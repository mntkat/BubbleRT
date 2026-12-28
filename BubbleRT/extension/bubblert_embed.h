/* bubblert_embed.h - between a program that shows an app inside itself (the browser plugin) and the
 * BubbleRT process that runs the app, started with --embed.
 *
 * On macOS the app process is given three descriptors:
 * - EMBED_SOCKET: a datagram socket. Each datagram is one EmbedMessage.
 * - EMBED_MEMORY: shared memory, an EmbedShared and then EMBED_SLOTS frames of EMBED_SLOT_BYTES.
 * - EMBED_LIFELINE: a pipe that nothing is written to. It closes when the host is gone.
 *
 * On Windows it inherits four handles, and $BUBBLERT_EMBED has their values in hex, separated by
 * spaces: the shared memory (EmbedShared, with the messages in it, and then the frames), an event that
 * is set when the host has sent something, one for when the app has, and the end of the lifeline pipe.
 * The memory of the frames is reserved: commit what is needed of it before touching it (embed_commit).
 * The two may be a 32-bit and a 64-bit program, so everything here has the same layout in both.
 *
 * The host must not trust anything the app process sends or writes: check it, from a copy.
 */
#ifndef BUBBLERT_EMBED_H
#define BUBBLERT_EMBED_H

#include <stddef.h>
#if defined(_MSC_VER) && _MSC_VER < 1600
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
#else
#include <stdint.h>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

#define EMBED_VERSION 1
#define EMBED_ENV "BUBBLERT_EMBED" /* set in the app process: by --embed on macOS, by the host on Windows */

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
	int32_t type;
	int32_t a, b, c;
	double x, y, dy;
	uint32_t mods; /* NSEventModifierFlags; on Windows 1 shift, 2 ctrl, 4 alt */
	uint16_t text[8], plain[8]; /* UTF-16, with a 0 at the end if there is room */
} EmbedMessage;

#ifdef _WIN32
#define EMBED_RING 256 /* a power of two */

/* Messages one way. Each side only trusts its own count. */
typedef struct {
	volatile LONG written, read;
	EmbedMessage messages[EMBED_RING];
} EmbedRing;
#endif

typedef struct {
	uint32_t version;
	/* The area the app is shown in, in points, and the pixels in a point. Set by the host. */
	volatile int32_t width, height, scale;
	/* The app takes a free slot, draws in it and sends its number. The host frees it. */
	volatile int32_t slots[EMBED_SLOTS];
	/* UTF-8 with a 0 at the end. The host fills paste before it sends the keys that paste. */
	char paste[EMBED_TEXT_BYTES];
	char copy[EMBED_TEXT_BYTES];
#ifdef _WIN32
	EmbedRing to_app, to_host;
#endif
} EmbedShared;

enum {
	/* From the host. */
	EMBED_RESIZE = 1, /* width, height or scale changed */
	/* a: an NSEventType, b: button, x, y: in the app's window from its top left.
	 * On Windows a: a WM_ message, b: how far the wheel turned. */
	EMBED_MOUSE,
	/* a: an NSEventType, b: key code, c: whether it repeats, text, plain.
	 * On Windows a: a WM_ message, b: virtual key, c: its lParam, text: what the key types. */
	EMBED_KEY,
	EMBED_TEXT, /* text, from an input method */
	EMBED_FOCUS, /* a: whether it has it */
	EMBED_QUIT, /* the app is asked to end */
	/* From the app. */
	EMBED_FRAME = 100, /* a: slot, b, c: size in pixels (BGRX, no gaps), x, y: size in the window's units */
	EMBED_CURSOR, /* a: Godot's CursorShape, or -1 for none */
	EMBED_COPY /* copy is for the clipboard */
};

#ifdef _WIN32
/* Leaves the message out, and returns 0, if the other side has not read enough. */
static __inline int embed_ring_put(EmbedRing *ring, uint32_t *written, const EmbedMessage *m) {
	if (*written - (uint32_t)ring->read >= EMBED_RING) return 0;
	ring->messages[*written % EMBED_RING] = *m;
	InterlockedExchange(&ring->written, (LONG)++*written);
	return 1;
}

static __inline int embed_ring_get(EmbedRing *ring, uint32_t *read, EmbedMessage *m) {
	if ((uint32_t)ring->written == *read) return 0;
	MemoryBarrier();
	*m = ring->messages[*read % EMBED_RING];
	InterlockedExchange(&ring->read, (LONG)++*read);
	return 1;
}

/* A slot's pixels, with memory behind the first bytes of them, or NULL. */
static __inline unsigned char *embed_commit(EmbedShared *shared, int slot, size_t bytes) {
	unsigned char *pixels = (unsigned char *)shared + EMBED_HEADER_BYTES + (size_t)slot * EMBED_SLOT_BYTES;
	return VirtualAlloc(pixels, bytes, MEM_COMMIT, PAGE_READWRITE) ? pixels : NULL;
}
#endif

#endif
