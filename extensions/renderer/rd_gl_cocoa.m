/* rd_gl_cocoa.m - see rd_gl_cocoa.h. Apple deprecated OpenGL in macOS 10.14, but still ships it. */
#define GL_SILENCE_DEPRECATION
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#import "rd_cocoa.h"
#include "rd_gl_cocoa.h"
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>

@interface RdGlSurface : NSObject {
@public
	RdWindow window;
	NSOpenGLContext *context; /* shows the texture */
	GLuint framebuffer, texture, depth;
	GLuint mask;
	NSData *mask_data; /* what mask was made from */
	int width, height, vsync;
	BOOL attached, resized;
}
@end
@implementation RdGlSurface
@end

static NSOpenGLContext *ctx(void *context) {
	return (__bridge NSOpenGLContext *)context;
}

void *rd_glc_open(char *error) {
	@autoreleasepool {
		static const NSOpenGLPixelFormatAttribute attributes[] = {
			NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersionLegacy, NSOpenGLPFADoubleBuffer, NSOpenGLPFAColorSize, 24,
			NSOpenGLPFAAlphaSize, 8, NSOpenGLPFAAllowOfflineRenderers, 0
		};
		NSOpenGLPixelFormat *format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attributes];
		NSOpenGLContext *context = format ? [[NSOpenGLContext alloc] initWithFormat:format shareContext:nil] : nil;
		if (!context) {
			rd_set_error(error, "Cannot create an OpenGL context");
			return NULL;
		}
		[context makeCurrentContext];
		return (void *)CFBridgingRetain(context);
	}
}

void rd_glc_close(void *context) {
	@autoreleasepool {
		[NSOpenGLContext clearCurrentContext];
		if (context) CFRelease(context);
	}
}

/* The current context is the drawing one. */
static int make_buffers(RdGlSurface *s, int width, int height) {
	GLint bound = 0, texture = 0;
	int ok;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &bound);
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
	if (!s->framebuffer) {
		glGenFramebuffersEXT(1, &s->framebuffer);
		glGenTextures(1, &s->texture);
		glGenRenderbuffersEXT(1, &s->depth);
	}
	glBindTexture(GL_TEXTURE_2D, s->texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, NULL);
	glBindTexture(GL_TEXTURE_2D, (GLuint)texture);
	glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, s->depth);
	glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT24, width, height);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, s->framebuffer);
	glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, s->texture, 0);
	glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, s->depth);
	ok = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT;
	if (ok) {
		glClearColor(0, 0, 0, 1);
		glDepthMask(GL_TRUE);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, (GLuint)bound);
	s->width = width;
	s->height = height;
	s->resized = YES;
	return ok;
}

void *rd_glc_surface_create(void *context, RdWindow window, int width, int height, int vsync, char *error) {
	@autoreleasepool {
		RdGlSurface *s = [[RdGlSurface alloc] init];
		RdView *view = rd_view(window);
		s->window = window;
		s->vsync = vsync;
		s->context = [[NSOpenGLContext alloc] initWithFormat:ctx(context).pixelFormat shareContext:ctx(context)];
		view.wantsBestResolutionOpenGLSurface = YES;
		view.wantsLayer = YES;
		view.drawsMask = YES;
		if (!s->context || !make_buffers(s, width, height)) {
			rd_set_error(error, "OpenGL cannot make a %dx%d frame", width, height);
			rd_glc_surface_destroy(context, (void *)CFBridgingRetain(s));
			return NULL;
		}
		return (void *)CFBridgingRetain(s);
	}
}

void rd_glc_surface_destroy(void *context, void *surface) {
	@autoreleasepool {
		RdGlSurface *s = CFBridgingRelease(surface);
		if (!s) return;
		[ctx(context) makeCurrentContext];
		if (s->framebuffer) {
			glDeleteFramebuffersEXT(1, &s->framebuffer);
			glDeleteRenderbuffersEXT(1, &s->depth);
			glDeleteTextures(1, &s->texture);
		}
		if (s->mask) glDeleteTextures(1, &s->mask);
		[s->context clearDrawable];
	}
}

int rd_glc_surface_resize(void *context, void *surface, int width, int height) {
	@autoreleasepool {
		return make_buffers((__bridge RdGlSurface *)surface, width, height);
	}
}

int rd_glc_surface_bind(void *context, void *surface) {
	RdGlSurface *s = (__bridge RdGlSurface *)surface;
	@autoreleasepool {
		if (NSOpenGLContext.currentContext != ctx(context)) [ctx(context) makeCurrentContext];
	}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, s->framebuffer);
	return 1;
}

static void fill(GLuint texture, int top_down) {
	float top = top_down ? 0 : 1, bottom = top_down ? 1 : 0;
	glBindTexture(GL_TEXTURE_2D, texture);
	glBegin(GL_QUADS);
	glTexCoord2f(0, bottom); glVertex2f(-1, -1);
	glTexCoord2f(1, bottom); glVertex2f(1, -1);
	glTexCoord2f(1, top); glVertex2f(1, 1);
	glTexCoord2f(0, top); glVertex2f(-1, 1);
	glEnd();
}

int rd_glc_surface_present(void *context, void *surface) {
	@autoreleasepool {
		RdGlSurface *s = (__bridge RdGlSurface *)surface;
		RdView *view = rd_view(s->window);
		NSData *mask = view.mask;
		glFlush(); /* the other context sees what was drawn */
		if (!rd_can_present(s->window, s->vsync)) return 1;
		[s->context makeCurrentContext];
		if (!s->attached) {
			GLint interval = s->vsync ? 1 : 0;
			/* Not before it shows: a hidden window has nothing to draw on. */
			s->context.view = view;
			[s->context setValues:&interval forParameter:NSOpenGLContextParameterSwapInterval];
			s->attached = YES;
			s->resized = YES;
		}
		if (s->resized) {
			[s->context update];
			s->resized = NO;
		}
		if (mask != s->mask_data) {
			GLint opaque = mask ? 0 : 1;
			[s->context setValues:&opaque forParameter:NSOpenGLContextParameterSurfaceOpacity];
			if (mask) {
				if (!s->mask) glGenTextures(1, &s->mask);
				glBindTexture(GL_TEXTURE_2D, s->mask);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_INTENSITY8, view.maskWidth, view.maskHeight, 0, GL_LUMINANCE,
						GL_UNSIGNED_BYTE, mask.bytes);
			}
			s->mask_data = mask;
		}
		glViewport(0, 0, s->width, s->height);
		glEnable(GL_TEXTURE_2D);
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
		glDisable(GL_BLEND);
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);
		/* What was blended may have left the frame's alpha below one. */
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
		fill(s->texture, 0);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		if (mask) {
			glEnable(GL_BLEND);
			glBlendFunc(GL_ZERO, GL_SRC_ALPHA);
			fill(s->mask, 1);
		}
		[s->context flushBuffer];
		[ctx(context) makeCurrentContext];
		return 1;
	}
}

void *rd_egl_layer(RdWindow window) {
	RdView *view = rd_view(window);
	view.wantsLayer = YES;
	view.layer.contentsScale = ((__bridge NSWindow *)window).backingScaleFactor;
	return (__bridge void *)view.layer;
}
