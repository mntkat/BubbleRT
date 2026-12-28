/* rd_win32.c - the Renderer extension's windows, events, cursors and clipboard on Windows (see
 * rd_window.h).
 */
#include "rd_window.h"
#include "../windows/win_embed.h"
#include <math.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef WM_MOUSELEAVE
#define WM_MOUSELEAVE 0x02A3
#endif

HMODULE rd_module;

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
	if (reason == DLL_PROCESS_ATTACH) rd_module = instance;
	return TRUE;
}

static WCHAR high_surrogate;
static const WCHAR window_class[] = L"BubbleRTRenderer";
static int class_registered;
static HCURSOR new_cursor; /* for windows opened after set_cursor */

/* Pixels in a unit of an embedded window. */
static int embed_scale(void) {
	int scale = embed_shared()->scale;
	return scale < 1 ? 1 : scale;
}

static HWND embed_window; /* an embedded app has one */
static int embed_mods; /* of the message that is being handled */

static int modifiers(void) {
	if (embed_active()) return embed_mods;
	return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
			(GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

static void button_event(Win *w, int type, int button, LPARAM lp) {
	Event *e = rd_push_event(w, type);
	if (e) {
		e->button = button;
		e->x = (short)LOWORD(lp);
		e->y = (short)HIWORD(lp);
		e->mods = modifiers();
	}
	if (type == EV_BUTTON_DOWN) {
		if (!w->buttons_down && !embed_active()) SetCapture(w->handle);
		w->buttons_down |= 1 << button;
	} else {
		w->buttons_down &= ~(1 << button);
		if (!w->buttons_down && !embed_active()) ReleaseCapture();
	}
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	Event *e;
	Win *w = rd_find_window(hwnd);
	if (!w) return DefWindowProcW(hwnd, msg, wp, lp); /* it is being made or destroyed */
	if (embed_active() && (msg == WM_SIZE || msg == WM_MOVE)) return 0; /* the host says how large it is */
	switch (msg) {
		case WM_CLOSE:
			rd_push_event(w, rd_is_main_window(w) ? EV_QUIT : EV_CLOSE);
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_MOVE:
			if (!IsIconic(hwnd)) rd_window_moved(w);
			return 0;
		case WM_MOUSEACTIVATE:
			if (w->flags & FLAG_POPUP) return MA_NOACTIVATE;
			break;
		case WM_NCHITTEST:
			if (w->flags & FLAG_PASS_THROUGH) return HTTRANSPARENT;
			break;
		case WM_PAINT:
			ValidateRect(hwnd, NULL);
			rd_push_event(w, EV_EXPOSE);
			return 0;
		case WM_SETFOCUS:
			rd_push_event(w, EV_FOCUS_GAINED);
			return 0;
		case WM_KILLFOCUS:
			rd_push_event(w, EV_FOCUS_LOST);
			if (w->buttons_down) {
				w->buttons_down = 0;
				ReleaseCapture();
			}
			return 0;
		case WM_SIZE:
			if (wp != SIZE_MINIMIZED && LOWORD(lp) > 0 && HIWORD(lp) > 0) rd_window_resized(w, LOWORD(lp), HIWORD(lp), 1);
			return 0;
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYUP:
			e = rd_push_event(w, msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ? EV_KEY_DOWN : EV_KEY_UP);
			if (e) {
				e->vk = (int)wp;
				e->mods = modifiers();
				e->repeat = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && (lp & 0x40000000) != 0;
			}
			if ((msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && !embed_active()) break; /* Alt+F4 and the system menu */
			return 0;
		case WM_CHAR: {
			unsigned code = (unsigned)wp;
			if (code >= 0xD800 && code < 0xDC00) {
				high_surrogate = (WCHAR)code;
				return 0;
			}
			if (code >= 0xDC00 && code < 0xE000) {
				code = high_surrogate ? 0x10000 + ((high_surrogate - 0xD800) << 10) + (code - 0xDC00) : 0xFFFD;
			}
			high_surrogate = 0;
			rd_push_text(w, code);
			return 0;
		}
		case WM_MOUSEMOVE: {
			int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
			if (!w->tracking_leave && embed_active()) {
				w->tracking_leave = 1; /* the host tells */
			} else if (!w->tracking_leave) {
				TRACKMOUSEEVENT track;
				track.cbSize = sizeof(track);
				track.dwFlags = TME_LEAVE;
				track.hwndTrack = hwnd;
				track.dwHoverTime = 0;
				w->tracking_leave = TrackMouseEvent(&track) != 0;
			} else if (x == w->mouse_x && y == w->mouse_y) {
				return 0;
			}
			e = rd_push_event(w, EV_MOTION);
			if (e) {
				e->x = x;
				e->y = y;
				e->dx = x - w->mouse_x;
				e->dy = y - w->mouse_y;
			}
			w->mouse_x = x;
			w->mouse_y = y;
			return 0;
		}
		case WM_MOUSELEAVE:
			w->tracking_leave = 0;
			rd_push_event(w, EV_LEAVE);
			return 0;
		case WM_SETCURSOR:
			if (LOWORD(lp) != HTCLIENT || !w->cursor) break;
			SetCursor(w->cursor);
			return TRUE;
		case WM_LBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 1, lp); return 0;
		case WM_MBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 2, lp); return 0;
		case WM_RBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 3, lp); return 0;
		case WM_LBUTTONUP: button_event(w, EV_BUTTON_UP, 1, lp); return 0;
		case WM_MBUTTONUP: button_event(w, EV_BUTTON_UP, 2, lp); return 0;
		case WM_RBUTTONUP: button_event(w, EV_BUTTON_UP, 3, lp); return 0;
		case WM_MOUSEWHEEL: {
			POINT p;
			p.x = (short)LOWORD(lp);
			p.y = (short)HIWORD(lp);
			if (!embed_active()) ScreenToClient(hwnd, &p);
			e = rd_push_event(w, EV_WHEEL);
			if (e) {
				e->x = p.x;
				e->y = p.y;
				e->dy = (short)HIWORD(wp) / WHEEL_DELTA;
				e->mods = modifiers();
			}
			return 0;
		}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

WCHAR *rd_widen(const char *utf8) {
	int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
	WCHAR *w = n > 0 ? (WCHAR *)malloc(sizeof(WCHAR) * n) : NULL;
	if (w) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
	return w;
}

int rd_sys_create(Win *w, const char *title) {
	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
	RECT rect;
	WCHAR *wide;
	if (!class_registered) {
		WNDCLASSW wc;
		memset(&wc, 0, sizeof(wc));
		wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
		wc.lpfnWndProc = window_proc;
		wc.hInstance = rd_module;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(1));
		if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
		wc.lpszClassName = window_class;
		if (!RegisterClassW(&wc)) return 0;
		class_registered = 1;
	}
	if (w->flags & FLAG_POPUP) style = WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
	else if (w->flags & FLAG_RESIZABLE) style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
	if (embed_active()) {
		/* Never shown. Without a frame, it can be larger than the screen. */
		style = WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
		w->scale = embed_scale();
		if (w->flags & FLAG_RESIZABLE) {
			w->width = embed_shared()->width;
			w->height = embed_shared()->height;
		}
	}
	rect.left = rect.top = 0;
	rect.right = w->width * w->scale;
	rect.bottom = w->height * w->scale;
	AdjustWindowRect(&rect, style, FALSE);
	wide = rd_widen(title);
	if (!wide) return 0;
	w->handle = CreateWindowExW(w->flags & FLAG_POPUP ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0, window_class, wide, style,
			CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, w->owner ? w->owner->handle : NULL,
			NULL, rd_module, NULL);
	free(wide);
	w->cursor = new_cursor;
	if (embed_active()) embed_window = w->handle;
	return w->handle != NULL;
}

void rd_sys_destroy(Win *w) {
	if (w->buttons_down) ReleaseCapture();
	DestroyWindow(w->handle);
}

unsigned long rd_sys_last_error(void) {
	return GetLastError();
}

void rd_sys_get_size(Win *w) {
	RECT rect;
	if (embed_active()) return;
	if (GetClientRect(w->handle, &rect) && rect.right > 0 && rect.bottom > 0) {
		w->width = rect.right;
		w->height = rect.bottom;
	}
}

void rd_sys_position(Win *w) {
	POINT p = {0, 0};
	if (!embed_active()) ClientToScreen(w->handle, &p);
	w->x = p.x;
	w->y = p.y;
}

/* How far the frame goes past the client area on each side (left and top are negative). */
static RECT frame_of(HWND hwnd) {
	RECT rect = {0, 0, 0, 0};
	AdjustWindowRect(&rect, (DWORD)GetWindowLong(hwnd, GWL_STYLE), FALSE);
	return rect;
}

/* An embedded window was given another size. */
static void embed_set_size(Win *w, int width, int height, int scale) {
	SetWindowPos(w->handle, NULL, 0, 0, width * scale, height * scale, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	rd_window_resized(w, width, height, scale);
}

int rd_sys_resize(Win *w, int width, int height) {
	RECT frame = frame_of(w->handle);
	if (embed_active()) {
		/* The page says how large a resizable one is. */
		if (!(w->flags & FLAG_RESIZABLE)) embed_set_size(w, width, height, w->scale);
		return 1;
	}
	return SetWindowPos(w->handle, NULL, 0, 0, width + frame.right - frame.left, height + frame.bottom - frame.top,
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0;
}

int rd_sys_move(Win *w, int x, int y) {
	RECT frame = frame_of(w->handle);
	if (embed_active()) return 1;
	return SetWindowPos(w->handle, NULL, x + frame.left, y + frame.top, 0, 0,
			SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != 0;
}

int rd_sys_follows_owner(const Win *w) {
	return 0;
}

int rd_sys_center(Win *win, const Win *other) {
	MONITORINFO monitor;
	RECT area, rect;
	int w, h, x, y;
	if (embed_active()) return 1;
	monitor.cbSize = sizeof(monitor);
	if (!GetWindowRect(win->handle, &rect) ||
			!GetMonitorInfo(MonitorFromWindow(other ? other->handle : win->handle, MONITOR_DEFAULTTONEAREST), &monitor)) {
		return 0;
	}
	area = monitor.rcWork;
	/* A minimized window has no place to be over. */
	if (other && !IsIconic(other->handle)) GetWindowRect(other->handle, &area);
	w = rect.right - rect.left;
	h = rect.bottom - rect.top;
	x = area.left + (area.right - area.left - w) / 2;
	y = area.top + (area.bottom - area.top - h) / 2;
	if (x + w > monitor.rcWork.right) x = monitor.rcWork.right - w;
	if (y + h > monitor.rcWork.bottom) y = monitor.rcWork.bottom - h;
	if (x < monitor.rcWork.left) x = monitor.rcWork.left;
	if (y < monitor.rcWork.top) y = monitor.rcWork.top;
	return SetWindowPos(win->handle, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != 0;
}

int rd_sys_screen_rect(int x, int y, int rect[4]) {
	MONITORINFO monitor;
	POINT p;
	p.x = x;
	p.y = y;
	monitor.cbSize = sizeof(monitor);
	if (!GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &monitor)) return 0;
	rect[0] = monitor.rcWork.left;
	rect[1] = monitor.rcWork.top;
	rect[2] = monitor.rcWork.right - monitor.rcWork.left;
	rect[3] = monitor.rcWork.bottom - monitor.rcWork.top;
	return 1;
}

int rd_sys_shape(Win *w, const unsigned char *rgb, int width, int height, const unsigned char key[3]) {
	const unsigned char *p = rgb;
	RGNDATA *data = NULL;
	RECT *rects;
	HRGN region = NULL;
	int x, y, count = 0, capacity = 0, cut = 0;
	for (y = 0; y < height; ++y) {
		for (x = 0; x < width;) {
			int from;
			while (x < width && !memcmp(p + x * 3, key, 3)) {
				++x;
				cut = 1;
			}
			from = x;
			while (x < width && memcmp(p + x * 3, key, 3)) ++x;
			if (x == from) continue;
			if (count == capacity) {
				RGNDATA *grown;
				capacity = capacity ? capacity * 2 : height + 64;
				grown = (RGNDATA *)realloc(data, sizeof(RGNDATAHEADER) + sizeof(RECT) * (size_t)capacity);
				if (!grown) {
					free(data);
					return 0;
				}
				data = grown;
			}
			rects = (RECT *)data->Buffer;
			SetRect(&rects[count++], from, y, x, y + 1);
		}
		p += width * 3;
	}
	if (cut && count) {
		data->rdh.dwSize = sizeof(RGNDATAHEADER);
		data->rdh.iType = RDH_RECTANGLES;
		data->rdh.nCount = (DWORD)count;
		data->rdh.nRgnSize = 0;
		SetRect(&data->rdh.rcBound, 0, 0, width, height);
		region = ExtCreateRegion(NULL, sizeof(RGNDATAHEADER) + sizeof(RECT) * (DWORD)count, data);
	}
	free(data);
	return SetWindowRgn(w->handle, region, TRUE) != 0; /* the window owns the region now */
}

void rd_sys_show(Win *w) {
	if (embed_active()) return;
	if (w->flags & FLAG_POPUP) {
		SetWindowPos(w->handle, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
		return;
	}
	ShowWindow(w->handle, IsIconic(w->handle) ? SW_RESTORE : SW_SHOW);
	SetForegroundWindow(w->handle);
}

void rd_sys_hide(Win *w) {
	ShowWindow(w->handle, SW_HIDE);
}

void rd_sys_enable(Win *w, int enabled) {
	EnableWindow(w->handle, enabled ? TRUE : FALSE);
}

int rd_sys_set_title(Win *w, const char *title) {
	WCHAR *wide = rd_widen(title);
	int ok = wide && SetWindowTextW(w->handle, wide) != 0;
	free(wide);
	return ok;
}

static void embed_pump(void) {
	static const EmbedMessage none;
	EmbedMessage m = none;
	Win *w = embed_window ? rd_find_window(embed_window) : NULL;
	int i;
	if (!w) return;
	while (!rd_events_full() && embed_receive(&m)) {
		embed_mods = (int)m.mods;
		switch (m.type) {
			case EMBED_KEY:
				window_proc(w->handle, (UINT)m.a, (WPARAM)m.b, (LPARAM)m.c);
				break;
			case EMBED_MOUSE:
				window_proc(w->handle, (UINT)m.a, MAKEWPARAM(0, m.b), MAKELPARAM((int)floor(m.x), (int)floor(m.y)));
				break;
			case EMBED_TEXT:
				for (i = 0; i < 8 && m.text[i]; ++i) window_proc(w->handle, WM_CHAR, m.text[i], 0);
				break;
			case EMBED_FOCUS:
				if (!m.a) w->buttons_down = 0;
				rd_push_event(w, m.a ? EV_FOCUS_GAINED : EV_FOCUS_LOST);
				break;
			case EMBED_QUIT:
				rd_push_event(w, EV_QUIT);
				break;
		}
	}
	/* Looked at each time, as a message may have come before the window opened. */
	if (w->flags & FLAG_RESIZABLE) {
		if (w->width != embed_shared()->width || w->height != embed_shared()->height || w->scale != embed_scale()) {
			embed_set_size(w, embed_shared()->width, embed_shared()->height, embed_scale());
		}
	} else if (w->scale != embed_scale()) {
		embed_set_size(w, w->width, w->height, embed_scale());
	}
}

void rd_sys_pump(void) {
	MSG msg;
	if (embed_active()) embed_pump();
	while (!rd_events_full() && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

void rd_sys_wait(int milliseconds) {
	if (embed_active()) {
		HANDLE sent = embed_link()->sent;
		MsgWaitForMultipleObjects(1, &sent, FALSE, (DWORD)milliseconds, QS_ALLINPUT);
		return;
	}
	MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)milliseconds, QS_ALLINPUT);
}

void rd_sys_set_cursor(Win *w, int shape) {
	static const LPCTSTR shapes[RD_CURSOR_COUNT] = {
		IDC_ARROW, IDC_IBEAM, MAKEINTRESOURCE(32649) /* IDC_HAND */, IDC_CROSS, IDC_WAIT, IDC_APPSTARTING, IDC_ARROW,
		IDC_ARROW, IDC_NO, IDC_SIZENS, IDC_SIZEWE, IDC_SIZENESW, IDC_SIZENWSE, IDC_SIZEALL, IDC_SIZENS, IDC_SIZEWE,
		IDC_HELP
	};
	HCURSOR cursor;
	if (embed_active()) {
		embed_send(EMBED_CURSOR, shape, 0, 0, 0, 0);
		return;
	}
	cursor = LoadCursor(NULL, shapes[shape]);
	if (!cursor) cursor = LoadCursor(NULL, IDC_ARROW);
	if (w) w->cursor = cursor;
	else new_cursor = cursor;
	if (w && w->tracking_leave) SetCursor(cursor);
}

int rd_sys_set_clipboard(Win *w, const char *text) {
	WCHAR *wide;
	int ok = 0;
	if (embed_active()) {
		/* The host decides whether it gets there. */
		if (strlen(text) >= EMBED_TEXT_BYTES) return 0;
		strcpy(embed_shared()->copy, text);
		embed_send(EMBED_COPY, 0, 0, 0, 0, 0);
		return 1;
	}
	wide = rd_widen(text);
	if (wide) {
		size_t bytes = (wcslen(wide) + 1) * sizeof(WCHAR);
		HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
		if (memory) {
			memcpy(GlobalLock(memory), wide, bytes);
			GlobalUnlock(memory);
			if (OpenClipboard(w ? w->handle : NULL)) {
				EmptyClipboard();
				ok = SetClipboardData(CF_UNICODETEXT, memory) != NULL;
				CloseClipboard();
			}
			if (!ok) GlobalFree(memory);
		}
	}
	free(wide);
	return ok;
}

char *rd_sys_get_clipboard(Win *w) {
	HANDLE memory;
	char *text = NULL;
	if (embed_active()) {
		text = (char *)malloc(EMBED_TEXT_BYTES);
		if (text) memcpy(text, embed_shared()->paste, EMBED_TEXT_BYTES);
		if (text) text[EMBED_TEXT_BYTES - 1] = 0;
		return text;
	}
	if (!OpenClipboard(w ? w->handle : NULL)) return NULL;
	memory = GetClipboardData(CF_UNICODETEXT);
	if (memory) {
		const WCHAR *wide = (const WCHAR *)GlobalLock(memory);
		int n = wide ? WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL) : 0;
		if (n > 0) text = (char *)malloc((size_t)n);
		if (text) WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, n, NULL, NULL);
		if (wide) GlobalUnlock(memory);
	}
	CloseClipboard();
	return text;
}

/* Whether Windows 10 and later are set to dark apps; false on older ones. */
int rd_sys_is_dark(void) {
	HKEY key;
	DWORD light = 1, size = sizeof(light), type = 0;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
				KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
		if (RegQueryValueExW(key, L"AppsUseLightTheme", NULL, &type, (BYTE *)&light, &size) != ERROR_SUCCESS ||
				type != REG_DWORD) {
			light = 1;
		}
		RegCloseKey(key);
	}
	return light == 0;
}

double rd_sys_ticks(void) {
	static LARGE_INTEGER start, rate;
	LARGE_INTEGER now;
	if (!rate.QuadPart) {
		if (!QueryPerformanceFrequency(&rate) || !rate.QuadPart) return GetTickCount();
		QueryPerformanceCounter(&start);
	}
	QueryPerformanceCounter(&now);
	return (double)(now.QuadPart - start.QuadPart) * 1000.0 / (double)rate.QuadPart;
}

void rd_sys_sleep(int milliseconds) {
	Sleep((DWORD)milliseconds);
}

void rd_sys_shutdown(void) {
	if (class_registered) UnregisterClassW(window_class, rd_module);
	class_registered = 0;
}

int rd_sys_embedded(void) {
	return embed_active();
}

/* A hidden window does not wait for the display, so its frames keep the time one would. */
static void keep_time(void) {
	static double due;
	double now = rd_sys_ticks();
	if (!due) timeBeginPeriod(1); /* for as long as the process lives */
	if (due > now) Sleep((DWORD)(due - now + 0.5));
	due = (due > now - 100 ? due : now) + 1000.0 / 60;
}

void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb)) {
	static unsigned char *rgb;
	static size_t capacity;
	int width = w->width * w->scale, height = w->height * w->scale, slot;
	size_t n = (size_t)width * height, i;
	unsigned char *out = embed_begin_frame(width, height, &slot);
	const unsigned char *in;
	if (out && capacity < n) {
		free(rgb);
		rgb = (unsigned char *)malloc(n * 3);
		capacity = rgb ? n : 0;
	}
	if (out && rgb && read(0, 0, width, height, rgb)) {
		for (in = rgb, i = 0; i < n; ++i, in += 3, out += 4) {
			*(DWORD *)out = 0xFF000000u | ((DWORD)in[0] << 16) | ((DWORD)in[1] << 8) | in[2];
		}
		embed_end_frame(slot, width, height, w->width, w->height);
	} else if (out) {
		InterlockedExchange((volatile LONG *)&embed_shared()->slots[slot], EMBED_SLOT_FREE);
	}
	if (w->flags & FLAG_VSYNC) keep_time();
}
