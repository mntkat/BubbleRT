/* renderer.c - the Renderer native extension: a 2D and 3D renderer over Direct3D 9, OpenGL 2.0,
 * OpenGL ES 2.0 and OpenGL 1.1 (see rd.h for the backends).
 *
 * It registers the static class Renderer and the reference-counted RendererTexture,
 * RendererMesh and RendererFont. The extension owns a main Win32 window with the device,
 * and any number of others that draw with it. Textures and meshes keep their pixels and
 * vertices, so they can be made before a window opens and survive closing it or switching
 * backends: each is uploaded to the device the first time it is drawn there.
 */
#include "bubblert_extension.h"
#include "rd.h"
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef WM_MOUSEWHEEL
#define WM_MOUSEWHEEL 0x020A
#endif
#ifndef WM_MOUSELEAVE
#define WM_MOUSELEAVE 0x02A3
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

HMODULE rd_module;

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
	if (reason == DLL_PROCESS_ATTACH) rd_module = instance;
	return TRUE;
}

static char last_error[512];

void rd_set_error(char *error, const char *format, ...) {
	va_list args;
	va_start(args, format);
	_vsnprintf(error, 255, format, args);
	error[255] = 0;
	va_end(args);
}

static void set_error(const char *format, ...) {
	va_list args;
	va_start(args, format);
	_vsnprintf(last_error, sizeof(last_error) - 1, format, args);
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

#define FLAG_HIDDEN 1
#define FLAG_VSYNC 2
#define FLAG_RESIZABLE 4
#define FLAG_POPUP 8 /* no frame, and never active: a menu that leaves the focus where it is */
#define FLAG_PASS_THROUGH 16 /* the mouse goes to what is under it, as with a tooltip */
#define STACK_DEPTH 32

static const RdBackend *const all_backends[] = {&rd_d3d9_backend, &rd_gl20_backend, &rd_gles2_backend, &rd_gl11_backend};
#define BACKEND_COUNT 4
static const char default_order[] = "d3d9,gl20,gl11";

static const RdBackend *backend; /* NULL while no window is open */
static RdInfo info;
static unsigned generation; /* changes whenever a device opens */

/* A window. The first in the list is the main one; closing it closes all. */
typedef struct Win {
	int id;
	HWND hwnd;
	RdHandle target; /* the backend's; NULL for the main window */
	int width, height;
	int flags;
	int x, y; /* of the drawing area, on the screen */
	struct Win *owner; /* it stays above this one, and closes with it */
	int mouse_x, mouse_y, buttons_down, tracking_leave;
	HCURSOR cursor;
	struct Win *next;
} Win;

static Win *windows;
static Win *selected; /* what drawing, the size, the title and so on are about */
static int last_window_id;
/* The selected window's, or NULL and zeros. */
static HWND window;
static int width, height;
static int mode_3d;
static float projection[16], view[16];
static float stack[STACK_DEPTH][16];
static int top;
static int blend = RD_BLEND_ALPHA, depth_test, depth_write, cull = RD_CULL_NONE, lighting = 1;
static float light_dir[3] = {-0.4f, -1.0f, -0.6f}, light_color[3] = {1, 1, 1}, ambient[3] = {0.3f, 0.3f, 0.3f};
static LARGE_INTEGER clock_start, clock_rate;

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

enum {
	EV_QUIT, EV_KEY_DOWN, EV_KEY_UP, EV_TEXT, EV_MOTION, EV_BUTTON_DOWN, EV_BUTTON_UP, EV_WHEEL, EV_RESIZE,
	EV_EXPOSE, EV_FOCUS_GAINED, EV_FOCUS_LOST, EV_LEAVE, EV_CLOSE
};

static const char *const event_names[] = {
	"quit", "key_down", "key_up", "text", "mouse_motion", "mouse_down", "mouse_up", "mouse_wheel", "resize",
	"expose", "focus_gained", "focus_lost", "mouse_leave", "window_close"
};

typedef struct {
	int type, window;
	int vk, mods, repeat;
	int x, y, dx, dy, button;
	char text[8];
} Event;

#define QUEUE_SIZE 256
static Event queue[QUEUE_SIZE];
static int queue_head, queue_count;
static WCHAR high_surrogate;
static const WCHAR window_class[] = L"BubbleRTRenderer";
static int class_registered;
static HCURSOR new_cursor; /* for windows opened after set_cursor */

static Win *find_win(HWND hwnd) {
	Win *w;
	for (w = windows; w && w->hwnd != hwnd; w = w->next) {}
	return w;
}

static Win *win_by_id(FZInt id) {
	Win *w;
	for (w = windows; w && w->id != id; w = w->next) {}
	return w;
}

static Event *push_event(const Win *w, int type) {
	Event *e;
	if (queue_count == QUEUE_SIZE) return NULL;
	e = &queue[(queue_head + queue_count++) % QUEUE_SIZE];
	memset(e, 0, sizeof(*e));
	e->type = type;
	e->window = w->id;
	return e;
}

static int modifiers(void) {
	return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
			(GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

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
		{0xDB, "["}, {0xDC, "\\"}, {0xDD, "]"}, {0xDE, "'"}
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

static void button_event(Win *w, int type, int button, LPARAM lp) {
	Event *e = push_event(w, type);
	if (e) {
		e->button = button;
		e->x = (short)LOWORD(lp);
		e->y = (short)HIWORD(lp);
		e->mods = modifiers();
	}
	if (type == EV_BUTTON_DOWN) {
		if (!w->buttons_down) SetCapture(w->hwnd);
		w->buttons_down |= 1 << button;
	} else {
		w->buttons_down &= ~(1 << button);
		if (!w->buttons_down) ReleaseCapture();
	}
}

static void win_resized(Win *w, int new_width, int new_height) {
	Win *other;
	Event *e;
	if (w->width == new_width && w->height == new_height) return;
	w->width = new_width;
	w->height = new_height;
	if (backend) {
		if (w != selected) backend->window_select(w->target);
		backend->resize(new_width, new_height);
		if (w != selected) backend->window_select(selected->target);
	}
	if (w == selected) {
		width = new_width;
		height = new_height;
		if (!mode_3d) m_ortho(projection, 0, (float)width, (float)height, 0, -1, 1);
	}
	e = push_event(w, EV_RESIZE);
	if (e) {
		e->x = new_width;
		e->y = new_height;
	}
	/* Direct3D 9 resizes the main window by resetting the device, which empties the others. */
	for (other = windows; w == windows && other; other = other->next) {
		if (other != w) push_event(other, EV_EXPOSE);
	}
}

static void win_position(Win *w) {
	POINT p = {0, 0};
	ClientToScreen(w->hwnd, &p);
	w->x = p.x;
	w->y = p.y;
}

/* A window takes its popups along, even while the user drags it. */
static void win_moved(Win *w) {
	int dx = w->x, dy = w->y;
	Win *p;
	win_position(w);
	dx = w->x - dx;
	dy = w->y - dy;
	if (!dx && !dy) return;
	for (p = windows; p; p = p->next) {
		if (p->owner == w && (p->flags & FLAG_POPUP)) {
			SetWindowPos(p->hwnd, NULL, p->x + dx, p->y + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}
}

/* Shows a window in front, active unless it is a popup. */
static void win_show(Win *w) {
	if (w->flags & FLAG_POPUP) {
		SetWindowPos(w->hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
		return;
	}
	ShowWindow(w->hwnd, IsIconic(w->hwnd) ? SW_RESTORE : SW_SHOW);
	SetForegroundWindow(w->hwnd);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	Event *e;
	Win *w = find_win(hwnd);
	if (!w) return DefWindowProcW(hwnd, msg, wp, lp); /* it is being made or destroyed */
	switch (msg) {
		case WM_CLOSE:
			push_event(w, w == windows ? EV_QUIT : EV_CLOSE);
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_MOVE:
			if (!IsIconic(hwnd)) win_moved(w);
			return 0;
		case WM_MOUSEACTIVATE:
			if (w->flags & FLAG_POPUP) return MA_NOACTIVATE;
			break;
		case WM_NCHITTEST:
			if (w->flags & FLAG_PASS_THROUGH) return HTTRANSPARENT;
			break;
		case WM_PAINT:
			ValidateRect(hwnd, NULL);
			push_event(w, EV_EXPOSE);
			return 0;
		case WM_SETFOCUS:
			push_event(w, EV_FOCUS_GAINED);
			return 0;
		case WM_KILLFOCUS:
			push_event(w, EV_FOCUS_LOST);
			if (w->buttons_down) {
				w->buttons_down = 0;
				ReleaseCapture();
			}
			return 0;
		case WM_SIZE:
			if (wp != SIZE_MINIMIZED && LOWORD(lp) > 0 && HIWORD(lp) > 0) win_resized(w, LOWORD(lp), HIWORD(lp));
			return 0;
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYUP:
			e = push_event(w, msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN ? EV_KEY_DOWN : EV_KEY_UP);
			if (e) {
				e->vk = (int)wp;
				e->mods = modifiers();
				e->repeat = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && (lp & 0x40000000) != 0;
			}
			if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break; /* Alt+F4 and the system menu */
			return 0;
		case WM_CHAR: {
			unsigned code = (unsigned)wp;
			if (code >= 0xD800 && code < 0xDC00) {
				high_surrogate = (WCHAR)code;
				return 0;
			}
			if (code >= 0xDC00 && code < 0xE000) {
				code = high_surrogate ? 0x10000 + ((high_surrogate - 0xD800) << 10) + (code - 0xDC00) : 0xFFFD;
			}
			high_surrogate = 0;
			if (code < 32 || code == 127) return 0;
			e = push_event(w, EV_TEXT);
			if (e) {
				unsigned char *t = (unsigned char *)e->text;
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
			return 0;
		}
		case WM_MOUSEMOVE: {
			int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
			if (!w->tracking_leave) {
				TRACKMOUSEEVENT track;
				track.cbSize = sizeof(track);
				track.dwFlags = TME_LEAVE;
				track.hwndTrack = hwnd;
				track.dwHoverTime = 0;
				w->tracking_leave = TrackMouseEvent(&track) != 0;
			} else if (x == w->mouse_x && y == w->mouse_y) {
				return 0;
			}
			e = push_event(w, EV_MOTION);
			if (e) {
				e->x = x;
				e->y = y;
				e->dx = x - w->mouse_x;
				e->dy = y - w->mouse_y;
			}
			w->mouse_x = x;
			w->mouse_y = y;
			return 0;
		}
		case WM_MOUSELEAVE:
			w->tracking_leave = 0;
			push_event(w, EV_LEAVE);
			return 0;
		case WM_SETCURSOR:
			if (LOWORD(lp) != HTCLIENT || !w->cursor) break;
			SetCursor(w->cursor);
			return TRUE;
		case WM_LBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 1, lp); return 0;
		case WM_MBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 2, lp); return 0;
		case WM_RBUTTONDOWN: button_event(w, EV_BUTTON_DOWN, 3, lp); return 0;
		case WM_LBUTTONUP: button_event(w, EV_BUTTON_UP, 1, lp); return 0;
		case WM_MBUTTONUP: button_event(w, EV_BUTTON_UP, 2, lp); return 0;
		case WM_RBUTTONUP: button_event(w, EV_BUTTON_UP, 3, lp); return 0;
		case WM_MOUSEWHEEL: {
			POINT p;
			p.x = (short)LOWORD(lp);
			p.y = (short)HIWORD(lp);
			ScreenToClient(hwnd, &p);
			e = push_event(w, EV_WHEEL);
			if (e) {
				e->x = p.x;
				e->y = p.y;
				e->dy = (short)HIWORD(wp) / WHEEL_DELTA;
				e->mods = modifiers();
			}
			return 0;
		}
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

static WCHAR *widen(const char *utf8) {
	int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
	WCHAR *w = n > 0 ? (WCHAR *)malloc(sizeof(WCHAR) * n) : NULL;
	if (w) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
	return w;
}

static Win *make_window(int w, int h, const WCHAR *title, int flags, Win *owner) {
	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
	RECT rect;
	Win *win, **end;
	if (!class_registered) {
		WNDCLASSW wc;
		memset(&wc, 0, sizeof(wc));
		wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
		wc.lpfnWndProc = window_proc;
		wc.hInstance = rd_module;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(1));
		if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
		wc.lpszClassName = window_class;
		if (!RegisterClassW(&wc)) return NULL;
		class_registered = 1;
	}
	if (flags & FLAG_POPUP) style = WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
	else if (flags & FLAG_RESIZABLE) style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
	rect.left = rect.top = 0;
	rect.right = w;
	rect.bottom = h;
	AdjustWindowRect(&rect, style, FALSE);
	win = (Win *)calloc(1, sizeof(Win));
	if (!win) return NULL;
	win->hwnd = CreateWindowExW(flags & FLAG_POPUP ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0, window_class, title, style,
			CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top, owner ? owner->hwnd : NULL, NULL, rd_module, NULL);
	if (!win->hwnd) {
		free(win);
		return NULL;
	}
	win->id = ++last_window_id;
	win->width = w;
	win->height = h;
	win->owner = owner;
	win->flags = flags;
	win_position(win);
	win->cursor = new_cursor;
	for (end = &windows; *end; end = &(*end)->next) {}
	*end = win;
	return win;
}

static void setup_window(Win *w) {
	selected = w;
	window = w ? w->hwnd : NULL;
	width = w ? w->width : 0;
	height = w ? w->height : 0;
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
	/* Windows destroys the windows it owns with it. */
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
	if (w->buttons_down) ReleaseCapture();
	for (p = &windows; *p != w; p = &(*p)->next) {}
	*p = w->next;
	DestroyWindow(w->hwnd);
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

/* Tries each backend of a comma-separated list, each in a new window (a window's pixel
 * format can only be set once). */
static int open_device(int w, int h, const WCHAR *title, const char *list, int flags) {
	char errors[sizeof(last_error)], error[256];
	const char *p = list;
	errors[0] = 0;
	while (*p) {
		const char *name = p, *end = strchr(p, ',');
		size_t length = end ? (size_t)(end - p) : strlen(p);
		const RdBackend *candidate = find_backend(name, length);
		p += length + (end ? 1 : 0);
		if (!candidate) {
			set_error("Unknown renderer backend '%.*s' (use d3d9, gl20, gles2, gl11 or auto)", (int)length, name);
			return 0;
		}
		setup_window(make_window(w, h, title, flags, NULL));
		if (!window) {
			set_error("Cannot create the window (error %lu)", GetLastError());
			return 0;
		}
		error[0] = 0;
		memset(&info, 0, sizeof(info));
		if (candidate->open(window, w, h, (flags & FLAG_VSYNC) != 0, &info, error)) {
			backend = candidate;
			++generation;
			if (!(flags & FLAG_HIDDEN)) {
				ShowWindow(window, SW_SHOW);
				SetForegroundWindow(window);
			}
			return 1;
		}
		setup_window(NULL);
		destroy_win(windows);
		if (strlen(errors) + strlen(candidate->name) + strlen(error) + 8 < sizeof(errors)) {
			if (errors[0]) strcat(errors, "; ");
			strcat(errors, candidate->name);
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
	WCHAR *wide = NULL;
	const char *order;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		fail(result, "Window dimensions must be from 1 to 16384");
		return;
	}
	title = copy_string(args[2], &length);
	list = copy_string(args[3], &length);
	wide = title ? widen(title) : NULL;
	if (!title || !list || !wide) {
		fail(result, "Cannot allocate the window title");
		goto done;
	}
	order = list;
	if (!*list || !strcmp(list, "auto")) {
		order = getenv("BUBBLERT_RENDERER");
		if (!order || !*order || !strcmp(order, "auto")) order = default_order;
	}
	close_device();
	if (!open_device((int)w, (int)h, wide, order, (int)flags)) {
		set_bool(result, 0);
		goto done;
	}
	setup_2d();
	set_bool(result, 1);
done:
	free(title);
	free(list);
	free(wide);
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
	WCHAR *wide;
	RECT rect;
	int length;
	set_int(result, 0);
	if (!backend) {
		set_error("Open the main window before creating others");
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
	wide = title ? widen(title) : NULL;
	win = wide ? make_window((int)w, (int)h, wide, (int)flags, owner) : NULL;
	free(title);
	free(wide);
	if (!win) {
		set_error("Cannot create the window (error %lu)", GetLastError());
		return;
	}
	/* Windows may have made it another size. */
	if (GetClientRect(win->hwnd, &rect) && rect.right > 0 && rect.bottom > 0) {
		win->width = rect.right;
		win->height = rect.bottom;
	}
	reason[0] = 0;
	win->target = backend->window_create(win->hwnd, win->width, win->height, reason);
	if (!win->target) {
		destroy_win(win);
		set_error("The %s backend cannot draw in another window. %s", backend->name, reason);
		return;
	}
	set_int(result, win->id);
	if (!(flags & FLAG_HIDDEN)) win_show(win);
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

/* How far the frame goes past the client area on each side (left and top are negative). */
static RECT frame_of(HWND hwnd) {
	RECT rect = {0, 0, 0, 0};
	AdjustWindowRect(&rect, (DWORD)GetWindowLong(hwnd, GWL_STYLE), FALSE);
	return rect;
}

/* resize_window(width, height): the drawing area. Windows may limit it: see get_width. */
METHOD(resize_window) {
	FZInt w = as_int(args[0]), h = as_int(args[1]);
	RECT frame;
	if (!need_window(result)) return;
	if (w < 1 || w > 16384 || h < 1 || h > 16384) {
		fail(result, "Window dimensions must be from 1 to 16384");
		return;
	}
	frame = frame_of(window);
	set_bool(result, SetWindowPos(window, NULL, 0, 0, (int)w + frame.right - frame.left, (int)h + frame.bottom - frame.top,
			SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0);
}

/* move_window(x, y): the drawing area's top-left corner, on the screen. */
METHOD(move_window) {
	RECT frame;
	if (!need_window(result)) return;
	frame = frame_of(window);
	set_bool(result, SetWindowPos(window, NULL, (int)as_int(args[0]) + frame.left, (int)as_int(args[1]) + frame.top, 0, 0,
			SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != 0);
}

/* get_window_position(): [x, y], as move_window takes them. */
METHOD(get_window_position) {
	POINT p = {0, 0};
	FZVariantPtr value;
	set_array(result);
	if (!window) return;
	ClientToScreen(window, &p);
	value = new_variant();
	set_int(value, p.x);
	array_append(result, value);
	set_int(value, p.y);
	array_append(result, value);
	destroy_variant(value);
}

/* center_window(over = 0): over another window or, with 0, on its screen; kept on the screen. */
METHOD(center_window) {
	FZInt over = as_int(args[0]);
	Win *other = over ? win_by_id(over) : NULL;
	MONITORINFO monitor;
	RECT area, rect;
	int w, h, x, y;
	if (!need_window(result)) return;
	if (over && !other) {
		fail(result, "There is no such window");
		return;
	}
	monitor.cbSize = sizeof(monitor);
	if (!GetWindowRect(window, &rect) ||
			!GetMonitorInfo(MonitorFromWindow(other ? other->hwnd : window, MONITOR_DEFAULTTONEAREST), &monitor)) {
		fail(result, "Cannot find the window's screen");
		return;
	}
	area = monitor.rcWork;
	/* A minimized window has no place to be over. */
	if (other && !IsIconic(other->hwnd)) GetWindowRect(other->hwnd, &area);
	w = rect.right - rect.left;
	h = rect.bottom - rect.top;
	x = area.left + (area.right - area.left - w) / 2;
	y = area.top + (area.bottom - area.top - h) / 2;
	if (x + w > monitor.rcWork.right) x = monitor.rcWork.right - w;
	if (y + h > monitor.rcWork.bottom) y = monitor.rcWork.bottom - h;
	if (x < monitor.rcWork.left) x = monitor.rcWork.left;
	if (y < monitor.rcWork.top) y = monitor.rcWork.top;
	set_bool(result, SetWindowPos(window, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != 0);
}

/* get_screen_rect(x, y): [x, y, width, height] of the screen nearest to a point, without the taskbar. */
METHOD(get_screen_rect) {
	MONITORINFO monitor;
	POINT p;
	LONG values[4];
	FZVariantPtr value;
	int i;
	p.x = (LONG)as_int(args[0]);
	p.y = (LONG)as_int(args[1]);
	monitor.cbSize = sizeof(monitor);
	set_array(result);
	if (!GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &monitor)) return;
	values[0] = monitor.rcWork.left;
	values[1] = monitor.rcWork.top;
	values[2] = monitor.rcWork.right - monitor.rcWork.left;
	values[3] = monitor.rcWork.bottom - monitor.rcWork.top;
	value = new_variant();
	for (i = 0; i < 4; ++i) {
		set_int(value, values[i]);
		array_append(result, value);
	}
	destroy_variant(value);
}

/* shape_window(rgb): cuts the pixels of that color, in the frame drawn so far, out of the window:
 * for the corners of a rounded menu. Drawing without such pixels makes it whole again. */
METHOD(shape_window) {
	unsigned char *rgb, key[3], *p;
	RGNDATA *data;
	RECT *rects;
	HRGN region;
	FZInt color = as_int(args[0]);
	int x, y, count = 0, capacity = 0, cut = 0;
	if (!need_window(result)) return;
	key[0] = (unsigned char)(color >> 16);
	key[1] = (unsigned char)(color >> 8);
	key[2] = (unsigned char)color;
	rgb = (unsigned char *)malloc((size_t)width * height * 3);
	if (!rgb || !backend->read_pixels(0, 0, width, height, rgb)) {
		free(rgb);
		fail(result, "Cannot read the pixels");
		return;
	}
	data = NULL;
	for (y = 0, p = rgb; y < height; ++y) {
		for (x = 0; x < width;) {
			int from;
			while (x < width && !memcmp(p + x * 3, key, 3)) {
				++x;
				cut = 1;
			}
			from = x;
			while (x < width && memcmp(p + x * 3, key, 3)) ++x;
			if (x == from) continue;
			if (count == capacity) {
				RGNDATA *grown;
				capacity = capacity ? capacity * 2 : height + 64;
				grown = (RGNDATA *)realloc(data, sizeof(RGNDATAHEADER) + sizeof(RECT) * (size_t)capacity);
				if (!grown) {
					free(data);
					free(rgb);
					fail(result, "Cannot allocate the window's shape");
					return;
				}
				data = grown;
			}
			rects = (RECT *)data->Buffer;
			SetRect(&rects[count++], from, y, x, y + 1);
		}
		p += width * 3;
	}
	free(rgb);
	region = NULL;
	if (cut && count) {
		data->rdh.dwSize = sizeof(RGNDATAHEADER);
		data->rdh.iType = RDH_RECTANGLES;
		data->rdh.nCount = (DWORD)count;
		data->rdh.nRgnSize = 0;
		SetRect(&data->rdh.rcBound, 0, 0, width, height);
		region = ExtCreateRegion(NULL, sizeof(RGNDATAHEADER) + sizeof(RECT) * (DWORD)count, data);
	}
	free(data);
	set_bool(result, SetWindowRgn(window, region, TRUE) != 0); /* the window owns the region now */
}

/* show_window(shown): showing a window also brings it to the front. */
METHOD(show_window) {
	if (!need_window(result)) return;
	if (as_bool(args[0])) {
		win_show(selected);
	} else {
		ShowWindow(window, SW_HIDE);
	}
	set_bool(result, 1);
}

/* enable_window(enabled): a disabled window gets no mouse or keyboard input, as under a dialog. */
METHOD(enable_window) {
	if (!need_window(result)) return;
	EnableWindow(window, as_bool(args[0]) ? TRUE : FALSE);
	set_bool(result, 1);
}

METHOD(is_open) {
	set_bool(result, backend != NULL);
}

METHOD(set_title) {
	int length;
	char *title;
	WCHAR *wide;
	if (!window) {
		fail(result, "Open a window before setting its title");
		return;
	}
	title = copy_string(args[0], &length);
	wide = title ? widen(title) : NULL;
	if (!wide) fail(result, "Cannot allocate the window title");
	else set_bool(result, SetWindowTextW(window, wide) != 0);
	free(title);
	free(wide);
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
	MSG msg;
	Event e;
	FZVariantPtr key, value;
	char name[16];
	if (!window) return;
	while (queue_count < QUEUE_SIZE && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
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
	if (!queue_count) MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)ms, QS_ALLINPUT);
}

/* set_cursor(shape): the mouse pointer over the selected window, numbered as Godot's CursorShape. */
METHOD(set_cursor) {
	static const LPCTSTR shapes[] = {
		IDC_ARROW, IDC_IBEAM, MAKEINTRESOURCE(32649) /* IDC_HAND */, IDC_CROSS, IDC_WAIT, IDC_APPSTARTING, IDC_ARROW,
		IDC_ARROW, IDC_NO, IDC_SIZENS, IDC_SIZEWE, IDC_SIZENESW, IDC_SIZENWSE, IDC_SIZEALL, IDC_SIZENS, IDC_SIZEWE,
		IDC_HELP
	};
	FZInt shape = as_int(args[0]);
	HCURSOR cursor;
	if (shape < 0 || shape >= (FZInt)(sizeof(shapes) / sizeof(shapes[0]))) {
		fail(result, "Unknown cursor shape");
		return;
	}
	cursor = LoadCursor(NULL, shapes[shape]);
	if (!cursor) cursor = LoadCursor(NULL, IDC_ARROW);
	if (selected) selected->cursor = cursor;
	else new_cursor = cursor;
	if (selected && selected->tracking_leave) SetCursor(cursor);
	set_bool(result, 1);
}

METHOD(set_clipboard) {
	int length, ok = 0;
	char *text = copy_string(args[0], &length);
	WCHAR *wide = text ? widen(text) : NULL;
	if (wide) {
		size_t bytes = (wcslen(wide) + 1) * sizeof(WCHAR);
		HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
		if (memory) {
			memcpy(GlobalLock(memory), wide, bytes);
			GlobalUnlock(memory);
			if (OpenClipboard(window)) {
				EmptyClipboard();
				ok = SetClipboardData(CF_UNICODETEXT, memory) != NULL;
				CloseClipboard();
			}
			if (!ok) GlobalFree(memory);
		}
	}
	free(wide);
	free(text);
	if (ok) set_bool(result, 1);
	else fail(result, "Cannot write to the clipboard");
}

METHOD(get_clipboard) {
	HANDLE memory;
	set_string(result, "", 0);
	if (!OpenClipboard(window)) return;
	memory = GetClipboardData(CF_UNICODETEXT);
	if (memory) {
		const WCHAR *wide = (const WCHAR *)GlobalLock(memory);
		int n = wide ? WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL) : 0;
		char *text = n > 0 ? (char *)malloc((size_t)n) : NULL;
		if (text) {
			WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, n, NULL, NULL);
			set_string(result, text, n - 1);
			free(text);
		}
		if (wide) GlobalUnlock(memory);
	}
	CloseClipboard();
}

/* Whether Windows 10 and later are set to dark apps; false on older ones. */
METHOD(is_dark_mode) {
	HKEY key;
	DWORD light = 1, size = sizeof(light), type = 0;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
				KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
		if (RegQueryValueExW(key, L"AppsUseLightTheme", NULL, &type, (BYTE *)&light, &size) != ERROR_SUCCESS ||
				type != REG_DWORD) {
			light = 1;
		}
		RegCloseKey(key);
	}
	set_bool(result, light == 0);
}

METHOD(present) {
	if (!backend) fail(result, "Open a window before presenting");
	else if (!backend->present()) fail(result, "Presenting the frame failed");
	else set_bool(result, 1);
}

METHOD(get_pixel) {
	FZInt x = as_int(args[0]), y = as_int(args[1]);
	set_int(result, -1);
	if (!backend) set_error("Open a window before reading pixels");
	else if (x >= 0 && y >= 0 && x < width && y < height) {
		unsigned char p[3];
		if (backend->read_pixels((int)x, (int)y, 1, 1, p)) set_int(result, (p[0] << 16) | (p[1] << 8) | p[2]);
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
	if (rgb && backend->read_pixels((int)x, (int)y, (int)w, (int)h, rgb)) set_string(result, (const char *)rgb, (int)(w * h * 3));
	else set_error("Cannot read the pixels");
	free(rgb);
}

METHOD(get_ticks) {
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	set_int(result, clock_rate.QuadPart ? (FZInt)((now.QuadPart - clock_start.QuadPart) * 1000 / clock_rate.QuadPart)
			: (FZInt)GetTickCount());
}

METHOD(delay) {
	FZInt ms = as_int(args[0]);
	if (ms < 0 || ms > INT_MAX) {
		fail(result, "Delay must be between 0 and 2147483647 milliseconds");
		return;
	}
	Sleep((DWORD)ms);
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
	backend->draw(&s, primitive, NULL, v, count, indices, index_count);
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
	short width, height, left, top, advance;
	unsigned atlas_serial; /* the atlas filling the bitmap is in */
} Glyph;

/* A font at one size, with the glyphs used so far in an atlas texture (white, with coverage
 * as alpha). A full atlas grows, up to ATLAS_MAX, and then starts over. */
typedef struct {
	RdFont *font;
	int ascent, descent;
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
	if (!rd_font_glyph(f->font, codepoint, &r)) return NULL;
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
	WCHAR *family = NULL;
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
	if (!is_file) family = widen(source);
	message[0] = 0;
	font = is_file || family ? rd_font_open(family, is_file ? (unsigned char *)source : NULL, length, (int)size,
			(int)weight, as_bool(args[3]) ? 1 : 0, message) : NULL;
	free(source);
	free(family);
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
		float x0, y0, x1, y1, u, v, k = 1.0f / f->atlas->width;
		RdVertex *q = text_vertices + quads * 4;
		int i;
		if (!g->used) continue;
		x0 = pen + g->left;
		y0 = base - g->top;
		x1 = x0 + g->width;
		y1 = y0 + g->height;
		pen += g->advance;
		if (!g->width || g->atlas_serial != f->serial || x1 <= left || x0 >= right || y1 <= top_ || y0 >= bottom) continue;
		u = g->x - x0; /* texture x = screen x + u */
		v = g->y - y0;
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
		{"get_ticks", get_ticks, 'i', "", NULL},
		{"delay", delay, 'b', "i", NULL},
		{"get_error", get_error, 's', "", NULL},
		{"begin_2d", begin_2d, 'b', "", NULL},
		{"begin_3d", begin_3d, 'b', "fff", "60.0 0.1 1000.0"},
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
	QueryPerformanceFrequency(&clock_rate);
	QueryPerformanceCounter(&clock_start);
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
	if (class_registered) UnregisterClassW(window_class, rd_module);
	class_registered = 0;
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
