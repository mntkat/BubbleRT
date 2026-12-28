/* web_host.h - what the extensions share in a web page: the canvas an app shows itself in, its input,
 * and giving the browser its turn. The JavaScript side is web_host.js.
 *
 * An app runs in the page's only thread, and scripts have loops of their own. The browser shows
 * frames, delivers input and plays sound only while the app waits in one of the functions here that
 * are marked "waits". The compiler lets them pause the program (Asyncify or JSPI).
 */
#ifndef WEB_HOST_H
#define WEB_HOST_H

enum {
	WEB_KEY_DOWN = 1, WEB_KEY_UP, WEB_MOTION, WEB_BUTTON_DOWN, WEB_BUTTON_UP, WEB_WHEEL, WEB_LEAVE,
	WEB_FOCUS_GAINED, WEB_FOCUS_LOST, WEB_QUIT
};

/* web_host.js writes these fields in this order. */
typedef struct {
	int type;
	int vk; /* a Windows virtual key code */
	int location; /* of the key: 1 left, 2 right, 3 the number pad */
	int text; /* the character that the key types, or 0 */
	int repeat;
	int mods; /* 1 shift, 2 ctrl (or Command), 4 alt */
	int x, y; /* in units of the canvas's size */
	int button; /* 1 left, 2 middle, 3 right */
	int wheel; /* notches, up is positive */
} WebEvent;

/* ------------------------------------------------------------------ the canvas: an app has one */

/* Whether there is a page at all; not when the program runs in Node. */
int web_available(void);
/* Makes the canvas. Its size on the page is width by height, or if it fills the page's box for the
 * app, whatever that is. */
int web_canvas_open(int width, int height, int fill);
void web_canvas_close(void);
/* The size it should have, and the screen's pixels in a unit, rounded up. */
void web_canvas_wanted(int *width, int *height, int *scale);
/* Gives it that size on the page, and pixels to draw in. That clears it. */
void web_canvas_resize(int width, int height, int pixel_width, int pixel_height);
/* Shows rows of RGBA bytes, top row first, in a canvas without WebGL. */
void web_canvas_put(const void *rgba, int width, int height);
/* Starts WebGL 1 on it. Returns 0 if the browser cannot. */
int web_canvas_webgl(void);
void web_set_title(const char *title);
void web_set_cursor(int shape); /* numbered as Godot's CursorShape; -1 for none */

/* ------------------------------------------------------------------ input */

/* Takes the oldest event. Returns 0 if there is none. */
int web_next_event(WebEvent *event);
void web_set_clipboard(const char *text);
char *web_get_clipboard(void); /* malloc'ed: what was last copied in the app or pasted in the page */
int web_is_dark(void);
void web_screen_size(int *width, int *height);

/* ------------------------------------------------------------------ time */

void web_sleep(int milliseconds); /* waits */
void web_wait_event(int milliseconds); /* waits, but no longer than until there is input */
void web_wait_frame(void); /* waits until the browser is about to show a frame */
/* Waits for a moment if the app has not for a while, so that one that never sleeps still gets input
 * and does not hang the page. */
void web_yield(void);

#endif
