/* rd_gl_cocoa.h - OpenGL contexts and windows on macOS, for rd_gl.c. rd_web.c has the first seven too,
 * for the one window of a web page.
 *
 * One context, without a window, does all the drawing. Each window is a surface: a framebuffer
 * object that is drawn in, and a second context that shows it. So windows share textures and
 * meshes, hidden ones can be drawn in and read, and switching is cheap.
 */
#ifndef RD_GL_COCOA_H
#define RD_GL_COCOA_H

#include "rd.h"

void *rd_glc_open(char *error); /* makes the context and makes it current */
void rd_glc_close(void *context);
void *rd_glc_surface_create(void *context, RdWindow window, int width, int height, int vsync, char *error);
void rd_glc_surface_destroy(void *context, void *surface);
int rd_glc_surface_resize(void *context, void *surface, int width, int height);
/* Draws in the surface from now on. */
int rd_glc_surface_bind(void *context, void *surface);
int rd_glc_surface_present(void *context, void *surface);

/* The layer that ANGLE's EGL draws a window in. */
void *rd_egl_layer(RdWindow window);

#endif
