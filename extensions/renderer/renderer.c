/* renderer.c - the Renderer native extension: a 2D and 3D renderer over Direct3D 9, Metal,
 * OpenGL 2.0, OpenGL ES 2.0 and OpenGL 1.1 (see rd.h for the backends).
 *
 * It registers the static class Renderer and the reference-counted RendererTexture,
 * RendererMesh and RendererFont. The extension owns a main window with the device, and any
 * number of others that draw with it (see rd_window.h for what makes the windows). Textures and meshes keep their pixels and
 * vertices, so they can be made before a window opens and survive closing it or switching
 * backends: each is uploaded to the device the first time it is drawn there.
 */
#include "bubblert_extension.h"
#include "rd_window.h"
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#define vsnprintf _vsnprintf /* Visual C++ 2008 has only this one */
#endif

static FZInterfaceClassdbRegisterClass register_class;
static FZInterfaceClassdbRegisterMethod register_method;
static FZInterfaceClassdbRegisterConstant register_constant;
static FZInterfaceVariantAsBool as_bool;
static FZInterfaceVariantAsInt as_int;
static FZInterfaceVariantAsFloat as_float;
static FZInterfaceVariantAsString as_string;
static FZInterfaceVariantGetType get_type;
static FZInterfaceVariantSetInt set_int;
static FZInterfaceVariantSetFloat set_float;
static FZInterfaceVariantSetBool set_bool;
static FZInterfaceVariantSetString set_string;
static FZInterfaceVariantSetDictionary set_dictionary;
static FZInterfaceVariantSetArray set_array;
static FZInterfaceVariantNew new_variant;
static FZInterfaceVariantDestroy destroy_variant;
static FZInterfaceDictionarySet dictionary_set;
static FZInterfaceArraySize array_size;
static FZInterfaceArrayGet array_get;
static FZInterfaceArrayAppend array_append;
static FZInterfaceClassdbInstantiate instantiate;
static FZInterfaceVariantAsObject as_object;
static FZInterfaceVariantSetObject set_object;
static FZInterfaceVariantSetNil set_nil;
static FZInterfaceObjectIsClass is_class;
static FZInterfaceObjectGetExtensionInstance extension_instance;

static char last_error[512];

void rd_set_error(char *error, const char *format, ...) {
	va_list args;
	va_start(args, format);
	vsnprintf(error, 255, format, args);
	error[255] = 0;
	va_end(args);
}

static void set_error(const char *format, ...) {
	va_list args;
	va_start(args, format);
	vsnprintf(last_error, sizeof(last_error) - 1, format, args);
	last_error[sizeof(last_error) - 1] = 0;
	va_end(args);
}

#define METHOD(name) static void name(void *userdata, FZClassInstancePtr instance, \
		const FZConstVariantPtr *args, FZInt argc, FZVariantPtr result, FZCallError *error)

static void fail(FZVariantPtr result, const char *message) {
	set_error("%s", message);
	set_bool(result, 0);
}

static char *copy_string(FZConstVariantPtr arg, int *length) {
	FZInt n = as_string(arg, NULL, 0);
	char *copy;
	if (n < 0 || n >= INT_MAX) return NULL;
	copy = (char *)malloc((size_t)n + 1);
	if (copy) {
		as_string(arg, copy, n + 1);
		*length = (int)n;
	}
	return copy;
}

/* ------------------------------------------------------------------ matrices */

static void m_identity(float *m) {
	memset(m, 0, sizeof(float) * 16);
	m[0] = m[5] = m[10] = m[15] = 1;
}

/* out = a * b; out may be a or b. */
static void m_multiply(float *out, const float *a, const float *b) {
	float t[16];
	int r, c, k;
	for (c = 0; c < 4; ++c) {
		for (r = 0; r < 4; ++r) {
			float sum = 0;
			for (k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
			t[c * 4 + r] = sum;
		}
	}
	memcpy(out, t, sizeof(t));
}

static void m_translate(float *m, float x, float y, float z) {
	float t[16];
	m_identity(t);
	t[12] = x;
	t[13] = y;
	t[14] = z;
	m_multiply(m, m, t);
}

static void m_scale(float *m, float x, float y, float z) {
	float t[16];
	m_identity(t);
	t[0] = x;
	t[5] = y;
	t[10] = z;
	m_multiply(m, m, t);
}

static void m_rotate(float *m, float degrees, float x, float y, float z) {
	float t[16], length = (float)sqrt(x * x + y * y + z * z), a = degrees * 3.14159265358979f / 180;
	float c = (float)cos(a), s = (float)sin(a), k = 1 - c;
	if (length < 1e-12f) return;
	x /= length;
	y /= length;
	z /= length;
	m_identity(t);
	t[0] = x * x * k + c;
	t[1] = y * x * k + z * s;
	t[2] = x * z * k - y * s;
	t[4] = x * y * k - z * s;
	t[5] = y * y * k + c;
	t[6] = y * z * k + x * s;
	t[8] = x * z * k + y * s;
	t[9] = y * z * k - x * s;
	t[10] = z * z * k + c;
	m_multiply(m, m, t);
}

static void m_ortho(float *m, float l, float r, float b, float t, float n, float f) {
	m_identity(m);
	m[0] = 2 / (r - l);
	m[5] = 2 / (t - b);
	m[10] = -2 / (f - n);
	m[12] = -(r + l) / (r - l);
	m[13] = -(t + b) / (t - b);
	m[14] = -(f + n) / (f - n);
}

static void m_perspective(float *m, float fovy, float aspect, float n, float f) {
	float c = 1 / (float)tan(fovy * 3.14159265358979f / 360);
	memset(m, 0, sizeof(float) * 16);
	m[0] = c / aspect;
	m[5] = c;
	m[10] = (f + n) / (n - f);
	m[11] = -1;
	m[14] = 2 * f * n / (n - f);
}

static int normalize3(float *v) {
	float length = (float)sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (length < 1e-12f) return 0;
	v[0] /= length;
	v[1] /= length;
	v[2] /= length;
	return 1;
}

static void cross3(float *out, const float *a, const float *b) {
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static int m_look_at(float *m, const float *eye, const float *target, const float *up_in) {
	float f[3], s[3], u[3], up[3];
	int i;
	for (i = 0; i < 3; ++i) {
		f[i] = target[i] - eye[i];
		up[i] = up_in[i];
	}
	if (!normalize3(f) || !normalize3(up)) return 0;
	cross3(s, f, up);
	if (!normalize3(s)) return 0;
	cross3(u, s, f);
	m_identity(m);
	m[0] = s[0]; m[4] = s[1]; m[8] = s[2];
	m[1] = u[0]; m[5] = u[1]; m[9] = u[2];
	m[2] = -f[0]; m[6] = -f[1]; m[10] = -f[2];
	m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
	m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
	m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
	return 1;
}

/* The inverse transpose of m's upper 3x3, column-major, for transforming normals. */
static void m_normal(float *n, const float *m) {
	float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10];
	float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
	float D = -(b * i - c * h), E = a * i - c * g, F = -(a * h - b * g);
	float G = b * f - c * e, H = -(a * f - c * d), I = a * e - b * d;
	float det = a * A + b * B + c * C;
	if (fabs(det) < 1e-20) {
		memset(n, 0, sizeof(float) * 9);
		n[0] = n[4] = n[8] = 1;
		return;
	}
	/* The cofactor matrix over the determinant; element (row r, column c) at n[c * 3 + r]. */
	n[0] = A / det; n[3] = B / det; n[6] = C / det;
	n[1] = D / det; n[4] = E / det; n[7] = F / det;
	n[2] = G / det; n[5] = H / det; n[8] = I / det;
}

/* ------------------------------------------------------------------ device state */

#define STACK_DEPTH 32

#if defined(__APPLE__) && !RD_HAS_METAL
static const RdBackend *const all_backends[] = {&rd_gl20_backend, &rd_gles2_backend, &rd_gl11_backend};
#define BACKEND_NAMES "gl20, gles2, gl11"
static const char default_order[] = "gl20,gl11";
#elif defined(__APPLE__)
static const RdBackend *const all_backends[] = {&rd_metal_backend, &rd_gl20_backend, &rd_gles2_backend, &rd_gl11_backend};
#define BACKEND_NAMES "metal, gl20, gles2, gl11"
static const char default_order[] = "metal,gl20,gl11";
#elif defined(__EMSCRIPTEN__)
static const RdBackend *const all_backends[] = {&rd_gles2_backend};
#define BACKEND_NAMES "gles2"
static const char default_order[] = "gles2";
#elif defined(__3DS__)
static const RdBackend *const all_backends[] = {&rd_citro3d_backend};
#define BACKEND_NAMES "citro3d"
static const char default_order[] = "citro3d";
#else
static const RdBackend *const all_backends[] = {&rd_d3d9_backend, &rd_gl20_backend, &rd_gles2_backend, &rd_gl11_backend};
#define BACKEND_NAMES "d3d9, gl20, gles2, gl11"
static const char default_order[] = "d3d9,gl20,gl11";
#endif
#define BACKEND_COUNT ((int)(sizeof(all_backends) / sizeof(all_backends[0])))

static const RdBackend *backend; /* NULL while no window is open */
static RdInfo info;
static unsigned generation; /* changes whenever a device opens */

static Win *windows; /* the first is the main one; closing it closes all */
static Win *selected; /* what drawing, the size, the title and so on are about */
static int last_window_id;
/* The selected window's, or NULL and zeros. */
static int width, height;
static int pixel_scale = 1;
static int mode_3d;
static float projection[16], view[16];
static float stack[STACK_DEPTH][16];
static int top;
static int blend = RD_BLEND_ALPHA, depth_test, depth_write, cull = RD_CULL_NONE, lighting = 1;
static float light_dir[3] = {-0.4f, -1.0f, -0.6f}, light_color[3] = {1, 1, 1}, ambient[3] = {0.3f, 0.3f, 0.3f};

static void color_floats(float *out, FZInt rgb) {
	out[0] = (float)((rgb >> 16) & 255) / 255;
	out[1] = (float)((rgb >> 8) & 255) / 255;
	out[2] = (float)(rgb & 255) / 255;
}

static void reset_transform(void) {
	top = 0;
	m_identity(stack[0]);
}

static void setup_2d(void) {
	mode_3d = 0;
	m_ortho(projection, 0, (float)width, (float)height, 0, -1, 1);
	m_identity(view);
	depth_test = depth_write = 0;
	cull = RD_CULL_NONE;
	reset_transform();
}

static void make_state(RdState *s, float r, float g, float b, float a) {
	memcpy(s->projection, projection, sizeof(projection));
	memcpy(s->view, view, sizeof(view));
	memcpy(s->model, stack[top], sizeof(s->model));
	m_normal(s->normal, s->model);
	s->blend = blend;
	s->depth_test = depth_test;
	s->depth_write = depth_write;
	s->cull = cull;
	s->lighting = mode_3d && lighting;
	memcpy(s->light_dir, light_dir, sizeof(light_dir));
	memcpy(s->light_color, light_color, sizeof(light_color));
	memcpy(s->ambient, ambient, sizeof(ambient));
	s->tint[0] = r;
	s->tint[1] = g;
	s->tint[2] = b;
	s->tint[3] = a;
	s->texture = NULL;
}

/* ------------------------------------------------------------------ textures and meshes */

typedef struct Texture {
	int width, height;
	unsigned char *rgba;
	int smooth;
	RdHandle handle;
	unsigned handle_generation;
	struct Texture *prev, *next;
} Texture;

typedef struct Mesh {
	RdVertex *vertices;
	unsigned short *indices;
	int vertex_count, index_count;
	int primitive;
	RdHandle handle;
	unsigned handle_generation;
	struct Mesh *prev, *next;
} Mesh;

static Texture *textures;
static Mesh *meshes;

static void drop_texture_handle(Texture *t) {
	if (t->handle && backend && t->handle_generation == generation) backend->texture_destroy(t->handle);
	t->handle = NULL;
}

static void drop_mesh_handle(Mesh *m) {
	if (m->handle && backend && m->handle_generation == generation) backend->mesh_destroy(m->handle);
	m->handle = NULL;
}

static FZClassInstancePtr create_texture_instance(void *userdata, FZObjectPtr object) {
	Texture *t = (Texture *)calloc(1, sizeof(Texture));
	if (t) {
		t->next = textures;
		if (textures) textures->prev = t;
		textures = t;
	}
	return t;
}

static void free_texture_instance(void *userdata, FZClassInstancePtr instance) {
	Texture *t = (Texture *)instance;
	if (!t) return;
	drop_texture_handle(t);
	if (t->prev) t->prev->next = t->next;
	else textures = t->next;
	if (t->next) t->next->prev = t->prev;
	free(t->rgba);
	free(t);
}

static FZClassInstancePtr create_mesh_instance(void *userdata, FZObjectPtr object) {
	Mesh *m = (Mesh *)calloc(1, sizeof(Mesh));
	if (m) {
		m->next = meshes;
		if (meshes) meshes->prev = m;
		meshes = m;
	}
	return m;
}

static void free_mesh_instance(void *userdata, FZClassInstancePtr instance) {
	Mesh *m = (Mesh *)instance;
	if (!m) return;
	drop_mesh_handle(m);
	if (m->prev) m->prev->next = m->next;
	else meshes = m->next;
	if (m->next) m->next->prev = m->prev;
	free(m->vertices);
	free(m->indices);
	free(m);
}

static Texture *texture_arg(FZConstVariantPtr arg) {
	FZObjectPtr object = as_object(arg);
	Texture *t = object && is_class(object, "RendererTexture") ? (Texture *)extension_instance(object) : NULL;
	return t && t->rgba ? t : NULL;
}

static Mesh *mesh_arg(FZConstVariantPtr arg) {
	FZObjectPtr object = as_object(arg);
	Mesh *m = object && is_class(object, "RendererMesh") ? (Mesh *)extension_instance(object) : NULL;
	return m && m->vertices ? m : NULL;
}

static int is_pot(int n) {
	return n > 0 && (n & (n - 1)) == 0;
}

static int pot_at_most(int n, int max) {
	int p = 1;
	while (p < n && p < max) p <<= 1;
	return p;
}

/* Resamples RGBA pixels to another size: nearest, or bilinear for smooth textures. */
static unsigned char *resample(const unsigned char *src, int sw, int sh, int dw, int dh, int smooth) {
	unsigned char *dst = (unsigned char *)malloc((size_t)dw * dh * 4);
	int x, y, c;
	if (!dst) return NULL;
	for (y = 0; y < dh; ++y) {
		for (x = 0; x < dw; ++x) {
			unsigned char *out = dst + ((size_t)y * dw + x) * 4;
			if (!smooth) {
				const unsigned char *in = src + ((size_t)(y * sh / dh) * sw + x * sw / dw) * 4;
				memcpy(out, in, 4);
			} else {
				float fx = (x + 0.5f) * sw / dw - 0.5f, fy = (y + 0.5f) * sh / dh - 0.5f;
				int x0 = (int)floor(fx), y0 = (int)floor(fy), x1, y1;
				float tx = fx - x0, ty = fy - y0;
				if (x0 < 0) { x0 = 0; tx = 0; }
				if (y0 < 0) { y0 = 0; ty = 0; }
				x1 = x0 + 1 < sw ? x0 + 1 : x0;
				y1 = y0 + 1 < sh ? y0 + 1 : y0;
				for (c = 0; c < 4; ++c) {
					float a = src[((size_t)y0 * sw + x0) * 4 + c], b = src[((size_t)y0 * sw + x1) * 4 + c];
					float d = src[((size_t)y1 * sw + x0) * 4 + c], e = src[((size_t)y1 * sw + x1) * 4 + c];
					float top_ = a + (b - a) * tx, bottom = d + (e - d) * tx;
					out[c] = (unsigned char)(top_ + (bottom - top_) * ty + 0.5f);
				}
			}
		}
	}
	return dst;
}

/* The texture's handle on the current device, made if needed. */
static RdHandle texture_handle(Texture *t) {
	int w = t->width, h = t->height, max = info.max_texture_size;
	unsigned char *pixels = t->rgba, *resized = NULL;
	if (t->handle && t->handle_generation == generation) return t->handle;
	t->handle = NULL;
	if (!info.npot && (!is_pot(w) || !is_pot(h))) {
		w = pot_at_most(w, max);
		h = pot_at_most(h, max);
	}
	if (w > max) w = max;
	if (h > max) h = max;
	if (w != t->width || h != t->height) {
		resized = resample(t->rgba, t->width, t->height, w, h, t->smooth);
		if (!resized) {
			set_error("Cannot allocate the resized texture");
			return NULL;
		}
		pixels = resized;
	}
	t->handle = backend->texture_create(w, h, pixels, t->smooth);
	t->handle_generation = generation;
	free(resized);
	if (!t->handle) set_error("The %s backend could not create a %dx%d texture", backend->name, w, h);
	return t->handle;
}

static RdHandle mesh_handle(Mesh *m) {
	if (m->handle && m->handle_generation == generation) return m->handle;
	m->handle = backend->mesh_create(m->vertices, m->vertex_count, m->indices, m->index_count);
	m->handle_generation = generation;
	if (!m->handle) set_error("The %s backend could not create a mesh of %d vertices", backend->name, m->vertex_count);
	return m->handle;
}

static void return_texture(FZVariantPtr result, unsigned char *rgba, int w, int h, int smooth) {
	FZObjectPtr object = instantiate("RendererTexture");
	Texture *t;
	set_object(result, object);
	t = object ? (Texture *)extension_instance(object) : NULL;
	if (!t) {
		set_nil(result);
		free(rgba);
		set_error("Cannot allocate a RendererTexture");
		return;
	}
	t->rgba = rgba;
	t->width = w;
	t->height = h;
	t->smooth = smooth;
}

static void return_mesh(FZVariantPtr result, RdVertex *vertices, int vertex_count, unsigned short *indices,
		int index_count, int primitive) {
	FZObjectPtr object = instantiate("RendererMesh");
	Mesh *m;
	set_object(result, object);
	m = object ? (Mesh *)extension_instance(object) : NULL;
	if (!m) {
		set_nil(result);
		free(vertices);
		free(indices);
		set_error("Cannot allocate a RendererMesh");
		return;
	}
	m->vertices = vertices;
	m->vertex_count = vertex_count;
	m->indices = indices;
	m->index_count = index_count;
	m->primitive = primitive;
}

/* ------------------------------------------------------------------ the window and its events */

static const char *const event_names[] = {
	"quit", "key_down", "key_up", "text", "mouse_motion", "mouse_down", "mouse_up", "mouse_wheel", "resize",
	"expose", "focus_gained", "focus_lost", "mouse_leave", "window_close"
};

#define QUEUE_SIZE 256
static Event queue[QUEUE_SIZE];
static int queue_head, queue_count;
Win *rd_find_window(RdWindow handle) {
	Win *w;
	for (w = windows; w && w->handle != handle; w = w->next) {}
	return w;
}

int rd_is_main_window(const Win *w) {
	return w == windows;
}

static Win *win_by_id(FZInt id) {
	Win *w;
	for (w = windows; w && w->id != id; w = w->next) {}
	return w;
}

Event *rd_push_event(const Win *w, int type) {
	Event *e;
	if (queue_count == QUEUE_SIZE) return NULL;
	e = &queue[(queue_head + queue_count++) % QUEUE_SIZE];
	memset(e, 0, sizeof(*e));
	e->type = type;
	e->window = w->id;
	return e;
}

#ifndef _WIN32
#include "rd_keys.h"
#endif

/* Key names, as SDL 1.2 names them where it can. */
static void key_name(int vk, char *out) {
	static const struct { int vk; const char *name; } names[] = {
		{VK_ESCAPE, "escape"}, {VK_SPACE, "space"}, {VK_RETURN, "return"}, {VK_BACK, "backspace"},
		{VK_TAB, "tab"}, {VK_LEFT, "left"}, {VK_RIGHT, "right"}, {VK_UP, "up"}, {VK_DOWN, "down"},
		{VK_SHIFT, "shift"}, {VK_CONTROL, "ctrl"}, {VK_MENU, "alt"}, {VK_PAUSE, "pause"},
		{VK_CAPITAL, "caps lock"}, {VK_PRIOR, "page up"}, {VK_NEXT, "page down"}, {VK_END, "end"},
		{VK_HOME, "home"}, {VK_INSERT, "insert"}, {VK_DELETE, "delete"}, {VK_MULTIPLY, "[*]"},
		{VK_ADD, "[+]"}, {VK_SUBTRACT, "[-]"}, {VK_DECIMAL, "[.]"}, {VK_DIVIDE, "[/]"},
		{0xBA, ";"}, {0xBB, "="}, {0xBC, ","}, {0xBD, "-"}, {0xBE, "."}, {0xBF, "/"}, {0xC0, "`"},
		{0xDB, "["}, {0xDC, "\\"}, {0xDD, "]"}, {0xDE, "'"}, {VK_LWIN, "meta"}
	};
	size_t i;
	if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
		out[0] = (char)(vk >= 'A' && vk <= 'Z' ? vk - 'A' + 'a' : vk);
		out[1] = 0;
		return;
	}
	if (vk >= VK_F1 && vk <= VK_F12) {
		sprintf(out, "f%d", vk - VK_F1 + 1);
		return;
	}
	if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
		sprintf(out, "[%d]", vk - VK_NUMPAD0);
		return;
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
		if (names[i].vk == vk) {
			strcpy(out, names[i].name);
			return;
		}
	}
	strcpy(out, "unknown");
}

/* The window's drawing area has another size, or another number of pixels. */
void rd_window_resized(Win *w, int new_width, int new_height, int new_scale) {
	Win *other;
	Event *e;
	int same_size = w->width == new_width && w->height == new_height;
	if (same_size && w->scale == new_scale) return;
	w->width = new_width;
	w->height = new_height;
	w->scale = new_scale;
	if (backend) {
		if (w != selected) backend->window_select(w->target);
		backend->resize(new_width * new_scale, new_height * new_scale);
		if (w != selected) backend->window_select(selected->target);
	}
	if (w == selected) {
		width = new_width;
		height = new_height;
		pixel_scale = new_scale;
		if (!mode_3d) m_ortho(projection, 0, (float)width, (float)height, 0, -1, 1);
	}
	e = rd_push_event(w, same_size ? EV_EXPOSE : EV_RESIZE);
	if (e && !same_size) {
		e->x = new_width;
		e->y = new_height;
	}
	/* Direct3D 9 resizes the main window by resetting the device, which empties the others. */
	for (other = windows; w == windows && other; other = other->next) {
		if (other != w) rd_push_event(other, EV_EXPOSE);
	}
}

/* A window takes its popups along, even while the user drags it. */
void rd_window_moved(Win *w) {
	int dx = w->x, dy = w->y;
	Win *p;
	rd_sys_position(w);
	dx = w->x - dx;
	dy = w->y - dy;
	if (!dx && !dy) return;
	for (p = windows; p; p = p->next) {
		if (p->owner == w && (p->flags & FLAG_POPUP) && !rd_sys_follows_owner(p)) rd_sys_move(p, p->x + dx, p->y + dy);
	}
}

void rd_push_text(const Win *w, unsigned code) {
	Event *e;
	unsigned char *t;
	if (code < 32 || code == 127) return;
	e = rd_push_event(w, EV_TEXT);
	if (!e) return;
	t = (unsigned char *)e->text;
	if (code < 0x80) {
		t[0] = (unsigned char)code;
	} else if (code < 0x800) {
		t[0] = (unsigned char)(0xC0 | (code >> 6));
		t[1] = (unsigned char)(0x80 | (code & 63));
	} else if (code < 0x10000) {
		t[0] = (unsigned char)(0xE0 | (code >> 12));
		t[1] = (unsigned char)(0x80 | ((code >> 6) & 63));
		t[2] = (unsigned char)(0x80 | (code & 63));
	} else {
		t[0] = (unsigned char)(0xF0 | (code >> 18));
		t[1] = (unsigned char)(0x80 | ((code >> 12) & 63));
		t[2] = (unsigned char)(0x80 | ((code >> 6) & 63));
		t[3] = (unsigned char)(0x80 | (code & 63));
	}
}

int rd_events_full(void) {
	return queue_count == QUEUE_SIZE;
}

static Win *make_window(int w, int h, const char *title, int flags, Win *owner) {
	Win *win = (Win *)calloc(1, sizeof(Win)), **end;
	if (!win) return NULL;
	win->width = w;
	win->height = h;
	win->scale = 1;
	win->owner = owner;
	win->flags = flags;
	if (!rd_sys_create(win, title)) {
		free(win);
		return NULL;
	}
	win->id = ++last_window_id;
	rd_sys_position(win);
	for (end = &windows; *end; end = &(*end)->next) {}
	*end = win;
	return win;
}

static void setup_window(Win *w) {
	selected = w;
	width = w ? w->width : 0;
	height = w ? w->height : 0;
	pixel_scale = w ? w->scale : 1;
}

/* Drawing goes on in the window, as after begin_2d. */
static int select_win(Win *w) {
	if (w == selected) return 1;
	setup_window(w);
	setup_2d();
	return backend->window_select(w->target);
}

static void destroy_win(Win *w) {
	Win **p, *other;
	/* A window goes with the one that owns it. */
	for (other = windows; other;) {
		if (other->owner == w) {
			destroy_win(other);
			other = windows;
		} else {
			other = other->next;
		}
	}
	if (w == selected && w != windows) select_win(windows);
	if (w->target) backend->window_destroy(w->target);
	for (p = &windows; *p != w; p = &(*p)->next) {}
	*p = w->next;
	rd_sys_destroy(w);
	free(w);
}

static void close_device(void) {
	Texture *t;
	Mesh *m;
	while (windows && windows->next) destroy_win(windows->next);
	if (backend) {
		for (t = textures; t; t = t->next) drop_texture_handle(t);
		for (m = meshes; m; m = m->next) drop_mesh_handle(m);
		backend->close();
	}
	backend = NULL;
	setup_window(NULL);
	if (windows) destroy_win(windows);
	queue_head = queue_count = 0;
	memset(&info, 0, sizeof(info));
}

static const RdBackend *find_backend(const char *name, size_t length) {
	int i;
	for (i = 0; i < BACKEND_COUNT; ++i) {
		if (strlen(all_backends[i]->name) == length && !memcmp(all_backends[i]->name, name, length)) {
			return all_backends[i];
		}
	}
	return NULL;
}

/* A backend of another system, which a list may name for scripts that run on both. */
static int is_foreign_backend(const char *name, size_t length) {
#if defined(__APPLE__) && !RD_HAS_METAL
	return (length == 4 && !memcmp(name, "d3d9", 4)) || (length == 5 && !memcmp(name, "metal", 5));
#elif defined(__APPLE__)
	return length == 4 && !memcmp(name, "d3d9", 4);
#elif defined(__EMSCRIPTEN__)
	return (length == 4 && (!memcmp(name, "d3d9", 4) || !memcmp(name, "gl20", 4) || !memcmp(name, "gl11", 4))) ||
			(length == 5 && !memcmp(name, "metal", 5));
#elif defined(__3DS__)
	return (length == 4 && (!memcmp(name, "d3d9", 4) || !memcmp(name, "gl20", 4) || !memcmp(name, "gl11", 4))) ||
			(length == 5 && (!memcmp(name, "metal", 5) || !memcmp(name, "gles2", 5)));
#else
	return length == 5 && !memcmp(name, "metal", 5);
#endif
}

/* Tries each backend of a comma-separated list, each in a new window (on Windows, a window's
 * pixel format can only be set once). */
static int open_device(int w, int h, const char *title, const char *list, int flags) {
	char errors[sizeof(last_error)], error[256];
	const char *p = list;
	int vsync = (flags & FLAG_VSYNC) != 0;
	errors[0] = 0;
	while (*p) {
		const char *name = p, *end = strchr(p, ',');
		size_t length = end ? (size_t)(end - p) : strlen(p);
		const RdBackend *candidate = find_backend(name, length);
		Win *win;
		p += length + (end ? 1 : 0);
		error[0] = 0;
		if (candidate) {
			win = make_window(w, h, title, flags, NULL);
			if (!win) {
				set_error("Cannot create the window (error %lu)", rd_sys_last_error());
				return 0;
			}
			setup_window(win);
			memset(&info, 0, sizeof(info));
#ifdef _WIN32
			/* rd_sys_show_frame keeps the time of embedded frames. */
			vsync = vsync && !rd_sys_embedded();
#endif
			if (candidate->open(win->handle, win->width * win->scale, win->height * win->scale, vsync, &info, error)) {
				backend = candidate;
				++generation;
				if (!(flags & FLAG_HIDDEN)) rd_sys_show(win);
				return 1;
			}
			setup_window(NULL);
			destroy_win(windows);
		} else if (is_foreign_backend(name, length)) {
			strcpy(error, "not on this system");
		} else {
			set_error("Unknown renderer backend '%.*s' (use " BACKEND_NAMES " or auto)", (int)length, name);
			return 0;
		}
		if (strlen(errors) + length + strlen(error) + 8 < sizeof(errors)) {
			if (errors[0]) strcat(errors, "; ");
			strncat(errors, name, length);
			strcat(errors, ": ");
			strcat(errors, error);
		}
	}
	set_error("No renderer backend could start. %s", errors);
	return 0;
}

/* open_window(width, height, title, backend = "auto", flags = 0) */
METHOD(open_window) {
	FZInt w = as_int(args[0]), h = as_int(args[1]), flags = as_int(args[4]);
	int length;
	char *title = NULL, *list = NULL;
	const char *order;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		fail(result, "Window dimensions must be from 1 to 16384");
		return;
	}
	title = copy_string(args[2], &length);
	list = copy_string(args[3], &length);
	if (!title || !list) {
		fail(result, "Cannot allocate the window title");
		goto done;
	}
	order = list;
	if (!*list || !strcmp(list, "auto")) {
		order = getenv("BUBBLERT_RENDERER");
		if (!order || !*order || !strcmp(order, "auto")) order = default_order;
	}
	close_device();
	if (!open_device((int)w, (int)h, title, order, (int)flags)) {
		set_bool(result, 0);
		goto done;
	}
	setup_2d();
	set_bool(result, 1);
done:
	free(title);
	free(list);
}

METHOD(close_window) {
	close_device();
}

/* create_window(width, height, title, flags = 4, owner = 0): another window on the open device.
 * Returns its id, or 0. It does not wait for vsync. An owned one stays above its owner. */
METHOD(create_window) {
	FZInt w = as_int(args[0]), h = as_int(args[1]), flags = as_int(args[3]), owner_id = as_int(args[4]);
	Win *owner = owner_id ? win_by_id(owner_id) : NULL, *win;
	char *title, reason[256];
	int length;
	set_int(result, 0);
	if (!backend) {
		set_error("Open the main window before creating others");
		return;
	}
	if (rd_sys_embedded()) {
		set_error("An embedded app has one window");
		return;
	}
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		set_error("Window dimensions must be from 1 to 16384");
		return;
	}
	if (owner_id && !owner) {
		set_error("There is no window %d to own the new one", (int)owner_id);
		return;
	}
	title = copy_string(args[2], &length);
	win = title ? make_window((int)w, (int)h, title, (int)flags, owner) : NULL;
	free(title);
	if (!win) {
		set_error("Cannot create the window (error %lu)", rd_sys_last_error());
		return;
	}
	rd_sys_get_size(win); /* the system may have made it another size */
	reason[0] = 0;
	win->target = backend->window_create(win->handle, win->width * win->scale, win->height * win->scale, reason);
	if (!win->target) {
		destroy_win(win);
		set_error("The %s backend cannot draw in another window. %s", backend->name, reason);
		return;
	}
	set_int(result, win->id);
	if (!(flags & FLAG_HIDDEN)) rd_sys_show(win);
}

/* destroy_window(id): closes a window made by create_window, and those it owns. */
METHOD(destroy_window) {
	Win *w = win_by_id(as_int(args[0]));
	if (!w) {
		fail(result, "There is no such window");
	} else if (w == windows) {
		fail(result, "The main window is closed with close_window");
	} else {
		destroy_win(w);
		set_bool(result, 1);
	}
}

/* select_window(id): drawing, the size, title, cursor and pixels are this window's from now on. */
METHOD(select_window) {
	Win *w = win_by_id(as_int(args[0]));
	if (!w) fail(result, "There is no such window");
	else if (!select_win(w)) fail(result, "The backend cannot draw in the window");
	else set_bool(result, 1);
}

/* get_window(): the selected window's id, or 0 when none is open. */
METHOD(get_window) {
	set_int(result, selected ? selected->id : 0);
}

static int need_window(FZVariantPtr result) {
	if (selected) return 1;
	fail(result, "Open a window first");
	return 0;
}

/* resize_window(width, height): the drawing area. The system may limit it: see get_width. */
METHOD(resize_window) {
	FZInt w = as_int(args[0]), h = as_int(args[1]);
	if (!need_window(result)) return;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		fail(result, "Window dimensions must be from 1 to 16384");
		return;
	}
	set_bool(result, rd_sys_resize(selected, (int)w, (int)h));
}

/* move_window(x, y): the drawing area's top-left corner, on the screen. */
METHOD(move_window) {
	if (!need_window(result)) return;
	set_bool(result, rd_sys_move(selected, (int)as_int(args[0]), (int)as_int(args[1])));
}

static void return_ints(FZVariantPtr result, const int *values, int count) {
	FZVariantPtr value = new_variant();
	int i;
	for (i = 0; i < count; ++i) {
		set_int(value, values[i]);
		array_append(result, value);
	}
	destroy_variant(value);
}

/* get_window_position(): [x, y], as move_window takes them. */
METHOD(get_window_position) {
	int at[2];
	set_array(result);
	if (!selected) return;
	rd_sys_position(selected);
	at[0] = selected->x;
	at[1] = selected->y;
	return_ints(result, at, 2);
}

/* center_window(over = 0): over another window or, with 0, on its screen; kept on the screen. */
METHOD(center_window) {
	FZInt over = as_int(args[0]);
	Win *other = over ? win_by_id(over) : NULL;
	if (!need_window(result)) return;
	if (over && !other) fail(result, "There is no such window");
	else if (!rd_sys_center(selected, other)) fail(result, "Cannot find the window's screen");
	else set_bool(result, 1);
}

/* get_screen_rect(x, y): [x, y, width, height] of the screen nearest to a point, without the
 * taskbar, or the menu bar and Dock. */
METHOD(get_screen_rect) {
	int rect[4];
	set_array(result);
	if (rd_sys_screen_rect((int)as_int(args[0]), (int)as_int(args[1]), rect)) return_ints(result, rect, 4);
}

/* shape_window(rgb): cuts the pixels of that color, in the frame drawn so far, out of the window:
 * for the corners of a rounded menu. Drawing without such pixels makes it whole again. */
METHOD(shape_window) {
	unsigned char *rgb, key[3];
	FZInt color = as_int(args[0]);
	int w = width * pixel_scale, h = height * pixel_scale;
	if (!need_window(result)) return;
	key[0] = (unsigned char)(color >> 16);
	key[1] = (unsigned char)(color >> 8);
	key[2] = (unsigned char)color;
	rgb = (unsigned char *)malloc((size_t)w * h * 3);
	if (!rgb || !backend->read_pixels(0, 0, w, h, rgb)) fail(result, "Cannot read the pixels");
	else if (!rd_sys_shape(selected, rgb, w, h, key)) fail(result, "Cannot shape the window");
	else set_bool(result, 1);
	free(rgb);
}

/* show_window(shown): showing a window also brings it to the front. */
METHOD(show_window) {
	if (!need_window(result)) return;
	if (as_bool(args[0])) rd_sys_show(selected);
	else rd_sys_hide(selected);
	set_bool(result, 1);
}

/* enable_window(enabled): a disabled window gets no mouse or keyboard input, as under a dialog. */
METHOD(enable_window) {
	if (!need_window(result)) return;
	rd_sys_enable(selected, as_bool(args[0]) ? 1 : 0);
	set_bool(result, 1);
}

METHOD(is_open) {
	set_bool(result, backend != NULL);
}

METHOD(set_title) {
	int length;
	char *title;
	if (!selected) {
		fail(result, "Open a window before setting its title");
		return;
	}
	title = copy_string(args[0], &length);
	if (!title) fail(result, "Cannot allocate the window title");
	else set_bool(result, rd_sys_set_title(selected, title));
	free(title);
}

METHOD(get_backend) {
	set_string(result, backend ? backend->name : "", -1);
}

METHOD(get_backends) {
	FZVariantPtr name = new_variant();
	int i;
	set_array(result);
	for (i = 0; i < BACKEND_COUNT; ++i) {
		set_string(name, all_backends[i]->name, -1);
		array_append(result, name);
	}
	destroy_variant(name);
}

static void field(FZVariantPtr dict, FZVariantPtr key, FZVariantPtr value, const char *name) {
	set_string(key, name, -1);
	dictionary_set(dict, key, value);
}

static void int_field(FZVariantPtr dict, FZVariantPtr key, FZVariantPtr value, const char *name, int n) {
	set_int(value, n);
	field(dict, key, value, name);
}

static void string_field(FZVariantPtr dict, FZVariantPtr key, FZVariantPtr value, const char *name, const char *s) {
	set_string(value, s, -1);
	field(dict, key, value, name);
}

METHOD(get_info) {
	FZVariantPtr key, value;
	if (!backend) return;
	set_dictionary(result);
	key = new_variant();
	value = new_variant();
	string_field(result, key, value, "backend", backend->name);
	string_field(result, key, value, "vendor", info.vendor);
	string_field(result, key, value, "renderer", info.renderer);
	string_field(result, key, value, "version", info.version);
	int_field(result, key, value, "max_texture_size", info.max_texture_size);
	set_bool(value, info.npot);
	field(result, key, value, "npot");
	destroy_variant(key);
	destroy_variant(value);
}

METHOD(get_width) {
	set_int(result, backend ? width : 0);
}

METHOD(get_height) {
	set_int(result, backend ? height : 0);
}

METHOD(poll_event) {
	Event e;
	FZVariantPtr key, value;
	char name[16];
	if (!selected) return;
	rd_sys_pump();
	do {
		if (!queue_count) return;
		e = queue[queue_head];
		queue_head = (queue_head + 1) % QUEUE_SIZE;
		--queue_count;
	} while (!win_by_id(e.window)); /* closed since */
	set_dictionary(result);
	key = new_variant();
	value = new_variant();
	string_field(result, key, value, "type", event_names[e.type]);
	int_field(result, key, value, "window", e.window);
	switch (e.type) {
		case EV_KEY_DOWN:
		case EV_KEY_UP:
			key_name(e.vk, name);
			string_field(result, key, value, "key", name);
			int_field(result, key, value, "sym", e.vk);
			int_field(result, key, value, "mod", e.mods);
			set_bool(value, e.repeat);
			field(result, key, value, "repeat");
			break;
		case EV_TEXT:
			string_field(result, key, value, "text", e.text);
			break;
		case EV_MOTION:
			int_field(result, key, value, "x", e.x);
			int_field(result, key, value, "y", e.y);
			int_field(result, key, value, "dx", e.dx);
			int_field(result, key, value, "dy", e.dy);
			break;
		case EV_BUTTON_DOWN:
		case EV_BUTTON_UP:
			int_field(result, key, value, "button", e.button);
			int_field(result, key, value, "mod", e.mods);
			int_field(result, key, value, "x", e.x);
			int_field(result, key, value, "y", e.y);
			break;
		case EV_WHEEL:
			int_field(result, key, value, "x", e.x);
			int_field(result, key, value, "y", e.y);
			int_field(result, key, value, "dy", e.dy);
			int_field(result, key, value, "mod", e.mods);
			break;
		case EV_RESIZE:
			int_field(result, key, value, "width", e.x);
			int_field(result, key, value, "height", e.y);
			break;
	}
	destroy_variant(key);
	destroy_variant(value);
}

/* wait_events(milliseconds): returns as soon as there is an event to poll, or after the time. */
METHOD(wait_events) {
	FZInt ms = as_int(args[0]);
	if (ms < 0 || ms > INT_MAX) ms = 0;
	if (!queue_count) rd_sys_wait((int)ms);
}

/* set_cursor(shape): the mouse pointer over the selected window, numbered as Godot's CursorShape. */
METHOD(set_cursor) {
	FZInt shape = as_int(args[0]);
	if (shape < 0 || shape >= RD_CURSOR_COUNT) {
		fail(result, "Unknown cursor shape");
		return;
	}
	rd_sys_set_cursor(selected, (int)shape);
	set_bool(result, 1);
}

METHOD(set_clipboard) {
	int length;
	char *text = copy_string(args[0], &length);
	if (text && rd_sys_set_clipboard(selected, text)) set_bool(result, 1);
	else fail(result, "Cannot write to the clipboard");
	free(text);
}

METHOD(get_clipboard) {
	char *text = rd_sys_get_clipboard(selected);
	set_string(result, text ? text : "", -1);
	free(text);
}

/* Whether the system is set to dark apps (Windows 10 and macOS 10.14, and later). */
METHOD(is_dark_mode) {
	set_bool(result, rd_sys_is_dark());
}

/* Whether the app is shown inside another program, such as a web browser: see rd_sys_embedded. */
METHOD(is_embedded) {
	set_bool(result, rd_sys_embedded());
}

METHOD(present) {
	if (backend && rd_sys_embedded()) rd_sys_show_frame(selected, backend->read_pixels);
	if (!backend) fail(result, "Open a window before presenting");
	else if (!backend->present()) fail(result, "Presenting the frame failed");
	else set_bool(result, 1);
}

/* Reads a rectangle of the frame, in the window's units: one pixel for each. */
static int read_rect(int x, int y, int w, int h, unsigned char *rgb) {
	int k = pixel_scale, i, j, ok;
	unsigned char *all;
	if (k == 1) return backend->read_pixels(x, y, w, h, rgb);
	all = (unsigned char *)malloc((size_t)w * k * h * k * 3);
	ok = all && backend->read_pixels(x * k, y * k, w * k, h * k, all);
	for (j = 0; ok && j < h; ++j) {
		const unsigned char *row = all + (size_t)j * k * w * k * 3;
		for (i = 0; i < w; ++i, rgb += 3) memcpy(rgb, row + i * k * 3, 3);
	}
	free(all);
	return ok;
}

METHOD(get_pixel) {
	FZInt x = as_int(args[0]), y = as_int(args[1]);
	set_int(result, -1);
	if (!backend) set_error("Open a window before reading pixels");
	else if (x >= 0 && y >= 0 && x < width && y < height) {
		unsigned char p[3];
		if (read_rect((int)x, (int)y, 1, 1, p)) set_int(result, (p[0] << 16) | (p[1] << 8) | p[2]);
	}
}

METHOD(read_pixels) {
	FZInt x = as_int(args[0]), y = as_int(args[1]), w = as_int(args[2]), h = as_int(args[3]);
	unsigned char *rgb;
	set_string(result, "", 0);
	if (!backend) {
		set_error("Open a window before reading pixels");
		return;
	}
	if (x < 0 || y < 0 || w <= 0 || h <= 0 || x >= width || y >= height || w > width - x || h > height - y) {
		set_error("The rectangle to read must be inside the window");
		return;
	}
	rgb = (unsigned char *)malloc((size_t)w * (size_t)h * 3);
	if (rgb && read_rect((int)x, (int)y, (int)w, (int)h, rgb)) set_string(result, (const char *)rgb, (int)(w * h * 3));
	else set_error("Cannot read the pixels");
	free(rgb);
}

METHOD(get_ticks) {
	set_int(result, (FZInt)rd_sys_ticks());
}

METHOD(delay) {
	FZInt ms = as_int(args[0]);
	if (ms < 0 || ms > INT_MAX) {
		fail(result, "Delay must be between 0 and 2147483647 milliseconds");
		return;
	}
	rd_sys_sleep((int)ms);
	set_bool(result, 1);
}

METHOD(get_error) {
	set_string(result, last_error, -1);
}

/* ------------------------------------------------------------------ state */

static int need_device(FZVariantPtr result) {
	if (backend) return 1;
	fail(result, "Open a window before drawing");
	return 0;
}

static int rgb_arg(FZConstVariantPtr arg, FZInt *rgb, FZVariantPtr result) {
	*rgb = as_int(arg);
	if (*rgb < 0 || *rgb > 0xffffff) {
		fail(result, "Color must be an RGB integer from 0 to 0xffffff");
		return 0;
	}
	return 1;
}

static int alpha_arg(FZConstVariantPtr arg, float *alpha, FZVariantPtr result) {
	FZFloat a = as_float(arg);
	if (!(a >= 0 && a <= 1)) {
		fail(result, "Alpha must be between 0 and 1");
		return 0;
	}
	*alpha = (float)a;
	return 1;
}

/* begin_2d(): pixel coordinates from the top-left corner, no depth test, no lighting. */
METHOD(begin_2d) {
	if (!need_device(result)) return;
	setup_2d();
	set_bool(result, 1);
}

/* begin_3d(fov = 60, near = 0.1, far = 1000): a perspective camera, set with look_at. */
METHOD(begin_3d) {
	FZFloat fov = as_float(args[0]), n = as_float(args[1]), f = as_float(args[2]);
	if (!need_device(result)) return;
	if (!(fov > 0 && fov < 180) || !(n > 0) || !(f > n)) {
		fail(result, "begin_3d needs 0 < fov < 180 and 0 < near < far");
		return;
	}
	mode_3d = 1;
	m_perspective(projection, (float)fov, (float)width / (float)height, (float)n, (float)f);
	depth_test = depth_write = 1;
	reset_transform();
	set_bool(result, 1);
}

/* begin_3d_ortho(height, near = 0.1, far = 1000): the same without perspective. `height` is how much
 * of the scene the window shows from top to bottom. */
METHOD(begin_3d_ortho) {
	FZFloat h = as_float(args[0]), n = as_float(args[1]), f = as_float(args[2]);
	float half_w, half_h = (float)h / 2;
	if (!need_device(result)) return;
	if (!(h > 0) || !(f > n)) {
		fail(result, "begin_3d_ortho needs a positive height and near < far");
		return;
	}
	half_w = half_h * (float)width / (float)height;
	mode_3d = 1;
	m_ortho(projection, -half_w, half_w, -half_h, half_h, (float)n, (float)f);
	depth_test = depth_write = 1;
	reset_transform();
	set_bool(result, 1);
}

/* look_at(eye_x, eye_y, eye_z, target_x, target_y, target_z, up_x = 0, up_y = 1, up_z = 0) */
METHOD(look_at) {
	float eye[3], target[3], up[3];
	int i;
	for (i = 0; i < 3; ++i) {
		eye[i] = (float)as_float(args[i]);
		target[i] = (float)as_float(args[3 + i]);
		up[i] = (float)as_float(args[6 + i]);
	}
	if (!m_look_at(view, eye, target, up)) fail(result, "look_at needs distinct eye and target, and an up vector off the line of sight");
	else set_bool(result, 1);
}

/* set_light(dx, dy, dz, rgb = 0xffffff): a directional light, shining along (dx, dy, dz). */
METHOD(set_light) {
	float d[3];
	FZInt rgb;
	int i;
	if (!rgb_arg(args[3], &rgb, result)) return;
	for (i = 0; i < 3; ++i) d[i] = (float)as_float(args[i]);
	if (!normalize3(d)) {
		fail(result, "The light direction cannot be zero");
		return;
	}
	memcpy(light_dir, d, sizeof(d));
	color_floats(light_color, rgb);
	set_bool(result, 1);
}

METHOD(set_ambient) {
	FZInt rgb;
	if (!rgb_arg(args[0], &rgb, result)) return;
	color_floats(ambient, rgb);
	set_bool(result, 1);
}

METHOD(set_lighting) {
	lighting = as_bool(args[0]) ? 1 : 0;
}

METHOD(set_blend_mode) {
	FZInt mode = as_int(args[0]);
	if (mode < RD_BLEND_NONE || mode > RD_BLEND_MULTIPLY) fail(result, "Unknown blend mode");
	else {
		blend = (int)mode;
		set_bool(result, 1);
	}
}

METHOD(set_cull_mode) {
	FZInt mode = as_int(args[0]);
	if (mode < RD_CULL_NONE || mode > RD_CULL_FRONT) fail(result, "Unknown cull mode");
	else {
		cull = (int)mode;
		set_bool(result, 1);
	}
}

/* set_depth_test(test, write = test) */
METHOD(set_depth_test) {
	depth_test = as_bool(args[0]) ? 1 : 0;
	depth_write = argc > 1 && get_type(args[1]) != FZ_VARIANT_TYPE_NIL ? (as_bool(args[1]) ? 1 : 0) : depth_test;
}

METHOD(push_transform) {
	if (top + 1 >= STACK_DEPTH) fail(result, "The transform stack is full (32 levels)");
	else {
		memcpy(stack[top + 1], stack[top], sizeof(stack[0]));
		++top;
		set_bool(result, 1);
	}
}

METHOD(pop_transform) {
	if (top == 0) fail(result, "pop_transform without push_transform");
	else {
		--top;
		set_bool(result, 1);
	}
}

METHOD(identity) {
	m_identity(stack[top]);
}

METHOD(translate) {
	m_translate(stack[top], (float)as_float(args[0]), (float)as_float(args[1]), (float)as_float(args[2]));
}

/* rotate(degrees, x = 0, y = 0, z = 1): about an axis; the default turns 2D drawing. */
METHOD(rotate) {
	m_rotate(stack[top], (float)as_float(args[0]), (float)as_float(args[1]), (float)as_float(args[2]),
			(float)as_float(args[3]));
}

METHOD(scale) {
	m_scale(stack[top], (float)as_float(args[0]), (float)as_float(args[1]), (float)as_float(args[2]));
}

/* multiply_transform(xx, xy, xz, yx, yy, yz, zx, zy, zz, x, y, z): where the X, Y and Z axes go, and
 * the origin. */
METHOD(multiply_transform) {
	float t[16];
	int i;
	m_identity(t);
	for (i = 0; i < 12; ++i) t[i / 3 * 4 + i % 3] = (float)as_float(args[i]);
	m_multiply(stack[top], stack[top], t);
}

/* ------------------------------------------------------------------ drawing */

static RdColor vertex_color(FZInt rgb, float alpha) {
	return ((RdColor)(alpha * 255 + 0.5f) << 24) | (RdColor)rgb;
}

static void set_vertex(RdVertex *v, float x, float y, float z, RdColor color, float u, float tv) {
	v->x = x;
	v->y = y;
	v->z = z;
	v->nx = 0;
	v->ny = 0;
	v->nz = 1;
	v->color = color;
	v->u = u;
	v->v = tv;
}

/* A line is one pixel wide in every API, which is a hair on a Retina display. There, lines are drawn
 * as rectangles one unit wide on the screen, made in the space of the vertices. */
#define LINES_AT_ONCE 256

static void draw_wide_lines(const RdState *line_state, const RdVertex *v, int count, const unsigned short *indices,
		int index_count) {
	static const int corners[6] = {0, 1, 2, 2, 1, 3};
	RdVertex quads[LINES_AT_ONCE * 6];
	RdState s = *line_state;
	float mv[16], inv[9], half_x, half_y, near_z;
	int total = (indices && index_count ? index_count : count) / 2, n = 0, i, k, c;
	if (width <= 0 || height <= 0) return;
	m_multiply(mv, s.view, s.model);
	m_normal(inv, mv); /* the inverse's transpose: rows and columns are swapped below */
	half_x = 1 / ((float)width * s.projection[0]);
	half_y = 1 / ((float)height * s.projection[5]);
	/* Just in front of the eye, where a perspective line's direction can still be told. */
	near_z = s.projection[11] != 0 ? s.projection[14] / (s.projection[10] - 1) : 0;
	s.cull = RD_CULL_NONE;
	for (i = 0; i < total; ++i) {
		const RdVertex *ends[2];
		float p[2][3], q[2][3], w[2], dx, dy, length;
		RdVertex out[4];
		for (k = 0; k < 2; ++k) {
			ends[k] = &v[indices && index_count ? indices[i * 2 + k] : i * 2 + k];
			for (c = 0; c < 3; ++c) {
				p[k][c] = q[k][c] = mv[c] * ends[k]->x + mv[4 + c] * ends[k]->y + mv[8 + c] * ends[k]->z + mv[12 + c];
			}
			w[k] = s.projection[11] != 0 ? -p[k][2] : 1;
		}
		if (s.projection[11] != 0) {
			if (p[0][2] > -near_z && p[1][2] > -near_z) continue;
			for (k = 0; k < 2; ++k) {
				if (p[k][2] > -near_z) {
					float t = (-near_z - p[k][2]) / (p[1 - k][2] - p[k][2]);
					for (c = 0; c < 3; ++c) q[k][c] = p[k][c] + (p[1 - k][c] - p[k][c]) * t;
				}
			}
			for (k = 0; k < 2; ++k) {
				q[k][0] /= -q[k][2];
				q[k][1] /= -q[k][2];
			}
		}
		dx = (q[1][0] - q[0][0]) / half_x;
		dy = (q[1][1] - q[0][1]) / half_y;
		length = (float)sqrt(dx * dx + dy * dy);
		if (length < 1e-6f) continue;
		for (k = 0; k < 4; ++k) {
			float side = k & 1 ? 1.0f : -1.0f, ox, oy;
			ox = -dy / length * side * half_x * w[k >> 1];
			oy = dx / length * side * half_y * w[k >> 1];
			out[k] = *ends[k >> 1];
			out[k].x += inv[0] * ox + inv[1] * oy;
			out[k].y += inv[3] * ox + inv[4] * oy;
			out[k].z += inv[6] * ox + inv[7] * oy;
		}
		for (k = 0; k < 6; ++k) quads[n++] = out[corners[k]];
		if (n == LINES_AT_ONCE * 6) {
			backend->draw(&s, RD_TRIANGLES, NULL, quads, n, NULL, 0);
			n = 0;
		}
	}
	if (n) backend->draw(&s, RD_TRIANGLES, NULL, quads, n, NULL, 0);
}

static void draw_vertices(int primitive, const RdVertex *v, int count, const unsigned short *indices, int index_count,
		Texture *texture, FZVariantPtr result) {
	RdState s;
	make_state(&s, 1, 1, 1, 1);
	s.lighting = 0;
	if (texture) {
		s.texture = texture_handle(texture);
		if (!s.texture) {
			set_bool(result, 0);
			return;
		}
	}
	if (primitive == RD_LINES && pixel_scale > 1) draw_wide_lines(&s, v, count, indices, index_count);
	else backend->draw(&s, primitive, NULL, v, count, indices, index_count);
	set_bool(result, 1);
}

/* clear(rgb = 0): the color and depth buffers. */
METHOD(clear) {
	FZInt rgb;
	float rgba[4];
	if (!need_device(result) || !rgb_arg(args[0], &rgb, result)) return;
	color_floats(rgba, rgb);
	rgba[3] = 1;
	backend->clear(rgba, 1, 1);
	set_bool(result, 1);
}

METHOD(clear_depth) {
	float rgba[4] = {0, 0, 0, 0};
	if (!need_device(result)) return;
	backend->clear(rgba, 0, 1);
	set_bool(result, 1);
}

static const unsigned short quad_indices[6] = {0, 1, 2, 0, 2, 3};

/* fill_rect(x, y, width, height, rgb, alpha = 1) */
METHOD(fill_rect) {
	float x = (float)as_float(args[0]), y = (float)as_float(args[1]);
	float w = (float)as_float(args[2]), h = (float)as_float(args[3]), alpha;
	FZInt rgb;
	RdVertex v[4];
	RdColor c;
	if (!need_device(result) || !rgb_arg(args[4], &rgb, result) || !alpha_arg(args[5], &alpha, result)) return;
	c = vertex_color(rgb, alpha);
	set_vertex(&v[0], x, y, 0, c, 0, 0);
	set_vertex(&v[1], x, y + h, 0, c, 0, 1);
	set_vertex(&v[2], x + w, y + h, 0, c, 1, 1);
	set_vertex(&v[3], x + w, y, 0, c, 1, 0);
	draw_vertices(RD_TRIANGLES, v, 4, quad_indices, 6, NULL, result);
}

/* fill_triangle(x1, y1, x2, y2, x3, y3, rgb, alpha = 1) */
METHOD(fill_triangle) {
	RdVertex v[3];
	FZInt rgb;
	float alpha;
	RdColor c;
	int i;
	if (!need_device(result) || !rgb_arg(args[6], &rgb, result) || !alpha_arg(args[7], &alpha, result)) return;
	c = vertex_color(rgb, alpha);
	for (i = 0; i < 3; ++i) set_vertex(&v[i], (float)as_float(args[i * 2]), (float)as_float(args[i * 2 + 1]), 0, c, 0, 0);
	draw_vertices(RD_TRIANGLES, v, 3, NULL, 0, NULL, result);
}

/* draw_line(x1, y1, x2, y2, rgb, alpha = 1) */
METHOD(draw_line) {
	RdVertex v[2];
	FZInt rgb;
	float alpha;
	RdColor c;
	if (!need_device(result) || !rgb_arg(args[4], &rgb, result) || !alpha_arg(args[5], &alpha, result)) return;
	c = vertex_color(rgb, alpha);
	set_vertex(&v[0], (float)as_float(args[0]), (float)as_float(args[1]), 0, c, 0, 0);
	set_vertex(&v[1], (float)as_float(args[2]), (float)as_float(args[3]), 0, c, 0, 0);
	draw_vertices(RD_LINES, v, 2, NULL, 0, NULL, result);
}

/* draw_line_3d(x1, y1, z1, x2, y2, z2, rgb, alpha = 1) */
METHOD(draw_line_3d) {
	RdVertex v[2];
	FZInt rgb;
	float alpha;
	RdColor c;
	if (!need_device(result) || !rgb_arg(args[6], &rgb, result) || !alpha_arg(args[7], &alpha, result)) return;
	c = vertex_color(rgb, alpha);
	set_vertex(&v[0], (float)as_float(args[0]), (float)as_float(args[1]), (float)as_float(args[2]), c, 0, 0);
	set_vertex(&v[1], (float)as_float(args[3]), (float)as_float(args[4]), (float)as_float(args[5]), c, 0, 0);
	draw_vertices(RD_LINES, v, 2, NULL, 0, NULL, result);
}

static void draw_textured_quad(Texture *t, float sx, float sy, float sw, float sh, float x, float y, float w, float h,
		FZConstVariantPtr rgb_value, FZConstVariantPtr alpha_value, FZVariantPtr result) {
	RdVertex v[4];
	FZInt rgb;
	float alpha, u0, v0, u1, v1;
	RdColor c;
	if (!rgb_arg(rgb_value, &rgb, result) || !alpha_arg(alpha_value, &alpha, result)) return;
	c = vertex_color(rgb, alpha);
	u0 = sx / t->width;
	v0 = sy / t->height;
	u1 = (sx + sw) / t->width;
	v1 = (sy + sh) / t->height;
	set_vertex(&v[0], x, y, 0, c, u0, v0);
	set_vertex(&v[1], x, y + h, 0, c, u0, v1);
	set_vertex(&v[2], x + w, y + h, 0, c, u1, v1);
	set_vertex(&v[3], x + w, y, 0, c, u1, v0);
	draw_vertices(RD_TRIANGLES, v, 4, quad_indices, 6, t, result);
}

/* draw_texture(texture, x, y, width = -1, height = -1, rgb = 0xffffff, alpha = 1);
 * a negative size is the texture's own. */
METHOD(draw_texture) {
	Texture *t;
	float w = (float)as_float(args[3]), h = (float)as_float(args[4]);
	if (!need_device(result)) return;
	t = texture_arg(args[0]);
	if (!t) {
		fail(result, "Expected a RendererTexture");
		return;
	}
	if (w < 0) w = (float)t->width;
	if (h < 0) h = (float)t->height;
	draw_textured_quad(t, 0, 0, (float)t->width, (float)t->height, (float)as_float(args[1]), (float)as_float(args[2]),
			w, h, args[5], args[6], result);
}

/* draw_texture_region(texture, sx, sy, sw, sh, x, y, width, height, rgb = 0xffffff, alpha = 1) */
METHOD(draw_texture_region) {
	Texture *t;
	if (!need_device(result)) return;
	t = texture_arg(args[0]);
	if (!t) {
		fail(result, "Expected a RendererTexture");
		return;
	}
	draw_textured_quad(t, (float)as_float(args[1]), (float)as_float(args[2]), (float)as_float(args[3]),
			(float)as_float(args[4]), (float)as_float(args[5]), (float)as_float(args[6]), (float)as_float(args[7]),
			(float)as_float(args[8]), args[9], args[10], result);
}

/* draw_mesh(mesh, texture = nil, rgb = 0xffffff, alpha = 1); texture may be false too */
METHOD(draw_mesh) {
	Mesh *m;
	Texture *t = NULL;
	RdState s;
	RdHandle handle;
	FZInt rgb;
	float alpha, tint[3];
	if (!need_device(result)) return;
	m = mesh_arg(args[0]);
	if (!m) {
		fail(result, "Expected a RendererMesh");
		return;
	}
	/* nil or false: untextured */
	if (get_type(args[1]) != FZ_VARIANT_TYPE_NIL && (get_type(args[1]) != FZ_VARIANT_TYPE_BOOL || as_bool(args[1]))) {
		t = texture_arg(args[1]);
		if (!t) {
			fail(result, "Expected a RendererTexture, or nil or false");
			return;
		}
	}
	if (!rgb_arg(args[2], &rgb, result) || !alpha_arg(args[3], &alpha, result)) return;
	color_floats(tint, rgb);
	make_state(&s, tint[0], tint[1], tint[2], alpha);
	if (t) {
		s.texture = texture_handle(t);
		if (!s.texture) {
			set_bool(result, 0);
			return;
		}
	}
	if (m->primitive == RD_LINES && pixel_scale > 1) {
		draw_wide_lines(&s, m->vertices, m->vertex_count, m->indices, m->index_count);
		set_bool(result, 1);
		return;
	}
	handle = mesh_handle(m);
	if (!handle) {
		set_bool(result, 0);
		return;
	}
	backend->draw(&s, m->primitive, handle, NULL, 0, NULL, 0);
	set_bool(result, 1);
}

/* ------------------------------------------------------------------ text */

typedef struct {
	unsigned codepoint;
	int used;
	short x, y; /* in the atlas */
	short width, height, left, top; /* in pixels */
	short advance; /* in the window's units */
	unsigned atlas_serial; /* the atlas filling the bitmap is in */
} Glyph;

/* A font at one size, with the glyphs used so far in an atlas texture (white, with coverage
 * as alpha). A full atlas grows, up to ATLAS_MAX, and then starts over. */
typedef struct {
	RdFont *font;
	int ascent, descent;
	int scale; /* of the window the glyphs in the atlas are for */
	Texture *atlas;
	unsigned serial;
	int pen_x, pen_y, row_height;
	Glyph *glyphs; /* open addressing */
	int capacity, count;
} Font;

#define ATLAS_START 256
#define ATLAS_MAX 2048

static FZClassInstancePtr create_font_instance(void *userdata, FZObjectPtr object) {
	return calloc(1, sizeof(Font));
}

static void free_font_instance(void *userdata, FZClassInstancePtr instance) {
	Font *f = (Font *)instance;
	if (!f) return;
	free_texture_instance(NULL, f->atlas);
	rd_font_close(f->font);
	free(f->glyphs);
	free(f);
}

static Font *font_arg(FZConstVariantPtr arg) {
	FZObjectPtr object = as_object(arg);
	Font *f = object && is_class(object, "RendererFont") ? (Font *)extension_instance(object) : NULL;
	return f && f->font ? f : NULL;
}

static int atlas_reset(Font *f, int size) {
	unsigned char *pixels = (unsigned char *)malloc((size_t)size * size * 4);
	int i;
	if (!pixels) return 0;
	for (i = 0; i < size * size; ++i) {
		pixels[i * 4] = pixels[i * 4 + 1] = pixels[i * 4 + 2] = 255;
		pixels[i * 4 + 3] = 0;
	}
	if (!f->atlas) f->atlas = (Texture *)create_texture_instance(NULL, NULL);
	if (!f->atlas) {
		free(pixels);
		return 0;
	}
	drop_texture_handle(f->atlas);
	free(f->atlas->rgba);
	f->atlas->rgba = pixels;
	f->atlas->width = f->atlas->height = size;
	f->pen_x = f->pen_y = 1;
	f->row_height = 0;
	++f->serial;
	return 1;
}

static Glyph *glyph_slot(Font *f, unsigned codepoint) {
	unsigned i = codepoint * 2654435761u;
	for (i &= (unsigned)f->capacity - 1;; i = (i + 1) & ((unsigned)f->capacity - 1)) {
		if (!f->glyphs[i].used || f->glyphs[i].codepoint == codepoint) return &f->glyphs[i];
	}
}

static int grow_glyphs(Font *f) {
	Glyph *old = f->glyphs;
	int old_capacity = f->capacity, i;
	f->capacity = old_capacity ? old_capacity * 2 : 256;
	f->glyphs = (Glyph *)calloc((size_t)f->capacity, sizeof(Glyph));
	if (!f->glyphs) {
		f->glyphs = old;
		f->capacity = old_capacity;
		return 0;
	}
	for (i = 0; i < old_capacity; ++i) {
		if (old[i].used) *glyph_slot(f, old[i].codepoint) = old[i];
	}
	free(old);
	return 1;
}

/* The glyph's metrics, and with need_bitmap its place in the atlas. Sets *full, and returns
 * NULL, when the atlas has no room left. */
static Glyph *get_glyph(Font *f, unsigned codepoint, int need_bitmap, int *full) {
	Glyph *g;
	RdGlyph r;
	int x, y;
	if ((f->count + 1) * 4 > f->capacity * 3 && !grow_glyphs(f)) return NULL;
	g = glyph_slot(f, codepoint);
	if (g->used && (!need_bitmap || !g->width || g->atlas_serial == f->serial)) return g;
	if (!rd_font_glyph(f->font, codepoint, f->scale, &r)) return NULL;
	if (!g->used) {
		g->used = 1;
		g->codepoint = codepoint;
		++f->count;
	}
	g->width = (short)r.width;
	g->height = (short)r.height;
	g->left = (short)r.left;
	g->top = (short)r.top;
	g->advance = (short)r.advance;
	g->atlas_serial = 0;
	if (need_bitmap && r.alpha) {
		int size = f->atlas->width;
		if (f->pen_x + r.width + 1 > size) {
			f->pen_x = 1;
			f->pen_y += f->row_height + 1;
			f->row_height = 0;
		}
		if (f->pen_y + r.height + 1 > size || r.width + 2 > size) {
			free(r.alpha);
			*full = 1;
			return NULL;
		}
		for (y = 0; y < r.height; ++y) {
			unsigned char *out = f->atlas->rgba + ((size_t)(f->pen_y + y) * size + f->pen_x) * 4 + 3;
			for (x = 0; x < r.width; ++x, out += 4) *out = r.alpha[y * r.width + x];
		}
		g->x = (short)f->pen_x;
		g->y = (short)f->pen_y;
		g->atlas_serial = f->serial;
		f->pen_x += r.width + 1;
		if (r.height > f->row_height) f->row_height = r.height;
		drop_texture_handle(f->atlas); /* uploaded again when next drawn */
	}
	free(r.alpha);
	return g;
}

/* The next code point of UTF-8 text; bytes that are not UTF-8 give U+FFFD. */
static unsigned next_codepoint(const char **text, const char *end) {
	const unsigned char *p = (const unsigned char *)*text;
	unsigned c = *p++;
	int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
	if (more < 0 || more > end - (const char *)p) {
		*text = (const char *)p;
		return 0xFFFD;
	}
	if (more) c &= 0x3F >> more;
	while (more--) {
		if ((*p & 0xC0) != 0x80) {
			c = 0xFFFD;
			break;
		}
		c = c << 6 | (*p++ & 0x3F);
	}
	*text = (const char *)p;
	return c;
}

/* load_font(font, size, weight = 0, italic = false): an installed family's name, or the bytes
 * of a .ttf or .otf file. A weight of 0 is the font's own. */
METHOD(load_font) {
	FZInt size = as_int(args[1]), weight = as_int(args[2]);
	int length, is_file;
	char *source;
	char message[256];
	FZObjectPtr object;
	Font *f;
	RdFont *font;
	if (size < 1 || size > 512) {
		set_error("Font sizes must be from 1 to 512");
		return;
	}
	source = copy_string(args[0], &length);
	if (!source) {
		set_error("Cannot allocate the font");
		return;
	}
	is_file = length > 12 && (!memcmp(source, "\0\1\0\0", 4) || !memcmp(source, "OTTO", 4) || !memcmp(source, "true", 4));
	message[0] = 0;
	font = rd_font_open(is_file ? NULL : source, is_file ? (unsigned char *)source : NULL, length, (int)size, (int)weight,
			as_bool(args[3]) ? 1 : 0, message);
	free(source);
	if (!font) {
		set_error("%s", message[0] ? message : "Cannot load the font");
		return;
	}
	object = instantiate("RendererFont");
	set_object(result, object);
	f = object ? (Font *)extension_instance(object) : NULL;
	if (!f || !grow_glyphs(f) || !atlas_reset(f, ATLAS_START)) {
		if (f) f->font = font;
		else rd_font_close(font);
		set_nil(result);
		set_error("Cannot allocate a RendererFont");
		return;
	}
	f->font = font;
	f->scale = pixel_scale;
	rd_font_metrics(font, &f->ascent, &f->descent);
}

METHOD(font_ascent) {
	Font *f = font_arg(args[0]);
	set_int(result, f ? f->ascent : -1);
}

METHOD(font_descent) {
	Font *f = font_arg(args[0]);
	set_int(result, f ? f->descent : -1);
}

/* char_advance(font, codepoint): how far the pen moves for one character. */
METHOD(char_advance) {
	Font *f = font_arg(args[0]);
	int full = 0;
	Glyph *g = f ? get_glyph(f, (unsigned)as_int(args[1]), 0, &full) : NULL;
	set_int(result, g ? g->advance : -1);
}

METHOD(text_width) {
	Font *f = font_arg(args[0]);
	int length, full = 0;
	FZInt width_ = 0;
	char *text;
	const char *p, *end;
	set_int(result, -1);
	if (!f) {
		set_error("Expected a RendererFont");
		return;
	}
	text = copy_string(args[1], &length);
	if (!text) return;
	for (p = text, end = text + length; p < end;) {
		Glyph *g = get_glyph(f, next_codepoint(&p, end), 0, &full);
		if (g) width_ += g->advance;
	}
	free(text);
	set_int(result, width_);
}

static RdVertex *text_vertices;
static unsigned short *text_indices;
static int text_capacity; /* in glyphs */

/* draw_text(font, text, x, y, rgb = 0xffffff, alpha = 1, clip_x = 0, clip_y = 0, clip_width = -1,
 * clip_height = -1): one line, with y at the baseline. A negative clip size is no clipping. */
METHOD(draw_text) {
	Font *f;
	FZInt rgb;
	float alpha, left, top_, right, bottom, pen, base;
	RdColor c;
	char *text;
	const char *p, *end;
	int length, quads = 0, full, attempt;
	if (!need_device(result) || !rgb_arg(args[4], &rgb, result) || !alpha_arg(args[5], &alpha, result)) return;
	f = font_arg(args[0]);
	if (!f) {
		fail(result, "Expected a RendererFont");
		return;
	}
	text = copy_string(args[1], &length);
	if (!text) {
		fail(result, "Cannot allocate the text");
		return;
	}
	if (length > 65536 / 4) length = 65536 / 4; /* 16-bit indices */
	if (length > text_capacity) {
		RdVertex *v = (RdVertex *)realloc(text_vertices, sizeof(RdVertex) * 4 * length);
		unsigned short *n = (unsigned short *)realloc(text_indices, sizeof(unsigned short) * 6 * length);
		if (v) text_vertices = v;
		if (n) text_indices = n;
		if (!v || !n) {
			free(text);
			fail(result, "Cannot allocate the text");
			return;
		}
		text_capacity = length;
	}
	end = text + length;
	if (f->scale != pixel_scale && atlas_reset(f, f->atlas->width)) f->scale = pixel_scale;
	/* Put every glyph in the atlas first: filling it moves them. */
	for (attempt = 0; attempt < 6; ++attempt) {
		full = 0;
		for (p = text; p < end && !full;) get_glyph(f, next_codepoint(&p, end), 1, &full);
		if (!full) break;
		if (!atlas_reset(f, f->atlas->width < ATLAS_MAX ? f->atlas->width * 2 : ATLAS_MAX)) break;
	}
	c = vertex_color(rgb, alpha);
	pen = (float)floor(as_float(args[2]) + 0.5);
	base = (float)floor(as_float(args[3]) + 0.5);
	left = (float)as_float(args[6]);
	top_ = (float)as_float(args[7]);
	right = left + (float)as_float(args[8]);
	bottom = top_ + (float)as_float(args[9]);
	if (as_float(args[8]) < 0 || as_float(args[9]) < 0) {
		left = top_ = -1e9f;
		right = bottom = 1e9f;
	}
	for (p = text; p < end;) {
		Glyph *g = glyph_slot(f, next_codepoint(&p, end));
		float x0, y0, x1, y1, u, v, px = (float)f->scale, k = px / f->atlas->width;
		RdVertex *q = text_vertices + quads * 4;
		int i;
		if (!g->used) continue;
		x0 = pen + g->left / px;
		y0 = base - g->top / px;
		x1 = x0 + g->width / px;
		y1 = y0 + g->height / px;
		pen += g->advance;
		if (!g->width || g->atlas_serial != f->serial || x1 <= left || x0 >= right || y1 <= top_ || y0 >= bottom) continue;
		u = g->x / px - x0; /* texture x = (screen x + u) * px */
		v = g->y / px - y0;
		if (x0 < left) x0 = left;
		if (y0 < top_) y0 = top_;
		if (x1 > right) x1 = right;
		if (y1 > bottom) y1 = bottom;
		set_vertex(&q[0], x0, y0, 0, c, (x0 + u) * k, (y0 + v) * k);
		set_vertex(&q[1], x0, y1, 0, c, (x0 + u) * k, (y1 + v) * k);
		set_vertex(&q[2], x1, y1, 0, c, (x1 + u) * k, (y1 + v) * k);
		set_vertex(&q[3], x1, y0, 0, c, (x1 + u) * k, (y0 + v) * k);
		for (i = 0; i < 6; ++i) text_indices[quads * 6 + i] = (unsigned short)(quads * 4 + quad_indices[i]);
		++quads;
	}
	free(text);
	if (quads) draw_vertices(RD_TRIANGLES, text_vertices, quads * 4, text_indices, quads * 6, f->atlas, result);
	else set_bool(result, 1);
}

/* ------------------------------------------------------------------ meshes */

#define MESH_STRIDE 9 /* x, y, z, nx, ny, nz, u, v, rgb */

static FZFloat array_number(FZConstVariantPtr array, FZInt index, FZVariantPtr scratch) {
	array_get(array, index, scratch);
	return as_float(scratch);
}

/* create_mesh(vertices, indices = [], lines = false): vertices is a flat array of
 * x, y, z, nx, ny, nz, u, v, rgb per vertex; indices count from 0. Without indices, every
 * three vertices make a triangle (or every two a line). */
METHOD(create_mesh) {
	FZInt n = array_size(args[0]), ni = get_type(args[1]) == FZ_VARIANT_TYPE_ARRAY ? array_size(args[1]) : 0;
	int lines = as_bool(args[2]) ? 1 : 0, per = lines ? 2 : 3, count, i;
	RdVertex *vertices = NULL;
	unsigned short *indices = NULL;
	FZVariantPtr scratch;
	if (n <= 0 || n % MESH_STRIDE) {
		set_error("A mesh needs 9 numbers per vertex: x, y, z, nx, ny, nz, u, v, rgb");
		return;
	}
	count = (int)(n / MESH_STRIDE);
	if (count > 65536) {
		set_error("A mesh can have at most 65536 vertices");
		return;
	}
	if ((ni ? ni : count) % per) {
		set_error(lines ? "A line mesh needs an even number of vertices or indices"
				: "A triangle mesh needs three vertices or indices per triangle");
		return;
	}
	if (ni > 0x7fffffff / 2) {
		set_error("Too many indices");
		return;
	}
	vertices = (RdVertex *)malloc(sizeof(RdVertex) * count);
	indices = ni ? (unsigned short *)malloc(sizeof(unsigned short) * (size_t)ni) : NULL;
	scratch = new_variant();
	if (!vertices || (ni && !indices)) {
		set_error("Cannot allocate the mesh");
		goto fail;
	}
	for (i = 0; i < count; ++i) {
		FZInt base = (FZInt)i * MESH_STRIDE;
		FZInt rgb;
		RdVertex *v = &vertices[i];
		v->x = (float)array_number(args[0], base, scratch);
		v->y = (float)array_number(args[0], base + 1, scratch);
		v->z = (float)array_number(args[0], base + 2, scratch);
		v->nx = (float)array_number(args[0], base + 3, scratch);
		v->ny = (float)array_number(args[0], base + 4, scratch);
		v->nz = (float)array_number(args[0], base + 5, scratch);
		v->u = (float)array_number(args[0], base + 6, scratch);
		v->v = (float)array_number(args[0], base + 7, scratch);
		array_get(args[0], base + 8, scratch);
		rgb = as_int(scratch);
		if (rgb < 0 || rgb > 0xffffff) {
			set_error("Vertex %d's color must be an RGB integer from 0 to 0xffffff", i);
			goto fail;
		}
		v->color = 0xff000000u | (RdColor)rgb;
	}
	for (i = 0; i < (int)ni; ++i) {
		FZInt index;
		array_get(args[1], i, scratch);
		index = as_int(scratch);
		if (index < 0 || index >= count) {
			set_error("Index %d (%d) is not a vertex of the mesh", i, (int)index);
			goto fail;
		}
		indices[i] = (unsigned short)index;
	}
	destroy_variant(scratch);
	return_mesh(result, vertices, count, indices, (int)ni, lines ? RD_LINES : RD_TRIANGLES);
	return;
fail:
	destroy_variant(scratch);
	free(vertices);
	free(indices);
}

typedef struct {
	RdVertex *v;
	unsigned short *i;
	int nv, ni;
} Builder;

/* A quad around center with half-extents u and v, facing u x v. */
static void add_face(Builder *b, const float *c, const float *u, const float *v, RdColor color, float uv) {
	static const float corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
	static const float uvs[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
	float n[3];
	int k, base = b->nv;
	cross3(n, u, v);
	normalize3(n);
	for (k = 0; k < 4; ++k) {
		RdVertex *p = &b->v[b->nv++];
		p->x = c[0] + u[0] * corners[k][0] + v[0] * corners[k][1];
		p->y = c[1] + u[1] * corners[k][0] + v[1] * corners[k][1];
		p->z = c[2] + u[2] * corners[k][0] + v[2] * corners[k][1];
		p->nx = n[0];
		p->ny = n[1];
		p->nz = n[2];
		p->color = color;
		p->u = uvs[k][0] * uv;
		p->v = uvs[k][1] * uv;
	}
	for (k = 0; k < 6; ++k) b->i[b->ni++] = (unsigned short)(base + quad_indices[k]);
}

static int builder_alloc(Builder *b, int vertices, int indices) {
	memset(b, 0, sizeof(*b));
	b->v = (RdVertex *)malloc(sizeof(RdVertex) * vertices);
	b->i = (unsigned short *)malloc(sizeof(unsigned short) * indices);
	if (b->v && b->i) return 1;
	free(b->v);
	free(b->i);
	set_error("Cannot allocate the mesh");
	return 0;
}

/* mesh_cube(size = 1, rgb = 0xffffff): centered on the origin, with each face's texture
 * upright. */
METHOD(mesh_cube) {
	static const float faces[6][2][3] = {
		{{0, 0, -1}, {0, 1, 0}}, {{0, 0, 1}, {0, 1, 0}}, {{1, 0, 0}, {0, 0, -1}},
		{{1, 0, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 1, 0}}, {{-1, 0, 0}, {0, 1, 0}}
	};
	float half = (float)as_float(args[0]) / 2;
	FZInt rgb = as_int(args[1]);
	Builder b;
	int f, k;
	if (!(half > 0) || rgb < 0 || rgb > 0xffffff) {
		set_error("mesh_cube needs a positive size and an RGB color");
		return;
	}
	if (!builder_alloc(&b, 24, 36)) return;
	for (f = 0; f < 6; ++f) {
		float u[3], v[3], n[3], c[3];
		for (k = 0; k < 3; ++k) {
			u[k] = faces[f][0][k] * half;
			v[k] = faces[f][1][k] * half;
		}
		cross3(n, faces[f][0], faces[f][1]);
		for (k = 0; k < 3; ++k) c[k] = n[k] * half;
		add_face(&b, c, u, v, 0xff000000u | (RdColor)rgb, 1);
	}
	return_mesh(result, b.v, b.nv, b.i, b.ni, RD_TRIANGLES);
}

/* mesh_plane(width = 1, depth = 1, uv_repeat = 1, rgb = 0xffffff): in the XZ plane, facing +Y. */
METHOD(mesh_plane) {
	float w = (float)as_float(args[0]) / 2, d = (float)as_float(args[1]) / 2, repeat = (float)as_float(args[2]);
	FZInt rgb = as_int(args[3]);
	float c[3] = {0, 0, 0}, u[3], v[3];
	Builder b;
	if (!(w > 0) || !(d > 0) || !(repeat > 0) || rgb < 0 || rgb > 0xffffff) {
		set_error("mesh_plane needs a positive size and repeat, and an RGB color");
		return;
	}
	if (!builder_alloc(&b, 4, 6)) return;
	u[0] = w; u[1] = 0; u[2] = 0;
	v[0] = 0; v[1] = 0; v[2] = -d;
	add_face(&b, c, u, v, 0xff000000u | (RdColor)rgb, repeat);
	return_mesh(result, b.v, b.nv, b.i, b.ni, RD_TRIANGLES);
}

/* mesh_sphere(radius = 0.5, segments = 24, rings = 16, rgb = 0xffffff) */
METHOD(mesh_sphere) {
	float radius = (float)as_float(args[0]);
	FZInt segments = as_int(args[1]), rings = as_int(args[2]), rgb = as_int(args[3]);
	Builder b;
	int i, j;
	if (!(radius > 0) || segments < 3 || rings < 2 || segments > 255 || rings > 255 || rgb < 0 || rgb > 0xffffff) {
		set_error("mesh_sphere needs a positive radius, 3-255 segments, 2-255 rings and an RGB color");
		return;
	}
	if (!builder_alloc(&b, (int)((rings + 1) * (segments + 1)), (int)(rings * segments * 6))) return;
	for (i = 0; i <= rings; ++i) {
		float phi = 3.14159265358979f * i / (float)rings;
		for (j = 0; j <= segments; ++j) {
			float theta = 2 * 3.14159265358979f * j / (float)segments;
			RdVertex *p = &b.v[b.nv++];
			p->nx = (float)(sin(phi) * sin(theta));
			p->ny = (float)cos(phi);
			p->nz = (float)(sin(phi) * cos(theta));
			p->x = p->nx * radius;
			p->y = p->ny * radius;
			p->z = p->nz * radius;
			p->color = 0xff000000u | (RdColor)rgb;
			p->u = (float)j / (float)segments;
			p->v = (float)i / (float)rings;
		}
	}
	for (i = 0; i < rings; ++i) {
		for (j = 0; j < segments; ++j) {
			unsigned short a = (unsigned short)(i * (segments + 1) + j), c = (unsigned short)(a + segments + 1);
			b.i[b.ni++] = a;
			b.i[b.ni++] = c;
			b.i[b.ni++] = (unsigned short)(c + 1);
			b.i[b.ni++] = a;
			b.i[b.ni++] = (unsigned short)(c + 1);
			b.i[b.ni++] = (unsigned short)(a + 1);
		}
	}
	return_mesh(result, b.v, b.nv, b.i, b.ni, RD_TRIANGLES);
}

METHOD(mesh_vertex_count) {
	Mesh *m = mesh_arg(args[0]);
	set_int(result, m ? m->vertex_count : -1);
}

/* ------------------------------------------------------------------ textures */

static unsigned read_le32(const unsigned char *p) {
	return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int mask_shift(unsigned mask) {
	int s = 0;
	if (!mask) return 0;
	while (!(mask & 1)) {
		mask >>= 1;
		++s;
	}
	return s;
}

static int mask_value(unsigned pixel, unsigned mask) {
	unsigned max;
	if (!mask) return 255;
	max = mask >> mask_shift(mask);
	return (int)(((pixel & mask) >> mask_shift(mask)) * 255 / max);
}

/* Decodes an uncompressed Windows BMP (1, 4, 8, 16, 24 or 32 bits, BI_RGB or BI_BITFIELDS) to
 * RGBA rows, top row first. */
static unsigned char *decode_bmp(const unsigned char *data, int length, int *out_w, int *out_h) {
	unsigned header, offset, compression, colors, stride, masks[4] = {0, 0, 0, 0};
	int w, h, depth, top_down, x, y;
	const unsigned char *palette;
	unsigned char *rgba;
	if (length < 54 || data[0] != 'B' || data[1] != 'M') return NULL;
	offset = read_le32(data + 10);
	header = read_le32(data + 14);
	if (header < 40 || header > (unsigned)length - 14 || offset > (unsigned)length) return NULL;
	w = (int)read_le32(data + 18);
	h = (int)read_le32(data + 22);
	depth = data[28] | (data[29] << 8);
	compression = read_le32(data + 30);
	top_down = h < 0;
	if (top_down) h = -h;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) return NULL;
	if (compression == 3 && (depth == 16 || depth == 32)) {
		/* BI_BITFIELDS: masks follow a 40-byte header, or are part of a V4/V5 header. */
		if (14 + 40 + 12 > (unsigned)length) return NULL;
		masks[0] = read_le32(data + 54);
		masks[1] = read_le32(data + 58);
		masks[2] = read_le32(data + 62);
		if (header >= 56) masks[3] = read_le32(data + 66);
	} else if (compression != 0) {
		return NULL;
	} else if (depth == 16) {
		masks[0] = 0x7c00; masks[1] = 0x03e0; masks[2] = 0x001f;
	} else if (depth == 32) {
		masks[0] = 0xff0000; masks[1] = 0xff00; masks[2] = 0xff;
	} else if (depth != 1 && depth != 4 && depth != 8 && depth != 24) {
		return NULL;
	}
	colors = 0;
	palette = data + 14 + header;
	if (depth <= 8) {
		colors = read_le32(data + 46);
		if (!colors) colors = 1u << depth;
		if (colors > (1u << depth) || 14 + header + colors * 4 > offset) return NULL;
	}
	stride = ((unsigned)w * depth + 31) / 32 * 4;
	if (offset + (unsigned long)stride * h > (unsigned)length || stride * (unsigned long)h / stride != (unsigned)h) return NULL;
	rgba = (unsigned char *)malloc((size_t)w * h * 4);
	if (!rgba) return NULL;
	for (y = 0; y < h; ++y) {
		const unsigned char *row = data + offset + (size_t)stride * (top_down ? y : h - 1 - y);
		unsigned char *out = rgba + (size_t)y * w * 4;
		for (x = 0; x < w; ++x, out += 4) {
			if (depth <= 8) {
				int bit = x * depth, shift = 8 - depth - bit % 8;
				unsigned index = (row[bit / 8] >> shift) & ((1u << depth) - 1);
				const unsigned char *c = palette + (index < colors ? index : 0) * 4;
				out[0] = c[2];
				out[1] = c[1];
				out[2] = c[0];
				out[3] = 255;
			} else if (depth == 24) {
				out[0] = row[x * 3 + 2];
				out[1] = row[x * 3 + 1];
				out[2] = row[x * 3];
				out[3] = 255;
			} else {
				unsigned p = depth == 16 ? (unsigned)(row[x * 2] | (row[x * 2 + 1] << 8)) : read_le32(row + x * 4);
				out[0] = (unsigned char)mask_value(p, masks[0]);
				out[1] = (unsigned char)mask_value(p, masks[1]);
				out[2] = (unsigned char)mask_value(p, masks[2]);
				out[3] = (unsigned char)mask_value(p, masks[3]);
			}
		}
	}
	*out_w = w;
	*out_h = h;
	return rgba;
}

/* load_bmp(bytes, transparent_rgb = -1, smooth = false) */
METHOD(load_bmp) {
	FZInt key = as_int(args[1]);
	int length, w, h;
	unsigned char *data, *rgba;
	if (key < -1 || key > 0xffffff) {
		set_error("Transparent color must be -1 or an RGB integer from 0 to 0xffffff");
		return;
	}
	data = (unsigned char *)copy_string(args[0], &length);
	if (!data) {
		set_error("Cannot allocate the BMP data");
		return;
	}
	rgba = decode_bmp(data, length, &w, &h);
	free(data);
	if (!rgba) {
		set_error("Expected an uncompressed Windows BMP of at most 16384x16384 pixels");
		return;
	}
	if (key >= 0) {
		size_t i, n = (size_t)w * h;
		for (i = 0; i < n; ++i) {
			unsigned char *p = rgba + i * 4;
			if (((FZInt)p[0] << 16 | (FZInt)p[1] << 8 | p[2]) == key) p[3] = 0;
		}
	}
	return_texture(result, rgba, w, h, as_bool(args[2]) ? 1 : 0);
}

/* create_texture(width, height, rgba = "", smooth = false): rgba is width * height * 4
 * bytes, top row first; empty makes it white. */
METHOD(create_texture) {
	FZInt w = as_int(args[0]), h = as_int(args[1]);
	int length;
	unsigned char *pixels, *rgba;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		set_error("Texture dimensions must be from 1 to 16384");
		return;
	}
	pixels = (unsigned char *)copy_string(args[2], &length);
	if (!pixels) {
		set_error("Cannot allocate the texture");
		return;
	}
	if (length && (FZInt)length != w * h * 4) {
		free(pixels);
		set_error("Expected %d bytes of RGBA pixels, not %d", (int)(w * h * 4), length);
		return;
	}
	rgba = (unsigned char *)malloc((size_t)(w * h * 4));
	if (!rgba) {
		free(pixels);
		set_error("Cannot allocate the texture");
		return;
	}
	if (length) memcpy(rgba, pixels, (size_t)length);
	else memset(rgba, 255, (size_t)(w * h * 4));
	free(pixels);
	return_texture(result, rgba, (int)w, (int)h, as_bool(args[3]) ? 1 : 0);
}

/* update_texture(texture, rgba): new pixels of the same size. */
METHOD(update_texture) {
	Texture *t = texture_arg(args[0]);
	int length;
	unsigned char *pixels;
	if (!t) {
		fail(result, "Expected a RendererTexture");
		return;
	}
	pixels = (unsigned char *)copy_string(args[1], &length);
	if (!pixels) {
		fail(result, "Cannot allocate the pixels");
		return;
	}
	if ((size_t)length != (size_t)t->width * t->height * 4) {
		free(pixels);
		set_error("Expected %d bytes of RGBA pixels, not %d", t->width * t->height * 4, length);
		set_bool(result, 0);
		return;
	}
	free(t->rgba);
	t->rgba = pixels;
	drop_texture_handle(t);
	set_bool(result, 1);
}

METHOD(texture_width) {
	Texture *t = texture_arg(args[0]);
	set_int(result, t ? t->width : -1);
}

METHOD(texture_height) {
	Texture *t = texture_arg(args[0]);
	set_int(result, t ? t->height : -1);
}

/* ------------------------------------------------------------------ registration */

/* Argument and return types as letters: i int, f float, s string, b bool, o object, a array,
 * d dictionary, * anything, n nothing (returns only). Defaults are space-separated values for
 * the last arguments: integers, decimals, true, false, nil or "strings" without spaces. */
typedef struct {
	const char *name;
	FZClassMethodCall call;
	char returns;
	const char *types;
	const char *defaults;
} MethodSpec;

static int type_of(char c) {
	switch (c) {
		case 'i': return FZ_VARIANT_TYPE_INT;
		case 'f': return FZ_VARIANT_TYPE_FLOAT;
		case 's': return FZ_VARIANT_TYPE_STRING;
		case 'b': return FZ_VARIANT_TYPE_BOOL;
		case 'o': return FZ_VARIANT_TYPE_OBJECT;
		case 'a': return FZ_VARIANT_TYPE_ARRAY;
		case 'd': return FZ_VARIANT_TYPE_DICTIONARY;
		default: return FZ_VARIANT_TYPE_NIL;
	}
}

static void register_spec(void *library, const MethodSpec *spec) {
	FZClassMethodInfo m;
	int types[16];
	FZConstVariantPtr defaults[16];
	FZVariantPtr owned[16];
	int argc = (int)strlen(spec->types), ndefaults = 0, i;
	const char *p = spec->defaults;
	memset(&m, 0, sizeof(m));
	for (i = 0; i < argc; ++i) types[i] = type_of(spec->types[i]);
	while (p && *p) {
		char token[32];
		size_t n = strcspn(p, " ");
		FZVariantPtr v = new_variant();
		if (n >= sizeof(token)) n = sizeof(token) - 1;
		memcpy(token, p, n);
		token[n] = 0;
		p += n;
		while (*p == ' ') ++p;
		if (!strcmp(token, "true") || !strcmp(token, "false")) set_bool(v, token[0] == 't');
		else if (!strcmp(token, "nil")) set_nil(v);
		else if (token[0] == '"') {
			token[strlen(token) - 1] = 0;
			set_string(v, token + 1, -1);
		} else if (strchr(token, '.')) set_float(v, atof(token));
		else set_int(v, (FZInt)strtol(token, NULL, 0));
		owned[ndefaults] = v;
		defaults[ndefaults++] = v;
	}
	m.name = spec->name;
	m.call_func = spec->call;
	m.method_flags = FZ_METHOD_FLAG_STATIC;
	m.has_return_value = spec->returns != 'n';
	m.return_type = type_of(spec->returns);
	m.argument_count = argc;
	m.argument_types = argc ? types : NULL;
	m.default_argument_count = ndefaults;
	m.default_arguments = ndefaults ? defaults : NULL;
	register_method(library, "Renderer", &m);
	for (i = 0; i < ndefaults; ++i) destroy_variant(owned[i]);
}

static void initialize(void *library, FZInitializationLevel level_) {
	static const MethodSpec methods[] = {
		{"open_window", open_window, 'b', "iissi", "\"auto\" 0"},
		{"close_window", close_window, 'n', "", NULL},
		{"is_open", is_open, 'b', "", NULL},
		{"create_window", create_window, 'i', "iisii", "4 0"},
		{"destroy_window", destroy_window, 'b', "i", NULL},
		{"select_window", select_window, 'b', "i", NULL},
		{"get_window", get_window, 'i', "", NULL},
		{"resize_window", resize_window, 'b', "ii", NULL},
		{"move_window", move_window, 'b', "ii", NULL},
		{"get_window_position", get_window_position, 'a', "", NULL},
		{"center_window", center_window, 'b', "i", "0"},
		{"get_screen_rect", get_screen_rect, 'a', "ii", NULL},
		{"shape_window", shape_window, 'b', "i", NULL},
		{"show_window", show_window, 'b', "b", NULL},
		{"enable_window", enable_window, 'b', "b", NULL},
		{"set_title", set_title, 'b', "s", NULL},
		{"get_backend", get_backend, 's', "", NULL},
		{"get_backends", get_backends, 'a', "", NULL},
		{"get_info", get_info, 'd', "", NULL},
		{"get_width", get_width, 'i', "", NULL},
		{"get_height", get_height, 'i', "", NULL},
		{"poll_event", poll_event, 'd', "", NULL},
		{"present", present, 'b', "", NULL},
		{"get_pixel", get_pixel, 'i', "ii", NULL},
		{"read_pixels", read_pixels, 's', "iiii", NULL},
		{"wait_events", wait_events, 'n', "i", NULL},
		{"set_cursor", set_cursor, 'b', "i", NULL},
		{"set_clipboard", set_clipboard, 'b', "s", NULL},
		{"get_clipboard", get_clipboard, 's', "", NULL},
		{"is_dark_mode", is_dark_mode, 'b', "", NULL},
		{"is_embedded", is_embedded, 'b', "", NULL},
		{"get_ticks", get_ticks, 'i', "", NULL},
		{"delay", delay, 'b', "i", NULL},
		{"get_error", get_error, 's', "", NULL},
		{"begin_2d", begin_2d, 'b', "", NULL},
		{"begin_3d", begin_3d, 'b', "fff", "60.0 0.1 1000.0"},
		{"begin_3d_ortho", begin_3d_ortho, 'b', "fff", "0.1 1000.0"},
		{"look_at", look_at, 'b', "fffffffff", "0.0 1.0 0.0"},
		{"set_light", set_light, 'b', "fffi", "16777215"},
		{"set_ambient", set_ambient, 'b', "i", NULL},
		{"set_lighting", set_lighting, 'n', "b", NULL},
		{"set_blend_mode", set_blend_mode, 'b', "i", NULL},
		{"set_cull_mode", set_cull_mode, 'b', "i", NULL},
		{"set_depth_test", set_depth_test, 'n', "b*", "nil"},
		{"push_transform", push_transform, 'b', "", NULL},
		{"pop_transform", pop_transform, 'b', "", NULL},
		{"identity", identity, 'n', "", NULL},
		{"translate", translate, 'n', "fff", "0.0"},
		{"rotate", rotate, 'n', "ffff", "0.0 0.0 1.0"},
		{"scale", scale, 'n', "fff", "1.0"},
		{"multiply_transform", multiply_transform, 'n', "ffffffffffff", NULL},
		{"clear", clear, 'b', "i", "0"},
		{"clear_depth", clear_depth, 'b', "", NULL},
		{"fill_rect", fill_rect, 'b', "ffffif", "1.0"},
		{"fill_triangle", fill_triangle, 'b', "ffffffif", "1.0"},
		{"draw_line", draw_line, 'b', "ffffif", "1.0"},
		{"draw_line_3d", draw_line_3d, 'b', "ffffffif", "1.0"},
		{"draw_texture", draw_texture, 'b', "offffif", "-1.0 -1.0 16777215 1.0"},
		{"draw_texture_region", draw_texture_region, 'b', "offffffffif", "16777215 1.0"},
		{"draw_mesh", draw_mesh, 'b', "o*if", "nil 16777215 1.0"},
		{"load_font", load_font, 'o', "siib", "0 false"},
		{"font_ascent", font_ascent, 'i', "o", NULL},
		{"font_descent", font_descent, 'i', "o", NULL},
		{"char_advance", char_advance, 'i', "oi", NULL},
		{"text_width", text_width, 'i', "os", NULL},
		{"draw_text", draw_text, 'b', "osffifffff", "16777215 1.0 0.0 0.0 -1.0 -1.0"},
		{"create_mesh", create_mesh, 'o', "a*b", "nil false"},
		{"mesh_cube", mesh_cube, 'o', "fi", "1.0 16777215"},
		{"mesh_plane", mesh_plane, 'o', "fffi", "1.0 1.0 1.0 16777215"},
		{"mesh_sphere", mesh_sphere, 'o', "fiii", "0.5 24 16 16777215"},
		{"mesh_vertex_count", mesh_vertex_count, 'i', "o", NULL},
		{"load_bmp", load_bmp, 'o', "sib", "-1 false"},
		{"create_texture", create_texture, 'o', "iisb", "\"\" false"},
		{"update_texture", update_texture, 'b', "os", NULL},
		{"texture_width", texture_width, 'i', "o", NULL},
		{"texture_height", texture_height, 'i', "o", NULL}
	};
	static const struct { const char *name; int value; } constants[] = {
		{"FLAG_HIDDEN", FLAG_HIDDEN}, {"FLAG_VSYNC", FLAG_VSYNC}, {"FLAG_RESIZABLE", FLAG_RESIZABLE},
		{"FLAG_POPUP", FLAG_POPUP}, {"FLAG_PASS_THROUGH", FLAG_PASS_THROUGH},
		{"BLEND_NONE", RD_BLEND_NONE}, {"BLEND_ALPHA", RD_BLEND_ALPHA}, {"BLEND_ADD", RD_BLEND_ADD},
		{"BLEND_MULTIPLY", RD_BLEND_MULTIPLY}, {"CULL_NONE", RD_CULL_NONE}, {"CULL_BACK", RD_CULL_BACK},
		{"CULL_FRONT", RD_CULL_FRONT}
	};
	FZClassCreationInfo cls;
	size_t i;
	if (level_ != FZ_INITIALIZATION_CORE) return;
	rd_sys_ticks(); /* counts from now */
	memset(&cls, 0, sizeof(cls));
	cls.is_abstract = 1;
	if (!register_class(library, "Renderer", "Object", &cls)) return;
	cls.is_abstract = 0;
	cls.create_instance_func = create_texture_instance;
	cls.free_instance_func = free_texture_instance;
	if (!register_class(library, "RendererTexture", "RefCounted", &cls)) return;
	cls.create_instance_func = create_mesh_instance;
	cls.free_instance_func = free_mesh_instance;
	if (!register_class(library, "RendererMesh", "RefCounted", &cls)) return;
	cls.create_instance_func = create_font_instance;
	cls.free_instance_func = free_font_instance;
	if (!register_class(library, "RendererFont", "RefCounted", &cls)) return;
	for (i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) register_spec(library, &methods[i]);
	for (i = 0; i < sizeof(constants) / sizeof(constants[0]); ++i) {
		register_constant(library, "Renderer", NULL, constants[i].name, constants[i].value);
	}
	reset_transform();
	m_identity(projection);
	m_identity(view);
}

static void deinitialize(void *library, FZInitializationLevel level_) {
	if (level_ != FZ_INITIALIZATION_CORE) return;
	close_device();
	rd_sys_shutdown();
	free(text_vertices);
	free(text_indices);
	text_vertices = NULL;
	text_indices = NULL;
	text_capacity = 0;
}

#define LOAD(var, type, name) do { var = (type)get_proc(name); if (!var) return 0; } while (0)

FZ_EXTENSION_EXPORT FZBool renderer_extension_init(FZInterfaceGetProcAddress get_proc, FZLibraryPtr library,
		FZInitialization *init) {
	FZInterfaceGetVersion get_version;
	FZVersion version;
	LOAD(get_version, FZInterfaceGetVersion, "get_version");
	get_version(&version);
	if (version.major != FZ_EXTENSION_API_VERSION_MAJOR) return 0;
	LOAD(register_class, FZInterfaceClassdbRegisterClass, "classdb_register_class");
	LOAD(register_method, FZInterfaceClassdbRegisterMethod, "classdb_register_method");
	LOAD(register_constant, FZInterfaceClassdbRegisterConstant, "classdb_register_constant");
	LOAD(as_bool, FZInterfaceVariantAsBool, "variant_as_bool");
	LOAD(as_int, FZInterfaceVariantAsInt, "variant_as_int");
	LOAD(as_float, FZInterfaceVariantAsFloat, "variant_as_float");
	LOAD(as_string, FZInterfaceVariantAsString, "variant_as_string");
	LOAD(get_type, FZInterfaceVariantGetType, "variant_get_type");
	LOAD(set_bool, FZInterfaceVariantSetBool, "variant_set_bool");
	LOAD(set_int, FZInterfaceVariantSetInt, "variant_set_int");
	LOAD(set_float, FZInterfaceVariantSetFloat, "variant_set_float");
	LOAD(set_string, FZInterfaceVariantSetString, "variant_set_string");
	LOAD(set_dictionary, FZInterfaceVariantSetDictionary, "variant_set_dictionary");
	LOAD(set_array, FZInterfaceVariantSetArray, "variant_set_array");
	LOAD(new_variant, FZInterfaceVariantNew, "variant_new");
	LOAD(destroy_variant, FZInterfaceVariantDestroy, "variant_destroy");
	LOAD(dictionary_set, FZInterfaceDictionarySet, "dictionary_set");
	LOAD(array_size, FZInterfaceArraySize, "array_size");
	LOAD(array_get, FZInterfaceArrayGet, "array_get");
	LOAD(array_append, FZInterfaceArrayAppend, "array_append");
	LOAD(instantiate, FZInterfaceClassdbInstantiate, "classdb_instantiate");
	LOAD(set_object, FZInterfaceVariantSetObject, "variant_set_object");
	LOAD(set_nil, FZInterfaceVariantSetNil, "variant_set_nil");
	LOAD(as_object, FZInterfaceVariantAsObject, "variant_as_object");
	LOAD(is_class, FZInterfaceObjectIsClass, "object_is_class");
	LOAD(extension_instance, FZInterfaceObjectGetExtensionInstance, "object_get_extension_instance");
	init->minimum_initialization_level = FZ_INITIALIZATION_CORE;
	init->userdata = library;
	init->initialize = initialize;
	init->deinitialize = deinitialize;
	return 1;
}
