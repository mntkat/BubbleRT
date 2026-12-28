/* web_host.c - see web_host.h. The rest is in web_host.js. */
#include "web_host.h"
#include <emscripten.h>

/* In web_host.js. */
void web_js_sleep(int milliseconds);
void web_js_wait_event(int milliseconds);
void web_js_wait_frame(void);
void web_js_turn(void);

#define LONGEST_TURN 12 /* milliseconds */

static double last_wait;

void web_sleep(int milliseconds) {
	web_js_sleep(milliseconds);
	last_wait = emscripten_get_now();
}

void web_wait_event(int milliseconds) {
	web_js_wait_event(milliseconds);
	last_wait = emscripten_get_now();
}

void web_wait_frame(void) {
	web_js_wait_frame();
	last_wait = emscripten_get_now();
}

void web_yield(void) {
	if (emscripten_get_now() - last_wait < LONGEST_TURN) return;
	web_js_turn();
	last_wait = emscripten_get_now();
}
