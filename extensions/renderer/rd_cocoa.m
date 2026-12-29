/* rd_cocoa.m - the Renderer extension's windows, events, cursors and clipboard on macOS (see
 * rd_window.h).
 *
 * A unit is a point. Screen positions are turned over, as AppKit's go up from the bottom of the
 * main screen.
 */
#include "rd_window.h"
#include "rd_keys.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#import "rd_cocoa.h"
#import <Carbon/Carbon.h> /* kVK_ key codes */
#import <QuartzCore/QuartzCore.h>
#define COCOA_APP_DELEGATE RdAppDelegate
#import "../macos/cocoa_app.h"
#define COCOA_EMBED_EVENT RdEmbedEvent
#import "../macos/cocoa_embed.h"

static int new_cursor; /* for windows opened after set_cursor */
static id quit_observer;

static Win *win_of(NSWindow *window) {
	return window ? rd_find_window((__bridge void *)window) : NULL;
}

static NSWindow *ns(const Win *w) {
	return (__bridge NSWindow *)w->handle;
}

/* The y of AppKit's zero, from the top of the main screen. */
static CGFloat screen_top(void) {
	return NSScreen.screens.count ? NSMaxY(NSScreen.screens[0].frame) : 0;
}

/* ------------------------------------------------------------------ keys */

static int modifiers(NSEventModifierFlags flags) {
	/* Command is Ctrl to scripts: it does here what Ctrl does elsewhere. */
	return (flags & NSEventModifierFlagShift ? 1 : 0) |
			(flags & (NSEventModifierFlagControl | NSEventModifierFlagCommand) ? 2 : 0) |
			(flags & NSEventModifierFlagOption ? 4 : 0);
}

static int virtual_key(NSEvent *event) {
	static const struct { unsigned short code; int vk; } keys[] = {
		{kVK_Escape, VK_ESCAPE}, {kVK_Space, VK_SPACE}, {kVK_Return, VK_RETURN}, {kVK_ANSI_KeypadEnter, VK_RETURN},
		{kVK_Delete, VK_BACK}, {kVK_ForwardDelete, VK_DELETE}, {kVK_Tab, VK_TAB}, {kVK_LeftArrow, VK_LEFT},
		{kVK_RightArrow, VK_RIGHT}, {kVK_UpArrow, VK_UP}, {kVK_DownArrow, VK_DOWN}, {kVK_Shift, VK_SHIFT},
		{kVK_RightShift, VK_SHIFT}, {kVK_Control, VK_CONTROL}, {kVK_RightControl, VK_CONTROL}, {kVK_Option, VK_MENU},
		{kVK_RightOption, VK_MENU}, {kVK_Command, VK_LWIN}, {kVK_RightCommand, VK_LWIN}, {kVK_CapsLock, VK_CAPITAL},
		{kVK_PageUp, VK_PRIOR}, {kVK_PageDown, VK_NEXT}, {kVK_End, VK_END}, {kVK_Home, VK_HOME}, {kVK_Help, VK_INSERT},
		{kVK_ANSI_KeypadMultiply, VK_MULTIPLY}, {kVK_ANSI_KeypadPlus, VK_ADD}, {kVK_ANSI_KeypadMinus, VK_SUBTRACT},
		{kVK_ANSI_KeypadDecimal, VK_DECIMAL}, {kVK_ANSI_KeypadDivide, VK_DIVIDE}, {kVK_ANSI_Keypad0, VK_NUMPAD0},
		{kVK_ANSI_Keypad1, VK_NUMPAD0 + 1}, {kVK_ANSI_Keypad2, VK_NUMPAD0 + 2}, {kVK_ANSI_Keypad3, VK_NUMPAD0 + 3},
		{kVK_ANSI_Keypad4, VK_NUMPAD0 + 4}, {kVK_ANSI_Keypad5, VK_NUMPAD0 + 5}, {kVK_ANSI_Keypad6, VK_NUMPAD0 + 6},
		{kVK_ANSI_Keypad7, VK_NUMPAD0 + 7}, {kVK_ANSI_Keypad8, VK_NUMPAD0 + 8}, {kVK_ANSI_Keypad9, VK_NUMPAD0 + 9},
		{kVK_F1, VK_F1}, {kVK_F2, VK_F1 + 1}, {kVK_F3, VK_F1 + 2}, {kVK_F4, VK_F1 + 3}, {kVK_F5, VK_F1 + 4},
		{kVK_F6, VK_F1 + 5}, {kVK_F7, VK_F1 + 6}, {kVK_F8, VK_F1 + 7}, {kVK_F9, VK_F1 + 8}, {kVK_F10, VK_F1 + 9},
		{kVK_F11, VK_F1 + 10}, {kVK_F12, VK_F1 + 11}
	};
	/* The rest go by what they type without modifiers, or in a layout without Latin letters, by
	 * where they are. */
	static const struct { unsigned short code; char c; } places[] = {
		{kVK_ANSI_A, 'A'}, {kVK_ANSI_B, 'B'}, {kVK_ANSI_C, 'C'}, {kVK_ANSI_D, 'D'}, {kVK_ANSI_E, 'E'}, {kVK_ANSI_F, 'F'},
		{kVK_ANSI_G, 'G'}, {kVK_ANSI_H, 'H'}, {kVK_ANSI_I, 'I'}, {kVK_ANSI_J, 'J'}, {kVK_ANSI_K, 'K'}, {kVK_ANSI_L, 'L'},
		{kVK_ANSI_M, 'M'}, {kVK_ANSI_N, 'N'}, {kVK_ANSI_O, 'O'}, {kVK_ANSI_P, 'P'}, {kVK_ANSI_Q, 'Q'}, {kVK_ANSI_R, 'R'},
		{kVK_ANSI_S, 'S'}, {kVK_ANSI_T, 'T'}, {kVK_ANSI_U, 'U'}, {kVK_ANSI_V, 'V'}, {kVK_ANSI_W, 'W'}, {kVK_ANSI_X, 'X'},
		{kVK_ANSI_Y, 'Y'}, {kVK_ANSI_Z, 'Z'}, {kVK_ANSI_0, '0'}, {kVK_ANSI_1, '1'}, {kVK_ANSI_2, '2'}, {kVK_ANSI_3, '3'},
		{kVK_ANSI_4, '4'}, {kVK_ANSI_5, '5'}, {kVK_ANSI_6, '6'}, {kVK_ANSI_7, '7'}, {kVK_ANSI_8, '8'}, {kVK_ANSI_9, '9'},
		{kVK_ANSI_Semicolon, ';'}, {kVK_ANSI_Equal, '='}, {kVK_ANSI_Comma, ','}, {kVK_ANSI_Minus, '-'},
		{kVK_ANSI_Period, '.'}, {kVK_ANSI_Slash, '/'}, {kVK_ANSI_Grave, '`'}, {kVK_ANSI_LeftBracket, '['},
		{kVK_ANSI_Backslash, '\\'}, {kVK_ANSI_RightBracket, ']'}, {kVK_ANSI_Quote, '\''}
	};
	static const char symbols[] = ";=,-./`[\\]'";
	static const int symbol_keys[] = {0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xC0, 0xDB, 0xDC, 0xDD, 0xDE};
	unsigned short code = event.keyCode;
	NSString *text;
	const char *symbol;
	unichar c = 0;
	size_t i;
	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
		if (keys[i].code == code) return keys[i].vk;
	}
	if (event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp) {
		text = [event charactersByApplyingModifiers:0];
		if (text.length) c = [text characterAtIndex:0];
	}
	/* The digit row types other things in some layouts (French), but its keys are the digits. */
	for (i = 0; i < sizeof(places) / sizeof(places[0]); ++i) {
		if (places[i].code == code && (c >= 128 || c < 32 || (places[i].c >= '0' && places[i].c <= '9'))) c = places[i].c;
	}
	if (c >= 'a' && c <= 'z') return c - 'a' + 'A';
	if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
	symbol = c && c < 128 ? strchr(symbols, c) : NULL;
	return symbol ? symbol_keys[symbol - symbols] : 0;
}

/* ------------------------------------------------------------------ cursors */

static NSCursor *cursor_shape(int shape) {
	switch (shape) {
		case 1: return NSCursor.IBeamCursor;
		case 2: return NSCursor.pointingHandCursor;
		case 3: return NSCursor.crosshairCursor;
		case 6: return NSCursor.closedHandCursor;
		case 7: return NSCursor.dragCopyCursor;
		case 8: return NSCursor.operationNotAllowedCursor;
		case 13: return NSCursor.openHandCursor;
	}
	if (@available(macOS 15.0, *)) {
		NSCursorFrameResizeDirections both = NSCursorFrameResizeDirectionsAll;
		switch (shape) {
			case 9: return [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTop inDirections:both];
			case 10: return [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionLeft inDirections:both];
			case 11: return [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTopRight inDirections:both];
			case 12: return [NSCursor frameResizeCursorFromPosition:NSCursorFrameResizePositionTopLeft inDirections:both];
			case 14: return NSCursor.rowResizeCursor;
			case 15: return NSCursor.columnResizeCursor;
		}
	}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	if (shape == 9 || shape == 14) return NSCursor.resizeUpDownCursor;
	if (shape == 10 || shape == 15) return NSCursor.resizeLeftRightCursor;
#pragma clang diagnostic pop
	return NSCursor.arrowCursor; /* macOS shows the wait cursor itself, and has none for help */
}

static void show_cursor_shape(int shape) {
	if (embed_active()) embed_send(EMBED_CURSOR, shape, 0, 0, 0, 0);
	else [cursor_shape(shape) set];
}

/* ------------------------------------------------------------------ the view */

@implementation RdView {
	NSTrackingArea *tracking;
	NSMutableAttributedString *marked; /* what an input method is composing */
	CGFloat wheel; /* the part of a notch that a trackpad has scrolled */
	BOOL controlClick;
}

- (BOOL)isFlipped {
	return YES;
}
- (BOOL)isOpaque {
	return self.window.opaque;
}
- (BOOL)acceptsFirstResponder {
	return YES;
}
/* A click that activates the window counts, as on Windows. */
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
	return YES;
}
- (BOOL)mouseDownCanMoveWindow {
	return NO;
}

- (void)updateTrackingAreas {
	[super updateTrackingAreas];
	if (tracking) [self removeTrackingArea:tracking];
	/* Active always: a menu is never the key window. */
	tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
											options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
													NSTrackingCursorUpdate | NSTrackingActiveAlways | NSTrackingInVisibleRect
											  owner:self
										   userInfo:nil];
	[self addTrackingArea:tracking];
}

/* The window, unless it gets no input now. */
- (Win *)inputWin {
	Win *w = win_of(self.window);
	return w && !w->disabled ? w : NULL;
}

- (NSPoint)place:(NSEvent *)event {
	NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
	return NSMakePoint(floor(p.x), floor(p.y));
}

- (void)button:(int)button event:(int)type from:(NSEvent *)event {
	Win *w = win_of(self.window);
	NSPoint p = [self place:event];
	Event *e;
	if (!w) return;
	/* A button that was down when the window was disabled is still let go of. */
	if (w->disabled && (type == EV_BUTTON_DOWN || !(w->buttons_down & 1 << button))) return;
	if (type == EV_BUTTON_DOWN) w->buttons_down |= 1 << button;
	else w->buttons_down &= ~(1 << button);
	e = rd_push_event(w, type);
	if (e) {
		e->button = button;
		e->x = (int)p.x;
		e->y = (int)p.y;
		e->mods = modifiers(event.modifierFlags);
	}
}

- (void)mouseDown:(NSEvent *)event {
	/* Control-click is a right click to a Mac user. */
	controlClick = (event.modifierFlags & NSEventModifierFlagControl) != 0;
	[self button:controlClick ? 3 : 1 event:EV_BUTTON_DOWN from:event];
}
- (void)mouseUp:(NSEvent *)event {
	[self button:controlClick ? 3 : 1 event:EV_BUTTON_UP from:event];
	controlClick = NO;
}
- (void)rightMouseDown:(NSEvent *)event {
	[self button:3 event:EV_BUTTON_DOWN from:event];
}
- (void)rightMouseUp:(NSEvent *)event {
	[self button:3 event:EV_BUTTON_UP from:event];
}
- (void)otherMouseDown:(NSEvent *)event {
	if (event.buttonNumber == 2) [self button:2 event:EV_BUTTON_DOWN from:event];
}
- (void)otherMouseUp:(NSEvent *)event {
	if (event.buttonNumber == 2) [self button:2 event:EV_BUTTON_UP from:event];
}

- (void)mouseMoved:(NSEvent *)event {
	Win *w = [self inputWin];
	NSPoint p = [self place:event];
	int x = (int)p.x, y = (int)p.y;
	Event *e;
	if (!w) return;
	/* One that comes just after the mouse left would have it back in. */
	if (!w->buttons_down && !NSPointInRect(p, self.bounds)) return;
	if (!w->tracking_leave) {
		w->tracking_leave = 1;
		show_cursor_shape(w->cursor);
	} else if (x == w->mouse_x && y == w->mouse_y) {
		return;
	}
	e = rd_push_event(w, EV_MOTION);
	if (e) {
		e->x = x;
		e->y = y;
		e->dx = x - w->mouse_x;
		e->dy = y - w->mouse_y;
	}
	w->mouse_x = x;
	w->mouse_y = y;
}
- (void)mouseDragged:(NSEvent *)event {
	[self mouseMoved:event];
}
- (void)rightMouseDragged:(NSEvent *)event {
	[self mouseMoved:event];
}
- (void)otherMouseDragged:(NSEvent *)event {
	[self mouseMoved:event];
}
- (void)mouseEntered:(NSEvent *)event {
	[self mouseMoved:event];
}
- (void)mouseExited:(NSEvent *)event {
	Win *w = win_of(self.window);
	if (!w || !w->tracking_leave) return;
	w->tracking_leave = 0;
	rd_push_event(w, EV_LEAVE);
}
- (void)cursorUpdate:(NSEvent *)event {
	Win *w = win_of(self.window);
	show_cursor_shape(w ? w->cursor : 0);
}

- (void)scrollWheel:(NSEvent *)event {
	Win *w = [self inputWin];
	NSPoint p = [self place:event];
	int notches;
	Event *e;
	if (!w) return;
	if (event.hasPreciseScrollingDeltas) {
		/* A trackpad scrolls by points. */
		if (event.phase == NSEventPhaseBegan) wheel = 0;
		wheel += event.scrollingDeltaY / 24;
		notches = (int)wheel;
		wheel -= notches;
	} else {
		/* A wheel turned slowly gives less than one line. */
		notches = (int)(event.scrollingDeltaY > 0 ? ceil(event.scrollingDeltaY) : floor(event.scrollingDeltaY));
	}
	if (!notches) return;
	e = rd_push_event(w, EV_WHEEL);
	if (e) {
		e->x = (int)p.x;
		e->y = (int)p.y;
		e->dy = notches;
		e->mods = modifiers(event.modifierFlags);
	}
}

- (void)key:(int)type vk:(int)vk from:(NSEvent *)event {
	Win *w = [self inputWin];
	Event *e = w ? rd_push_event(w, type) : NULL;
	if (e) {
		e->vk = vk;
		e->mods = modifiers(event.modifierFlags);
		e->repeat = event.type == NSEventTypeKeyDown && event.ARepeat;
	}
}

- (void)keyDown:(NSEvent *)event {
	/* Keys an input method is composing with are its own. */
	BOOL composing = self.hasMarkedText;
	if (embed_active()) {
		/* The host's window has the input methods. */
		[self key:EV_KEY_DOWN vk:virtual_key(event) from:event];
		if (!(event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) {
			[self insertText:event.characters replacementRange:NSMakeRange(NSNotFound, 0)];
		}
		return;
	}
	if (!composing) [self key:EV_KEY_DOWN vk:virtual_key(event) from:event];
	if (composing || !(event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) {
		[self interpretKeyEvents:@[ event ]];
	}
}
- (void)keyUp:(NSEvent *)event {
	[self key:EV_KEY_UP vk:virtual_key(event) from:event];
}
- (void)flagsChanged:(NSEvent *)event {
	NSEventModifierFlags flag;
	int vk = virtual_key(event);
	switch (vk) {
		case VK_SHIFT: flag = NSEventModifierFlagShift; break;
		case VK_CONTROL: flag = NSEventModifierFlagControl; break;
		case VK_MENU: flag = NSEventModifierFlagOption; break;
		case VK_LWIN: flag = NSEventModifierFlagCommand; break;
		case VK_CAPITAL: flag = NSEventModifierFlagCapsLock; break;
		default: return;
	}
	[self key:event.modifierFlags & flag ? EV_KEY_DOWN : EV_KEY_UP vk:vk from:event];
}

/* NSTextInputClient: typing, dead keys and input methods. */

- (void)insertText:(id)string replacementRange:(NSRange)range {
	NSString *text = [string isKindOfClass:[NSAttributedString class]] ? [string string] : string;
	Win *w = [self inputWin];
	NSData *codes = [text dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
	const uint32_t *c = codes.bytes;
	NSUInteger i;
	marked = nil;
	for (i = 0; w && i < codes.length / 4; ++i) {
		/* AppKit's codes for keys that type nothing. */
		if (c[i] < 0xF700 || c[i] > 0xF8FF) rd_push_text(w, c[i]);
	}
}
- (void)doCommandBySelector:(SEL)selector {
	/* Return, the arrows and so on are key events already. */
}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)range {
	marked = [string isKindOfClass:[NSAttributedString class]]
			? [[NSMutableAttributedString alloc] initWithAttributedString:string]
			: [[NSMutableAttributedString alloc] initWithString:string];
	if (!marked.length) marked = nil;
}
- (void)unmarkText {
	marked = nil;
}
- (BOOL)hasMarkedText {
	return marked != nil;
}
- (NSRange)markedRange {
	return marked ? NSMakeRange(0, marked.length) : NSMakeRange(NSNotFound, 0);
}
- (NSRange)selectedRange {
	return NSMakeRange(NSNotFound, 0);
}
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText {
	return @[];
}
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual {
	return nil;
}
- (NSUInteger)characterIndexForPoint:(NSPoint)point {
	return NSNotFound;
}
/* Where an input method's list goes. The script draws the text, so near the mouse is the best guess. */
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
	Win *w = win_of(self.window);
	NSRect r = NSMakeRect(w ? w->mouse_x : 0, w ? w->mouse_y : 0, 1, 16);
	return [self.window convertRectToScreen:[self convertRect:r toView:nil]];
}

- (void)viewDidChangeBackingProperties {
	Win *w = win_of(self.window);
	[super viewDidChangeBackingProperties];
	if (w && !embed_active()) rd_window_resized(w, w->width, w->height, (int)self.window.backingScaleFactor);
}

- (void)layout {
	[super layout];
	self.layer.mask.frame = self.layer.bounds;
}

- (void)updateMask {
	CALayer *mask = nil;
	if (self.mask && !self.drawsMask) {
		CGDataProviderRef provider;
		CGImageRef image;
		CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
		/* An image of alpha only would do, but Core Animation does not take one: gray with alpha. */
		NSMutableData *pixels = [NSMutableData dataWithLength:self.mask.length * 2];
		const unsigned char *in = self.mask.bytes;
		unsigned char *out = pixels.mutableBytes;
		NSUInteger i;
		for (i = 0; i < self.mask.length; ++i) out[i * 2] = out[i * 2 + 1] = in[i];
		provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);
		image = CGImageCreate(self.maskWidth, self.maskHeight, 8, 16, self.maskWidth * 2, gray,
				(CGBitmapInfo)kCGImageAlphaPremultipliedLast, provider, NULL, false, kCGRenderingIntentDefault);
		mask = [CALayer layer];
		mask.contents = (__bridge id)image;
		mask.frame = self.layer.bounds;
		CGImageRelease(image);
		CGDataProviderRelease(provider);
		CGColorSpaceRelease(gray);
	}
	self.layer.mask = mask;
}
@end

/* ------------------------------------------------------------------ the windows */

@interface RdWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation RdWindowDelegate
- (BOOL)windowShouldClose:(NSWindow *)window {
	Win *w = win_of(window);
	if (w && !w->disabled) rd_push_event(w, rd_is_main_window(w) ? EV_QUIT : EV_CLOSE);
	return NO;
}
- (void)windowDidResize:(NSNotification *)note {
	NSWindow *window = note.object;
	Win *w = win_of(window);
	NSSize size = window.contentView.frame.size;
	if (w && size.width >= 1 && size.height >= 1) {
		rd_window_resized(w, (int)size.width, (int)size.height, (int)window.backingScaleFactor);
		rd_window_moved(w);
	}
}
- (void)windowDidMove:(NSNotification *)note {
	Win *w = win_of(note.object);
	if (w) rd_window_moved(w);
}
- (void)windowDidBecomeKey:(NSNotification *)note {
	Win *w = win_of(note.object);
	if (w) rd_push_event(w, EV_FOCUS_GAINED);
}
- (void)windowDidResignKey:(NSNotification *)note {
	Win *w = win_of(note.object);
	if (!w) return;
	w->buttons_down = 0;
	rd_push_event(w, EV_FOCUS_LOST);
}
- (void)windowDidDeminiaturize:(NSNotification *)note {
	Win *w = win_of(note.object);
	if (w) rd_push_event(w, EV_EXPOSE);
}
@end

@interface RdNormalWindow : NSWindow
@end
@implementation RdNormalWindow
/* While a dialog has disabled it, it does not take the focus from it. */
- (BOOL)canBecomeKeyWindow {
	Win *w = win_of(self);
	return !w || !w->disabled;
}
- (BOOL)canBecomeMainWindow {
	return YES;
}
@end

@interface RdPopupWindow : NSPanel
@end
@implementation RdPopupWindow
- (BOOL)canBecomeKeyWindow {
	return NO;
}
- (BOOL)canBecomeMainWindow {
	return NO;
}
/* A menu goes where it was put. */
- (NSRect)constrainFrameRect:(NSRect)frame toScreen:(NSScreen *)screen {
	return frame;
}
@end

int rd_sys_create(Win *w, const char *title) {
	@autoreleasepool {
		static RdWindowDelegate *delegate;
		int popup = (w->flags & FLAG_POPUP) != 0;
		NSWindowStyleMask style = popup ? NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
				: NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable |
						(w->flags & FLAG_RESIZABLE ? NSWindowStyleMaskResizable : 0);
		NSRect rect = NSMakeRect(0, 0, w->width, w->height);
		NSWindow *window;
		RdView *view;
		cocoa_app_start();
		if (embed_active() && (w->flags & FLAG_RESIZABLE)) {
			w->width = embed_shared()->width;
			w->height = embed_shared()->height;
			rect.size = NSMakeSize(w->width, w->height);
		}
		if (!delegate) delegate = [[RdWindowDelegate alloc] init];
		if (!quit_observer) {
			quit_observer = [[NSNotificationCenter defaultCenter]
					addObserverForName:CocoaAppQuit
								object:nil
								 queue:nil
							usingBlock:^(NSNotification *note) {
								NSWindow *open;
								for (open in NSApp.windows) {
									Win *main = win_of(open);
									if (main && rd_is_main_window(main)) rd_push_event(main, EV_QUIT);
								}
							}];
		}
		window = [(popup ? [RdPopupWindow class] : [RdNormalWindow class]) alloc];
		window = [window initWithContentRect:rect styleMask:style backing:NSBackingStoreBuffered defer:NO];
		if (!window) return 0;
		window.releasedWhenClosed = NO;
		if (!embed_active()) window.delegate = delegate;
		window.title = [NSString stringWithUTF8String:title] ?: @"";
		window.colorSpace = NSColorSpace.sRGBColorSpace;
		window.restorable = NO;
		window.ignoresMouseEvents = (w->flags & FLAG_PASS_THROUGH) != 0;
		if (popup) {
			window.hasShadow = NO; /* a theme draws its own */
			window.level = NSPopUpMenuWindowLevel;
			window.animationBehavior = NSWindowAnimationBehaviorNone;
			((NSPanel *)window).hidesOnDeactivate = NO;
			((NSPanel *)window).becomesKeyOnlyIfNeeded = YES;
		} else if (!(w->flags & FLAG_RESIZABLE)) {
			window.collectionBehavior = NSWindowCollectionBehaviorFullScreenNone;
		}
		view = [[RdView alloc] initWithFrame:rect];
		window.contentView = view;
		[window makeFirstResponder:view];
		[window center];
		w->cursor = new_cursor;
		w->handle = (void *)CFBridgingRetain(window);
		rd_sys_get_size(w);
		return 1;
	}
}

void rd_sys_destroy(Win *w) {
	@autoreleasepool {
		NSWindow *window = CFBridgingRelease(w->handle);
		window.delegate = nil;
		[window.parentWindow removeChildWindow:window];
		[window orderOut:nil];
		[window close];
	}
}

unsigned long rd_sys_last_error(void) {
	return 0;
}

void rd_sys_get_size(Win *w) {
	NSSize size = ns(w).contentView.frame.size;
	if (size.width >= 1 && size.height >= 1) {
		w->width = (int)size.width;
		w->height = (int)size.height;
	}
	w->scale = embed_active() ? embed_shared()->scale : (int)ns(w).backingScaleFactor;
	if (w->scale < 1) w->scale = 1;
}

/* An embedded window was given another size. */
static void embed_set_size(Win *w, int width, int height) {
	[ns(w) setContentSize:NSMakeSize(width, height)];
	rd_window_resized(w, width, height, embed_shared()->scale);
}

void rd_sys_position(Win *w) {
	NSWindow *window = ns(w);
	NSRect content = [window contentRectForFrameRect:window.frame];
	if (embed_active()) {
		w->x = w->y = 0;
		return;
	}
	w->x = (int)NSMinX(content);
	w->y = (int)(screen_top() - NSMaxY(content));
}

int rd_sys_resize(Win *w, int width, int height) {
	@autoreleasepool {
		NSWindow *window = ns(w);
		NSRect content = [window contentRectForFrameRect:window.frame];
		if (embed_active()) {
			/* The page says how large a resizable one is. */
			if (!(w->flags & FLAG_RESIZABLE)) embed_set_size(w, width, height);
			return 1;
		}
		content.origin.y = NSMaxY(content) - height; /* the top stays */
		content.size = NSMakeSize(width, height);
		[window setFrame:[window frameRectForContentRect:content] display:NO];
		return 1; /* windowDidResize: has told the core */
	}
}

int rd_sys_move(Win *w, int x, int y) {
	if (embed_active()) return 1;
	@autoreleasepool {
		NSWindow *window = ns(w);
		NSRect content = [window contentRectForFrameRect:window.frame];
		content.origin = NSMakePoint(x, screen_top() - y - content.size.height);
		[window setFrameOrigin:[window frameRectForContentRect:content].origin];
		rd_window_moved(w); /* AppKit tells only of windows that are shown */
		return 1;
	}
}

int rd_sys_follows_owner(const Win *w) {
	return ns(w).parentWindow != nil;
}

int rd_sys_center(Win *w, const Win *over) {
	if (embed_active()) return 1;
	@autoreleasepool {
		NSWindow *window = ns(w), *other = over ? ns(over) : nil;
		NSScreen *screen = (other ? other.screen : window.screen) ?: NSScreen.mainScreen;
		NSRect visible = screen.visibleFrame, area = visible, frame = window.frame;
		if (!screen) return 0;
		/* A minimized window has no place to be over. */
		if (other && !other.miniaturized) area = other.frame;
		frame.origin.x = floor(NSMidX(area) - frame.size.width / 2);
		frame.origin.y = floor(NSMidY(area) - frame.size.height / 2);
		/* Kept on the screen; the top left corner matters most. */
		frame.origin.x = fmax(fmin(frame.origin.x, NSMaxX(visible) - frame.size.width), NSMinX(visible));
		frame.origin.y = fmin(fmax(frame.origin.y, NSMinY(visible)), NSMaxY(visible) - frame.size.height);
		[window setFrameOrigin:frame.origin];
		rd_window_moved(w);
		return 1;
	}
}

int rd_sys_screen_rect(int x, int y, int rect[4]) {
	@autoreleasepool {
		NSPoint p = NSMakePoint(x, screen_top() - y);
		NSScreen *best = nil;
		CGFloat nearest = 0;
		NSRect r;
		cocoa_app_start();
		for (NSScreen *screen in NSScreen.screens) {
			NSRect f = screen.frame;
			CGFloat dx = fmax(fmax(NSMinX(f) - p.x, p.x - NSMaxX(f)), 0), dy = fmax(fmax(NSMinY(f) - p.y, p.y - NSMaxY(f)), 0);
			if (!best || dx * dx + dy * dy < nearest) {
				best = screen;
				nearest = dx * dx + dy * dy;
			}
		}
		if (!best) return 0;
		r = best.visibleFrame;
		rect[0] = (int)NSMinX(r);
		rect[1] = (int)(screen_top() - NSMaxY(r));
		rect[2] = (int)r.size.width;
		rect[3] = (int)r.size.height;
		return 1;
	}
}

int rd_sys_shape(Win *w, const unsigned char *rgb, int width, int height, const unsigned char key[3]) {
	@autoreleasepool {
		NSWindow *window = ns(w);
		RdView *view = (RdView *)window.contentView;
		NSMutableData *mask = [NSMutableData dataWithLength:(NSUInteger)width * height];
		unsigned char *out = mask.mutableBytes;
		size_t i, n = (size_t)width * height;
		int cut = 0;
		for (i = 0; i < n; ++i) {
			out[i] = memcmp(rgb + i * 3, key, 3) ? 255 : 0;
			cut |= !out[i];
		}
		view.mask = cut ? mask : nil;
		view.maskWidth = width;
		view.maskHeight = height;
		window.opaque = !cut;
		window.backgroundColor = cut ? NSColor.clearColor : NSColor.windowBackgroundColor;
		[view updateMask];
		return 1;
	}
}

void rd_sys_show(Win *w) {
	if (embed_active()) return;
	@autoreleasepool {
		NSWindow *window = ns(w);
		/* What was presented before is not kept. Later versions ask for it again by themselves. */
		if (cocoa_is_10_6() && !window.visible) rd_push_event(w, EV_EXPOSE);
		/* A child window stays above its parent. Adding one that is hidden would show it. */
		if (w->owner && ns(w->owner).visible && !window.parentWindow) [ns(w->owner) addChildWindow:window ordered:NSWindowAbove];
		if (w->flags & FLAG_POPUP) {
			[window orderFront:nil];
			return;
		}
		cocoa_app_activate();
		if (window.miniaturized) [window deminiaturize:nil];
		[window makeKeyAndOrderFront:nil];
	}
}

void rd_sys_hide(Win *w) {
	@autoreleasepool {
		[ns(w).parentWindow removeChildWindow:ns(w)];
		[ns(w) orderOut:nil];
	}
}

void rd_sys_enable(Win *w, int enabled) {
	w->disabled = !enabled;
}

int rd_sys_set_title(Win *w, const char *title) {
	@autoreleasepool {
		NSString *text = [NSString stringWithUTF8String:title];
		if (text) ns(w).title = text;
		return text != nil;
	}
}

int rd_can_present(RdWindow window, int vsync) {
	if (((__bridge NSWindow *)window).visible) return 1;
	if (vsync && embed_active()) {
		/* The program shows the frames, so they keep the time a display would. */
		static double due;
		double now = rd_sys_ticks();
		if (due > now) usleep((useconds_t)((due - now) * 1000));
		due = (due > now - 100 ? due : now) + 1000.0 / 60;
	} else if (vsync) {
		usleep(16000);
	}
	return 0;
}

/* ------------------------------------------------------------------ events and the desktop */

int rd_sys_embedded(void) {
	return embed_active();
}

void rd_sys_show_frame(const Win *w, int (*read)(int x, int y, int w, int h, unsigned char *rgb)) {
	static unsigned char *rgb;
	static size_t capacity;
	int width = w->width * w->scale, height = w->height * w->scale, slot;
	size_t n = (size_t)width * height, i;
	unsigned char *out = embed_begin_frame(width, height, &slot);
	const unsigned char *in;
	if (!out) return;
	if (capacity < n) {
		free(rgb);
		rgb = (unsigned char *)malloc(n * 3);
		capacity = rgb ? n : 0;
	}
	if (!rgb || !read(0, 0, width, height, rgb)) {
		embed_shared()->slots[slot] = EMBED_SLOT_FREE;
		return;
	}
	for (in = rgb, i = 0; i < n; ++i, in += 3, out += 4) {
		out[0] = in[2];
		out[1] = in[1];
		out[2] = in[0];
		out[3] = 255;
	}
	__sync_synchronize();
	embed_send(EMBED_FRAME, slot, width, height, w->width, w->height);
}

static void embed_pump(void) {
	NSWindow *window;
	EmbedMessage m;
	Win *w = NULL;
	for (window in NSApp.windows) {
		if (win_of(window)) w = win_of(window);
	}
	if (!w) return;
	while (!rd_events_full() && embed_receive(&m)) {
		switch (m.type) {
			case EMBED_KEY:
			case EMBED_MOUSE:
				embed_dispatch(ns(w).contentView, &m, w->height);
				break;
			case EMBED_TEXT: {
				NSUInteger length = 0;
				while (length < 8 && m.text[length]) ++length;
				[(RdView *)ns(w).contentView insertText:[NSString stringWithCharacters:m.text length:length]
									   replacementRange:NSMakeRange(NSNotFound, 0)];
				break;
			}
			case EMBED_FOCUS:
				if (!m.a) w->buttons_down = 0;
				rd_push_event(w, m.a ? EV_FOCUS_GAINED : EV_FOCUS_LOST);
				break;
			case EMBED_QUIT:
				rd_push_event(w, EV_QUIT);
				break;
		}
	}
	/* Looked at each time, as a message may have come before the window opened. */
	if (w->flags & FLAG_RESIZABLE) {
		if (w->width != embed_shared()->width || w->height != embed_shared()->height || w->scale != embed_shared()->scale) {
			embed_set_size(w, embed_shared()->width, embed_shared()->height);
		}
	} else if (w->scale != embed_shared()->scale) {
		embed_set_size(w, w->width, w->height);
	}
}

void rd_sys_pump(void) {
	if (embed_active()) {
		@autoreleasepool {
			embed_pump();
		}
	}
	while (!rd_events_full()) {
		@autoreleasepool {
			NSEvent *event = cocoa_app_next_event(NSDate.distantPast, YES);
			if (!event) break;
			cocoa_app_send(event);
		}
	}
}

void rd_sys_wait(int milliseconds) {
	if (embed_active()) {
		embed_wait(milliseconds);
		return;
	}
	@autoreleasepool {
		if (NSApp) cocoa_app_next_event([NSDate dateWithTimeIntervalSinceNow:milliseconds / 1000.0], NO);
		else rd_sys_sleep(milliseconds);
	}
}

void rd_sys_set_cursor(Win *w, int shape) {
	@autoreleasepool {
		if (w) w->cursor = shape;
		else new_cursor = shape;
		if (w && (w->tracking_leave || embed_active())) show_cursor_shape(shape);
	}
}

int rd_sys_set_clipboard(Win *w, const char *text) {
	@autoreleasepool {
		NSString *string = [NSString stringWithUTF8String:text];
		if (!string) return 0;
		if (embed_active()) {
			/* The host decides whether it gets there. */
			if (strlen(text) >= EMBED_TEXT_BYTES) return 0;
			strcpy(embed_shared()->copy, text);
			embed_send(EMBED_COPY, 0, 0, 0, 0, 0);
			return 1;
		}
		[NSPasteboard.generalPasteboard clearContents];
		return [NSPasteboard.generalPasteboard setString:string forType:NSPasteboardTypeString];
	}
}

char *rd_sys_get_clipboard(Win *w) {
	@autoreleasepool {
		if (embed_active()) return strndup(embed_shared()->paste, EMBED_TEXT_BYTES - 1);
		const char *text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString].UTF8String;
		return text ? strdup(text) : NULL;
	}
}

int rd_sys_is_dark(void) {
	@autoreleasepool {
		/* The setting itself: a script may ask before there is an application. */
		NSString *style = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
		return [style isEqualToString:@"Dark"];
	}
}

double rd_sys_ticks(void) {
	static double start;
	double now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6;
	if (start == 0) start = now;
	return now - start;
}

void rd_sys_sleep(int milliseconds) {
	struct timespec t;
	t.tv_sec = milliseconds / 1000;
	t.tv_nsec = (long)(milliseconds % 1000) * 1000000;
	nanosleep(&t, NULL);
}

void rd_sys_shutdown(void) {
	if (quit_observer) [[NSNotificationCenter defaultCenter] removeObserver:quit_observer];
	quit_observer = nil;
}
