/* sdl_cocoa.m - SDL 1.2's video driver for macOS: a 32-bit software surface in a Cocoa window.
 *
 * A pixel is a point, so on a Retina display it is a square of four. There is no full-screen mode,
 * OpenGL or YUV overlay, which the extension does not use.
 */
#include "SDL_config.h"
#include "SDL_video.h"
#include "SDL_mouse.h"
#include "src/video/SDL_sysvideo.h"
#include "src/video/SDL_pixels_c.h"
#include "src/video/SDL_cursor_c.h"
#include "src/events/SDL_events_c.h"
#import <Carbon/Carbon.h> /* kVK_ key codes */
#import <QuartzCore/QuartzCore.h>
#define COCOA_APP_DELEGATE SdlAppDelegate
#import "../macos/cocoa_app.h"
#define COCOA_EMBED_EVENT SdlEmbedEvent
#import "../macos/cocoa_embed.h"

@interface SdlView : NSView
@end

/* SDL 1.2 has one window. */
static NSWindow *window;
static SdlView *view;
static id quit_observer;
static NSCursor *cursor; /* what SDL shows now */
static BOOL inside; /* whether the mouse is over the view */

struct WMcursor {
	CFTypeRef cursor;
};

/* ------------------------------------------------------------------ keys */

static SDLKey key_of(NSEvent *event) {
	static const struct { unsigned short code; SDLKey key; } keys[] = {
		{kVK_Escape, SDLK_ESCAPE}, {kVK_Space, SDLK_SPACE}, {kVK_Return, SDLK_RETURN}, {kVK_Delete, SDLK_BACKSPACE},
		{kVK_ForwardDelete, SDLK_DELETE}, {kVK_Tab, SDLK_TAB}, {kVK_LeftArrow, SDLK_LEFT}, {kVK_RightArrow, SDLK_RIGHT},
		{kVK_UpArrow, SDLK_UP}, {kVK_DownArrow, SDLK_DOWN}, {kVK_Shift, SDLK_LSHIFT}, {kVK_RightShift, SDLK_RSHIFT},
		{kVK_Control, SDLK_LCTRL}, {kVK_RightControl, SDLK_RCTRL}, {kVK_Option, SDLK_LALT}, {kVK_RightOption, SDLK_RALT},
		{kVK_Command, SDLK_LMETA}, {kVK_RightCommand, SDLK_RMETA}, {kVK_CapsLock, SDLK_CAPSLOCK},
		{kVK_PageUp, SDLK_PAGEUP}, {kVK_PageDown, SDLK_PAGEDOWN}, {kVK_Home, SDLK_HOME}, {kVK_End, SDLK_END},
		{kVK_Help, SDLK_INSERT}, {kVK_ANSI_KeypadClear, SDLK_NUMLOCK}, {kVK_ANSI_KeypadEnter, SDLK_KP_ENTER},
		{kVK_ANSI_KeypadEquals, SDLK_KP_EQUALS}, {kVK_ANSI_KeypadMultiply, SDLK_KP_MULTIPLY},
		{kVK_ANSI_KeypadPlus, SDLK_KP_PLUS}, {kVK_ANSI_KeypadMinus, SDLK_KP_MINUS}, {kVK_ANSI_KeypadDecimal, SDLK_KP_PERIOD},
		{kVK_ANSI_KeypadDivide, SDLK_KP_DIVIDE}, {kVK_ANSI_Keypad0, SDLK_KP0}, {kVK_ANSI_Keypad1, SDLK_KP1},
		{kVK_ANSI_Keypad2, SDLK_KP2}, {kVK_ANSI_Keypad3, SDLK_KP3}, {kVK_ANSI_Keypad4, SDLK_KP4},
		{kVK_ANSI_Keypad5, SDLK_KP5}, {kVK_ANSI_Keypad6, SDLK_KP6}, {kVK_ANSI_Keypad7, SDLK_KP7},
		{kVK_ANSI_Keypad8, SDLK_KP8}, {kVK_ANSI_Keypad9, SDLK_KP9}, {kVK_F1, SDLK_F1}, {kVK_F2, SDLK_F2}, {kVK_F3, SDLK_F3},
		{kVK_F4, SDLK_F4}, {kVK_F5, SDLK_F5}, {kVK_F6, SDLK_F6}, {kVK_F7, SDLK_F7}, {kVK_F8, SDLK_F8}, {kVK_F9, SDLK_F9},
		{kVK_F10, SDLK_F10}, {kVK_F11, SDLK_F11}, {kVK_F12, SDLK_F12}, {kVK_F13, SDLK_F13}, {kVK_F14, SDLK_F14},
		{kVK_F15, SDLK_F15}
	};
	/* Where the keys are, for a layout without Latin letters. */
	static const struct { unsigned short code; char c; } places[] = {
		{kVK_ANSI_A, 'a'}, {kVK_ANSI_B, 'b'}, {kVK_ANSI_C, 'c'}, {kVK_ANSI_D, 'd'}, {kVK_ANSI_E, 'e'}, {kVK_ANSI_F, 'f'},
		{kVK_ANSI_G, 'g'}, {kVK_ANSI_H, 'h'}, {kVK_ANSI_I, 'i'}, {kVK_ANSI_J, 'j'}, {kVK_ANSI_K, 'k'}, {kVK_ANSI_L, 'l'},
		{kVK_ANSI_M, 'm'}, {kVK_ANSI_N, 'n'}, {kVK_ANSI_O, 'o'}, {kVK_ANSI_P, 'p'}, {kVK_ANSI_Q, 'q'}, {kVK_ANSI_R, 'r'},
		{kVK_ANSI_S, 's'}, {kVK_ANSI_T, 't'}, {kVK_ANSI_U, 'u'}, {kVK_ANSI_V, 'v'}, {kVK_ANSI_W, 'w'}, {kVK_ANSI_X, 'x'},
		{kVK_ANSI_Y, 'y'}, {kVK_ANSI_Z, 'z'}, {kVK_ANSI_0, '0'}, {kVK_ANSI_1, '1'}, {kVK_ANSI_2, '2'}, {kVK_ANSI_3, '3'},
		{kVK_ANSI_4, '4'}, {kVK_ANSI_5, '5'}, {kVK_ANSI_6, '6'}, {kVK_ANSI_7, '7'}, {kVK_ANSI_8, '8'}, {kVK_ANSI_9, '9'},
		{kVK_ANSI_Semicolon, ';'}, {kVK_ANSI_Equal, '='}, {kVK_ANSI_Comma, ','}, {kVK_ANSI_Minus, '-'},
		{kVK_ANSI_Period, '.'}, {kVK_ANSI_Slash, '/'}, {kVK_ANSI_Grave, '`'}, {kVK_ANSI_LeftBracket, '['},
		{kVK_ANSI_Backslash, '\\'}, {kVK_ANSI_RightBracket, ']'}, {kVK_ANSI_Quote, '\''}
	};
	unsigned short code = event.keyCode;
	NSString *text;
	unichar c = 0;
	size_t i;
	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
		if (keys[i].code == code) return keys[i].key;
	}
	if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp) {
		text = [event charactersByApplyingModifiers:0];
		if (text.length) c = [text characterAtIndex:0];
	}
	if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
	if (c > ' ' && c < 127) return (SDLKey)c;
	for (i = 0; i < sizeof(places) / sizeof(places[0]); ++i) {
		if (places[i].code == code) return (SDLKey)places[i].c;
	}
	return SDLK_UNKNOWN;
}

static void send_key(Uint8 state, NSEvent *event) {
	SDL_keysym key;
	SDL_memset(&key, 0, sizeof(key));
	key.scancode = (Uint8)event.keyCode;
	key.sym = key_of(event);
	if (state == SDL_PRESSED && event.type == NSEventTypeKeyDown && SDL_TranslateUNICODE && event.characters.length) {
		unichar c = [event.characters characterAtIndex:0];
		if (c < 0xF700 || c > 0xF8FF) key.unicode = c; /* AppKit's codes for keys that type nothing */
	}
	SDL_PrivateKeyboard(state, &key);
}

/* ------------------------------------------------------------------ the window */

@implementation SdlView {
	NSTrackingArea *tracking;
	CGFloat wheel; /* the part of a notch that a trackpad has scrolled */
	BOOL controlClick;
}

- (BOOL)isFlipped {
	return YES;
}
- (BOOL)isOpaque {
	return YES;
}
- (BOOL)acceptsFirstResponder {
	return YES;
}
/* A click that activates the window counts, as on Windows. */
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
	return YES;
}
- (BOOL)wantsUpdateLayer {
	return YES;
}
- (void)updateLayer {
}

- (void)updateTrackingAreas {
	[super updateTrackingAreas];
	if (tracking) [self removeTrackingArea:tracking];
	tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
											options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
													NSTrackingCursorUpdate | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
											  owner:self
										   userInfo:nil];
	[self addTrackingArea:tracking];
}

- (void)motion:(NSEvent *)event {
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	/* SDL keeps it in the window. */
	SDL_PrivateMouseMotion(0, 0, (Sint16)SDL_max(-32768, SDL_min(32767, floor(p.x))),
			(Sint16)SDL_max(-32768, SDL_min(32767, floor(p.y))));
}
- (void)button:(Uint8)button state:(Uint8)state from:(NSEvent *)event {
	[self motion:event];
	SDL_PrivateMouseButton(state, button, 0, 0);
}

- (void)mouseDown:(NSEvent *)event {
	/* Control-click is a right click to a Mac user. */
	controlClick = (event.modifierFlags & NSEventModifierFlagControl) != 0;
	[self button:controlClick ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT state:SDL_PRESSED from:event];
}
- (void)mouseUp:(NSEvent *)event {
	[self button:controlClick ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT state:SDL_RELEASED from:event];
	controlClick = NO;
}
- (void)rightMouseDown:(NSEvent *)event {
	[self button:SDL_BUTTON_RIGHT state:SDL_PRESSED from:event];
}
- (void)rightMouseUp:(NSEvent *)event {
	[self button:SDL_BUTTON_RIGHT state:SDL_RELEASED from:event];
}
- (void)otherMouseDown:(NSEvent *)event {
	if (event.buttonNumber == 2) [self button:SDL_BUTTON_MIDDLE state:SDL_PRESSED from:event];
}
- (void)otherMouseUp:(NSEvent *)event {
	if (event.buttonNumber == 2) [self button:SDL_BUTTON_MIDDLE state:SDL_RELEASED from:event];
}
- (void)mouseMoved:(NSEvent *)event {
	if (inside) [self motion:event];
}
- (void)mouseDragged:(NSEvent *)event {
	[self motion:event];
}
- (void)rightMouseDragged:(NSEvent *)event {
	[self motion:event];
}
- (void)otherMouseDragged:(NSEvent *)event {
	[self motion:event];
}
- (void)mouseEntered:(NSEvent *)event {
	inside = YES;
	if (!embed_active()) [cursor set];
	SDL_PrivateAppActive(1, SDL_APPMOUSEFOCUS);
	[self motion:event];
}
- (void)mouseExited:(NSEvent *)event {
	inside = NO;
	SDL_PrivateAppActive(0, SDL_APPMOUSEFOCUS);
}
- (void)cursorUpdate:(NSEvent *)event {
	[cursor set];
}

- (void)scrollWheel:(NSEvent *)event {
	int notches;
	if (event.hasPreciseScrollingDeltas) {
		/* A trackpad scrolls by points. */
		if (event.phase == NSEventPhaseBegan) wheel = 0;
		wheel += event.scrollingDeltaY / 24;
		notches = (int)wheel;
		wheel -= notches;
	} else {
		notches = (int)(event.scrollingDeltaY > 0 ? ceil(event.scrollingDeltaY) : floor(event.scrollingDeltaY));
	}
	for (; notches; notches += notches > 0 ? -1 : 1) {
		Uint8 button = notches > 0 ? SDL_BUTTON_WHEELUP : SDL_BUTTON_WHEELDOWN;
		SDL_PrivateMouseButton(SDL_PRESSED, button, 0, 0);
		SDL_PrivateMouseButton(SDL_RELEASED, button, 0, 0);
	}
}

- (void)keyDown:(NSEvent *)event {
	send_key(SDL_PRESSED, event); /* SDL drops the repeats */
}
- (void)keyUp:(NSEvent *)event {
	send_key(SDL_RELEASED, event);
}
- (void)flagsChanged:(NSEvent *)event {
	/* The bit for each key itself, as the left and right ones share a flag. */
	static const struct { unsigned short code; NSUInteger bit; } sides[] = {
		{kVK_Control, NX_DEVICELCTLKEYMASK}, {kVK_RightControl, NX_DEVICERCTLKEYMASK},
		{kVK_Shift, NX_DEVICELSHIFTKEYMASK}, {kVK_RightShift, NX_DEVICERSHIFTKEYMASK},
		{kVK_Command, NX_DEVICELCMDKEYMASK}, {kVK_RightCommand, NX_DEVICERCMDKEYMASK},
		{kVK_Option, NX_DEVICELALTKEYMASK}, {kVK_RightOption, NX_DEVICERALTKEYMASK}
	};
	size_t i;
	if (event.keyCode == kVK_CapsLock) send_key(SDL_PRESSED, event); /* SDL makes on and off of it */
	for (i = 0; i < sizeof(sides) / sizeof(sides[0]); ++i) {
		if (sides[i].code == event.keyCode) send_key(event.modifierFlags & sides[i].bit ? SDL_PRESSED : SDL_RELEASED, event);
	}
}
@end

@interface SdlWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation SdlWindowDelegate
- (BOOL)windowShouldClose:(NSWindow *)sender {
	SDL_PrivateQuit();
	return NO;
}
- (void)windowDidBecomeKey:(NSNotification *)note {
	SDL_PrivateAppActive(1, SDL_APPINPUTFOCUS);
}
- (void)windowDidResignKey:(NSNotification *)note {
	SDL_PrivateAppActive(0, SDL_APPINPUTFOCUS);
}
- (void)windowDidMiniaturize:(NSNotification *)note {
	SDL_PrivateAppActive(0, SDL_APPACTIVE);
}
- (void)windowDidDeminiaturize:(NSNotification *)note {
	SDL_PrivateAppActive(1, SDL_APPACTIVE);
	SDL_PrivateExpose();
}
- (void)windowDidResize:(NSNotification *)note {
	SDL_Surface *screen = SDL_VideoSurface;
	NSSize size = view.frame.size;
	if (screen && (screen->flags & SDL_RESIZABLE) && size.width >= 1 && size.height >= 1 &&
			((int)size.width != screen->w || (int)size.height != screen->h)) {
		SDL_PrivateResize((int)size.width, (int)size.height);
	}
}
@end

/* ------------------------------------------------------------------ the driver */

struct SDL_PrivateVideoData {
	void *pixels;
};

static int video_init(SDL_VideoDevice *device, SDL_PixelFormat *format) {
	@autoreleasepool {
		cocoa_app_start();
		if (!quit_observer) {
			quit_observer = [[NSNotificationCenter defaultCenter] addObserverForName:CocoaAppQuit
																			  object:nil
																			   queue:nil
																		  usingBlock:^(NSNotification *note) {
																			  if (window) SDL_PrivateQuit();
																		  }];
		}
		format->BitsPerPixel = 32;
		format->BytesPerPixel = 4;
		format->Rmask = 0xff0000;
		format->Gmask = 0xff00;
		format->Bmask = 0xff;
		device->info.wm_available = 1;
		device->info.current_w = (int)NSScreen.mainScreen.frame.size.width;
		device->info.current_h = (int)NSScreen.mainScreen.frame.size.height;
		return 0;
	}
}

static SDL_Rect **list_modes(SDL_VideoDevice *device, SDL_PixelFormat *format, Uint32 flags) {
	return format->BitsPerPixel == 32 ? (SDL_Rect **)-1 : NULL; /* any size */
}

static void set_caption(SDL_VideoDevice *device, const char *title, const char *icon) {
	@autoreleasepool {
		window.title = (title ? [NSString stringWithUTF8String:title] : nil) ?: @"";
	}
}

static SDL_Surface *set_video_mode(SDL_VideoDevice *device, SDL_Surface *current, int width, int height, int bpp,
		Uint32 flags) {
	@autoreleasepool {
		static SdlWindowDelegate *delegate;
		NSWindowStyleMask style = flags & SDL_NOFRAME ? NSWindowStyleMaskBorderless
				: NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
						(flags & SDL_RESIZABLE ? NSWindowStyleMaskResizable : 0);
		NSRect rect = NSMakeRect(0, 0, width, height);
		void *pixels = SDL_calloc((size_t)width * (size_t)height, 4);
		if (!pixels || !SDL_ReallocFormat(current, 32, 0xff0000, 0xff00, 0xff, 0)) {
			SDL_free(pixels);
			SDL_OutOfMemory();
			return NULL;
		}
		SDL_free(device->hidden->pixels);
		device->hidden->pixels = pixels;
		current->flags = flags & (SDL_NOFRAME | SDL_RESIZABLE);
		current->w = width;
		current->h = height;
		current->pitch = (Uint16)(width * 4);
		current->pixels = pixels;

		if (!window) {
			window = [[NSWindow alloc] initWithContentRect:rect styleMask:style backing:NSBackingStoreBuffered defer:NO];
			if (!delegate) delegate = [[SdlWindowDelegate alloc] init];
			window.releasedWhenClosed = NO;
			window.restorable = NO;
			window.colorSpace = NSColorSpace.sRGBColorSpace;
			if (!embed_active()) window.delegate = delegate;
			view = [[SdlView alloc] initWithFrame:rect];
			if (cocoa_is_10_6()) view.layer = [CALayer layer];
			view.wantsLayer = YES;
			view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
			view.layer.magnificationFilter = kCAFilterNearest;
			view.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
			window.contentView = view;
			[window makeFirstResponder:view];
			[window center];
		} else {
			NSRect content = [window contentRectForFrameRect:window.frame];
			window.styleMask = style;
			content.origin.y = NSMaxY(content) - height; /* the top stays */
			content.size = rect.size;
			[window setFrame:[window frameRectForContentRect:content] display:YES];
		}
		if (!(flags & SDL_RESIZABLE)) window.collectionBehavior = NSWindowCollectionBehaviorFullScreenNone;
		set_caption(device, device->wm_title, NULL);
		if (!embed_active()) {
			cocoa_app_activate();
			[window makeKeyAndOrderFront:nil];
		}
		SDL_PrivateAppActive(1, SDL_APPACTIVE);
		return current;
	}
}

static void update_rects(SDL_VideoDevice *device, int count, SDL_Rect *rects) {
	@autoreleasepool {
		SDL_Surface *screen = device->screen;
		CGColorSpaceRef srgb;
		CFDataRef data;
		CGDataProviderRef provider;
		CGImageRef image;
		if (!view || !screen || !screen->pixels) return;
		if (embed_active()) {
			int slot, y;
			unsigned char *out = embed_begin_frame(screen->w, screen->h, &slot);
			if (!out) return;
			for (y = 0; y < screen->h; ++y) {
				memcpy(out + (size_t)y * screen->w * 4, (const char *)screen->pixels + (size_t)y * screen->pitch,
						(size_t)screen->w * 4);
			}
			__sync_synchronize();
			embed_send(EMBED_FRAME, slot, screen->w, screen->h, screen->w, screen->h);
			return;
		}
		/* Copied: the script draws the next frame while this one shows. */
		data = CFDataCreate(NULL, (const UInt8 *)screen->pixels, (CFIndex)screen->pitch * screen->h);
		if (!data) return;
		provider = CGDataProviderCreateWithCFData(data);
		srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
		image = CGImageCreate((size_t)screen->w, (size_t)screen->h, 8, 32, screen->pitch, srgb,
				(CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, provider, NULL, false,
				kCGRenderingIntentDefault);
		[CATransaction begin];
		CATransaction.disableActions = YES;
		view.layer.contents = (__bridge id)image;
		[CATransaction commit];
		[CATransaction flush]; /* the script may not poll events for a while */
		CGImageRelease(image);
		CGColorSpaceRelease(srgb);
		CGDataProviderRelease(provider);
		CFRelease(data);
	}
}

static void video_quit(SDL_VideoDevice *device) {
	@autoreleasepool {
		if (window) {
			window.delegate = nil;
			[window orderOut:nil];
			[window close];
			window = nil;
			view = nil;
		}
		if (quit_observer) [[NSNotificationCenter defaultCenter] removeObserver:quit_observer];
		quit_observer = nil;
		inside = NO;
		cursor = nil;
		[NSCursor.arrowCursor set];
		SDL_free(device->hidden->pixels);
		device->hidden->pixels = NULL;
		if (device->screen) device->screen->pixels = NULL;
	}
}

static int set_colors(SDL_VideoDevice *device, int first, int count, SDL_Color *colors) {
	return 0; /* there is no palette */
}

/* All surfaces are in memory. */
static int alloc_surface(SDL_VideoDevice *device, SDL_Surface *surface) {
	return -1;
}
static int lock_surface(SDL_VideoDevice *device, SDL_Surface *surface) {
	return 0;
}
static void surface_nothing(SDL_VideoDevice *device, SDL_Surface *surface) {
}

static int iconify(SDL_VideoDevice *device) {
	[window miniaturize:nil];
	return window != nil;
}

static WMcursor *create_cursor(SDL_VideoDevice *device, Uint8 *data, Uint8 *mask, int w, int h, int hot_x, int hot_y) {
	@autoreleasepool {
		WMcursor *result = (WMcursor *)SDL_malloc(sizeof(*result));
		NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
																		   pixelsWide:w
																		   pixelsHigh:h
																		bitsPerSample:8
																	  samplesPerPixel:4
																			 hasAlpha:YES
																			 isPlanar:NO
																	   colorSpaceName:NSDeviceRGBColorSpace
																		  bytesPerRow:w * 4
																		 bitsPerPixel:32];
		NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(w, h)];
		unsigned char *out = bitmap.bitmapData;
		int x, y;
		if (!result || !out) {
			SDL_free(result);
			SDL_OutOfMemory();
			return NULL;
		}
		for (y = 0; y < h; ++y) {
			for (x = 0; x < w; ++x, out += 4) {
				int bit = 0x80 >> (x & 7), i = y * (w / 8) + x / 8;
				/* Data without a mask inverts what is below, which is black here. */
				out[0] = out[1] = out[2] = data[i] & bit || !(mask[i] & bit) ? 0 : 255;
				out[3] = (data[i] | mask[i]) & bit ? 255 : 0;
			}
		}
		[image addRepresentation:bitmap];
		result->cursor = CFBridgingRetain([[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(hot_x, hot_y)]);
		return result;
	}
}

static void free_cursor(SDL_VideoDevice *device, WMcursor *c) {
	CFRelease(c->cursor);
	SDL_free(c);
}

static int show_cursor(SDL_VideoDevice *device, WMcursor *c) {
	@autoreleasepool {
		static NSCursor *blank;
		if (!c && !blank) {
			blank = [[NSCursor alloc] initWithImage:[[NSImage alloc] initWithSize:NSMakeSize(16, 16)] hotSpot:NSZeroPoint];
		}
		if (embed_active()) {
			embed_send(EMBED_CURSOR, c ? 0 : -1, 0, 0, 0, 0);
			return 1;
		}
		cursor = c ? (__bridge NSCursor *)c->cursor : blank;
		if (inside) [cursor set];
		return 1;
	}
}

static void init_keymap(SDL_VideoDevice *device) {
}

static void embed_pump(void) {
	EmbedMessage m;
	while (view && embed_receive(&m)) {
		if (m.type == EMBED_KEY || m.type == EMBED_MOUSE) {
			embed_dispatch(view, &m, SDL_VideoSurface ? SDL_VideoSurface->h : 0);
		} else if (m.type == EMBED_FOCUS) {
			SDL_PrivateAppActive(m.a != 0, SDL_APPINPUTFOCUS);
		} else if (m.type == EMBED_QUIT) {
			SDL_PrivateQuit();
		}
	}
}

static void pump_events(SDL_VideoDevice *device) {
	if (embed_active()) {
		@autoreleasepool {
			embed_pump();
		}
	}
	for (;;) {
		@autoreleasepool {
			NSEvent *event = cocoa_app_next_event(NSDate.distantPast, YES);
			if (!event) break;
			cocoa_app_send(event);
		}
	}
}

static int available(void) {
	return 1;
}

static void delete_device(SDL_VideoDevice *device) {
	SDL_free(device->hidden);
	SDL_free(device);
}

static SDL_VideoDevice *create_device(int index) {
	SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(*device));
	if (device) device->hidden = (struct SDL_PrivateVideoData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device || !device->hidden) {
		SDL_OutOfMemory();
		SDL_free(device);
		return NULL;
	}
	device->VideoInit = video_init;
	device->ListModes = list_modes;
	device->SetVideoMode = set_video_mode;
	device->SetColors = set_colors;
	device->UpdateRects = update_rects;
	device->VideoQuit = video_quit;
	device->AllocHWSurface = alloc_surface;
	device->LockHWSurface = lock_surface;
	device->UnlockHWSurface = surface_nothing;
	device->FreeHWSurface = surface_nothing;
	device->SetCaption = set_caption;
	device->IconifyWindow = iconify;
	device->CreateWMCursor = create_cursor;
	device->FreeWMCursor = free_cursor;
	device->ShowWMCursor = show_cursor;
	device->InitOSKeymap = init_keymap;
	device->PumpEvents = pump_events;
	device->free = delete_device;
	return device;
}

VideoBootStrap QZ_bootstrap = {"Quartz", "macOS Cocoa", available, create_device};
