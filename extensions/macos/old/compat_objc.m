/* compat_objc.m - what the Objective-C code needs that Mac OS X 10.6 lacks (see compat.sh): the
 * functions that ARC calls, which came with 10.7, and methods of AppKit and Foundation.
 *
 * This file itself is compiled without ARC. Every extension has its own copy, so it has no classes.
 */
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#if __has_feature(objc_arc)
#error "compat_objc.m is what ARC is made of"
#endif

/* ------------------------------------------------------------------ ARC */

id objc_retain(id object) {
	return [object retain];
}
void objc_release(id object) {
	[object release];
}
id objc_autorelease(id object) {
	return [object autorelease];
}
id objc_retainAutorelease(id object) {
	return [[object retain] autorelease];
}
id objc_autoreleaseReturnValue(id object) {
	return [object autorelease];
}
id objc_retainAutoreleaseReturnValue(id object) {
	return [[object retain] autorelease];
}
id objc_retainAutoreleasedReturnValue(id object) {
	return [object retain];
}
id objc_unsafeClaimAutoreleasedReturnValue(id object) {
	return object;
}
id objc_retainBlock(id block) {
	return [block copy];
}
void objc_storeStrong(id *place, id object) {
	id old = *place;
	if (object == old) return;
	[object retain];
	*place = object;
	[old release];
}

/* ------------------------------------------------------------------ methods */

/* There are no Retina displays before 10.7. */
static CGFloat window_scale(NSWindow *self, SEL _cmd) {
	return 1;
}
static NSRect window_rect_to_screen(NSWindow *self, SEL _cmd, NSRect rect) {
	rect.origin = [self convertBaseToScreen:rect.origin];
	return rect;
}

/* A wheel's notches; a trackpad gives them too. */
static CGFloat event_wheel(NSEvent *self, SEL _cmd) {
	return [self deltaY];
}
static BOOL event_no(id self, SEL _cmd) {
	return NO;
}
static NSUInteger event_no_phase(NSEvent *self, SEL _cmd) {
	return 0;
}
/* Asked for no modifiers, but these are with Shift. The callers know both. */
static NSString *event_characters(NSEvent *self, SEL _cmd, NSUInteger flags) {
	return [self charactersIgnoringModifiers];
}

static NSOpenGLPixelFormat *context_format(NSOpenGLContext *self, SEL _cmd) {
	CGLPixelFormatObj format = CGLGetPixelFormat((CGLContextObj)[self CGLContextObj]);
	return [[[NSOpenGLPixelFormat alloc] initWithCGLPixelFormatObj:format] autorelease];
}

static id array_at(NSArray *self, SEL _cmd, NSUInteger index) {
	return [self objectAtIndex:index];
}

/* Settings for what 10.6 does not have, or does as asked anyway. */
static void ignore(id self, SEL _cmd, NSUInteger value) {
}

/* Adds the methods to the classes that do not have them yet. */
__attribute__((constructor)) static void add_methods(void) {
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	Class window = [NSWindow class], view = [NSView class], event = [NSEvent class];
	const char *rect_types = [[NSString stringWithFormat:@"%s@:%s", @encode(NSRect), @encode(NSRect)] UTF8String];
	class_addMethod(window, @selector(backingScaleFactor), (IMP)window_scale, "d@:");
	class_addMethod(window, @selector(convertRectToScreen:), (IMP)window_rect_to_screen, rect_types);
	class_addMethod(window, @selector(setRestorable:), (IMP)ignore, "v@:c");
	class_addMethod(window, @selector(setAnimationBehavior:), (IMP)ignore, "v@:q");
	class_addMethod(object_getClass(window), @selector(setAllowsAutomaticWindowTabbing:), (IMP)ignore, "v@:c");
	class_addMethod(view, @selector(setWantsBestResolutionOpenGLSurface:), (IMP)ignore, "v@:c");
	class_addMethod(event, @selector(scrollingDeltaY), (IMP)event_wheel, "d@:");
	class_addMethod(event, @selector(hasPreciseScrollingDeltas), (IMP)event_no, "c@:");
	class_addMethod(event, @selector(phase), (IMP)event_no_phase, "Q@:");
	class_addMethod(event, @selector(charactersByApplyingModifiers:), (IMP)event_characters, "@@:Q");
	class_addMethod([NSOpenGLContext class], @selector(pixelFormat), (IMP)context_format, "@@:");
	class_addMethod([NSArray class], @selector(objectAtIndexedSubscript:), (IMP)array_at, "@@:Q");
	[pool drain];
}
