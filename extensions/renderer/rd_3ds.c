/* rd_3ds.c - the Renderer extension's window and events on a Nintendo 3DS (see rd_window.h), over
 * extensions/3ds. An app has one window, as when it is embedded in another program.
 */
#include "rd_window.h"
#include "../3ds/ctr_host.h"
#include <stdlib.h>
#include <string.h>

/* A resizable window is at most this, so that text can be read on screens of 400 and 320 by 240. */
#define COMFORTABLE_WIDTH 480
#define COMFORTABLE_HEIGHT 288

static Win *window; /* the open one */
static int handle; /* its address stands for the screens */
static char *clipboard;

static void limit_size(const Win *w, int *width, int *height) {
	if (!(w->flags & FLAG_RESIZABLE)) return;
	if (*width > COMFORTABLE_WIDTH) *width = COMFORTABLE_WIDTH;
	if (*height > COMFORTABLE_HEIGHT) *height = COMFORTABLE_HEIGHT;
}

int rd_sys_create(Win *w, const char *title) {
	if (window) return 0;
	window = w;
	w->handle = &handle;
	limit_size(w, &w->width, &w->height);
	return 1;
}

void rd_sys_destroy(Win *w) {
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
	limit_size(w, &width, &height);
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
	rect[2] = 400;
	rect[3] = 240;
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
	return 1; /* there is nowhere to show it */
}

static void handle_event(Win *w, const CtrEvent *in) {
	static const int types[] = {0, EV_KEY_DOWN, EV_KEY_UP, EV_MOTION, EV_BUTTON_DOWN, EV_BUTTON_UP, EV_WHEEL, EV_LEAVE, EV_QUIT};
	Event *e;
	if (w->disabled) return;
	e = rd_push_event(w, types[in->type]);
	if (!e) return;
	switch (in->type) {
		case CTR_KEY_DOWN:
		case CTR_KEY_UP:
			e->vk = in->vk;
			e->repeat = in->repeat;
			if (in->text) rd_push_text(w, in->text);
			break;
		case CTR_MOTION:
			e->dx = in->x - w->mouse_x;
			e->dy = in->y - w->mouse_y;
			w->mouse_x = in->x;
			w->mouse_y = in->y;
			/* falls through */
		case CTR_BUTTON_DOWN:
		case CTR_BUTTON_UP:
			e->x = in->x;
			e->y = in->y;
			e->button = in->button;
			break;
		case CTR_WHEEL:
			e->x = in->x;
			e->y = in->y;
			e->dy = in->wheel;
			break;
	}
}

void rd_sys_pump(void) {
	CtrEvent e;
	ctr_poll();
	while (window && !rd_events_full() && ctr_next_event(&e)) handle_event(window, &e);
}

void rd_sys_wait(int milliseconds) {
	ctr_wait_event(milliseconds);
}

void rd_sys_set_cursor(Win *w, int shape) {
	if (w) w->cursor = shape;
}

/* The app's own: the system has none. */
int rd_sys_set_clipboard(Win *w, const char *text) {
	char *copy = strdup(text);
	if (!copy) return 0;
	free(clipboard);
	clipboard = copy;
	return 1;
}

char *rd_sys_get_clipboard(Win *w) {
	return clipboard ? strdup(clipboard) : NULL;
}

int rd_sys_is_dark(void) {
	return 0;
}

double rd_sys_ticks(void) {
	static double start;
	if (!start) start = ctr_now();
	return ctr_now() - start;
}

void rd_sys_sleep(int milliseconds) {
	ctr_sleep(milliseconds);
}

void rd_sys_shutdown(void) {
	free(clipboard);
	clipboard = NULL;
}

int rd_sys_embedded(void) {
	return 1;
}

void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb)) {
	/* The screens are the app's own. */
}
