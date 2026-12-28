/* cocoa_embed.h - the app's side of bubblert_embed.h, for the extensions with windows: frames go to
 * the host instead of the screen, and input comes from it. The window exists but never shows.
 *
 * As with cocoa_app.h, an includer first names its class, with COCOA_EMBED_EVENT.
 */
#ifndef COCOA_EMBED_H
#define COCOA_EMBED_H

#import <Cocoa/Cocoa.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "bubblert_embed.h"

/* A mouse event, with those of NSEvent's properties that the views read. AppKit has no way to make
 * an NSEvent with a window, a button and a wheel. */
@interface COCOA_EMBED_EVENT : NSObject
@property(nonatomic) NSEventType type;
@property(nonatomic) NSPoint locationInWindow;
@property(nonatomic) NSEventModifierFlags modifierFlags;
@property(nonatomic) NSInteger buttonNumber;
@property(nonatomic) CGFloat scrollingDeltaY;
@property(nonatomic) BOOL hasPreciseScrollingDeltas;
@property(nonatomic) NSEventPhase phase;
@end
@implementation COCOA_EMBED_EVENT
@end

/* Whether this process runs its app inside another program. */
static int embed_active(void) {
	static int active = -1;
	if (active < 0) active = getenv(EMBED_ENV) != NULL;
	return active;
}

static EmbedShared *embed_shared(void) {
	static EmbedShared *shared;
	void *p;
	if (!shared) {
		p = mmap(NULL, EMBED_MEMORY_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, EMBED_MEMORY, 0);
		if (p == MAP_FAILED) abort(); /* --embed checked it */
		shared = (EmbedShared *)p;
	}
	return shared;
}

static void embed_send(int type, int a, int b, int c, double x, double y) {
	EmbedMessage m;
	memset(&m, 0, sizeof(m));
	m.type = type;
	m.a = a;
	m.b = b;
	m.c = c;
	m.x = x;
	m.y = y;
	send(EMBED_SOCKET, &m, sizeof(m), 0);
}

static int embed_receive(EmbedMessage *m) {
	return recv(EMBED_SOCKET, m, sizeof(*m), MSG_DONTWAIT) == (ssize_t)sizeof(*m);
}

static inline void embed_wait(int milliseconds) {
	struct pollfd p = {EMBED_SOCKET, POLLIN, 0};
	poll(&p, 1, milliseconds);
}

/* Where to draw the next frame, or NULL when the host has not kept up, and the frame is left out. */
static unsigned char *embed_begin_frame(int width, int height, int *slot) {
	EmbedShared *s = embed_shared();
	int tries, i;
	if (width < 1 || height < 1 || (size_t)width * (size_t)height * 4 > EMBED_SLOT_BYTES) return NULL;
	for (tries = 0; tries < 50; ++tries) {
		for (i = 0; i < EMBED_SLOTS; ++i) {
			if (__sync_bool_compare_and_swap(&s->slots[i], EMBED_SLOT_FREE, EMBED_SLOT_BUSY)) {
				*slot = i;
				return (unsigned char *)s + EMBED_HEADER_BYTES + (size_t)i * EMBED_SLOT_BYTES;
			}
		}
		usleep(1000);
	}
	return NULL;
}

/* The view gets a key or mouse message as if from AppKit. height is the window's. */
static void embed_dispatch(NSView *view, const EmbedMessage *m, int height) {
	NSEventType type = (NSEventType)m->a;
	NSUInteger text = 0, plain = 0;
	COCOA_EMBED_EVENT *mouse;
	NSEvent *event;
	if (m->type == EMBED_KEY) {
		while (text < 8 && m->text[text]) ++text;
		while (plain < 8 && m->plain[plain]) ++plain;
		if (type != NSEventTypeKeyDown && type != NSEventTypeKeyUp && type != NSEventTypeFlagsChanged) return;
		event = [NSEvent keyEventWithType:type
								 location:NSZeroPoint
							modifierFlags:m->mods
								timestamp:0
							 windowNumber:0
								  context:nil
							   characters:[NSString stringWithCharacters:m->text length:text]
			  charactersIgnoringModifiers:[NSString stringWithCharacters:m->plain length:plain]
								isARepeat:m->c != 0
								  keyCode:(unsigned short)m->b];
		if (type == NSEventTypeKeyDown) [view keyDown:event];
		else if (type == NSEventTypeKeyUp) [view keyUp:event];
		else [view flagsChanged:event];
		return;
	}
	mouse = [[COCOA_EMBED_EVENT alloc] init];
	mouse.type = type;
	mouse.locationInWindow = NSMakePoint(m->x, height - m->y);
	mouse.modifierFlags = m->mods;
	mouse.buttonNumber = m->b;
	mouse.scrollingDeltaY = m->dy;
	mouse.hasPreciseScrollingDeltas = m->c != 0;
	event = (NSEvent *)mouse;
	switch (type) {
		case NSEventTypeLeftMouseDown: [view mouseDown:event]; break;
		case NSEventTypeLeftMouseUp: [view mouseUp:event]; break;
		case NSEventTypeRightMouseDown: [view rightMouseDown:event]; break;
		case NSEventTypeRightMouseUp: [view rightMouseUp:event]; break;
		case NSEventTypeOtherMouseDown: [view otherMouseDown:event]; break;
		case NSEventTypeOtherMouseUp: [view otherMouseUp:event]; break;
		case NSEventTypeMouseMoved: [view mouseMoved:event]; break;
		case NSEventTypeLeftMouseDragged: [view mouseDragged:event]; break;
		case NSEventTypeMouseEntered: [view mouseEntered:event]; break;
		case NSEventTypeMouseExited: [view mouseExited:event]; break;
		case NSEventTypeScrollWheel: [view scrollWheel:event]; break;
		default: break;
	}
}

#endif
