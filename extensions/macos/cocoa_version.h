/* cocoa_version.h - telling Mac OS X 10.6 from what came after it. */
#ifndef COCOA_VERSION_H
#define COCOA_VERSION_H

#import <Cocoa/Cocoa.h>

/* Its views have no layer until one is given to them, and its OpenGL has no profiles. */
static inline BOOL cocoa_is_10_6(void) {
	return NSAppKitVersionNumber < 1138; /* 10.7's */
}

#endif
