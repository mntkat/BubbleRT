/* bubblert_embed.h - between a program that shows an app inside itself (the browser plugin) and the
 * BubbleRT process that runs the app, started with --embed. macOS only.
 *
 * The app process is given three descriptors:
 * - EMBED_SOCKET: a datagram socket. Each datagram is one EmbedMessage.
 * - EMBED_MEMORY: shared memory, an EmbedShared and then EMBED_SLOTS frames of EMBED_SLOT_BYTES.
 * - EMBED_LIFELINE: a pipe that nothing is written to. It closes when the host is gone.
 *
 * The host must not trust anything the app process sends or writes: check it, from a copy.
 */
#ifndef BUBBLERT_EMBED_H
#define BUBBLERT_EMBED_H

#include <stddef.h>
#include <stdint.h>

#define EMBED_VERSION 1
#define EMBED_ENV "BUBBLERT_EMBED" /* set in the app process by --embed */

#define EMBED_SOCKET 3
#define EMBED_MEMORY 4
#define EMBED_LIFELINE 5

#define EMBED_SLOTS 3
#define EMBED_SLOT_BYTES (64 * 1024 * 1024) /* 5120 x 2880 fits. Memory is only used once written. */
#define EMBED_HEADER_BYTES (256 * 1024)
#define EMBED_MEMORY_BYTES ((size_t)EMBED_HEADER_BYTES + (size_t)EMBED_SLOTS * EMBED_SLOT_BYTES)
#define EMBED_TEXT_BYTES (64 * 1024)

enum { EMBED_SLOT_FREE, EMBED_SLOT_BUSY };

typedef struct {
	uint32_t version;
	/* The area the app is shown in, in points, and the pixels in a point. Set by the host. */
	volatile int32_t width, height, scale;
	/* The app takes a free slot, draws in it and sends its number. The host frees it. */
	volatile int32_t slots[EMBED_SLOTS];
	/* UTF-8 with a 0 at the end. The host fills paste before it sends the keys that paste. */
	char paste[EMBED_TEXT_BYTES];
	char copy[EMBED_TEXT_BYTES];
} EmbedShared;

enum {
	/* From the host. */
	EMBED_RESIZE = 1, /* width, height or scale changed */
	EMBED_MOUSE, /* a: an NSEventType, b: button, x, y: in the app's window from its top left */
	EMBED_KEY, /* a: an NSEventType, b: key code, c: whether it repeats, text, plain */
	EMBED_TEXT, /* text, from an input method */
	EMBED_FOCUS, /* a: whether it has it */
	EMBED_QUIT, /* the app is asked to end */
	/* From the app. */
	EMBED_FRAME = 100, /* a: slot, b, c: size in pixels (BGRX, no gaps), x, y: size in the window's units */
	EMBED_CURSOR, /* a: Godot's CursorShape, or -1 for none */
	EMBED_COPY /* copy is for the clipboard */
};

typedef struct {
	int32_t type;
	int32_t a, b, c;
	double x, y, dy;
	uint32_t mods; /* NSEventModifierFlags */
	uint16_t text[8], plain[8]; /* UTF-16, with a 0 at the end if there is room */
} EmbedMessage;

#endif
