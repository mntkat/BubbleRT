/* rd.h - the interface between the Renderer extension's core (renderer.c) and its graphics
 * backends: Direct3D 9 (rd_d3d9.c), Metal (rd_metal.m), OpenGL 1.1, 2.0 and ES 2.0 (rd_gl.c), and
 * citro3d (rd_citro3d.c).
 *
 * The core owns the windows, the matrices, textures' and meshes' pixels and vertices, and all
 * argument checking. A backend only turns that into API calls. Everything that is built on Windows
 * is C89, for Visual C++ 2008.
 *
 * Conventions:
 * - Matrices are float[16], column-major, for column vectors (OpenGL's convention), with
 *   clip-space z from -w to w. The Direct3D and Metal backends convert.
 * - Texture rows are given top row first, as RGBA bytes; texture coordinate v = 0 is the top.
 * - Sizes and positions given to a backend are in pixels. On a Retina display a window has several
 *   for each unit of its size, which only the core knows about.
 * - Colors in vertices are RdColor: 0xAARRGGBB (Direct3D's D3DCOLOR).
 */
#ifndef RD_H
#define RD_H

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HWND RdWindow;
#else
#include <stddef.h>
typedef void *RdWindow; /* an NSWindow, or what stands for a web page's canvas or a 3DS's screens */
#endif

#ifdef __APPLE__
#include <AvailabilityMacros.h>
/* Not in builds for Mac OS X before 10.9 (see extensions/macos/old). */
#define RD_HAS_METAL (MAC_OS_X_VERSION_MIN_REQUIRED >= 1090)
#endif

typedef unsigned int RdColor;

typedef struct {
	float x, y, z;
	float nx, ny, nz;
	RdColor color;
	float u, v;
} RdVertex; /* 36 bytes: D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1 */

enum { RD_TRIANGLES, RD_LINES };
enum { RD_BLEND_NONE, RD_BLEND_ALPHA, RD_BLEND_ADD, RD_BLEND_MULTIPLY };
enum { RD_CULL_NONE, RD_CULL_BACK, RD_CULL_FRONT };

/* A texture or mesh as the backend made it. The core keeps the source data, so a backend
 * object can be made again after the window (and device) is closed and reopened. */
typedef void *RdHandle;

typedef struct {
	float projection[16];
	float view[16];
	float model[16];
	float normal[9]; /* the inverse transpose of model's upper 3x3, column-major */
	int blend; /* RD_BLEND_* */
	int depth_test, depth_write;
	int cull; /* RD_CULL_*; front faces are counter-clockwise on screen */
	int lighting;
	float light_dir[3]; /* world space, the direction light travels, normalized */
	float light_color[3];
	float ambient[3];
	float tint[4]; /* multiplies vertex colors (and the texture) */
	RdHandle texture; /* or NULL */
} RdState;

typedef struct {
	char vendor[128];
	char renderer[128];
	char version[128];
	int max_texture_size;
	int npot; /* textures of any size; otherwise the core resizes them to powers of two */
} RdInfo;

typedef struct RdBackend {
	const char *name; /* "d3d9", "metal", "gl20", "gles2", "gl11", "citro3d" */
	/* Makes the device for the window. On failure write a message to error (256 bytes) and
	 * leave nothing behind; the core then destroys the window. */
	int (*open)(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error);
	void (*close)(void);
	int (*resize)(int width, int height);
	void (*clear)(const float rgba[4], int color, int depth);
	RdHandle (*texture_create)(int width, int height, const unsigned char *rgba, int smooth);
	void (*texture_destroy)(RdHandle texture);
	/* A static mesh. A backend may return its own copy of the arrays (OpenGL 1.1 does). */
	RdHandle (*mesh_create)(const RdVertex *vertices, int vertex_count, const unsigned short *indices, int index_count);
	void (*mesh_destroy)(RdHandle mesh);
	/* Draws either a mesh (vertices NULL) or the given arrays. indices may be NULL. */
	void (*draw)(const RdState *state, int primitive, RdHandle mesh, const RdVertex *vertices, int vertex_count,
			const unsigned short *indices, int index_count);
	/* Copies a rectangle of the back buffer, which must be inside it, before present: rows from the
	 * top, 3 bytes (red, green, blue) a pixel. Returns 0 on failure. */
	int (*read_pixels)(int x, int y, int w, int h, unsigned char *rgb);
	int (*present)(void);
	/* More windows on the same device, which share its textures and meshes. The main window, given
	 * to open, is NULL. clear, draw, read_pixels, resize and present are for the selected one. The
	 * core destroys these before close, and never the selected one. They do not wait for vsync:
	 * several windows that did would share the frame rate. */
	RdHandle (*window_create)(RdWindow window, int width, int height, char *error);
	void (*window_destroy)(RdHandle target);
	int (*window_select)(RdHandle target);
} RdBackend;

extern const RdBackend rd_d3d9_backend; /* Windows only */
extern const RdBackend rd_metal_backend; /* macOS only, if RD_HAS_METAL */
extern const RdBackend rd_citro3d_backend; /* Nintendo 3DS only; it has none of the others */
extern const RdBackend rd_gl11_backend; /* these two not in a web page */
extern const RdBackend rd_gl20_backend;
extern const RdBackend rd_gles2_backend;

/* Fonts: glyphs rasterized by GDI (rd_font.c), Core Text (rd_font_coretext.c), a web browser
 * (rd_font_web.c) or rd_font_3ds.c, independent of the backend. */
typedef struct RdFont RdFont;

typedef struct {
	int width, height;
	int left, top; /* the bitmap's top-left corner from the pen: right, and up from the baseline */
	int advance; /* in units, not pixels */
	unsigned char *alpha; /* width * height, malloc'ed; NULL for an empty glyph */
} RdGlyph;

/* An installed family (UTF-8), or with data, a TrueType or OpenType file. weight <= 0 is the font's own. */
RdFont *rd_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic, char *error);
void rd_font_close(RdFont *font);
void rd_font_metrics(const RdFont *font, int *ascent, int *descent);
/* scale is the pixels in a unit: 1, or more on a Retina display or in a web page. */
int rd_font_glyph(RdFont *font, unsigned codepoint, int scale, RdGlyph *out);

void rd_set_error(char *error, const char *format, ...);
#ifdef _WIN32
extern HMODULE rd_module; /* the extension's DLL */
WCHAR *rd_widen(const char *utf8); /* malloc'ed */
#endif

#endif
