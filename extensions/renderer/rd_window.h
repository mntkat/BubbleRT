/* rd_window.h - between the Renderer extension's core (renderer.c) and the system's windows,
 * events and desktop (rd_win32.c, rd_cocoa.m, rd_web.c or rd_3ds.c).
 *
 * Positions are of the drawing area's top-left corner, on the screen, down from the top. They, and
 * sizes, are in units: pixels on Windows, points on macOS, where a Retina display has two pixels to
 * a point.
 */
#ifndef RD_WINDOW_H
#define RD_WINDOW_H

#include "rd.h"

#define FLAG_HIDDEN 1
#define FLAG_VSYNC 2
#define FLAG_RESIZABLE 4
#define FLAG_POPUP 8 /* no frame, and never active: a menu that leaves the focus where it is */
#define FLAG_PASS_THROUGH 16 /* the mouse goes to what is under it, as with a tooltip */

#define RD_CURSOR_COUNT 17 /* numbered as Godot's CursorShape */

typedef struct Win {
	int id;
	RdWindow handle;
	RdHandle target; /* the backend's; NULL for the main window */
	int width, height;
	int scale; /* pixels in a unit */
	int flags;
	int x, y; /* of the drawing area, on the screen */
	struct Win *owner; /* it stays above this one, and closes with it */
	int mouse_x, mouse_y, buttons_down, tracking_leave;
#ifdef _WIN32
	HCURSOR cursor;
#else
	int cursor;
	int disabled;
#endif
	struct Win *next;
} Win;

enum {
	EV_QUIT, EV_KEY_DOWN, EV_KEY_UP, EV_TEXT, EV_MOTION, EV_BUTTON_DOWN, EV_BUTTON_UP, EV_WHEEL, EV_RESIZE,
	EV_EXPOSE, EV_FOCUS_GAINED, EV_FOCUS_LOST, EV_LEAVE, EV_CLOSE
};

typedef struct {
	int type, window;
	int vk, mods, repeat; /* a Windows virtual key code everywhere; 1 shift, 2 ctrl, 4 alt */
	int x, y, dx, dy, button;
	char text[8];
} Event;

/* ------------------------------------------------------------------ in the core */

/* NULL while the window is being made or destroyed. */
Win *rd_find_window(RdWindow handle);
int rd_is_main_window(const Win *w);
/* Returns NULL when the queue is full. */
Event *rd_push_event(const Win *w, int type);
void rd_push_text(const Win *w, unsigned codepoint);
int rd_events_full(void);
/* Call these when a window was resized or moved, by anyone. */
void rd_window_resized(Win *w, int width, int height, int scale);
void rd_window_moved(Win *w);

/* ------------------------------------------------------------------ in the system's part */

/* Makes the window, not shown, for w's size, flags and owner, and sets handle, scale and cursor. */
int rd_sys_create(Win *w, const char *title);
void rd_sys_destroy(Win *w);
unsigned long rd_sys_last_error(void);
void rd_sys_get_size(Win *w); /* sets width, height and scale */
void rd_sys_position(Win *w); /* sets x and y */
int rd_sys_resize(Win *w, int width, int height);
int rd_sys_move(Win *w, int x, int y);
/* Whether the system moves an owned window along with its owner by itself. */
int rd_sys_follows_owner(const Win *w);
int rd_sys_center(Win *w, const Win *over);
int rd_sys_screen_rect(int x, int y, int rect[4]);
/* Shows a window in front, active unless it is a popup. */
void rd_sys_show(Win *w);
void rd_sys_hide(Win *w);
void rd_sys_enable(Win *w, int enabled);
int rd_sys_set_title(Win *w, const char *title);
/* Leaves the pixels that have the key's color out of the window. rgb is width * height pixels. */
int rd_sys_shape(Win *w, const unsigned char *rgb, int width, int height, const unsigned char key[3]);
void rd_sys_pump(void);
void rd_sys_wait(int milliseconds);
void rd_sys_set_cursor(Win *w, int shape); /* w may be NULL: for windows made later */
int rd_sys_set_clipboard(Win *w, const char *text);
char *rd_sys_get_clipboard(Win *w); /* malloc'ed, or NULL */
int rd_sys_is_dark(void);
double rd_sys_ticks(void); /* milliseconds since the first call */
void rd_sys_sleep(int milliseconds);
void rd_sys_shutdown(void);
/* Whether the app is shown inside another program, as in a web page. It then has the main window
 * only, which the program gives its size if it is resizable. */
int rd_sys_embedded(void);
/* Before an embedded window presents: hands its frame to the program. read is the backend's. */
void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb));

#endif
