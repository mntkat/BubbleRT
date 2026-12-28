/* win_embed.h - the app's side of bubblert_embed.h on Windows, for the extensions with windows:
 * frames go to the host instead of the screen, and input comes from it.
 */
#ifndef WIN_EMBED_H
#define WIN_EMBED_H

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bubblert_embed.h"

typedef struct {
	int active;
	HANDLE sent, received; /* set when the host, and the app, sent something */
	EmbedShared *shared;
	uint32_t written, read;
} EmbedLink;

static EmbedLink *embed_link(void) {
	static EmbedLink l;
	static int known;
	char value[64];
	unsigned handles[4];
	DWORD n;
	if (known) return &l;
	known = 1;
	n = GetEnvironmentVariableA(EMBED_ENV, value, sizeof(value));
	if (!n || n >= sizeof(value) || sscanf(value, "%x %x %x %x", &handles[0], &handles[1], &handles[2], &handles[3]) != 4) return &l;
	l.shared = (EmbedShared *)MapViewOfFile((HANDLE)(size_t)handles[0], FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, EMBED_MEMORY_BYTES);
	if (!l.shared) abort(); /* --embed checked it */
	l.sent = (HANDLE)(size_t)handles[1];
	l.received = (HANDLE)(size_t)handles[2];
	/* Where another extension, which had the app's window before, left off. */
	l.written = (uint32_t)l.shared->to_host.written;
	l.read = (uint32_t)l.shared->to_app.read;
	l.active = 1;
	return &l;
}

/* Whether this process runs its app inside another program. */
static int embed_active(void) {
	return embed_link()->active;
}

static EmbedShared *embed_shared(void) {
	return embed_link()->shared;
}

/* Another extension may have sent or read some since, so the counts are not only this one's. */
static void embed_send(int type, int a, int b, int c, double x, double y) {
	EmbedLink *l = embed_link();
	EmbedMessage m;
	memset(&m, 0, sizeof(m));
	m.type = type;
	m.a = a;
	m.b = b;
	m.c = c;
	m.x = x;
	m.y = y;
	l->written = (uint32_t)l->shared->to_host.written;
	embed_ring_put(&l->shared->to_host, &l->written, &m);
	SetEvent(l->received);
}

static int embed_receive(EmbedMessage *m) {
	EmbedLink *l = embed_link();
	l->read = (uint32_t)l->shared->to_app.read;
	return embed_ring_get(&l->shared->to_app, &l->read, m);
}

/* Where to draw the next frame, or NULL when the host has not kept up, and the frame is left out. */
static unsigned char *embed_begin_frame(int width, int height, int *slot) {
	EmbedShared *s = embed_shared();
	int tries, i;
	if (width < 1 || height < 1 || (size_t)width > EMBED_SLOT_BYTES / 4 / (size_t)height) return NULL;
	for (tries = 0; tries < 50; ++tries) {
		for (i = 0; i < EMBED_SLOTS; ++i) {
			if (InterlockedCompareExchange((volatile LONG *)&s->slots[i], EMBED_SLOT_BUSY, EMBED_SLOT_FREE) == EMBED_SLOT_FREE) {
				unsigned char *pixels = embed_commit(s, i, (size_t)width * (size_t)height * 4);
				if (!pixels) InterlockedExchange((volatile LONG *)&s->slots[i], EMBED_SLOT_FREE);
				*slot = i;
				return pixels;
			}
		}
		Sleep(1);
	}
	return NULL;
}

/* The pixels are drawn. The other size is the window's, in its units. */
static void embed_end_frame(int slot, int width, int height, int window_width, int window_height) {
	embed_send(EMBED_FRAME, slot, width, height, window_width, window_height);
}

#endif
