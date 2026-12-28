/* rd_win32.c - the Renderer extension's windows, events, cursors and clipboard on Windows (see
 * rd_window.h).
 */
#include "rd_window.h"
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

static int modifiers(void) {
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
		if (!w->buttons_down) SetCapture(w->handle);
		w->buttons_down |= 1 << button;
	} else {
		w->buttons_down &= ~(1 << button);
		if (!w->buttons_down) ReleaseCapture();
	}
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	Event *e;
	Win *w = rd_find_window(hwnd);
	if (!w) return DefWindowProcW(hwnd, msg, wp, lp); /* it is being made or destroyed */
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
			if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break; /* Alt+F4 and the system menu */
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
			if (!w->tracking_leave) {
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
			ScreenToClient(hwnd, &p);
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
	rect.left = rect.top = 0;
	rect.right = w->width;
	rect.bottom = w->height;
	AdjustWindowRect(&rect, style, FALSE);
	wide = rd_widen(title);
	if (!wide) return 0;
	w->handle = CreateWindowExW(w->flags & FLAG_POPUP ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0, window_class, wide, style,
			CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, w->owner ? w->owner->handle : NULL,
			NULL, rd_module, NULL);
	free(wide);
	w->cursor = new_cursor;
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
	if (GetClientRect(w->handle, &rect) && rect.right > 0 && rect.bottom > 0) {
		w->width = rect.right;
		w->height = rect.bottom;
	}
}

void rd_sys_position(Win *w) {
	POINT p = {0, 0};
	ClientToScreen(w->handle, &p);
	w->x = p.x;
	w->y = p.y;
}

/* How far the frame goes past the client area on each side (left and top are negative). */
static RECT frame_of(HWND hwnd) {
	RECT rect = {0, 0, 0, 0};
	AdjustWindowRect(&rect, (DWORD)GetWindowLong(hwnd, GWL_STYLE), FALSE);
	return rect;
}

int rd_sys_resize(Win *w, int width, int height) {
	RECT frame = frame_of(w->handle);
	return SetWindowPos(w->handle, NULL, 0, 0, width + frame.right - frame.left, height + frame.bottom - frame.top,
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0;
}

int rd_sys_move(Win *w, int x, int y) {
	RECT frame = frame_of(w->handle);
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

void rd_sys_pump(void) {
	MSG msg;
	while (!rd_events_full() && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

void rd_sys_wait(int milliseconds) {
	MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)milliseconds, QS_ALLINPUT);
}

void rd_sys_set_cursor(Win *w, int shape) {
	static const LPCTSTR shapes[RD_CURSOR_COUNT] = {
		IDC_ARROW, IDC_IBEAM, MAKEINTRESOURCE(32649) /* IDC_HAND */, IDC_CROSS, IDC_WAIT, IDC_APPSTARTING, IDC_ARROW,
		IDC_ARROW, IDC_NO, IDC_SIZENS, IDC_SIZEWE, IDC_SIZENESW, IDC_SIZENWSE, IDC_SIZEALL, IDC_SIZENS, IDC_SIZEWE,
		IDC_HELP
	};
	HCURSOR cursor = LoadCursor(NULL, shapes[shape]);
	if (!cursor) cursor = LoadCursor(NULL, IDC_ARROW);
	if (w) w->cursor = cursor;
	else new_cursor = cursor;
	if (w && w->tracking_leave) SetCursor(cursor);
}

int rd_sys_set_clipboard(Win *w, const char *text) {
	WCHAR *wide = rd_widen(text);
	int ok = 0;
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
	return 0;
}

void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb)) {
}
