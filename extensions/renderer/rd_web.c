/* rd_web.c - the Renderer extension's window, events, cursor and clipboard in a web page (see
 * rd_window.h), over extensions/web. The window is a canvas, and an app has only the one, as when it is
 * embedded in another program. It also has what rd_gl.c needs of rd_gl_cocoa.h, over WebGL.
 */
#include "rd_window.h"
#include "rd_gl_cocoa.h"
#include "../web/web_host.h"
#include <emscripten.h>
#include <stdlib.h>
#include <string.h>

static Win *window; /* the open one */
static int handle; /* its address stands for the canvas */
static int new_cursor; /* for windows opened after set_cursor */
static int vsync_on;

int rd_sys_create(Win *w, const char *title) {
	if (window || !web_canvas_open(w->width, w->height, (w->flags & FLAG_RESIZABLE) != 0)) return 0;
	window = w;
	w->handle = &handle;
	w->cursor = new_cursor;
	web_canvas_wanted(&w->width, &w->height, &w->scale);
	web_canvas_resize(w->width, w->height, w->width * w->scale, w->height * w->scale);
	web_set_title(title);
	web_set_cursor(new_cursor);
	return 1;
}

void rd_sys_destroy(Win *w) {
	web_canvas_close();
	window = NULL;
}

unsigned long rd_sys_last_error(void) {
	return 0;
}

void rd_sys_get_size(Win *w) {
}

void rd_sys_position(Win *w) {
	w->x = w->y = 0;
}

int rd_sys_resize(Win *w, int width, int height) {
	/* The page says how large a resizable one is. */
	if (w->flags & FLAG_RESIZABLE) return 1;
	web_canvas_resize(width, height, width * w->scale, height * w->scale);
	rd_window_resized(w, width, height, w->scale);
	return 1;
}

int rd_sys_move(Win *w, int x, int y) {
	return 1;
}

int rd_sys_follows_owner(const Win *w) {
	return 1;
}

int rd_sys_center(Win *w, const Win *over) {
	return 1;
}

int rd_sys_screen_rect(int x, int y, int rect[4]) {
	rect[0] = rect[1] = 0;
	web_screen_size(&rect[2], &rect[3]);
	return 1;
}

int rd_sys_shape(Win *w, const unsigned char *rgb, int width, int height, const unsigned char key[3]) {
	return 1;
}

void rd_sys_show(Win *w) {
}

void rd_sys_hide(Win *w) {
}

void rd_sys_enable(Win *w, int enabled) {
	w->disabled = !enabled;
}

int rd_sys_set_title(Win *w, const char *title) {
	web_set_title(title);
	return 1;
}

static void handle_event(Win *w, const WebEvent *in) {
	Event *e;
	if (w->disabled && in->type != WEB_FOCUS_LOST) return;
	switch (in->type) {
		case WEB_KEY_DOWN:
		case WEB_KEY_UP:
			e = rd_push_event(w, in->type == WEB_KEY_DOWN ? EV_KEY_DOWN : EV_KEY_UP);
			if (e) {
				e->vk = in->vk;
				e->mods = in->mods;
				e->repeat = in->repeat;
			}
			if (in->text) rd_push_text(w, (unsigned)in->text);
			break;
		case WEB_MOTION:
			if (w->tracking_leave && in->x == w->mouse_x && in->y == w->mouse_y) break;
			w->tracking_leave = 1;
			e = rd_push_event(w, EV_MOTION);
			if (e) {
				e->x = in->x;
				e->y = in->y;
				e->dx = in->x - w->mouse_x;
				e->dy = in->y - w->mouse_y;
			}
			w->mouse_x = in->x;
			w->mouse_y = in->y;
			break;
		case WEB_BUTTON_DOWN:
		case WEB_BUTTON_UP:
			e = rd_push_event(w, in->type == WEB_BUTTON_DOWN ? EV_BUTTON_DOWN : EV_BUTTON_UP);
			if (e) {
				e->button = in->button;
				e->x = in->x;
				e->y = in->y;
				e->mods = in->mods;
			}
			break;
		case WEB_WHEEL:
			e = rd_push_event(w, EV_WHEEL);
			if (e) {
				e->x = in->x;
				e->y = in->y;
				e->dy = in->wheel;
				e->mods = in->mods;
			}
			break;
		case WEB_LEAVE:
			w->tracking_leave = 0;
			rd_push_event(w, EV_LEAVE);
			break;
		case WEB_FOCUS_GAINED: rd_push_event(w, EV_FOCUS_GAINED); break;
		case WEB_FOCUS_LOST: rd_push_event(w, EV_FOCUS_LOST); break;
		case WEB_QUIT: rd_push_event(w, EV_QUIT); break;
	}
}

void rd_sys_pump(void) {
	WebEvent e;
	int width, height, scale;
	web_yield();
	if (!window) return;
	while (!rd_events_full() && web_next_event(&e)) handle_event(window, &e);
	web_canvas_wanted(&width, &height, &scale);
	if (width != window->width || height != window->height || scale != window->scale) {
		web_canvas_resize(width, height, width * scale, height * scale);
		rd_window_resized(window, width, height, scale);
	}
}

void rd_sys_wait(int milliseconds) {
	web_wait_event(milliseconds);
}

void rd_sys_set_cursor(Win *w, int shape) {
	if (w) w->cursor = shape;
	else new_cursor = shape;
	if (w) web_set_cursor(shape);
}

int rd_sys_set_clipboard(Win *w, const char *text) {
	web_set_clipboard(text);
	return 1;
}

char *rd_sys_get_clipboard(Win *w) {
	return web_get_clipboard();
}

int rd_sys_is_dark(void) {
	return web_is_dark();
}

double rd_sys_ticks(void) {
	static double start;
	if (!start) start = emscripten_get_now();
	return emscripten_get_now() - start;
}

void rd_sys_sleep(int milliseconds) {
	web_sleep(milliseconds);
}

void rd_sys_shutdown(void) {
}

int rd_sys_embedded(void) {
	return 1;
}

void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb)) {
	/* The canvas is on the page already. */
}

/* ------------------------------------------------------------------ WebGL, for rd_gl.c */

void *rd_glc_open(char *error) {
	if (web_canvas_webgl()) return &handle;
	rd_set_error(error, "The browser has no WebGL");
	return NULL;
}

void rd_glc_close(void *context) {
	/* It goes with the canvas. */
}

void *rd_glc_surface_create(void *context, RdWindow w, int width, int height, int vsync, char *error) {
	vsync_on = vsync;
	return &handle;
}

void rd_glc_surface_destroy(void *context, void *surface) {
}

int rd_glc_surface_resize(void *context, void *surface, int width, int height) {
	return 1;
}

int rd_glc_surface_bind(void *context, void *surface) {
	return 1;
}

int rd_glc_surface_present(void *context, void *surface) {
	if (vsync_on) web_wait_frame();
	else web_yield();
	return 1;
}
