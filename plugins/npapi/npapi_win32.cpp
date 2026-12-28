// npapi_win32.cpp - the BubbleRT browser plugin (NPAPI) for Windows. npapi.m is the one for macOS, and
// looks the same to a page: <embed type="application/x-bubblert" src="app.fzx" args="...">.
//
// The app runs in a process of its own (player_win32.h), in a sandbox, since it can come from any site.
// The plugin has the browser load the package. It has a window in the page, in which it draws the app's
// frames, and it hands the app the input that the window gets.
//
// Scripts see the element's state ("empty", "loading", "running", "ended" or "failed"), error,
// exitCode and version, and can call start(url) or start() and stop().
#include "player_win32.h"

#include <npapi.h>
#include <npfunctions.h>
#include <npruntime.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PLUGIN_NAME "BubbleRT"
#define PLUGIN_VERSION "1.0.0"
#define PLUGIN_DESCRIPTION "Runs BubbleRT apps (.fzx) in web pages."

static const __int64 MAX_PACKAGE = 256 * 1024 * 1024;
static const WCHAR INSTANCE_PROPERTY[] = L"BubbleRTInstance";
static const WCHAR PROCEDURE_PROPERTY[] = L"BubbleRTProcedure";

static NPNetscapeFuncs browser;
static HMODULE module;

enum State { STATE_EMPTY, STATE_LOADING, STATE_RUNNING, STATE_ENDED, STATE_FAILED };
static const char *const STATE_NAMES[] = { "empty", "loading", "running", "ended", "failed" };

static void update_instance(void *p_npp);

static std::wstring widen(const std::string &p_text) {
	int n = p_text.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, p_text.data(), (int)p_text.size(), NULL, 0);
	std::wstring wide(n, L'\0');
	if (n) {
		MultiByteToWideChar(CP_UTF8, 0, p_text.data(), (int)p_text.size(), &wide[0], n);
	}
	return wide;
}

static std::wstring runtime_folder() {
	std::vector<WCHAR> path(32768);
	DWORD n = GetModuleFileNameW(module, &path[0], (DWORD)path.size());
	std::wstring file(&path[0], n);
	return file.substr(0, file.rfind(L'\\')) + L"\\BubbleRT";
}

static std::string lower(std::string p_text) {
	for (size_t i = 0; i < p_text.size(); i++) {
		if (p_text[i] >= 'A' && p_text[i] <= 'Z') {
			p_text[i] += 'a' - 'A';
		}
	}
	return p_text;
}

// The site an address is of: scheme, host and port. Its apps share a folder, and no other site's do. Hex
// keeps any two names apart. Empty if the address cannot be used.
static std::string site_of(const std::string &p_address) {
	size_t colon = p_address.find(':');
	if (colon == std::string::npos) {
		return std::string();
	}
	std::string scheme = lower(p_address.substr(0, colon)), host, port = "0";
	if (p_address.compare(colon + 1, 2, "//") == 0) {
		size_t from = colon + 3, end = p_address.find_first_of("/\\?#", from);
		host = lower(p_address.substr(from, end == std::string::npos ? end : end - from));
		size_t at = host.rfind('@');
		if (at != std::string::npos) {
			host.erase(0, at + 1);
		}
		size_t separator = host.rfind(':'), bracket = host.rfind(']');
		if (separator != std::string::npos && (bracket == std::string::npos || separator > bracket)) {
			if (separator + 1 < host.size()) {
				port = host.substr(separator + 1);
			}
			host.erase(separator);
		}
	}
	std::string site = scheme + "_" + host + "_" + port, name;
	for (size_t i = 0; i < site.size(); i++) {
		unsigned char c = (unsigned char)site[i];
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') {
			name += (char)c;
		} else {
			char code[4];
			sprintf(code, "%%%02x", c);
			name += code;
		}
	}
	// The runtime does not take longer paths than Windows' old limit.
	return name.size() > 100 ? std::string() : name;
}

static std::wstring data_folder(const std::string &p_site) {
	WCHAR base[MAX_PATH];
	DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
	return n && n < MAX_PATH ? std::wstring(base) + L"\\BubbleRT\\web\\" + widen(p_site) : std::wstring();
}

// ------------------------------------------------------------------ one element

class Instance : public PlayerOwner {
public:
	NPP npp;
	HWND window;
	State state;
	std::string error, url;
	std::string source; // the element's src or data, until it is loaded
	bool embedded; // in a page, rather than a page of its own
	std::vector<std::wstring> arguments;
	Player *player;
	std::wstring temp;
	NPStream *stream; // the package while it loads
	HANDLE file;
	__int64 received;
	INT_PTR request; // the last one's number
	NPObject *object;
	bool inside, focused;
	int buttons;
	volatile LONG told; // the browser is to call update_instance

	explicit Instance(NPP p_npp) :
			npp(p_npp), window(NULL), state(STATE_EMPTY), embedded(false), player(NULL), stream(NULL), file(INVALID_HANDLE_VALUE),
			received(0), request(0), object(NULL), inside(false), focused(false), buttons(0), told(0) {}

	virtual void player_needs_update() {
		if (!InterlockedExchange(&told, 1)) {
			browser.pluginthreadasynccall(npp, update_instance, npp);
		}
	}

	void redraw() {
		if (window) {
			InvalidateRect(window, NULL, FALSE);
		}
	}

	void fail(const std::string &p_why) {
		state = STATE_FAILED;
		error = p_why;
		redraw();
	}

	void close_file() {
		if (file != INVALID_HANDLE_VALUE) {
			CloseHandle(file);
		}
		file = INVALID_HANDLE_VALUE;
	}

	void drop_package() {
		close_file();
		stream = NULL;
		if (!temp.empty()) {
			remove_folder(temp);
		}
		temp.clear();
	}

	void stop() {
		if (player) {
			player->stop();
			player->release();
		}
		player = NULL;
		drop_package();
		state = STATE_EMPTY;
		error.clear();
	}

	void get_area(int &r_width, int &r_height, int &r_dpi) const {
		RECT r = { 0, 0, 1, 1 };
		GetClientRect(window, &r);
		HDC dc = GetDC(window);
		r_width = r.right;
		r_height = r.bottom;
		r_dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
		if (dc) {
			ReleaseDC(window, dc);
		}
	}

	void resized() {
		int width, height, dpi;
		if (player && window) {
			get_area(width, height, dpi);
			player->resize(width, height, dpi);
			redraw();
		}
	}

	bool begin_stream(NPStream *p_stream) {
		if (stream || player || !p_stream->url) {
			return false;
		}
		url = p_stream->url;
		temp = make_temp_folder();
		if (temp.empty()) {
			fail("Cannot make a temporary folder.");
			return false;
		}
		file = CreateFileW((temp + L"\\app.fzx").c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE) {
			drop_package();
			fail("Cannot write a temporary file.");
			return false;
		}
		stream = p_stream;
		received = 0;
		state = STATE_LOADING;
		error.clear();
		redraw();
		return true;
	}

	void end_stream(NPReason p_reason) {
		std::string site = site_of(url), why;
		std::wstring data = data_folder(site);
		close_file();
		if (p_reason != NPRES_DONE || !received || site.empty() || data.empty()) {
			drop_package();
			fail("The app could not be loaded.");
			return;
		}
		stream = NULL;
		int width, height, dpi;
		get_area(width, height, dpi);
		player = Player::create(this, width, height, dpi);
		if (!player || !player->start(runtime_folder(), temp + L"\\app.fzx", site, data, temp, arguments, why)) {
			if (player) {
				player->stop();
				player->release();
			}
			player = NULL;
			drop_package();
			fail(why.empty() ? "BubbleRT could not start." : why);
			return;
		}
		temp.clear(); // the player deletes it
		state = STATE_RUNNING;
		if (focused) {
			player->send_focus(true);
		}
	}

	void update_player() {
		InterlockedExchange(&told, 0); // first, so that what comes from now on is told again
		if (!player) {
			return;
		}
		HCURSOR before = player->get_cursor();
		// Before the messages are read, so that none are missed.
		bool running = player->is_running(), changed = player->update();
		if (inside && player->get_cursor() != before) {
			SetCursor(player->get_cursor());
		}
		if (!running && state == STATE_RUNNING) {
			int code = player->get_exit_code();
			state = code ? STATE_FAILED : STATE_ENDED;
			if (code) {
				error = player->get_output();
				if (error.empty()) {
					char text[64];
					sprintf(text, code < 0 ? "The app ended with code 0x%08x." : "The app ended with code %d.", code);
					error = text;
				}
			}
			changed = true;
		}
		if (changed) {
			redraw();
		}
	}

	// From a script, or a click on an app that has ended. NULL for the same app again.
	bool start(const char *p_address) {
		std::string address = p_address ? p_address : url;
		if (address.empty()) {
			return false;
		}
		stop();
		url = address; // to try again; the stream has the full one
		state = STATE_LOADING;
		redraw();
		if (browser.geturlnotify(npp, address.c_str(), NULL, (void *)++request) != NPERR_NO_ERROR) {
			fail("The app could not be loaded.");
			return false;
		}
		return true;
	}

	void paint();
	bool handle(UINT p_message, WPARAM p_wparam, LPARAM p_lparam, LRESULT &r_result);
	void attach(HWND p_window);
	void detach();
};

static Instance *instance_of(NPP p_npp) {
	return p_npp ? (Instance *)p_npp->pdata : NULL;
}

// The browser drops these calls when the instance is destroyed.
static void update_instance(void *p_npp) {
	Instance *instance = instance_of((NPP)p_npp);
	if (instance) {
		instance->update_player();
	}
}

// ------------------------------------------------------------------ the window

void Instance::paint() {
	PAINTSTRUCT ps;
	RECT r;
	HDC screen = BeginPaint(window, &ps);
	if (!screen) {
		return;
	}
	GetClientRect(window, &r);
	// Drawn apart first, so that it does not flicker.
	HDC dc = CreateCompatibleDC(screen);
	HBITMAP bitmap = CreateCompatibleBitmap(screen, r.right > 0 ? r.right : 1, r.bottom > 0 ? r.bottom : 1);
	if (dc && bitmap) {
		HGDIOBJ old_bitmap = SelectObject(dc, bitmap);
		FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
		bool shown = player && player->is_shown();
		if (shown) {
			player->draw(dc);
		}
		std::wstring text;
		if (state == STATE_FAILED) {
			text = L"The app stopped.\n" + widen(error) + L"\n\nClick to start it again.";
		} else if (state == STATE_ENDED) {
			text = L"The app has ended. Click to start it again.";
		} else if (state == STATE_LOADING || (state == STATE_RUNNING && !shown)) {
			text = L"Loading\x2026";
		}
		if (!text.empty()) {
			// What is below shows through.
			HDC shade = CreateCompatibleDC(screen);
			HBITMAP pixel = CreateCompatibleBitmap(screen, 1, 1);
			if (shade && pixel) {
				BLENDFUNCTION blend = { AC_SRC_OVER, 0, 217, 0 };
				HGDIOBJ old_pixel = SelectObject(shade, pixel);
				SetPixel(shade, 0, 0, RGB(20, 23, 33));
				AlphaBlend(dc, 0, 0, r.right, r.bottom, shade, 0, 0, 1, 1, blend);
				SelectObject(shade, old_pixel);
			}
			DeleteObject(pixel);
			DeleteDC(shade);
			HFONT font = CreateFontW(-MulDiv(12, GetDeviceCaps(screen, LOGPIXELSY), 96), 0, 0, 0, FW_NORMAL, 0, 0, 0,
					DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
			HGDIOBJ old_font = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, RGB(255, 255, 255));
			RECT inner = r;
			InflateRect(&inner, -12, -12);
			DrawTextW(dc, text.c_str(), (int)text.size(), &inner, DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_EXPANDTABS);
			SelectObject(dc, old_font);
			if (font) {
				DeleteObject(font);
			}
		}
		BitBlt(screen, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
		SelectObject(dc, old_bitmap);
	}
	DeleteObject(bitmap);
	DeleteDC(dc);
	EndPaint(window, &ps);
}

// Whether the message is dealt with; the browser's own procedure gets it otherwise.
bool Instance::handle(UINT p_message, WPARAM p_wparam, LPARAM p_lparam, LRESULT &r_result) {
	int x = (short)LOWORD(p_lparam), y = (short)HIWORD(p_lparam), button = 0;
	r_result = 0;
	switch (p_message) {
		case WM_PAINT:
			paint();
			return true;
		case WM_ERASEBKGND:
			r_result = 1;
			return true;
		case WM_SIZE:
			resized();
			return false;
		case WM_GETDLGCODE:
			r_result = DLGC_WANTALLKEYS | DLGC_WANTARROWS | DLGC_WANTCHARS | DLGC_WANTTAB;
			return true;
		case WM_SETFOCUS:
		case WM_KILLFOCUS:
			focused = p_message == WM_SETFOCUS;
			if (player) {
				player->send_focus(focused);
			}
			return false;
		case WM_SETCURSOR:
			if (LOWORD(p_lparam) != HTCLIENT) {
				return false;
			}
			SetCursor(player && state == STATE_RUNNING ? player->get_cursor() : LoadCursor(NULL, IDC_ARROW));
			r_result = TRUE;
			return true;
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYUP: {
			// What the key types is already in the queue, and comes as a WM_CHAR too.
			MSG typed;
			WCHAR text = 0;
			if (p_message == WM_KEYDOWN && PeekMessageW(&typed, window, WM_CHAR, WM_CHAR, PM_NOREMOVE)) {
				text = (WCHAR)typed.wParam;
			}
			if (player) {
				player->send_key(p_message, p_wparam, p_lparam, text);
			}
			// Alt+F4 and the menus stay the browser's.
			return p_message == WM_KEYDOWN || p_message == WM_KEYUP;
		}
		case WM_CHAR:
			if (player) {
				player->send_text((WCHAR)p_wparam);
			}
			return true;
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK:
		case WM_LBUTTONUP:
			button = 1;
			break;
		case WM_RBUTTONDOWN:
		case WM_RBUTTONDBLCLK:
		case WM_RBUTTONUP:
			button = 2;
			break;
		case WM_MBUTTONDOWN:
		case WM_MBUTTONDBLCLK:
		case WM_MBUTTONUP:
			button = 4;
			break;
		case WM_MOUSEMOVE:
			if (!inside) {
				TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, window, 0 };
				inside = TrackMouseEvent(&track) != 0;
			}
			if (player) {
				player->send_mouse(p_message, x, y, 0);
			}
			return true;
		case WM_MOUSELEAVE:
			inside = false;
			if (player) {
				player->send_mouse(p_message, 0, 0, 0);
			}
			return true;
		case WM_MOUSEWHEEL: {
			POINT at = { x, y };
			if (!player || state != STATE_RUNNING) {
				return false;
			}
			ScreenToClient(window, &at);
			player->send_mouse(p_message, at.x, at.y, (short)HIWORD(p_wparam));
			return true;
		}
		case WM_CAPTURECHANGED:
			buttons = 0;
			return false;
		default:
			return false;
	}
	// A button.
	if (p_message == WM_LBUTTONUP || p_message == WM_RBUTTONUP || p_message == WM_MBUTTONUP) {
		// One that was pressed on an app that had ended is not the new app's.
		if (!(buttons & button)) {
			return true;
		}
		buttons &= ~button;
		if (player) {
			player->send_mouse(p_message, x, y, 0);
		}
		if (!buttons) {
			ReleaseCapture();
		}
		return true;
	}
	SetFocus(window);
	if (state == STATE_ENDED || state == STATE_FAILED) {
		start(NULL);
		return true;
	}
	if (!buttons) {
		SetCapture(window);
	}
	buttons |= button;
	if (player) {
		// The second press of a double click is one like any other.
		player->send_mouse(button == 1 ? WM_LBUTTONDOWN : button == 2 ? WM_RBUTTONDOWN : WM_MBUTTONDOWN, x, y, 0);
	}
	return true;
}

static LRESULT CALLBACK window_procedure(HWND p_window, UINT p_message, WPARAM p_wparam, LPARAM p_lparam) {
	Instance *instance = (Instance *)GetPropW(p_window, INSTANCE_PROPERTY);
	WNDPROC before = (WNDPROC)GetPropW(p_window, PROCEDURE_PROPERTY);
	LRESULT result;
	if (p_message == WM_NCDESTROY) {
		if (instance) {
			instance->window = NULL;
		}
		RemovePropW(p_window, INSTANCE_PROPERTY);
		RemovePropW(p_window, PROCEDURE_PROPERTY);
	} else if (instance && instance->handle(p_message, p_wparam, p_lparam, result)) {
		return result;
	}
	return before ? CallWindowProcW(before, p_window, p_message, p_wparam, p_lparam)
				  : DefWindowProcW(p_window, p_message, p_wparam, p_lparam);
}

// The browser made the window. Its procedure still gets what the plugin does not use, the focus among it.
void Instance::attach(HWND p_window) {
	if (p_window == window) {
		return;
	}
	detach();
	window = p_window;
	if (!GetPropW(window, PROCEDURE_PROPERTY)) {
		SetPropW(window, PROCEDURE_PROPERTY, (HANDLE)GetWindowLongPtrW(window, GWLP_WNDPROC));
		SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)window_procedure);
	}
	SetPropW(window, INSTANCE_PROPERTY, (HANDLE)this);
	resized();
	redraw();
}

void Instance::detach() {
	if (!window) {
		return;
	}
	if (buttons) {
		ReleaseCapture();
	}
	RemovePropW(window, INSTANCE_PROPERTY);
	// Unless another procedure was put before this one, which then still calls it.
	if ((WNDPROC)GetWindowLongPtrW(window, GWLP_WNDPROC) == window_procedure) {
		SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)GetPropW(window, PROCEDURE_PROPERTY));
		RemovePropW(window, PROCEDURE_PROPERTY);
	}
	window = NULL;
	inside = focused = false;
	buttons = 0;
}

// ------------------------------------------------------------------ for scripts

struct ScriptObject {
	NPObject base;
	NPP npp;
};

static NPObject *script_allocate(NPP p_npp, NPClass *) {
	ScriptObject *object = (ScriptObject *)calloc(1, sizeof(ScriptObject));
	if (object) {
		object->npp = p_npp;
	}
	return (NPObject *)object;
}

static void script_deallocate(NPObject *p_object) {
	free(p_object);
}

static void script_invalidate(NPObject *p_object) {
	((ScriptObject *)p_object)->npp = NULL;
}

static bool is_named(NPIdentifier p_id, const char *p_name) {
	return p_id == browser.getstringidentifier(p_name);
}

static bool script_has_method(NPObject *, NPIdentifier p_name) {
	return is_named(p_name, "start") || is_named(p_name, "stop");
}

static bool script_has_property(NPObject *, NPIdentifier p_name) {
	return is_named(p_name, "state") || is_named(p_name, "error") || is_named(p_name, "exitCode") || is_named(p_name, "version");
}

static bool script_invoke(NPObject *p_object, NPIdentifier p_name, const NPVariant *p_args, uint32_t p_count, NPVariant *r_result) {
	Instance *instance = instance_of(((ScriptObject *)p_object)->npp);
	if (!instance) {
		return false;
	}
	if (is_named(p_name, "stop")) {
		instance->stop();
		instance->redraw();
		VOID_TO_NPVARIANT(*r_result);
		return true;
	}
	if (is_named(p_name, "start")) {
		std::string address;
		if (p_count > 1 || (p_count == 1 && !NPVARIANT_IS_STRING(p_args[0]))) {
			browser.setexception(p_object, "start takes an address, or nothing");
			return false;
		}
		if (p_count) {
			NPString s = NPVARIANT_TO_STRING(p_args[0]);
			address.assign(s.UTF8Characters, s.UTF8Length);
		}
		bool started = instance->start(p_count ? address.c_str() : NULL);
		BOOLEAN_TO_NPVARIANT(started, *r_result);
		return true;
	}
	return false;
}

static bool return_string(const std::string &p_text, NPVariant *r_result) {
	char *copy = (char *)browser.memalloc((uint32_t)p_text.size() + 1);
	if (!copy) {
		return false;
	}
	memcpy(copy, p_text.c_str(), p_text.size() + 1);
	STRINGN_TO_NPVARIANT(copy, (uint32_t)p_text.size(), *r_result);
	return true;
}

static bool script_get(NPObject *p_object, NPIdentifier p_name, NPVariant *r_result) {
	Instance *instance = instance_of(((ScriptObject *)p_object)->npp);
	if (!instance) {
		return false;
	}
	if (is_named(p_name, "version")) {
		return return_string(PLUGIN_VERSION, r_result);
	}
	if (is_named(p_name, "state")) {
		return return_string(STATE_NAMES[instance->state], r_result);
	}
	if (is_named(p_name, "error")) {
		return return_string(instance->error, r_result);
	}
	if (is_named(p_name, "exitCode")) {
		if (instance->player && !instance->player->is_running()) {
			INT32_TO_NPVARIANT(instance->player->get_exit_code(), *r_result);
		} else {
			NULL_TO_NPVARIANT(*r_result);
		}
		return true;
	}
	return false;
}

static NPClass script_class = {
	NP_CLASS_STRUCT_VERSION, script_allocate, script_deallocate, script_invalidate, script_has_method, script_invoke, NULL,
	script_has_property, script_get, NULL, NULL, NULL, NULL
};

// ------------------------------------------------------------------ for the browser

static NPError npp_new(NPMIMEType, NPP p_npp, uint16_t p_mode, int16_t p_argc, char *p_names[], char *p_values[], NPSavedData *) {
	if (!p_npp) {
		return NPERR_INVALID_INSTANCE_ERROR;
	}
	Instance *instance = new Instance(p_npp);
	instance->embedded = p_mode == NP_EMBED;
	for (int i = 0; i < p_argc; i++) {
		if (!p_names[i] || !p_values[i]) {
			continue;
		}
		std::string name = lower(p_names[i]);
		if (*p_values[i] && instance->embedded && (name == "src" || name == "data")) {
			instance->source = p_values[i];
		}
		if (name == "args") {
			std::wstring all = widen(p_values[i]);
			const WCHAR *spaces = L" \t\r\n";
			size_t from = all.find_first_not_of(spaces);
			instance->arguments.clear();
			while (from != std::wstring::npos) {
				size_t end = all.find_first_of(spaces, from);
				instance->arguments.push_back(all.substr(from, end == std::wstring::npos ? end : end - from));
				from = all.find_first_not_of(spaces, end);
			}
		}
	}
	p_npp->pdata = instance;
	return NPERR_NO_ERROR;
}

static NPError npp_destroy(NPP p_npp, NPSavedData **) {
	Instance *instance = instance_of(p_npp);
	if (!instance) {
		return NPERR_INVALID_INSTANCE_ERROR;
	}
	instance->stop();
	instance->detach();
	if (instance->object) {
		browser.releaseobject(instance->object);
	}
	p_npp->pdata = NULL;
	delete instance;
	return NPERR_NO_ERROR;
}

static NPError npp_set_window(NPP p_npp, NPWindow *p_window) {
	Instance *instance = instance_of(p_npp);
	if (!instance) {
		return NPERR_INVALID_INSTANCE_ERROR;
	}
	if (!p_window || !p_window->window) {
		instance->detach();
		return NPERR_NO_ERROR;
	}
	instance->attach((HWND)p_window->window);
	if (!instance->source.empty() && p_window->width && p_window->height) {
		// Not in npp_new, where the browser takes no requests yet.
		std::string source = instance->source;
		instance->source.clear();
		instance->start(source.c_str());
	}
	return NPERR_NO_ERROR;
}

static NPError npp_new_stream(NPP p_npp, NPMIMEType, NPStream *p_stream, NPBool, uint16_t *r_type) {
	Instance *instance = instance_of(p_npp);
	if (!instance) {
		return NPERR_INVALID_INSTANCE_ERROR;
	}
	*r_type = NP_NORMAL;
	return instance->begin_stream(p_stream) ? NPERR_NO_ERROR : NPERR_GENERIC_ERROR;
}

static NPError npp_destroy_stream(NPP p_npp, NPStream *p_stream, NPReason p_reason) {
	Instance *instance = instance_of(p_npp);
	if (instance && p_stream == instance->stream) {
		instance->end_stream(p_reason);
	}
	return NPERR_NO_ERROR;
}

static int32_t npp_write_ready(NPP, NPStream *) {
	return 256 * 1024;
}

static int32_t npp_write(NPP p_npp, NPStream *p_stream, int32_t, int32_t p_length, void *p_buffer) {
	Instance *instance = instance_of(p_npp);
	DWORD done = 0;
	if (!instance || p_stream != instance->stream || instance->file == INVALID_HANDLE_VALUE || p_length < 0) {
		return -1;
	}
	instance->received += p_length;
	if (instance->received > MAX_PACKAGE || !WriteFile(instance->file, p_buffer, (DWORD)p_length, &done, NULL) ||
			done != (DWORD)p_length) {
		return -1;
	}
	return p_length;
}

// A request that ended without a stream failed, whatever the reason says: a page that is not found is
// NPRES_DONE.
static void npp_url_notify(NPP p_npp, const char *, NPReason, void *p_data) {
	Instance *instance = instance_of(p_npp);
	if (instance && (INT_PTR)p_data == instance->request && instance->state == STATE_LOADING && !instance->stream) {
		instance->fail("The app could not be loaded.");
	}
}

// Only plugins without a window get events.
static int16_t npp_event(NPP, void *) {
	return 0;
}

static NPError npp_get_value(NPP p_npp, NPPVariable p_variable, void *r_value) {
	Instance *instance = instance_of(p_npp);
	switch ((int)p_variable) {
		case NPPVpluginNameString:
			*(const char **)r_value = PLUGIN_NAME;
			return NPERR_NO_ERROR;
		case NPPVpluginDescriptionString:
			*(const char **)r_value = PLUGIN_DESCRIPTION;
			return NPERR_NO_ERROR;
		// The plugin asks for it itself, as it is not told when the browser's own request fails.
		case NPPVpluginCancelSrcStream:
			*(NPBool *)r_value = instance && instance->embedded;
			return NPERR_NO_ERROR;
		case NPPVpluginScriptableNPObject:
			if (!instance) {
				return NPERR_INVALID_INSTANCE_ERROR;
			}
			if (!instance->object) {
				instance->object = browser.createobject(p_npp, &script_class);
			}
			if (!instance->object) {
				return NPERR_OUT_OF_MEMORY_ERROR;
			}
			*(NPObject **)r_value = browser.retainobject(instance->object);
			return NPERR_NO_ERROR;
	}
	return NPERR_GENERIC_ERROR;
}

static NPError npp_set_value(NPP, NPNVariable, void *) {
	return NPERR_NO_ERROR;
}

BOOL WINAPI DllMain(HINSTANCE p_module, DWORD p_reason, LPVOID) {
	if (p_reason == DLL_PROCESS_ATTACH) {
		module = p_module;
		DisableThreadLibraryCalls(p_module);
	}
	return TRUE;
}

NPError OSCALL NP_Initialize(NPNetscapeFuncs *p_functions) {
	if (!p_functions) {
		return NPERR_INVALID_FUNCTABLE_ERROR;
	}
	if (p_functions->version >> 8 > NP_VERSION_MAJOR) {
		return NPERR_INCOMPATIBLE_VERSION_ERROR;
	}
	// pluginthreadasynccall is the newest one that is needed.
	if (p_functions->size < offsetof(NPNetscapeFuncs, construct)) {
		return NPERR_INVALID_FUNCTABLE_ERROR;
	}
	memset(&browser, 0, sizeof(browser));
	memcpy(&browser, p_functions, p_functions->size < sizeof(browser) ? p_functions->size : sizeof(browser));
	return NPERR_NO_ERROR;
}

NPError OSCALL NP_GetEntryPoints(NPPluginFuncs *r_functions) {
	if (!r_functions || r_functions->size < offsetof(NPPluginFuncs, setvalue) + sizeof(r_functions->setvalue)) {
		return NPERR_INVALID_FUNCTABLE_ERROR;
	}
	r_functions->version = (NP_VERSION_MAJOR << 8) | NP_VERSION_MINOR;
	r_functions->newp = npp_new;
	r_functions->destroy = npp_destroy;
	r_functions->setwindow = npp_set_window;
	r_functions->newstream = npp_new_stream;
	r_functions->destroystream = npp_destroy_stream;
	r_functions->asfile = NULL;
	r_functions->writeready = npp_write_ready;
	r_functions->write = npp_write;
	r_functions->print = NULL;
	r_functions->event = npp_event;
	r_functions->urlnotify = npp_url_notify;
	r_functions->getvalue = npp_get_value;
	r_functions->setvalue = npp_set_value;
	return NPERR_NO_ERROR;
}

NPError OSCALL NP_Shutdown() {
	return NPERR_NO_ERROR;
}
