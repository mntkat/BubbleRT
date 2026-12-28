/* rd_cocoa.h - what the macOS graphics backends (rd_metal.m, rd_gl_cocoa.m) use of a window. */
#ifndef RD_COCOA_H
#define RD_COCOA_H

#include "rd.h"
#import <Cocoa/Cocoa.h>

/* The view that a window is filled with, in which a backend puts its layer or context. */
@interface RdView : NSView <NSTextInputClient>
/* What shape_window left of the window: 255 or 0 a pixel, top row first, or nil for all of it. */
@property(nonatomic) NSData *mask;
@property(nonatomic) int maskWidth, maskHeight;
/* Set by a backend that cuts the shape out itself. Otherwise the view masks its layer. */
@property(nonatomic) BOOL drawsMask;
@end

static inline RdView *rd_view(RdWindow window) {
	return (RdView *)((__bridge NSWindow *)window).contentView;
}

/* Whether presenting to the window shows anything: it is not hidden or minimized. When it does not,
 * and the backend would have waited for the display, this waits about as long. */
int rd_can_present(RdWindow window, int vsync);

#endif
