/* rd_gl.c - the OpenGL backends.
 *
 * gl11:  OpenGL 1.1, the fixed-function pipeline with client vertex arrays. Every Windows since
 *        95 has it, at worst as Microsoft's software renderer.
 * gl20:  OpenGL 2.0 with GLSL 1.10 shaders and vertex buffer objects.
 * gles2: OpenGL ES 2.0, from ANGLE's libEGL and libGLESv2 if they are next to the extension (or
 *        on the library search path), else, on Windows, from a driver's WGL ES2 profile
 *        (WGL_EXT_create_context_es2_profile).
 *
 * gl20 and gles2 share one renderer, written to the common subset of the two APIs and called
 * through a table of function pointers, because ES functions come from a different library.
 *
 * On macOS, the contexts and windows are in rd_gl_cocoa.m.
 *
 * In a web page there is only gles2, over WebGL 1, with the canvas in rd_web.c.
 */
#include "rd.h"
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <dlfcn.h>
#include "rd_gl_cocoa.h"
#define APIENTRY
#elif defined(__EMSCRIPTEN__)
#include <GLES2/gl2.h>
#include "rd_gl_cocoa.h"
#undef APIENTRY
#define APIENTRY
#else
#include <GL/gl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef APIENTRY
#define APIENTRY __stdcall
#endif

#ifdef _WIN32
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE0 0x84C0
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_ES2_PROFILE_BIT_EXT 0x0004

typedef BOOL (WINAPI *PFNSWAPINTERVAL)(int interval);
typedef HGLRC (WINAPI *PFNCREATECONTEXTATTRIBS)(HDC dc, HGLRC share, const int *attributes);
typedef const char *(WINAPI *PFNGETEXTENSIONSSTRINGARB)(HDC dc);
typedef const char *(WINAPI *PFNGETEXTENSIONSSTRINGEXT)(void);

/* ------------------------------------------------------------------ shared WGL setup */

/* A window besides the main one. All windows share one context. */
typedef struct {
	HWND window;
	HDC dc; /* or, through EGL, */
	void *surface;
	int width, height;
} GlTarget;

typedef struct {
	HWND window;
	HDC dc;
	HGLRC context;
	int width, height;
	int vsync;
	GlTarget *target; /* the selected window, or NULL for the main one, which the rest is about */
} Wgl;

static int wgl_pixel_format(HDC dc, char *error) {
	PIXELFORMATDESCRIPTOR pfd;
	int format;
	memset(&pfd, 0, sizeof(pfd));
	pfd.nSize = sizeof(pfd);
	pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pfd.iPixelType = PFD_TYPE_RGBA;
	pfd.cColorBits = 32;
	pfd.cDepthBits = 24;
	pfd.iLayerType = PFD_MAIN_PLANE;
	format = ChoosePixelFormat(dc, &pfd);
	if (!format || !SetPixelFormat(dc, format, &pfd)) {
		rd_set_error(error, "No OpenGL pixel format for the window (error %lu)", GetLastError());
		return 0;
	}
	return 1;
}

static void wgl_close(Wgl *w) {
	if (w->context) {
		wglMakeCurrent(NULL, NULL);
		wglDeleteContext(w->context);
	}
	if (w->dc) ReleaseDC(w->window, w->dc);
	memset(w, 0, sizeof(*w));
}

static void wgl_vsync(int vsync) {
	PFNSWAPINTERVAL swap_interval = (PFNSWAPINTERVAL)wglGetProcAddress("wglSwapIntervalEXT");
	if (swap_interval) swap_interval(vsync ? 1 : 0);
}

/* A legacy context, current on the window. */
static int wgl_open(Wgl *w, HWND window, int width, int height, int vsync, char *error) {
	memset(w, 0, sizeof(*w));
	w->vsync = vsync;
	w->window = window;
	w->width = width;
	w->height = height;
	w->dc = GetDC(window);
	if (!w->dc) {
		rd_set_error(error, "No device context for the window");
		return 0;
	}
	if (!wgl_pixel_format(w->dc, error)) {
		wgl_close(w);
		return 0;
	}
	w->context = wglCreateContext(w->dc);
	if (!w->context || !wglMakeCurrent(w->dc, w->context)) {
		rd_set_error(error, "Cannot create an OpenGL context (error %lu)", GetLastError());
		wgl_close(w);
		return 0;
	}
	wgl_vsync(vsync);
	return 1;
}

static HDC wgl_dc(const Wgl *w) {
	return w->target ? w->target->dc : w->dc;
}

static int wgl_height(const Wgl *w) {
	return w->target ? w->target->height : w->height;
}

static void wgl_resized(Wgl *w, int width, int height) {
	if (w->target) {
		w->target->width = width;
		w->target->height = height;
	} else {
		w->width = width;
		w->height = height;
	}
}

/* A context can draw in any window with the pixel format it was made for. */
static GlTarget *wgl_target_create(Wgl *w, HWND window, int width, int height, char *error) {
	PIXELFORMATDESCRIPTOR pfd;
	int format = GetPixelFormat(w->dc);
	GlTarget *t = (GlTarget *)calloc(1, sizeof(GlTarget));
	if (!t) return NULL;
	t->window = window;
	t->width = width;
	t->height = height;
	t->dc = GetDC(window);
	if (!t->dc || !DescribePixelFormat(t->dc, format, sizeof(pfd), &pfd) || !SetPixelFormat(t->dc, format, &pfd) ||
			!wglMakeCurrent(t->dc, w->context)) {
		rd_set_error(error, "OpenGL cannot draw in another window (error %lu)", GetLastError());
		wglMakeCurrent(wgl_dc(w), w->context);
		if (t->dc) ReleaseDC(window, t->dc);
		free(t);
		return NULL;
	}
	wgl_vsync(0);
	wglMakeCurrent(w->dc, w->context);
	wgl_vsync(w->vsync); /* for drivers that keep it for the context */
	wglMakeCurrent(wgl_dc(w), w->context);
	return t;
}

static void wgl_target_destroy(Wgl *w, GlTarget *t) {
	if (t->dc) ReleaseDC(t->window, t->dc);
	free(t);
}

static int wgl_has_extension(HDC dc, const char *name) {
	PFNGETEXTENSIONSSTRINGARB arb = (PFNGETEXTENSIONSSTRINGARB)wglGetProcAddress("wglGetExtensionsStringARB");
	PFNGETEXTENSIONSSTRINGEXT ext = (PFNGETEXTENSIONSSTRINGEXT)wglGetProcAddress("wglGetExtensionsStringEXT");
	const char *list = arb ? arb(dc) : ext ? ext() : NULL;
	size_t n = strlen(name);
	while (list && *list) {
		const char *end = strchr(list, ' ');
		size_t len = end ? (size_t)(end - list) : strlen(list);
		if (len == n && !memcmp(list, name, n)) return 1;
		if (!end) break;
		list = end + 1;
	}
	return 0;
}

static int wgl_select(Wgl *w) {
	return wglMakeCurrent(wgl_dc(w), w->context);
}

static int wgl_present(Wgl *w) {
	return SwapBuffers(wgl_dc(w)) != 0;
}

#else

/* ------------------------------------------------------------------ the same, on macOS and the web */

/* A window besides the main one. All windows share one context. */
typedef struct {
	RdWindow window;
	void *glc; /* rd_gl_cocoa.m's surface, or, through EGL, */
	void *surface;
	int width, height;
} GlTarget;

typedef struct {
	RdWindow window;
	void *context;
	void *glc; /* the main window's surface */
	int width, height;
	int vsync;
	GlTarget *target; /* the selected window, or NULL for the main one, which the rest is about */
} Wgl;

static void wgl_close(Wgl *w) {
	if (w->glc) rd_glc_surface_destroy(w->context, w->glc);
	if (w->context) rd_glc_close(w->context);
	memset(w, 0, sizeof(*w));
}

/* A legacy context, current on the window. */
static int wgl_open(Wgl *w, RdWindow window, int width, int height, int vsync, char *error) {
	memset(w, 0, sizeof(*w));
	w->window = window;
	w->width = width;
	w->height = height;
	w->vsync = vsync;
	w->context = rd_glc_open(error);
	if (!w->context) return 0;
	w->glc = rd_glc_surface_create(w->context, window, width, height, vsync, error);
	if (!w->glc) {
		wgl_close(w);
		return 0;
	}
	return rd_glc_surface_bind(w->context, w->glc);
}

static int wgl_height(const Wgl *w) {
	return w->target ? w->target->height : w->height;
}

static void *wgl_surface(const Wgl *w) {
	return w->target ? w->target->glc : w->glc;
}

static int wgl_select(Wgl *w) {
	return rd_glc_surface_bind(w->context, wgl_surface(w));
}

static int wgl_present(Wgl *w) {
	return rd_glc_surface_present(w->context, wgl_surface(w));
}

static void wgl_resized(Wgl *w, int width, int height) {
	if (w->target) {
		w->target->width = width;
		w->target->height = height;
	} else {
		w->width = width;
		w->height = height;
	}
	if (w->context) rd_glc_surface_resize(w->context, wgl_surface(w), width, height); /* not with EGL */
}

static GlTarget *wgl_target_create(Wgl *w, RdWindow window, int width, int height, char *error) {
	GlTarget *t = (GlTarget *)calloc(1, sizeof(GlTarget));
	if (!t) return NULL;
	t->width = width;
	t->height = height;
	t->glc = rd_glc_surface_create(w->context, window, width, height, 0, error);
	if (!t->glc) {
		free(t);
		return NULL;
	}
	return t;
}

static void wgl_target_destroy(Wgl *w, GlTarget *t) {
	if (t->glc) rd_glc_surface_destroy(w->context, t->glc);
	free(t);
}

/* Windows' names for loading libraries, for the EGL code below. */
typedef void *HMODULE;

#ifdef __EMSCRIPTEN__
static void FreeLibrary(HMODULE library) {
}
#else
static void *GetProcAddress(HMODULE library, const char *name) {
	return dlsym(library, name);
}

static void FreeLibrary(HMODULE library) {
	dlclose(library);
}
#endif
#endif

static void copy_string(char *dst, size_t size, const char *src) {
	strncpy(dst, src ? src : "", size - 1);
	dst[size - 1] = 0;
}

#ifndef __EMSCRIPTEN__
/* Converts vertex colors (0xAARRGGBB) to RGBA bytes, multiplied by the tint. */
static unsigned char *scratch_colors;
static int scratch_capacity;

static const unsigned char *tinted_colors(const RdVertex *v, int count, const float tint[4]) {
	int i, t[4];
	if (count > scratch_capacity) {
		unsigned char *grown = (unsigned char *)realloc(scratch_colors, (size_t)count * 4);
		if (!grown) return NULL;
		scratch_colors = grown;
		scratch_capacity = count;
	}
	for (i = 0; i < 4; ++i) t[i] = (int)(tint[i] * 256.0f + 0.5f);
	for (i = 0; i < count; ++i) {
		RdColor c = v[i].color;
		unsigned char *p = scratch_colors + i * 4;
		p[0] = (unsigned char)((((c >> 16) & 255) * t[0]) >> 8);
		p[1] = (unsigned char)((((c >> 8) & 255) * t[1]) >> 8);
		p[2] = (unsigned char)(((c & 255) * t[2]) >> 8);
		p[3] = (unsigned char)((((c >> 24) & 255) * t[3]) >> 8);
	}
	return scratch_colors;
}

static void free_scratch(void) {
	free(scratch_colors);
	scratch_colors = NULL;
	scratch_capacity = 0;
}
#endif

static void fill_info(RdInfo *info, const GLubyte *vendor, const GLubyte *renderer, const GLubyte *version,
		int max_texture, int npot) {
	copy_string(info->vendor, sizeof(info->vendor), (const char *)vendor);
	copy_string(info->renderer, sizeof(info->renderer), (const char *)renderer);
	copy_string(info->version, sizeof(info->version), (const char *)version);
	info->max_texture_size = max_texture > 0 ? max_texture : 256;
	info->npot = npot;
}

/* "major.minor..." of a GL_VERSION string, past any "OpenGL ES " prefix. */
static int gl_version_at_least(const char *version, int major, int minor) {
	int a = 0, b = 0;
	if (!version) return 0;
	while (*version && (*version < '0' || *version > '9')) ++version;
	if (sscanf(version, "%d.%d", &a, &b) < 1) return 0;
	return a > major || (a == major && b >= minor);
}

static GLenum gl_blend_setup(int blend, GLenum *src, GLenum *dst) {
	switch (blend) {
		case RD_BLEND_ALPHA: *src = GL_SRC_ALPHA; *dst = GL_ONE_MINUS_SRC_ALPHA; return 1;
		case RD_BLEND_ADD: *src = GL_SRC_ALPHA; *dst = GL_ONE; return 1;
		case RD_BLEND_MULTIPLY: *src = GL_DST_COLOR; *dst = GL_ZERO; return 1;
		default: return 0;
	}
}

#ifndef __EMSCRIPTEN__
/* ================================================================== OpenGL 1.1 */

static Wgl g11;

typedef struct {
	GLuint name;
} Gl11Texture;

typedef struct {
	RdVertex *vertices;
	unsigned short *indices;
	int vertex_count, index_count;
} Gl11Mesh;

static int gl11_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	GLint max_texture = 0;
	if (!wgl_open(&g11, window, width, height, vsync, error)) return 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
	fill_info(info, glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION), max_texture, 0);
	glViewport(0, 0, width, height);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glEnable(GL_NORMALIZE);
	glDepthFunc(GL_LEQUAL);
	glFrontFace(GL_CCW);
	glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	return 1;
}

static void gl11_close(void) {
	wgl_close(&g11);
	free_scratch();
}

static int gl11_resize(int width, int height) {
	wgl_resized(&g11, width, height);
	glViewport(0, 0, width, height);
	return 1;
}

static void gl_clear_common(const float rgba[4], int color, int depth) {
	GLbitfield mask = 0;
	if (color) {
		glClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
		mask |= GL_COLOR_BUFFER_BIT;
	}
	if (depth) {
		glDepthMask(GL_TRUE);
		mask |= GL_DEPTH_BUFFER_BIT;
	}
	glClear(mask);
}

static void gl_texture_params(int smooth, GLint wrap) {
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
}

static RdHandle gl11_texture_create(int width, int height, const unsigned char *rgba, int smooth) {
	Gl11Texture *t = (Gl11Texture *)calloc(1, sizeof(Gl11Texture));
	if (!t) return NULL;
	while (glGetError() != GL_NO_ERROR) {}
	glGenTextures(1, &t->name);
	glBindTexture(GL_TEXTURE_2D, t->name);
	gl_texture_params(smooth, GL_REPEAT);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	if (glGetError() != GL_NO_ERROR) {
		glDeleteTextures(1, &t->name);
		free(t);
		return NULL;
	}
	return t;
}

static void gl11_texture_destroy(RdHandle handle) {
	Gl11Texture *t = (Gl11Texture *)handle;
	if (t) {
		if (g11.context) glDeleteTextures(1, &t->name);
		free(t);
	}
}

/* OpenGL 1.1 has no buffer objects: a mesh is drawn from its arrays in memory. */
static RdHandle gl11_mesh_create(const RdVertex *vertices, int vertex_count, const unsigned short *indices,
		int index_count) {
	Gl11Mesh *m = (Gl11Mesh *)calloc(1, sizeof(Gl11Mesh));
	if (!m) return NULL;
	m->vertices = (RdVertex *)malloc(sizeof(RdVertex) * (size_t)vertex_count);
	m->indices = index_count ? (unsigned short *)malloc(sizeof(unsigned short) * (size_t)index_count) : NULL;
	if (!m->vertices || (index_count && !m->indices)) {
		free(m->vertices);
		free(m->indices);
		free(m);
		return NULL;
	}
	memcpy(m->vertices, vertices, sizeof(RdVertex) * (size_t)vertex_count);
	if (index_count) memcpy(m->indices, indices, sizeof(unsigned short) * (size_t)index_count);
	m->vertex_count = vertex_count;
	m->index_count = index_count;
	return m;
}

static void gl11_mesh_destroy(RdHandle handle) {
	Gl11Mesh *m = (Gl11Mesh *)handle;
	if (m) {
		free(m->vertices);
		free(m->indices);
		free(m);
	}
}

static void gl_common_state(const RdState *s) {
	GLenum src, dst;
	if (gl_blend_setup(s->blend, &src, &dst)) {
		glEnable(GL_BLEND);
		glBlendFunc(src, dst);
	} else {
		glDisable(GL_BLEND);
	}
	if (s->depth_test) glEnable(GL_DEPTH_TEST);
	else glDisable(GL_DEPTH_TEST);
	glDepthMask(s->depth_write ? GL_TRUE : GL_FALSE);
	if (s->cull == RD_CULL_NONE) {
		glDisable(GL_CULL_FACE);
	} else {
		glEnable(GL_CULL_FACE);
		glCullFace(s->cull == RD_CULL_BACK ? GL_BACK : GL_FRONT);
	}
}

static void gl11_draw(const RdState *s, int primitive, RdHandle mesh, const RdVertex *vertices, int vertex_count,
		const unsigned short *indices, int index_count) {
	const unsigned char *colors;
	GLenum mode = primitive == RD_LINES ? GL_LINES : GL_TRIANGLES;
	if (mesh) {
		Gl11Mesh *m = (Gl11Mesh *)mesh;
		vertices = m->vertices;
		vertex_count = m->vertex_count;
		indices = m->indices;
		index_count = m->index_count;
	}
	colors = tinted_colors(vertices, vertex_count, s->tint);
	if (!colors || !vertex_count) return;
	gl_common_state(s);
	glMatrixMode(GL_PROJECTION);
	glLoadMatrixf(s->projection);
	glMatrixMode(GL_MODELVIEW);
	glLoadMatrixf(s->view);
	if (s->lighting) {
		/* The direction toward the light, in world space, which the view matrix carries. */
		GLfloat position[4], diffuse[4], ambient[4], black[4] = {0, 0, 0, 1};
		position[0] = -s->light_dir[0];
		position[1] = -s->light_dir[1];
		position[2] = -s->light_dir[2];
		position[3] = 0;
		memcpy(diffuse, s->light_color, sizeof(float) * 3);
		diffuse[3] = 1;
		memcpy(ambient, s->ambient, sizeof(float) * 3);
		ambient[3] = 1;
		glLightfv(GL_LIGHT0, GL_POSITION, position);
		glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
		glLightfv(GL_LIGHT0, GL_AMBIENT, black);
		glLightfv(GL_LIGHT0, GL_SPECULAR, black);
		glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
		glEnable(GL_LIGHTING);
		glEnable(GL_LIGHT0);
		glEnable(GL_COLOR_MATERIAL);
		glEnableClientState(GL_NORMAL_ARRAY);
		glNormalPointer(GL_FLOAT, sizeof(RdVertex), &vertices->nx);
	} else {
		glDisable(GL_LIGHTING);
		glDisable(GL_COLOR_MATERIAL);
		glDisableClientState(GL_NORMAL_ARRAY);
	}
	glMultMatrixf(s->model);
	if (s->texture) {
		glEnable(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, ((Gl11Texture *)s->texture)->name);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glTexCoordPointer(2, GL_FLOAT, sizeof(RdVertex), &vertices->u);
	} else {
		glDisable(GL_TEXTURE_2D);
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	}
	glVertexPointer(3, GL_FLOAT, sizeof(RdVertex), &vertices->x);
	glColorPointer(4, GL_UNSIGNED_BYTE, 4, colors);
	if (indices && index_count) glDrawElements(mode, index_count, GL_UNSIGNED_SHORT, indices);
	else glDrawArrays(mode, 0, vertex_count);
}

#endif

/* OpenGL's rows of RGBA from the bottom, as rows of RGB from the top. */
static void flip_rgba(const unsigned char *rgba, int w, int h, unsigned char *rgb) {
	int x, y;
	for (y = 0; y < h; y++) {
		const unsigned char *from = rgba + (size_t)(h - 1 - y) * w * 4;
		for (x = 0; x < w; x++, from += 4) {
			*rgb++ = from[0];
			*rgb++ = from[1];
			*rgb++ = from[2];
		}
	}
}

#ifndef __EMSCRIPTEN__
static int gl11_read_pixels(int x, int y, int w, int h, unsigned char *rgb) {
	unsigned char *rgba = (unsigned char *)malloc((size_t)w * h * 4);
	int ok;
	if (!rgba) return 0;
#ifdef _WIN32
	glReadBuffer(GL_BACK);
#endif
	while (glGetError() != GL_NO_ERROR) {}
	glReadPixels(x, wgl_height(&g11) - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	ok = glGetError() == GL_NO_ERROR;
	if (ok) flip_rgba(rgba, w, h, rgb);
	free(rgba);
	return ok;
}

static int gl11_present(void) {
	return wgl_present(&g11);
}

static RdHandle gl11_window_create(RdWindow window, int width, int height, char *error) {
	return wgl_target_create(&g11, window, width, height, error);
}

static void gl11_window_destroy(RdHandle target) {
	wgl_target_destroy(&g11, (GlTarget *)target);
}

static int gl11_window_select(RdHandle target) {
	g11.target = (GlTarget *)target;
	if (!wgl_select(&g11)) return 0;
	glViewport(0, 0, g11.target ? g11.target->width : g11.width, wgl_height(&g11));
	return 1;
}

const RdBackend rd_gl11_backend = {
	"gl11", gl11_open, gl11_close, gl11_resize, gl_clear_common, gl11_texture_create, gl11_texture_destroy,
	gl11_mesh_create, gl11_mesh_destroy, gl11_draw, gl11_read_pixels, gl11_present,
	gl11_window_create, gl11_window_destroy, gl11_window_select
};
#endif

/* ================================================================== OpenGL 2.0 and ES 2.0 */

/* The ES 2.0 subset of OpenGL 2.0, as function pointers. */
typedef struct {
	void (APIENTRY *Viewport)(GLint, GLint, GLsizei, GLsizei);
	void (APIENTRY *ClearColor)(GLclampf, GLclampf, GLclampf, GLclampf);
	void (APIENTRY *Clear)(GLbitfield);
	void (APIENTRY *Enable)(GLenum);
	void (APIENTRY *Disable)(GLenum);
	void (APIENTRY *BlendFunc)(GLenum, GLenum);
	void (APIENTRY *DepthFunc)(GLenum);
	void (APIENTRY *DepthMask)(GLboolean);
	void (APIENTRY *CullFace)(GLenum);
	void (APIENTRY *FrontFace)(GLenum);
	void (APIENTRY *PixelStorei)(GLenum, GLint);
	void (APIENTRY *GenTextures)(GLsizei, GLuint *);
	void (APIENTRY *DeleteTextures)(GLsizei, const GLuint *);
	void (APIENTRY *BindTexture)(GLenum, GLuint);
	void (APIENTRY *TexParameteri)(GLenum, GLenum, GLint);
	void (APIENTRY *TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
	void (APIENTRY *DrawArrays)(GLenum, GLint, GLsizei);
	void (APIENTRY *DrawElements)(GLenum, GLsizei, GLenum, const void *);
	void (APIENTRY *ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
	const GLubyte *(APIENTRY *GetString)(GLenum);
	void (APIENTRY *GetIntegerv)(GLenum, GLint *);
	GLenum (APIENTRY *GetError)(void);
	void (APIENTRY *ActiveTexture)(GLenum);
	void (APIENTRY *GenBuffers)(GLsizei, GLuint *);
	void (APIENTRY *DeleteBuffers)(GLsizei, const GLuint *);
	void (APIENTRY *BindBuffer)(GLenum, GLuint);
	void (APIENTRY *BufferData)(GLenum, ptrdiff_t, const void *, GLenum);
	GLuint (APIENTRY *CreateShader)(GLenum);
	void (APIENTRY *ShaderSource)(GLuint, GLsizei, const char *const *, const GLint *);
	void (APIENTRY *CompileShader)(GLuint);
	void (APIENTRY *GetShaderiv)(GLuint, GLenum, GLint *);
	void (APIENTRY *GetShaderInfoLog)(GLuint, GLsizei, GLsizei *, char *);
	void (APIENTRY *DeleteShader)(GLuint);
	GLuint (APIENTRY *CreateProgram)(void);
	void (APIENTRY *AttachShader)(GLuint, GLuint);
	void (APIENTRY *BindAttribLocation)(GLuint, GLuint, const char *);
	void (APIENTRY *LinkProgram)(GLuint);
	void (APIENTRY *GetProgramiv)(GLuint, GLenum, GLint *);
	void (APIENTRY *GetProgramInfoLog)(GLuint, GLsizei, GLsizei *, char *);
	void (APIENTRY *UseProgram)(GLuint);
	void (APIENTRY *DeleteProgram)(GLuint);
	GLint (APIENTRY *GetUniformLocation)(GLuint, const char *);
	void (APIENTRY *Uniform1i)(GLint, GLint);
	void (APIENTRY *Uniform1f)(GLint, GLfloat);
	void (APIENTRY *Uniform3fv)(GLint, GLsizei, const GLfloat *);
	void (APIENTRY *Uniform4fv)(GLint, GLsizei, const GLfloat *);
	void (APIENTRY *UniformMatrix3fv)(GLint, GLsizei, GLboolean, const GLfloat *);
	void (APIENTRY *UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat *);
	void (APIENTRY *EnableVertexAttribArray)(GLuint);
	void (APIENTRY *DisableVertexAttribArray)(GLuint);
	void (APIENTRY *VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
} GlFuncs;

#ifndef __EMSCRIPTEN__
static const char *const gl_func_names[] = {
	"glViewport", "glClearColor", "glClear", "glEnable", "glDisable", "glBlendFunc", "glDepthFunc", "glDepthMask",
	"glCullFace", "glFrontFace", "glPixelStorei", "glGenTextures", "glDeleteTextures", "glBindTexture",
	"glTexParameteri", "glTexImage2D", "glDrawArrays", "glDrawElements", "glReadPixels", "glGetString",
	"glGetIntegerv", "glGetError", "glActiveTexture", "glGenBuffers", "glDeleteBuffers", "glBindBuffer",
	"glBufferData", "glCreateShader", "glShaderSource", "glCompileShader", "glGetShaderiv", "glGetShaderInfoLog",
	"glDeleteShader", "glCreateProgram", "glAttachShader", "glBindAttribLocation", "glLinkProgram",
	"glGetProgramiv", "glGetProgramInfoLog", "glUseProgram", "glDeleteProgram", "glGetUniformLocation",
	"glUniform1i", "glUniform1f", "glUniform3fv", "glUniform4fv", "glUniformMatrix3fv", "glUniformMatrix4fv",
	"glEnableVertexAttribArray", "glDisableVertexAttribArray", "glVertexAttribPointer"
};
#endif

/* EGL, declared here because the Windows SDK has no EGL headers. */
typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef int EGLint;
typedef unsigned int EGLBoolean;
#define EGL_ALPHA_SIZE 0x3021
#define EGL_BLUE_SIZE 0x3022
#define EGL_GREEN_SIZE 0x3023
#define EGL_RED_SIZE 0x3024
#define EGL_DEPTH_SIZE 0x3025
#define EGL_SURFACE_TYPE 0x3033
#define EGL_NONE 0x3038
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WINDOW_BIT 0x0004
#define EGL_OPENGL_ES2_BIT 0x0004

typedef struct {
	HMODULE egl_dll, gles_dll;
	EGLDisplay (APIENTRY *GetDisplay)(void *);
	EGLBoolean (APIENTRY *Initialize)(EGLDisplay, EGLint *, EGLint *);
	EGLBoolean (APIENTRY *ChooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
	EGLSurface (APIENTRY *CreateWindowSurface)(EGLDisplay, EGLConfig, void *, const EGLint *);
	EGLContext (APIENTRY *CreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
	EGLBoolean (APIENTRY *MakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
	EGLBoolean (APIENTRY *SwapBuffers)(EGLDisplay, EGLSurface);
	EGLBoolean (APIENTRY *SwapInterval)(EGLDisplay, EGLint);
	EGLBoolean (APIENTRY *DestroySurface)(EGLDisplay, EGLSurface);
	EGLBoolean (APIENTRY *DestroyContext)(EGLDisplay, EGLContext);
	EGLBoolean (APIENTRY *Terminate)(EGLDisplay);
	void *(APIENTRY *GetProcAddress)(const char *);
	EGLint (APIENTRY *GetError)(void);
	EGLDisplay display;
	EGLSurface surface;
	EGLContext context;
	EGLConfig config;
} Egl;

static GlFuncs G;
static Wgl gw; /* the WGL context (gl20, or gles2 through WGL), and the windows' sizes with EGL too */
static Egl ge; /* the EGL context (gles2 through ANGLE) */
static int using_egl, es;
#ifdef __EMSCRIPTEN__
static GLuint stream_vbo, stream_ibo; /* WebGL only draws from buffers */
#else
static HMODULE gl_module; /* where GL 1.1 entry points come from */
#endif

static GLuint program;
#ifndef _WIN32
static GLuint no_texture; /* bound when there is none: the driver complains of an empty sampler */
#endif
static GLint u_mvp, u_normal, u_tint, u_lighting, u_light_dir, u_light_color, u_ambient, u_textured, u_texture;
enum { A_POSITION, A_NORMAL, A_COLOR, A_UV };

typedef struct {
	GLuint name;
} ProgTexture;

typedef struct {
	GLuint vbo, ibo;
	int vertex_count, index_count;
} ProgMesh;

#ifdef __EMSCRIPTEN__
/* Linked in, and with their own types: WebAssembly checks them in calls through pointers. */
static int load_gl_funcs(char *error) {
	static const GlFuncs linked = {
		glViewport, glClearColor, glClear, glEnable, glDisable, glBlendFunc, glDepthFunc, glDepthMask, glCullFace,
		glFrontFace, glPixelStorei, glGenTextures, glDeleteTextures, glBindTexture, glTexParameteri, glTexImage2D,
		glDrawArrays, glDrawElements, glReadPixels, glGetString, glGetIntegerv, glGetError, glActiveTexture,
		glGenBuffers, glDeleteBuffers, glBindBuffer, glBufferData, glCreateShader, glShaderSource, glCompileShader,
		glGetShaderiv, glGetShaderInfoLog, glDeleteShader, glCreateProgram, glAttachShader, glBindAttribLocation,
		glLinkProgram, glGetProgramiv, glGetProgramInfoLog, glUseProgram, glDeleteProgram, glGetUniformLocation,
		glUniform1i, glUniform1f, glUniform3fv, glUniform4fv, glUniformMatrix3fv, glUniformMatrix4fv,
		glEnableVertexAttribArray, glDisableVertexAttribArray, glVertexAttribPointer
	};
	G = linked;
	return 1;
}
#else
static int proc_is_valid(void *p) {
	/* Some drivers' wglGetProcAddress returns small numbers or -1 for failure. */
	return p && p != (void *)1 && p != (void *)2 && p != (void *)3 && p != (void *)-1;
}

static int load_gl_funcs(char *error) {
	void **slots = (void **)&G;
	size_t i, n = sizeof(gl_func_names) / sizeof(gl_func_names[0]);
	for (i = 0; i < n; ++i) {
#ifdef _WIN32
		void *p = using_egl ? ge.GetProcAddress(gl_func_names[i]) : (void *)wglGetProcAddress(gl_func_names[i]);
#else
		void *p = using_egl ? ge.GetProcAddress(gl_func_names[i]) : NULL;
#endif
		if (!proc_is_valid(p)) p = (void *)GetProcAddress(gl_module, gl_func_names[i]);
		if (!proc_is_valid(p)) {
			rd_set_error(error, "The OpenGL driver has no %s", gl_func_names[i]);
			return 0;
		}
		slots[i] = p;
	}
	return 1;
}
#endif

static const char vertex_shader[] =
	"uniform mat4 u_mvp;\n"
	"uniform mat3 u_normal;\n"
	"uniform vec4 u_tint;\n"
	"uniform float u_lighting;\n"
	"uniform vec3 u_light_dir;\n"
	"uniform vec3 u_light_color;\n"
	"uniform vec3 u_ambient;\n"
	"attribute vec3 a_position;\n"
	"attribute vec3 a_normal;\n"
	"attribute vec4 a_color;\n"
	"attribute vec2 a_uv;\n"
	"varying vec4 v_color;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	vec4 color = a_color.bgra * u_tint;\n" /* the bytes of 0xAARRGGBB are B, G, R, A */
	"	if (u_lighting > 0.5) {\n"
	"		vec3 n = normalize(u_normal * a_normal);\n"
	"		float d = max(dot(n, -u_light_dir), 0.0);\n"
	"		color.rgb = min(color.rgb * (u_ambient + u_light_color * d), vec3(1.0));\n"
	"	}\n"
	"	v_color = color;\n"
	"	v_uv = a_uv;\n"
	"	gl_Position = u_mvp * vec4(a_position, 1.0);\n"
	"}\n";

static const char fragment_shader[] =
	"#ifdef GL_ES\n"
	"precision mediump float;\n"
	"#endif\n"
	"uniform sampler2D u_texture;\n"
	"uniform float u_textured;\n"
	"varying vec4 v_color;\n"
	"varying vec2 v_uv;\n"
	"void main() {\n"
	"	vec4 color = v_color;\n"
	"	if (u_textured > 0.5) color *= texture2D(u_texture, v_uv);\n"
	"	gl_FragColor = color;\n"
	"}\n";

static GLuint compile(GLenum type, const char *source, char *error) {
	const char *parts[2];
	GLint ok = 0;
	GLuint shader = G.CreateShader(type);
	parts[0] = es ? "#version 100\n" : "#version 110\n";
	parts[1] = source;
	G.ShaderSource(shader, 2, parts, NULL);
	G.CompileShader(shader);
	G.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[200];
		log[0] = 0;
		G.GetShaderInfoLog(shader, sizeof(log), NULL, log);
		rd_set_error(error, "The %s shader did not compile: %s", type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
		G.DeleteShader(shader);
		return 0;
	}
	return shader;
}

static int build_program(char *error) {
	GLint ok = 0;
	GLuint vs = compile(GL_VERTEX_SHADER, vertex_shader, error), fs;
	if (!vs) return 0;
	fs = compile(GL_FRAGMENT_SHADER, fragment_shader, error);
	if (!fs) {
		G.DeleteShader(vs);
		return 0;
	}
	program = G.CreateProgram();
	G.AttachShader(program, vs);
	G.AttachShader(program, fs);
	G.BindAttribLocation(program, A_POSITION, "a_position");
	G.BindAttribLocation(program, A_NORMAL, "a_normal");
	G.BindAttribLocation(program, A_COLOR, "a_color");
	G.BindAttribLocation(program, A_UV, "a_uv");
	G.LinkProgram(program);
	G.DeleteShader(vs);
	G.DeleteShader(fs);
	G.GetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[200];
		log[0] = 0;
		G.GetProgramInfoLog(program, sizeof(log), NULL, log);
		rd_set_error(error, "The shader program did not link: %s", log);
		G.DeleteProgram(program);
		program = 0;
		return 0;
	}
	u_mvp = G.GetUniformLocation(program, "u_mvp");
	u_normal = G.GetUniformLocation(program, "u_normal");
	u_tint = G.GetUniformLocation(program, "u_tint");
	u_lighting = G.GetUniformLocation(program, "u_lighting");
	u_light_dir = G.GetUniformLocation(program, "u_light_dir");
	u_light_color = G.GetUniformLocation(program, "u_light_color");
	u_ambient = G.GetUniformLocation(program, "u_ambient");
	u_textured = G.GetUniformLocation(program, "u_textured");
	u_texture = G.GetUniformLocation(program, "u_texture");
	G.UseProgram(program);
	G.Uniform1i(u_texture, 0);
	return 1;
}

static void egl_close(void) {
	if (ge.display) {
		ge.MakeCurrent(ge.display, NULL, NULL, NULL);
		if (ge.context) ge.DestroyContext(ge.display, ge.context);
		if (ge.surface) ge.DestroySurface(ge.display, ge.surface);
		ge.Terminate(ge.display);
	}
	if (ge.egl_dll) FreeLibrary(ge.egl_dll);
	if (ge.gles_dll) FreeLibrary(ge.gles_dll);
	memset(&ge, 0, sizeof(ge));
}

#ifndef __EMSCRIPTEN__
#ifdef _WIN32
#define GLES_LIBRARY "libGLESv2.dll"
#define EGL_LIBRARY "libEGL.dll"
#else
#define GLES_LIBRARY "libGLESv2.dylib"
#define EGL_LIBRARY "libEGL.dylib"
#endif

/* Loads a library from the extension's own folder first, then the usual search path. */
static HMODULE load_beside(const char *name) {
#ifdef _WIN32
	char path[MAX_PATH];
	HMODULE dll = NULL;
	if (rd_module && GetModuleFileNameA(rd_module, path, MAX_PATH)) {
		char *slash = strrchr(path, '\\');
		if (slash && (size_t)(slash - path) + 1 + strlen(name) < MAX_PATH) {
			strcpy(slash + 1, name);
			dll = LoadLibraryA(path);
		}
	}
	return dll ? dll : LoadLibraryA(name);
#else
	char path[4096];
	void *library = NULL;
	Dl_info here;
	if (dladdr((void *)load_beside, &here) && here.dli_fname) {
		const char *slash = strrchr(here.dli_fname, '/');
		size_t folder = slash ? (size_t)(slash - here.dli_fname) + 1 : 0;
		if (folder + strlen(name) < sizeof(path)) {
			memcpy(path, here.dli_fname, folder);
			strcpy(path + folder, name);
			library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
		}
	}
	return library ? library : dlopen(name, RTLD_NOW | RTLD_LOCAL);
#endif
}

#define EGL_LOAD(field, name) do { \
	*(void **)&ge.field = (void *)GetProcAddress(ge.egl_dll, name); \
	if (!ge.field) { rd_set_error(error, EGL_LIBRARY " has no %s", name); goto fail; } \
} while (0)

#endif

static void *egl_window(RdWindow window) {
#ifndef __APPLE__
	return window;
#else
	return rd_egl_layer(window);
#endif
}

#ifndef __EMSCRIPTEN__
static int egl_open(RdWindow window, int vsync, char *error) {
	static const EGLint config_attributes[] = {
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 16,
		EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE
	};
	static const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
	EGLConfig config;
	EGLint count = 0;
	memset(&ge, 0, sizeof(ge));
	ge.gles_dll = load_beside(GLES_LIBRARY);
	ge.egl_dll = ge.gles_dll ? load_beside(EGL_LIBRARY) : NULL;
	if (!ge.egl_dll) {
		rd_set_error(error, EGL_LIBRARY " and " GLES_LIBRARY " (ANGLE) were not found");
		goto fail;
	}
	EGL_LOAD(GetDisplay, "eglGetDisplay");
	EGL_LOAD(Initialize, "eglInitialize");
	EGL_LOAD(ChooseConfig, "eglChooseConfig");
	EGL_LOAD(CreateWindowSurface, "eglCreateWindowSurface");
	EGL_LOAD(CreateContext, "eglCreateContext");
	EGL_LOAD(MakeCurrent, "eglMakeCurrent");
	EGL_LOAD(SwapBuffers, "eglSwapBuffers");
	EGL_LOAD(SwapInterval, "eglSwapInterval");
	EGL_LOAD(DestroySurface, "eglDestroySurface");
	EGL_LOAD(DestroyContext, "eglDestroyContext");
	EGL_LOAD(Terminate, "eglTerminate");
	EGL_LOAD(GetProcAddress, "eglGetProcAddress");
	EGL_LOAD(GetError, "eglGetError");
	ge.display = ge.GetDisplay(NULL); /* EGL_DEFAULT_DISPLAY */
	if (!ge.display || !ge.Initialize(ge.display, NULL, NULL)) {
		ge.display = NULL;
		rd_set_error(error, "eglInitialize failed");
		goto fail;
	}
	if (!ge.ChooseConfig(ge.display, config_attributes, &config, 1, &count) || count < 1) {
		rd_set_error(error, "No EGL configuration for OpenGL ES 2.0");
		goto fail;
	}
	ge.surface = ge.CreateWindowSurface(ge.display, config, egl_window(window), NULL);
	if (!ge.surface) {
		rd_set_error(error, "eglCreateWindowSurface failed (0x%x)", ge.GetError());
		goto fail;
	}
	ge.context = ge.CreateContext(ge.display, config, NULL, context_attributes);
	if (!ge.context || !ge.MakeCurrent(ge.display, ge.surface, ge.surface, ge.context)) {
		rd_set_error(error, "Cannot create an OpenGL ES 2.0 context (0x%x)", ge.GetError());
		goto fail;
	}
	ge.config = config;
	ge.SwapInterval(ge.display, vsync ? 1 : 0);
	gl_module = ge.gles_dll;
	return 1;
fail:
	egl_close();
	return 0;
}
#endif

#ifdef _WIN32
/* An ES 2.0 context from the desktop driver, through WGL_EXT_create_context_es2_profile. */
static int wgl_es_open(HWND window, int width, int height, int vsync, char *error) {
	static const int attributes[] = {
		WGL_CONTEXT_MAJOR_VERSION_ARB, 2, WGL_CONTEXT_MINOR_VERSION_ARB, 0,
		WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_ES2_PROFILE_BIT_EXT, 0
	};
	PFNCREATECONTEXTATTRIBS create;
	HGLRC es_context;
	if (!wgl_open(&gw, window, width, height, vsync, error)) return 0;
	create = (PFNCREATECONTEXTATTRIBS)wglGetProcAddress("wglCreateContextAttribsARB");
	if (!proc_is_valid((void *)create) || !wgl_has_extension(gw.dc, "WGL_EXT_create_context_es2_profile")) {
		rd_set_error(error, "The OpenGL driver has no ES 2.0 profile, and ANGLE (libEGL.dll) was not found");
		wgl_close(&gw);
		return 0;
	}
	es_context = create(gw.dc, NULL, attributes);
	if (!es_context) {
		rd_set_error(error, "The driver refused an OpenGL ES 2.0 context (error %lu)", GetLastError());
		wgl_close(&gw);
		return 0;
	}
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(gw.context);
	gw.context = es_context;
	if (!wglMakeCurrent(gw.dc, gw.context)) {
		rd_set_error(error, "Cannot make the OpenGL ES 2.0 context current");
		wgl_close(&gw);
		return 0;
	}
	wgl_vsync(vsync);
	return 1;
}
#endif

static void prog_close(void) {
	if (program && G.DeleteProgram) G.DeleteProgram(program);
	program = 0;
	if (using_egl) egl_close();
	else wgl_close(&gw);
	memset(&G, 0, sizeof(G));
	memset(&gw, 0, sizeof(gw));
	using_egl = 0;
}

static int prog_finish_open(int width, int height, RdInfo *info, char *error) {
	GLint max_texture = 0;
	const char *version;
	if (!load_gl_funcs(error)) return 0;
	version = (const char *)G.GetString(GL_VERSION);
	if (!es && !gl_version_at_least(version, 2, 0)) {
		rd_set_error(error, "OpenGL 2.0 is needed, but the driver has %s", version ? version : "an unknown version");
		return 0;
	}
	if (es && (!version || strncmp(version, "OpenGL ES", 9) != 0 || !gl_version_at_least(version, 2, 0))) {
		rd_set_error(error, "OpenGL ES 2.0 is needed, but the context is %s", version ? version : "unknown");
		return 0;
	}
	if (!build_program(error)) return 0;
	G.GetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
	/* ES 2.0 can only repeat power-of-two textures, so the core resizes them. */
	fill_info(info, G.GetString(GL_VENDOR), G.GetString(GL_RENDERER), (const GLubyte *)version, max_texture, !es);
	gw.width = width;
	gw.height = height;
	G.Viewport(0, 0, width, height);
	G.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
	G.PixelStorei(GL_PACK_ALIGNMENT, 1);
	G.DepthFunc(GL_LEQUAL);
	G.FrontFace(GL_CCW);
	G.ActiveTexture(GL_TEXTURE0);
	G.EnableVertexAttribArray(A_POSITION);
	G.EnableVertexAttribArray(A_NORMAL);
	G.EnableVertexAttribArray(A_COLOR);
	G.EnableVertexAttribArray(A_UV);
#ifdef __EMSCRIPTEN__
	G.GenBuffers(1, &stream_vbo); /* these go with the context */
	G.GenBuffers(1, &stream_ibo);
#endif
#ifndef _WIN32
	{
		static const unsigned char white[4] = {255, 255, 255, 255};
		G.GenTextures(1, &no_texture); /* goes with the context */
		G.BindTexture(GL_TEXTURE_2D, no_texture);
		G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		G.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
	}
#endif
	return 1;
}

#ifndef __EMSCRIPTEN__
static int gl20_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	es = 0;
	using_egl = 0;
#ifdef _WIN32
	gl_module = GetModuleHandleA("opengl32.dll");
#else
	gl_module = RTLD_DEFAULT;
#endif
	if (!wgl_open(&gw, window, width, height, vsync, error)) return 0;
	if (!prog_finish_open(width, height, info, error)) {
		prog_close();
		return 0;
	}
	return 1;
}

#endif

#ifdef __EMSCRIPTEN__
static int gles2_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	es = 1;
	using_egl = 0;
	if (!wgl_open(&gw, window, width, height, vsync, error)) return 0;
	if (!prog_finish_open(width, height, info, error)) {
		prog_close();
		return 0;
	}
	return 1;
}
#else
static int gles2_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	char egl_error[256];
	es = 1;
	egl_error[0] = 0;
	using_egl = egl_open(window, vsync, egl_error);
#ifndef _WIN32
	if (!using_egl) {
		rd_set_error(error, "%s", egl_error);
		return 0;
	}
#else
	if (!using_egl) {
		/* A failed EGL surface may have touched the window, but no pixel format was set. */
		gl_module = GetModuleHandleA("opengl32.dll");
		if (!wgl_es_open(window, width, height, vsync, error)) {
			if (strstr(egl_error, "were not found") == NULL) {
				char wgl_error[256];
				strcpy(wgl_error, error);
				rd_set_error(error, "%s; %s", egl_error, wgl_error);
			}
			return 0;
		}
	}
#endif
	if (!prog_finish_open(width, height, info, error)) {
		prog_close();
		return 0;
	}
	if (using_egl) {
		size_t n = strlen(info->renderer);
		gw.window = window;
		gw.vsync = vsync;
		if (n + 8 < sizeof(info->renderer)) strcat(info->renderer, " (EGL)");
	}
	return 1;
}
#endif

static int prog_resize(int width, int height) {
	wgl_resized(&gw, width, height);
#ifndef _WIN32
	if (using_egl) {
		/* ANGLE would keep the old size until the next frame. */
		EGLSurface *surface = gw.target ? (EGLSurface *)&gw.target->surface : &ge.surface;
		ge.MakeCurrent(ge.display, NULL, NULL, NULL);
		if (*surface) ge.DestroySurface(ge.display, *surface);
		*surface = ge.CreateWindowSurface(ge.display, ge.config,
				egl_window(gw.target ? gw.target->window : gw.window), NULL);
		if (!*surface || !ge.MakeCurrent(ge.display, *surface, *surface, ge.context)) return 0;
		ge.SwapInterval(ge.display, !gw.target && gw.vsync ? 1 : 0);
	}
#endif
	G.Viewport(0, 0, width, height);
	return 1;
}

static void prog_clear(const float rgba[4], int color, int depth) {
	GLbitfield mask = 0;
	if (color) {
		G.ClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
		mask |= GL_COLOR_BUFFER_BIT;
	}
	if (depth) {
		G.DepthMask(GL_TRUE);
		mask |= GL_DEPTH_BUFFER_BIT;
	}
	G.Clear(mask);
}

static RdHandle prog_texture_create(int width, int height, const unsigned char *rgba, int smooth) {
	ProgTexture *t = (ProgTexture *)calloc(1, sizeof(ProgTexture));
	if (!t) return NULL;
	while (G.GetError() != GL_NO_ERROR) {}
	G.GenTextures(1, &t->name);
	G.BindTexture(GL_TEXTURE_2D, t->name);
	G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
	G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
	G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	G.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	if (G.GetError() != GL_NO_ERROR) {
		G.DeleteTextures(1, &t->name);
		free(t);
		return NULL;
	}
	return t;
}

static void prog_texture_destroy(RdHandle handle) {
	ProgTexture *t = (ProgTexture *)handle;
	if (t) {
		if (G.DeleteTextures) G.DeleteTextures(1, &t->name);
		free(t);
	}
}

static RdHandle prog_mesh_create(const RdVertex *vertices, int vertex_count, const unsigned short *indices,
		int index_count) {
	ProgMesh *m = (ProgMesh *)calloc(1, sizeof(ProgMesh));
	if (!m) return NULL;
	while (G.GetError() != GL_NO_ERROR) {}
	G.GenBuffers(1, &m->vbo);
	G.BindBuffer(GL_ARRAY_BUFFER, m->vbo);
	G.BufferData(GL_ARRAY_BUFFER, (ptrdiff_t)(sizeof(RdVertex) * vertex_count), vertices, GL_STATIC_DRAW);
	G.BindBuffer(GL_ARRAY_BUFFER, 0);
	if (index_count) {
		G.GenBuffers(1, &m->ibo);
		G.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
		G.BufferData(GL_ELEMENT_ARRAY_BUFFER, (ptrdiff_t)(sizeof(unsigned short) * index_count), indices, GL_STATIC_DRAW);
		G.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	}
	m->vertex_count = vertex_count;
	m->index_count = index_count;
	if (G.GetError() != GL_NO_ERROR) {
		G.DeleteBuffers(1, &m->vbo);
		if (m->ibo) G.DeleteBuffers(1, &m->ibo);
		free(m);
		return NULL;
	}
	return m;
}

static void prog_mesh_destroy(RdHandle handle) {
	ProgMesh *m = (ProgMesh *)handle;
	if (m) {
		if (G.DeleteBuffers) {
			G.DeleteBuffers(1, &m->vbo);
			if (m->ibo) G.DeleteBuffers(1, &m->ibo);
		}
		free(m);
	}
}

static void multiply4(float *out, const float *a, const float *b) {
	int r, c, k;
	for (c = 0; c < 4; ++c) {
		for (r = 0; r < 4; ++r) {
			float sum = 0;
			for (k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
			out[c * 4 + r] = sum;
		}
	}
}

static void prog_draw(const RdState *s, int primitive, RdHandle mesh, const RdVertex *vertices, int vertex_count,
		const unsigned short *indices, int index_count) {
	GLenum src, dst, mode = primitive == RD_LINES ? GL_LINES : GL_TRIANGLES;
	float pv[16], mvp[16];
	const char *base;
#ifdef __EMSCRIPTEN__
	const int buffered = 1;
#else
	const int buffered = mesh != NULL;
#endif
	if (gl_blend_setup(s->blend, &src, &dst)) {
		G.Enable(GL_BLEND);
		G.BlendFunc(src, dst);
	} else {
		G.Disable(GL_BLEND);
	}
	if (s->depth_test) G.Enable(GL_DEPTH_TEST);
	else G.Disable(GL_DEPTH_TEST);
	G.DepthMask(s->depth_write ? GL_TRUE : GL_FALSE);
	if (s->cull == RD_CULL_NONE) {
		G.Disable(GL_CULL_FACE);
	} else {
		G.Enable(GL_CULL_FACE);
		G.CullFace(s->cull == RD_CULL_BACK ? GL_BACK : GL_FRONT);
	}
	multiply4(pv, s->projection, s->view);
	multiply4(mvp, pv, s->model);
	G.UniformMatrix4fv(u_mvp, 1, GL_FALSE, mvp);
	G.UniformMatrix3fv(u_normal, 1, GL_FALSE, s->normal);
	G.Uniform4fv(u_tint, 1, s->tint);
	G.Uniform1f(u_lighting, s->lighting ? 1.0f : 0.0f);
	G.Uniform3fv(u_light_dir, 1, s->light_dir);
	G.Uniform3fv(u_light_color, 1, s->light_color);
	G.Uniform3fv(u_ambient, 1, s->ambient);
	G.Uniform1f(u_textured, s->texture ? 1.0f : 0.0f);
	if (s->texture) G.BindTexture(GL_TEXTURE_2D, ((ProgTexture *)s->texture)->name);
#ifndef _WIN32
	else G.BindTexture(GL_TEXTURE_2D, no_texture);
#endif
	if (mesh) {
		ProgMesh *m = (ProgMesh *)mesh;
		G.BindBuffer(GL_ARRAY_BUFFER, m->vbo);
		base = NULL;
		vertex_count = m->vertex_count;
		index_count = m->index_count;
		if (m->ibo) G.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
		indices = NULL;
	} else {
#ifdef __EMSCRIPTEN__
		G.BindBuffer(GL_ARRAY_BUFFER, stream_vbo);
		G.BufferData(GL_ARRAY_BUFFER, (ptrdiff_t)(sizeof(RdVertex) * vertex_count), vertices, GL_STREAM_DRAW);
		base = NULL;
		if (indices && index_count) {
			G.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, stream_ibo);
			G.BufferData(GL_ELEMENT_ARRAY_BUFFER, (ptrdiff_t)(sizeof(unsigned short) * index_count), indices, GL_STREAM_DRAW);
		} else {
			index_count = 0;
		}
#else
		base = (const char *)vertices;
#endif
	}
	G.VertexAttribPointer(A_POSITION, 3, GL_FLOAT, GL_FALSE, sizeof(RdVertex), base);
	G.VertexAttribPointer(A_NORMAL, 3, GL_FLOAT, GL_FALSE, sizeof(RdVertex), base + 12);
	G.VertexAttribPointer(A_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RdVertex), base + 24);
	G.VertexAttribPointer(A_UV, 2, GL_FLOAT, GL_FALSE, sizeof(RdVertex), base + 28);
	if (buffered) {
		if (index_count) G.DrawElements(mode, index_count, GL_UNSIGNED_SHORT, NULL);
		else G.DrawArrays(mode, 0, vertex_count);
		G.BindBuffer(GL_ARRAY_BUFFER, 0);
		G.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	} else if (indices && index_count) {
		G.DrawElements(mode, index_count, GL_UNSIGNED_SHORT, indices);
	} else {
		G.DrawArrays(mode, 0, vertex_count);
	}
}

static int prog_read_pixels(int x, int y, int w, int h, unsigned char *rgb) {
	unsigned char *rgba = (unsigned char *)malloc((size_t)w * h * 4);
	int ok;
	if (!rgba) return 0;
	while (G.GetError() != GL_NO_ERROR) {}
	G.ReadPixels(x, wgl_height(&gw) - y - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	ok = G.GetError() == GL_NO_ERROR;
	if (ok) flip_rgba(rgba, w, h, rgb);
	free(rgba);
	return ok;
}

static EGLSurface egl_surface(void) {
	return gw.target ? (EGLSurface)gw.target->surface : ge.surface;
}

static int prog_present(void) {
	if (using_egl) return ge.SwapBuffers(ge.display, egl_surface()) != 0;
	return wgl_present(&gw);
}

static RdHandle prog_window_create(RdWindow window, int width, int height, char *error) {
	GlTarget *t;
	if (!using_egl) return wgl_target_create(&gw, window, width, height, error);
	t = (GlTarget *)calloc(1, sizeof(GlTarget));
	if (!t) return NULL;
	t->window = window;
	t->width = width;
	t->height = height;
	t->surface = ge.CreateWindowSurface(ge.display, ge.config, egl_window(window), NULL);
	if (!t->surface) {
		rd_set_error(error, "eglCreateWindowSurface failed (0x%x)", ge.GetError());
		free(t);
		return NULL;
	}
	if (ge.MakeCurrent(ge.display, t->surface, t->surface, ge.context)) ge.SwapInterval(ge.display, 0);
	ge.MakeCurrent(ge.display, egl_surface(), egl_surface(), ge.context);
	return t;
}

static void prog_window_destroy(RdHandle handle) {
	GlTarget *t = (GlTarget *)handle;
	if (t->surface) ge.DestroySurface(ge.display, t->surface);
	wgl_target_destroy(&gw, t);
}

static int prog_window_select(RdHandle handle) {
	gw.target = (GlTarget *)handle;
	if (using_egl ? !ge.MakeCurrent(ge.display, egl_surface(), egl_surface(), ge.context)
			: !wgl_select(&gw)) {
		return 0;
	}
	G.Viewport(0, 0, gw.target ? gw.target->width : gw.width, wgl_height(&gw));
	return 1;
}

#ifndef __EMSCRIPTEN__
const RdBackend rd_gl20_backend = {
	"gl20", gl20_open, prog_close, prog_resize, prog_clear, prog_texture_create, prog_texture_destroy,
	prog_mesh_create, prog_mesh_destroy, prog_draw, prog_read_pixels, prog_present,
	prog_window_create, prog_window_destroy, prog_window_select
};
#endif

const RdBackend rd_gles2_backend = {
	"gles2", gles2_open, prog_close, prog_resize, prog_clear, prog_texture_create, prog_texture_destroy,
	prog_mesh_create, prog_mesh_destroy, prog_draw, prog_read_pixels, prog_present,
	prog_window_create, prog_window_destroy, prog_window_select
};
