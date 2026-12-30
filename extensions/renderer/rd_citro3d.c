/* rd_citro3d.c - the Nintendo 3DS backend, over citro3d and extensions/3ds.
 *
 * The window is drawn into a texture that has its size, up to 1024 by 512 pixels, and ctr_show puts
 * that on the screens. A larger window has fewer pixels than units.
 *
 * What the GPU (a PICA200) does its own way:
 * - Clip-space z goes from -w to 0. The depth buffer has 1 at the near plane, and is cleared to 0.
 * - Textures are powers of two from 8 to 1024, in tiles of 8 by 8 pixels. The first row in memory is
 *   the top, for textures and for what is drawn into them.
 * - It has no lines: each becomes two triangles here.
 */
#include "rd.h"
#include "../3ds/ctr_host.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef char vertices_must_match[sizeof(CtrVertex) == sizeof(RdVertex) ? 1 : -1];

#define TARGET_MAX_WIDTH 1024
#define TARGET_MAX_PIXELS (1024 * 512) /* color and depth have to fit in a bank of video memory each */

typedef struct {
	RdVertex *vertices; /* linear memory, which the GPU reads */
	unsigned short *indices;
	int vertex_count, index_count;
} CtrMesh;

static C3D_Tex image;
static C3D_RenderTarget *target;
static int window_w, window_h; /* what the core has */
static int pixels_w, pixels_h; /* what is drawn */
static int vsync_on;

/* ------------------------------------------------------------------ the window */

static void target_free(void) {
	/* The GPU may still draw there. */
	ctr_frame_end();
	ctr_frame_begin();
	ctr_frame_end();
	if (target) {
		C3D_RenderTargetDelete(target);
		C3D_TexDelete(&image);
	}
	target = NULL;
}

static int target_make(int width, int height) {
	int w, h;
	float scale = 1;
	if (width > TARGET_MAX_WIDTH) scale = (float)TARGET_MAX_WIDTH / width;
	if (height * scale > TARGET_MAX_WIDTH) scale = (float)TARGET_MAX_WIDTH / height;
	for (;;) {
		pixels_w = (int)(width * scale + 0.5f);
		pixels_h = (int)(height * scale + 0.5f);
		if (pixels_w < 1) pixels_w = 1;
		if (pixels_h < 1) pixels_h = 1;
		w = ctr_texture_side(pixels_w);
		h = ctr_texture_side(pixels_h);
		if (w && h && w * h <= TARGET_MAX_PIXELS) break;
		scale *= 0.98f;
	}
	window_w = width;
	window_h = height;
	/* Smaller ones do not make a frame buffer. */
	if (w < 64) w = 64;
	if (h < 64) h = 64;
	if (!C3D_TexInitVRAM(&image, (u16)w, (u16)h, GPU_RGBA8)) return 0;
	C3D_TexSetFilter(&image, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetWrap(&image, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	target = C3D_RenderTargetCreateFromTex(&image, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH24_STENCIL8);
	if (!target) {
		C3D_TexDelete(&image);
		return 0;
	}
	C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x000000FF, 0);
	ctr_screens_resize(width, height);
	return 1;
}

static int ctr_open(RdWindow window, int width, int height, int vsync, RdInfo *info, char *error) {
	if (!ctr_screens_open(width, height)) {
		rd_set_error(error, "The GPU is in use, or there is too little memory");
		return 0;
	}
	if (!target_make(width, height)) {
		ctr_screens_close();
		rd_set_error(error, "There is too little video memory");
		return 0;
	}
	vsync_on = vsync;
	strcpy(info->vendor, "Nintendo");
	strcpy(info->renderer, "PICA200");
	strcpy(info->version, "citro3d");
	info->max_texture_size = 1024;
	info->npot = 0;
	return 1;
}

static void ctr_close(void) {
	target_free();
	ctr_screens_close();
}

static int ctr_resize(int width, int height) {
	target_free();
	return target_make(width, height);
}

/* ------------------------------------------------------------------ drawing */

/* Room in the frame, whose drawing goes to the window. */
static void *begin(size_t bytes) {
	void *memory;
	if (!target) return NULL;
	memory = ctr_frame_alloc(bytes);
	if (!memory) return NULL;
	C3D_FrameDrawOn(target);
	C3D_SetViewport(0, (u32)(image.height - pixels_h), (u32)pixels_w, (u32)pixels_h);
	return memory;
}

static void set_plain_transform(void) {
	float m[16] = {0};
	m[0] = m[5] = m[10] = m[15] = 1;
	ctr_set_transform(m);
	C3D_BoolUnifSet(GPU_VERTEX_SHADER, ctr_uniforms.lighting, false);
}

static u32 to_color(const float *rgba) {
	u32 out = 0;
	int i;
	static const int shifts[4] = {16, 8, 0, 24};
	for (i = 0; i < 4; ++i) {
		float f = rgba[i];
		out |= (u32)(f <= 0 ? 0 : f >= 1 ? 255 : (int)(f * 255 + 0.5f)) << shifts[i];
	}
	return out;
}

/* Clearing between draws would split the frame, so a large triangle does it. */
static void ctr_clear(const float rgba[4], int color, int depth) {
	CtrVertex *v;
	int i;
	if ((!color && !depth) || !(v = (CtrVertex *)begin(sizeof(CtrVertex) * 3))) return;
	memset(v, 0, sizeof(CtrVertex) * 3);
	for (i = 0; i < 3; ++i) {
		v[i].x = i == 1 ? 3.0f : -1.0f;
		v[i].y = i == 2 ? 3.0f : -1.0f;
		v[i].color = to_color(rgba);
	}
	ctr_bind_shader(v);
	set_plain_transform();
	ctr_set_vector(ctr_uniforms.tint, 1, 1, 1, 1);
	ctr_set_texture(NULL);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	C3D_DepthTest(true, GPU_ALWAYS, (color ? GPU_WRITE_COLOR : 0) | (depth ? GPU_WRITE_DEPTH : 0));
	C3D_DrawArrays(GPU_TRIANGLES, 0, 3);
}

static void set_state(const RdState *s) {
	int write = GPU_WRITE_COLOR | (s->depth_test && s->depth_write ? GPU_WRITE_DEPTH : 0);
	ctr_set_vector(ctr_uniforms.tint, s->tint[0], s->tint[1], s->tint[2], s->tint[3]);
	ctr_set_texture((C3D_Tex *)s->texture);
	C3D_DepthTest(s->depth_test != 0, GPU_GEQUAL, (GPU_WRITEMASK)write);
	switch (s->blend) {
		case RD_BLEND_ALPHA:
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
					GPU_ONE_MINUS_SRC_ALPHA);
			break;
		case RD_BLEND_ADD:
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
			break;
		case RD_BLEND_MULTIPLY:
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ZERO, GPU_DST_COLOR, GPU_ZERO);
			break;
		default:
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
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

/* From the core's matrices to the GPU's clip space: z from [-w, w] to [-w, 0]. */
static void make_transform(const RdState *s, float *out) {
	float t[16];
	int c;
	multiply4(t, s->projection, s->view);
	multiply4(out, t, s->model);
	for (c = 0; c < 4; ++c) out[c * 4 + 2] = (out[c * 4 + 2] - out[c * 4 + 3]) * 0.5f;
}

static void to_clip(const float *m, const RdVertex *v, float *out) {
	int r;
	for (r = 0; r < 4; ++r) out[r] = m[r] * v->x + m[4 + r] * v->y + m[8 + r] * v->z + m[12 + r];
}

/* Each line becomes a rectangle that is one pixel wide on the screen. */
static void draw_lines(const RdState *s, const RdVertex *vertices, int vertex_count, const unsigned short *indices,
		int index_count) {
	int count = (indices ? index_count : vertex_count) / 2, used = 0, i, k;
	float m[16], unit_x = 2.0f / pixels_w, unit_y = 2.0f / pixels_h;
	CtrVertex *out;
	if (count < 1 || !(out = (CtrVertex *)begin(sizeof(CtrVertex) * 6 * (size_t)count))) return;
	make_transform(s, m);
	for (i = 0; i < count; ++i) {
		const RdVertex *ends[2];
		float clip[2][4], dx, dy, length, nx, ny;
		static const unsigned char order[6] = {0, 1, 2, 2, 1, 3};
		CtrVertex corner[4];
		for (k = 0; k < 2; ++k) {
			ends[k] = &vertices[indices ? indices[i * 2 + k] : i * 2 + k];
			to_clip(m, ends[k], clip[k]);
		}
		/* The part in front of the near plane, where z = -w. */
		{
			float a = clip[0][2] + clip[0][3], b = clip[1][2] + clip[1][3];
			if (a < 0 && b < 0) continue;
			if (a < 0 || b < 0) {
				int behind = a < 0 ? 0 : 1;
				float t = a / (a - b);
				float cut[4];
				for (k = 0; k < 4; ++k) cut[k] = clip[0][k] + (clip[1][k] - clip[0][k]) * t;
				memcpy(clip[behind], cut, sizeof(cut));
			}
		}
		if (clip[0][3] <= 1e-6f || clip[1][3] <= 1e-6f) continue;
		for (k = 0; k < 2; ++k) {
			clip[k][0] /= clip[k][3];
			clip[k][1] /= clip[k][3];
			clip[k][2] /= clip[k][3];
		}
		dx = (clip[1][0] - clip[0][0]) / unit_x;
		dy = (clip[1][1] - clip[0][1]) / unit_y;
		length = sqrtf(dx * dx + dy * dy);
		if (length < 1e-6f) continue;
		nx = -dy / length * 0.5f * unit_x;
		ny = dx / length * 0.5f * unit_y;
		for (k = 0; k < 4; ++k) {
			const float *p = clip[k >> 1];
			float side = k & 1 ? 1.0f : -1.0f;
			memcpy(&corner[k], ends[k >> 1], sizeof(CtrVertex));
			corner[k].x = p[0] + nx * side;
			corner[k].y = p[1] + ny * side;
			corner[k].z = p[2];
		}
		for (k = 0; k < 6; ++k) out[used++] = corner[order[k]];
	}
	if (!used) return;
	ctr_bind_shader(out);
	set_plain_transform();
	set_state(s);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_DrawArrays(GPU_TRIANGLES, 0, used);
}

static void ctr_draw(const RdState *s, int primitive, RdHandle handle, const RdVertex *vertices, int vertex_count,
		const unsigned short *indices, int index_count) {
	const CtrMesh *mesh = (const CtrMesh *)handle;
	float m[16];
	int r;
	if (mesh) {
		vertices = mesh->vertices;
		vertex_count = mesh->vertex_count;
		indices = mesh->indices;
		index_count = mesh->index_count;
	}
	if (!index_count) indices = NULL;
	if (vertex_count < 1) return;
	if (primitive == RD_LINES) {
		draw_lines(s, vertices, vertex_count, indices, index_count);
		return;
	}
	if (mesh) {
		if (!begin(0)) return;
	} else {
		size_t vertex_bytes = sizeof(RdVertex) * (size_t)vertex_count, index_bytes = sizeof(short) * (size_t)index_count;
		u8 *memory = (u8 *)begin(vertex_bytes + index_bytes);
		if (!memory) return;
		memcpy(memory, vertices, vertex_bytes);
		vertices = (const RdVertex *)memory;
		if (indices) {
			memcpy(memory + vertex_bytes, indices, index_bytes);
			indices = (const unsigned short *)(memory + vertex_bytes);
		}
	}
	ctr_bind_shader((const CtrVertex *)vertices);
	make_transform(s, m);
	ctr_set_transform(m);
	C3D_BoolUnifSet(GPU_VERTEX_SHADER, ctr_uniforms.lighting, s->lighting != 0);
	if (s->lighting) {
		for (r = 0; r < 3; ++r) ctr_set_vector(ctr_uniforms.normal + r, s->normal[r], s->normal[3 + r], s->normal[6 + r], 0);
		ctr_set_vector(ctr_uniforms.light_dir, -s->light_dir[0], -s->light_dir[1], -s->light_dir[2], 0);
		ctr_set_vector(ctr_uniforms.light_color, s->light_color[0], s->light_color[1], s->light_color[2], 0);
		ctr_set_vector(ctr_uniforms.ambient, s->ambient[0], s->ambient[1], s->ambient[2], 0);
	}
	set_state(s);
	C3D_CullFace(s->cull == RD_CULL_BACK ? GPU_CULL_BACK_CCW : s->cull == RD_CULL_FRONT ? GPU_CULL_FRONT_CCW : GPU_CULL_NONE);
	if (indices) C3D_DrawElements(GPU_TRIANGLES, index_count / 3 * 3, C3D_UNSIGNED_SHORT, indices);
	else C3D_DrawArrays(GPU_TRIANGLES, 0, vertex_count / 3 * 3);
}

/* ------------------------------------------------------------------ textures and meshes */

/* Where a pixel is in tiled memory. The bits of x and y alternate inside a tile. */
static size_t tiled(int x, int y, int width) {
	static const unsigned char spread[8] = {0, 1, 4, 5, 16, 17, 20, 21};
	return (size_t)((y >> 3) * (width >> 3) + (x >> 3)) * 64 + spread[x & 7] + spread[y & 7] * 2;
}

static RdHandle ctr_texture_create(int width, int height, const unsigned char *rgba, int smooth) {
	C3D_Tex *t = (C3D_Tex *)calloc(1, sizeof(C3D_Tex));
	/* The core gives powers of two. Those below 8 are repeated, as texture coordinates past 1 do. */
	int w = width < 8 ? 8 : width, h = height < 8 ? 8 : height, x, y;
	GPU_TEXTURE_FILTER_PARAM filter = smooth ? GPU_LINEAR : GPU_NEAREST;
	u32 *out;
	if (!t || !C3D_TexInit(t, (u16)w, (u16)h, GPU_RGBA8)) {
		free(t);
		return NULL;
	}
	out = (u32 *)t->data;
	for (y = 0; y < h; ++y) {
		const unsigned char *row = rgba + (size_t)(y * height / h) * width * 4;
		for (x = 0; x < w; ++x) {
			const unsigned char *p = row + (size_t)(x * width / w) * 4;
			out[tiled(x, y, w)] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
		}
	}
	C3D_TexFlush(t);
	C3D_TexSetFilter(t, filter, filter);
	C3D_TexSetWrap(t, GPU_REPEAT, GPU_REPEAT);
	return t;
}

static void ctr_texture_destroy(RdHandle handle) {
	C3D_Tex *t = (C3D_Tex *)handle;
	if (!t) return;
	ctr_free_later(t->data);
	free(t);
}

static void ctr_mesh_destroy(RdHandle handle) {
	CtrMesh *m = (CtrMesh *)handle;
	if (!m) return;
	ctr_free_later(m->vertices);
	ctr_free_later(m->indices);
	free(m);
}

static RdHandle ctr_mesh_create(const RdVertex *vertices, int vertex_count, const unsigned short *indices, int index_count) {
	CtrMesh *m = (CtrMesh *)calloc(1, sizeof(CtrMesh));
	if (!m) return NULL;
	m->vertices = (RdVertex *)linearAlloc(sizeof(RdVertex) * (size_t)vertex_count);
	if (index_count) m->indices = (unsigned short *)linearAlloc(sizeof(short) * (size_t)index_count);
	if (!m->vertices || (index_count && !m->indices)) {
		ctr_mesh_destroy(m);
		return NULL;
	}
	memcpy(m->vertices, vertices, sizeof(RdVertex) * (size_t)vertex_count);
	if (index_count) memcpy(m->indices, indices, sizeof(short) * (size_t)index_count);
	m->vertex_count = vertex_count;
	m->index_count = index_count;
	return m;
}

/* ------------------------------------------------------------------ frames */

static int ctr_read_pixels(int x, int y, int w, int h, unsigned char *rgb) {
	const u32 *pixels = (const u32 *)image.data;
	int i, j;
	if (!target || x < 0 || y < 0 || x + w > window_w || y + h > window_h) return 0;
	/* Beginning another frame waits for this one. */
	ctr_frame_end();
	ctr_frame_begin();
	GSPGPU_InvalidateDataCache(image.data, image.size);
	for (j = y; j < y + h; ++j) {
		int py = (2 * j + 1) * pixels_h / (2 * window_h);
		for (i = x; i < x + w; ++i, rgb += 3) {
			u32 p = pixels[tiled((2 * i + 1) * pixels_w / (2 * window_w), py, image.width)];
			rgb[0] = (unsigned char)(p >> 24);
			rgb[1] = (unsigned char)(p >> 16);
			rgb[2] = (unsigned char)(p >> 8);
		}
	}
	return 1;
}

static int ctr_present(void) {
	if (!target) return 0;
	ctr_show(&image, pixels_w, pixels_h, vsync_on);
	return 1;
}

/* An app has one window (see rd_sys_embedded). */
static RdHandle ctr_window_create(RdWindow window, int width, int height, char *error) {
	rd_set_error(error, "There is one window on a 3DS");
	return NULL;
}

static void ctr_window_destroy(RdHandle handle) {
}

static int ctr_window_select(RdHandle handle) {
	return !handle;
}

const RdBackend rd_citro3d_backend = {
	"citro3d", ctr_open, ctr_close, ctr_resize, ctr_clear, ctr_texture_create, ctr_texture_destroy,
	ctr_mesh_create, ctr_mesh_destroy, ctr_draw, ctr_read_pixels, ctr_present,
	ctr_window_create, ctr_window_destroy, ctr_window_select
};
