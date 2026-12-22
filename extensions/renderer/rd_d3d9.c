/* rd_d3d9.c - the Direct3D 9 backend, on the fixed-function pipeline (every Direct3D 9
 * device has it, and shaders would need D3DX to compile them).
 *
 * d3d9.dll is loaded when a window opens, so the extension also loads where DirectX 9 is not
 * installed (Windows 2000 as shipped); the backend then just reports that it is missing.
 *
 * The core's matrices are column-major for column vectors, which is the same memory as
 * Direct3D's row-major matrices for row vectors, so they are passed as they are. Only the
 * projection changes: clip-space z goes from 0 to w instead of -w to w, and Direct3D 9 puts
 * pixel centers half a pixel away from where OpenGL does.
 */
#define COBJMACROS
#define CINTERFACE
#include "rd.h"
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FVF (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)

typedef IDirect3D9 *(WINAPI *PFNDIRECT3DCREATE9)(UINT version);

static HMODULE d3d9_dll;
static IDirect3D9 *d3d;
static IDirect3DDevice9 *device;
static D3DPRESENT_PARAMETERS pp;
static int in_scene, lost;

/* A window besides the main one: a swap chain and depth buffer on the same device. */
typedef struct D3dTarget {
	HWND window;
	int width, height;
	IDirect3DSwapChain9 *chain; /* NULL after a failure, until the next reset or resize */
	IDirect3DSurface9 *depth;
	struct D3dTarget *next;
} D3dTarget;

static D3dTarget *targets, *selected; /* selected is NULL for the main window */
static IDirect3DSurface9 *main_depth;

typedef struct {
	IDirect3DTexture9 *texture;
	int smooth;
} D3dTexture;

typedef struct {
	IDirect3DVertexBuffer9 *vb;
	IDirect3DIndexBuffer9 *ib;
	int vertex_count, index_count;
} D3dMesh;

static void default_states(void) {
	D3DMATERIAL9 material;
	memset(&material, 0, sizeof(material));
	material.Diffuse.r = material.Diffuse.g = material.Diffuse.b = material.Diffuse.a = 1;
	material.Ambient = material.Diffuse;
	IDirect3DDevice9_SetMaterial(device, &material);
	IDirect3DDevice9_SetFVF(device, FVF);
	IDirect3DDevice9_SetRenderState(device, D3DRS_NORMALIZENORMALS, TRUE);
	IDirect3DDevice9_SetRenderState(device, D3DRS_COLORVERTEX, TRUE);
	IDirect3DDevice9_SetRenderState(device, D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
	IDirect3DDevice9_SetRenderState(device, D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_COLOR1);
	IDirect3DDevice9_SetRenderState(device, D3DRS_SPECULARENABLE, FALSE);
	IDirect3DDevice9_SetRenderState(device, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	IDirect3DDevice9_SetRenderState(device, D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
	IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, FALSE);
	IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
	IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
	IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	/* Stage 1 applies the tint, kept in the texture factor. */
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_COLOROP, D3DTOP_MODULATE);
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_COLORARG1, D3DTA_CURRENT);
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_COLORARG2, D3DTA_TFACTOR);
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_ALPHAARG1, D3DTA_CURRENT);
	IDirect3DDevice9_SetTextureStageState(device, 1, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
	IDirect3DDevice9_SetTextureStageState(device, 2, D3DTSS_COLOROP, D3DTOP_DISABLE);
	IDirect3DDevice9_SetTextureStageState(device, 2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

static void target_release(D3dTarget *t) {
	if (t->depth) IDirect3DSurface9_Release(t->depth);
	if (t->chain) IDirect3DSwapChain9_Release(t->chain);
	t->depth = NULL;
	t->chain = NULL;
}

static HRESULT target_acquire(D3dTarget *t) {
	D3DPRESENT_PARAMETERS p = pp;
	HRESULT hr;
	p.BackBufferWidth = t->width;
	p.BackBufferHeight = t->height;
	p.hDeviceWindow = t->window;
	p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
	hr = IDirect3DDevice9_CreateAdditionalSwapChain(device, &p, &t->chain);
	if (FAILED(hr)) t->chain = NULL;
	else {
		hr = IDirect3DDevice9_CreateDepthStencilSurface(device, t->width, t->height, pp.AutoDepthStencilFormat,
				D3DMULTISAMPLE_NONE, 0, TRUE, &t->depth, NULL);
		if (FAILED(hr)) {
			t->depth = NULL;
			target_release(t);
		}
	}
	return hr;
}

/* Points the device at a window's buffers. Setting the render target sets the viewport too. */
static int bind_target(D3dTarget *t) {
	IDirect3DSurface9 *back = NULL;
	HRESULT hr;
	if (t && !t->chain) return 0;
	hr = t ? IDirect3DSwapChain9_GetBackBuffer(t->chain, 0, D3DBACKBUFFER_TYPE_MONO, &back)
			: IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
	if (FAILED(hr)) return 0;
	hr = IDirect3DDevice9_SetRenderTarget(device, 0, back);
	IDirect3DSurface9_Release(back);
	IDirect3DDevice9_SetDepthStencilSurface(device, t ? t->depth : main_depth);
	return SUCCEEDED(hr);
}

/* Resets the device to pp. Swap chains and depth buffers do not survive it; managed textures do. */
static int reset_device(void) {
	D3dTarget *t;
	bind_target(NULL);
	for (t = targets; t; t = t->next) target_release(t);
	if (main_depth) IDirect3DSurface9_Release(main_depth);
	main_depth = NULL;
	if (FAILED(IDirect3DDevice9_Reset(device, &pp))) return 0;
	default_states();
	if (FAILED(IDirect3DDevice9_GetDepthStencilSurface(device, &main_depth))) main_depth = NULL;
	for (t = targets; t; t = t->next) target_acquire(t);
	bind_target(selected);
	return 1;
}

static void release_all(void) {
	if (main_depth) IDirect3DSurface9_Release(main_depth);
	main_depth = NULL;
	selected = NULL;
	if (device) IDirect3DDevice9_Release(device);
	if (d3d) IDirect3D9_Release(d3d);
	if (d3d9_dll) FreeLibrary(d3d9_dll);
	device = NULL;
	d3d = NULL;
	d3d9_dll = NULL;
	in_scene = lost = 0;
}

static int d3d9_open(HWND window, int width, int height, int vsync, RdInfo *info, char *error) {
	PFNDIRECT3DCREATE9 create;
	D3DCAPS9 caps;
	D3DDISPLAYMODE mode;
	D3DADAPTER_IDENTIFIER9 id;
	DWORD behavior;
	HRESULT hr;
	d3d9_dll = LoadLibraryA("d3d9.dll");
	if (!d3d9_dll) {
		rd_set_error(error, "Direct3D 9 is not installed (d3d9.dll was not found)");
		return 0;
	}
	create = (PFNDIRECT3DCREATE9)GetProcAddress(d3d9_dll, "Direct3DCreate9");
	d3d = create ? create(D3D_SDK_VERSION) : NULL;
	if (!d3d) {
		rd_set_error(error, "Direct3DCreate9 failed");
		release_all();
		return 0;
	}
	if (FAILED(IDirect3D9_GetDeviceCaps(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps)) ||
			FAILED(IDirect3D9_GetAdapterDisplayMode(d3d, D3DADAPTER_DEFAULT, &mode))) {
		rd_set_error(error, "No Direct3D 9 hardware device");
		release_all();
		return 0;
	}
	memset(&pp, 0, sizeof(pp));
	pp.BackBufferWidth = width;
	pp.BackBufferHeight = height;
	pp.BackBufferFormat = mode.Format;
	pp.BackBufferCount = 1;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
	pp.hDeviceWindow = window;
	pp.Windowed = TRUE;
	pp.EnableAutoDepthStencil = TRUE;
	pp.AutoDepthStencilFormat = D3DFMT_D24S8;
	if (FAILED(IDirect3D9_CheckDepthStencilMatch(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, mode.Format, mode.Format,
			D3DFMT_D24S8))) {
		pp.AutoDepthStencilFormat = D3DFMT_D16;
	}
	pp.PresentationInterval = vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
	/* Keep the FPU in double precision: Lua's numbers are doubles. */
	behavior = D3DCREATE_FPU_PRESERVE;
	behavior |= (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) ? D3DCREATE_HARDWARE_VERTEXPROCESSING
			: D3DCREATE_SOFTWARE_VERTEXPROCESSING;
	hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, behavior, &pp, &device);
	if (FAILED(hr) && (behavior & D3DCREATE_HARDWARE_VERTEXPROCESSING)) {
		behavior = D3DCREATE_FPU_PRESERVE | D3DCREATE_SOFTWARE_VERTEXPROCESSING;
		hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, behavior, &pp, &device);
	}
	if (FAILED(hr)) {
		device = NULL;
		rd_set_error(error, "Cannot create a Direct3D 9 device (0x%08lx)", (unsigned long)hr);
		release_all();
		return 0;
	}
	memset(&id, 0, sizeof(id));
	IDirect3D9_GetAdapterIdentifier(d3d, D3DADAPTER_DEFAULT, 0, &id);
	_snprintf(info->vendor, sizeof(info->vendor) - 1, "0x%04lx", (unsigned long)id.VendorId);
	strncpy(info->renderer, id.Description, sizeof(info->renderer) - 1);
	_snprintf(info->version, sizeof(info->version) - 1, "Direct3D 9 (%s %u.%u.%u.%u)", id.Driver,
			(unsigned)HIWORD(id.DriverVersion.HighPart), (unsigned)LOWORD(id.DriverVersion.HighPart),
			(unsigned)HIWORD(id.DriverVersion.LowPart), (unsigned)LOWORD(id.DriverVersion.LowPart));
	info->max_texture_size = (int)(caps.MaxTextureWidth < caps.MaxTextureHeight ? caps.MaxTextureWidth
			: caps.MaxTextureHeight);
	/* Non-power-of-two textures that can wrap. */
	info->npot = !(caps.TextureCaps & D3DPTEXTURECAPS_POW2);
	default_states();
	if (FAILED(IDirect3DDevice9_GetDepthStencilSurface(device, &main_depth))) main_depth = NULL;
	return 1;
}

static void d3d9_close(void) {
	release_all();
}

/* Makes the device usable again after it was lost (another program went full screen,
 * the screen was locked, ...). Managed resources survive a Reset. */
static int ready(void) {
	HRESULT hr;
	if (!device) return 0;
	if (!lost) return 1;
	hr = IDirect3DDevice9_TestCooperativeLevel(device);
	if (hr == D3DERR_DEVICENOTRESET && reset_device()) {
		lost = 0;
	} else if (hr == D3D_OK) {
		lost = 0;
	}
	return !lost;
}

static int begin(void) {
	if (!ready() || (selected && !selected->chain)) return 0;
	if (!in_scene && SUCCEEDED(IDirect3DDevice9_BeginScene(device))) in_scene = 1;
	return in_scene;
}

static void end(void) {
	if (in_scene) IDirect3DDevice9_EndScene(device);
	in_scene = 0;
}

static int d3d9_resize(int width, int height) {
	if (!device || width < 1 || height < 1) return 0;
	end();
	if (selected) {
		selected->width = width;
		selected->height = height;
		if (lost) return 0; /* the reset makes it */
		bind_target(NULL);
		target_release(selected);
		return SUCCEEDED(target_acquire(selected)) && bind_target(selected);
	}
	pp.BackBufferWidth = width;
	pp.BackBufferHeight = height;
	if (!reset_device()) {
		lost = 1;
		return 0;
	}
	return 1;
}

static D3DCOLOR to_d3dcolor(const float *c, float alpha) {
	int i, v[4];
	for (i = 0; i < 4; ++i) {
		float f = i < 3 ? c[i] : alpha;
		v[i] = f <= 0 ? 0 : f >= 1 ? 255 : (int)(f * 255 + 0.5f);
	}
	return D3DCOLOR_ARGB(v[3], v[0], v[1], v[2]);
}

static void d3d9_clear(const float rgba[4], int color, int depth) {
	DWORD flags = (color ? D3DCLEAR_TARGET : 0) | (depth ? D3DCLEAR_ZBUFFER : 0);
	if (!begin() || !flags) return;
	if (depth && pp.AutoDepthStencilFormat == D3DFMT_D24S8) flags |= D3DCLEAR_STENCIL;
	IDirect3DDevice9_Clear(device, 0, NULL, flags, to_d3dcolor(rgba, rgba[3]), 1.0f, 0);
}

static RdHandle d3d9_texture_create(int width, int height, const unsigned char *rgba, int smooth) {
	D3dTexture *t;
	D3DLOCKED_RECT rect;
	int x, y;
	if (!device) return NULL;
	t = (D3dTexture *)calloc(1, sizeof(D3dTexture));
	if (!t) return NULL;
	if (FAILED(IDirect3DDevice9_CreateTexture(device, width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
			&t->texture, NULL))) {
		free(t);
		return NULL;
	}
	if (FAILED(IDirect3DTexture9_LockRect(t->texture, 0, &rect, NULL, 0))) {
		IDirect3DTexture9_Release(t->texture);
		free(t);
		return NULL;
	}
	for (y = 0; y < height; ++y) {
		unsigned char *row = (unsigned char *)rect.pBits + y * rect.Pitch;
		const unsigned char *src = rgba + (size_t)y * width * 4;
		for (x = 0; x < width; ++x) {
			row[x * 4 + 0] = src[x * 4 + 2];
			row[x * 4 + 1] = src[x * 4 + 1];
			row[x * 4 + 2] = src[x * 4 + 0];
			row[x * 4 + 3] = src[x * 4 + 3];
		}
	}
	IDirect3DTexture9_UnlockRect(t->texture, 0);
	t->smooth = smooth;
	return t;
}

static void d3d9_texture_destroy(RdHandle handle) {
	D3dTexture *t = (D3dTexture *)handle;
	if (t) {
		if (device && t->texture) IDirect3DTexture9_Release(t->texture);
		free(t);
	}
}

static RdHandle d3d9_mesh_create(const RdVertex *vertices, int vertex_count, const unsigned short *indices,
		int index_count) {
	D3dMesh *m;
	void *p;
	if (!device) return NULL;
	m = (D3dMesh *)calloc(1, sizeof(D3dMesh));
	if (!m) return NULL;
	if (FAILED(IDirect3DDevice9_CreateVertexBuffer(device, sizeof(RdVertex) * vertex_count, D3DUSAGE_WRITEONLY, FVF,
			D3DPOOL_MANAGED, &m->vb, NULL)) || FAILED(IDirect3DVertexBuffer9_Lock(m->vb, 0, 0, &p, 0))) {
		goto fail;
	}
	memcpy(p, vertices, sizeof(RdVertex) * vertex_count);
	IDirect3DVertexBuffer9_Unlock(m->vb);
	if (index_count) {
		if (FAILED(IDirect3DDevice9_CreateIndexBuffer(device, sizeof(unsigned short) * index_count, D3DUSAGE_WRITEONLY,
				D3DFMT_INDEX16, D3DPOOL_MANAGED, &m->ib, NULL)) || FAILED(IDirect3DIndexBuffer9_Lock(m->ib, 0, 0, &p, 0))) {
			goto fail;
		}
		memcpy(p, indices, sizeof(unsigned short) * index_count);
		IDirect3DIndexBuffer9_Unlock(m->ib);
	}
	m->vertex_count = vertex_count;
	m->index_count = index_count;
	return m;
fail:
	if (m->vb) IDirect3DVertexBuffer9_Release(m->vb);
	if (m->ib) IDirect3DIndexBuffer9_Release(m->ib);
	free(m);
	return NULL;
}

static void d3d9_mesh_destroy(RdHandle handle) {
	D3dMesh *m = (D3dMesh *)handle;
	if (m) {
		if (device) {
			if (m->vb) IDirect3DVertexBuffer9_Release(m->vb);
			if (m->ib) IDirect3DIndexBuffer9_Release(m->ib);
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

static void d3d9_draw(const RdState *s, int primitive, RdHandle mesh, const RdVertex *vertices, int vertex_count,
		const unsigned short *indices, int index_count) {
	D3DPRIMITIVETYPE type = primitive == RD_LINES ? D3DPT_LINELIST : D3DPT_TRIANGLELIST;
	int per = primitive == RD_LINES ? 2 : 3;
	float fix[16], projection[16];
	D3dMesh *m = (D3dMesh *)mesh;
	if (!begin()) return;
	/* z from [-w, w] to [0, w], then half a pixel up and left. */
	memset(fix, 0, sizeof(fix));
	fix[0] = fix[5] = fix[15] = 1;
	fix[10] = 0.5f;
	fix[12] = -1.0f / (float)(selected ? selected->width : pp.BackBufferWidth);
	fix[13] = 1.0f / (float)(selected ? selected->height : pp.BackBufferHeight);
	fix[14] = 0.5f;
	multiply4(projection, fix, s->projection);
	IDirect3DDevice9_SetTransform(device, D3DTS_PROJECTION, (const D3DMATRIX *)projection);
	IDirect3DDevice9_SetTransform(device, D3DTS_VIEW, (const D3DMATRIX *)s->view);
	IDirect3DDevice9_SetTransform(device, D3DTS_WORLD, (const D3DMATRIX *)s->model);
	switch (s->blend) {
		case RD_BLEND_ALPHA:
			IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
			IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
			IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
			break;
		case RD_BLEND_ADD:
			IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
			IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
			IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_ONE);
			break;
		case RD_BLEND_MULTIPLY:
			IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, TRUE);
			IDirect3DDevice9_SetRenderState(device, D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR);
			IDirect3DDevice9_SetRenderState(device, D3DRS_DESTBLEND, D3DBLEND_ZERO);
			break;
		default:
			IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHABLENDENABLE, FALSE);
	}
	IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, s->depth_test ? D3DZB_TRUE : D3DZB_FALSE);
	IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, s->depth_write ? TRUE : FALSE);
	/* Front faces are counter-clockwise on screen, as in OpenGL. */
	IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, s->cull == RD_CULL_BACK ? D3DCULL_CW
			: s->cull == RD_CULL_FRONT ? D3DCULL_CCW : D3DCULL_NONE);
	IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, s->lighting ? TRUE : FALSE);
	if (s->lighting) {
		D3DLIGHT9 light;
		memset(&light, 0, sizeof(light));
		light.Type = D3DLIGHT_DIRECTIONAL;
		light.Diffuse.r = s->light_color[0];
		light.Diffuse.g = s->light_color[1];
		light.Diffuse.b = s->light_color[2];
		light.Diffuse.a = 1;
		light.Direction.x = s->light_dir[0];
		light.Direction.y = s->light_dir[1];
		light.Direction.z = s->light_dir[2];
		IDirect3DDevice9_SetLight(device, 0, &light);
		IDirect3DDevice9_LightEnable(device, 0, TRUE);
		IDirect3DDevice9_SetRenderState(device, D3DRS_AMBIENT, to_d3dcolor(s->ambient, 1));
	}
	IDirect3DDevice9_SetRenderState(device, D3DRS_TEXTUREFACTOR, to_d3dcolor(s->tint, s->tint[3]));
	if (s->texture) {
		D3dTexture *t = (D3dTexture *)s->texture;
		DWORD filter = t->smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT;
		IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)t->texture);
		IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MINFILTER, filter);
		IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MAGFILTER, filter);
		IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
		IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	} else {
		IDirect3DDevice9_SetTexture(device, 0, NULL);
		IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
		IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
	}
	IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	if (m) {
		IDirect3DDevice9_SetStreamSource(device, 0, m->vb, 0, sizeof(RdVertex));
		if (m->ib) {
			IDirect3DDevice9_SetIndices(device, m->ib);
			IDirect3DDevice9_DrawIndexedPrimitive(device, type, 0, 0, m->vertex_count, 0, m->index_count / per);
		} else {
			IDirect3DDevice9_DrawPrimitive(device, type, 0, m->vertex_count / per);
		}
		IDirect3DDevice9_SetStreamSource(device, 0, NULL, 0, 0);
		IDirect3DDevice9_SetIndices(device, NULL);
	} else if (indices && index_count) {
		IDirect3DDevice9_DrawIndexedPrimitiveUP(device, type, 0, vertex_count, index_count / per, indices,
				D3DFMT_INDEX16, vertices, sizeof(RdVertex));
	} else if (vertex_count >= per) {
		IDirect3DDevice9_DrawPrimitiveUP(device, type, vertex_count / per, vertices, sizeof(RdVertex));
	}
}

static int d3d9_read_pixels(int x, int y, int w, int h, unsigned char *rgb) {
	IDirect3DSurface9 *target = NULL, *copy = NULL;
	D3DSURFACE_DESC desc;
	D3DLOCKED_RECT rect;
	int ok = 0, i, j;
	if (!ready() || (selected && !selected->chain)) return 0;
	end();
	if (FAILED(IDirect3DDevice9_GetRenderTarget(device, 0, &target))) return 0;
	IDirect3DSurface9_GetDesc(target, &desc);
	if (x < 0 || y < 0 || x + w > (int)desc.Width || y + h > (int)desc.Height) goto done;
	if (FAILED(IDirect3DDevice9_CreateOffscreenPlainSurface(device, desc.Width, desc.Height, desc.Format,
			D3DPOOL_SYSTEMMEM, &copy, NULL))) {
		goto done;
	}
	if (FAILED(IDirect3DDevice9_GetRenderTargetData(device, target, copy)) ||
			FAILED(IDirect3DSurface9_LockRect(copy, &rect, NULL, D3DLOCK_READONLY))) {
		goto done;
	}
	ok = 1;
	for (j = 0; j < h && ok; j++) {
		const unsigned char *row = (const unsigned char *)rect.pBits + (y + j) * rect.Pitch;
		for (i = x; i < x + w; i++, rgb += 3) {
			if (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8) {
				DWORD p = ((const DWORD *)row)[i];
				rgb[0] = (unsigned char)(p >> 16);
				rgb[1] = (unsigned char)(p >> 8);
				rgb[2] = (unsigned char)p;
			} else if (desc.Format == D3DFMT_R5G6B5) {
				unsigned p = ((const unsigned short *)row)[i];
				rgb[0] = (unsigned char)(((p >> 11) & 31) * 255 / 31);
				rgb[1] = (unsigned char)(((p >> 5) & 63) * 255 / 63);
				rgb[2] = (unsigned char)((p & 31) * 255 / 31);
			} else if (desc.Format == D3DFMT_X1R5G5B5 || desc.Format == D3DFMT_A1R5G5B5) {
				unsigned p = ((const unsigned short *)row)[i];
				rgb[0] = (unsigned char)(((p >> 10) & 31) * 255 / 31);
				rgb[1] = (unsigned char)(((p >> 5) & 31) * 255 / 31);
				rgb[2] = (unsigned char)((p & 31) * 255 / 31);
			} else {
				ok = 0;
				break;
			}
		}
	}
	IDirect3DSurface9_UnlockRect(copy);
done:
	if (copy) IDirect3DSurface9_Release(copy);
	IDirect3DSurface9_Release(target);
	return ok;
}

static int d3d9_present(void) {
	HRESULT hr;
	if (!ready()) return 1; /* a lost device draws nothing until it is back */
	end();
	if (selected && !selected->chain) return 0;
	hr = selected ? IDirect3DSwapChain9_Present(selected->chain, NULL, NULL, NULL, NULL, 0)
			: IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL);
	if (hr == D3DERR_DEVICELOST) {
		lost = 1;
		return 1;
	}
	return SUCCEEDED(hr);
}

static RdHandle d3d9_window_create(HWND window, int width, int height, char *error) {
	D3dTarget *t;
	HRESULT hr = S_OK;
	if (!device) return NULL;
	t = (D3dTarget *)calloc(1, sizeof(D3dTarget));
	if (!t) return NULL;
	t->window = window;
	t->width = width;
	t->height = height;
	/* On a lost device the reset makes the swap chain. */
	if (ready()) hr = target_acquire(t);
	if (FAILED(hr)) {
		rd_set_error(error, "Cannot create a Direct3D 9 swap chain (0x%08lx)", (unsigned long)hr);
		free(t);
		return NULL;
	}
	t->next = targets;
	targets = t;
	return t;
}

static void d3d9_window_destroy(RdHandle handle) {
	D3dTarget **p;
	for (p = &targets; *p; p = &(*p)->next) {
		if (*p == (D3dTarget *)handle) {
			*p = (*p)->next;
			target_release((D3dTarget *)handle);
			free(handle);
			return;
		}
	}
}

static int d3d9_window_select(RdHandle handle) {
	if (selected == (D3dTarget *)handle) return 1;
	end();
	selected = (D3dTarget *)handle;
	return lost || bind_target(selected);
}

const RdBackend rd_d3d9_backend = {
	"d3d9", d3d9_open, d3d9_close, d3d9_resize, d3d9_clear, d3d9_texture_create, d3d9_texture_destroy,
	d3d9_mesh_create, d3d9_mesh_destroy, d3d9_draw, d3d9_read_pixels, d3d9_present,
	d3d9_window_create, d3d9_window_destroy, d3d9_window_select
};
