/* ctr_host.c - see ctr_host.h. */
#include "ctr_host.h"
#include "ctr_shader_shbin.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define COMMAND_BYTES (C3D_DEFAULT_CMDBUF_SIZE * 2)
#define VERTEX_BYTES (1536 * 1024)

/* The GPU's memory is rotated: the screens' columns are its rows. */
#define SCREEN_HEIGHT 240
#define TOP_WIDTH 400
#define BOTTOM_WIDTH 320

#define TO_SCREEN (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
		GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
		GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

CtrUniforms ctr_uniforms;

static int is_open, in_frame, wait_vsync;
static int window_width, window_height;
static C3D_RenderTarget *screens[2]; /* top, bottom */
static DVLB_s *shader_file;
static shaderProgram_s shader;
static u8 *vertex_memory;
static size_t vertex_used;
static void **garbage;
static size_t garbage_count, garbage_capacity;

/* ------------------------------------------------------------------ frames */

static void free_garbage(void) {
	while (garbage_count) linearFree(garbage[--garbage_count]);
}

void ctr_free_later(void *linear) {
	if (!linear) return;
	if (garbage_count == garbage_capacity) {
		size_t capacity = garbage_capacity ? garbage_capacity * 2 : 64;
		void **larger = (void **)realloc(garbage, capacity * sizeof(void *));
		if (!larger) return; /* better lost than used after it is freed */
		garbage = larger;
		garbage_capacity = capacity;
	}
	garbage[garbage_count++] = linear;
}

void ctr_frame_begin(void) {
	if (!is_open || in_frame) return;
	C3D_FrameBegin(wait_vsync ? C3D_FRAME_SYNCDRAW : 0);
	wait_vsync = 0;
	in_frame = 1;
	/* All earlier frames are done. */
	free_garbage();
	vertex_used = 0;
}

void ctr_frame_end(void) {
	if (!in_frame) return;
	C3D_FrameEnd(0);
	in_frame = 0;
}

void *ctr_frame_alloc(size_t bytes) {
	void *memory;
	if (!is_open) return NULL;
	bytes = (bytes + 15) & ~(size_t)15;
	if (in_frame && (C3D_GetCmdBufUsage() > 0.75f || (bytes <= VERTEX_BYTES && vertex_used + bytes > VERTEX_BYTES))) {
		ctr_frame_end();
	}
	ctr_frame_begin();
	if (bytes > VERTEX_BYTES) {
		memory = linearAlloc(bytes);
		ctr_free_later(memory);
		return memory;
	}
	memory = vertex_memory + vertex_used;
	vertex_used += bytes;
	return memory;
}

/* ------------------------------------------------------------------ the screens */

static int uniform(const char *name) {
	return shaderInstanceGetUniformLocation(shader.vertexShader, name);
}

void ctr_screens_resize(int width, int height) {
	window_width = width;
	window_height = height;
}

int ctr_screens_open(int width, int height) {
	int i;
	if (is_open) return 0;
	gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
	gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
	gfxSetDoubleBuffering(GFX_TOP, true);
	gfxSetDoubleBuffering(GFX_BOTTOM, true);
	vertex_memory = (u8 *)linearAlloc(VERTEX_BYTES);
	if (!vertex_memory) return 0;
	if (!C3D_Init(COMMAND_BYTES)) {
		linearFree(vertex_memory);
		return 0;
	}
	is_open = 1;
	shader_file = DVLB_ParseFile((u32 *)ctr_shader_shbin, ctr_shader_shbin_size);
	shaderProgramInit(&shader);
	shaderProgramSetVsh(&shader, &shader_file->DVLE[0]);
	ctr_uniforms.transform = uniform("transform");
	ctr_uniforms.normal = uniform("normal");
	ctr_uniforms.light_dir = uniform("light_dir");
	ctr_uniforms.light_color = uniform("light_color");
	ctr_uniforms.ambient = uniform("ambient");
	ctr_uniforms.tint = uniform("tint");
	ctr_uniforms.lighting = uniform("lighting");
	for (i = 0; i < 2; ++i) {
		screens[i] = C3D_RenderTargetCreate(SCREEN_HEIGHT, i ? BOTTOM_WIDTH : TOP_WIDTH, GPU_RB_RGBA8, -1);
		if (!screens[i]) {
			ctr_screens_close();
			return 0;
		}
		C3D_RenderTargetSetOutput(screens[i], i ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, TO_SCREEN);
	}
	ctr_screens_resize(width, height);
	return 1;
}

void ctr_screens_close(void) {
	int i;
	if (!is_open) return;
	/* Beginning waits for the GPU. */
	ctr_frame_end();
	ctr_frame_begin();
	ctr_frame_end();
	for (i = 0; i < 2; ++i) {
		if (screens[i]) C3D_RenderTargetDelete(screens[i]);
		screens[i] = NULL;
	}
	shaderProgramFree(&shader);
	DVLB_Free(shader_file);
	C3D_Fini();
	free_garbage();
	linearFree(vertex_memory);
	vertex_memory = NULL;
	is_open = wait_vsync = 0;
}

void ctr_bind_shader(const CtrVertex *vertices) {
	C3D_AttrInfo *attributes = C3D_GetAttrInfo();
	C3D_BufInfo *buffers = C3D_GetBufInfo();
	C3D_BindProgram(&shader);
	AttrInfo_Init(attributes);
	AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attributes, 2, GPU_UNSIGNED_BYTE, 4);
	AttrInfo_AddLoader(attributes, 3, GPU_FLOAT, 2);
	BufInfo_Init(buffers);
	BufInfo_Add(buffers, vertices, sizeof(CtrVertex), 4, 0x3210);
}

void ctr_set_vector(int id, float x, float y, float z, float w) {
	C3D_FVUnifSet(GPU_VERTEX_SHADER, id, x, y, z, w);
}

void ctr_set_transform(const float *m) {
	int r;
	for (r = 0; r < 4; ++r) ctr_set_vector(ctr_uniforms.transform + r, m[r], m[4 + r], m[8 + r], m[12 + r]);
}

void ctr_set_texture(C3D_Tex *texture) {
	C3D_TexEnv *env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	if (texture) {
		C3D_TexBind(0, texture);
		C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
		C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
	} else {
		C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
		C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	}
}

/* Where the window is on a screen: x, y and the screen's pixels for one of the window. */
static void place_window(int screen_width, float *x, float *y, float *scale) {
	float across = (float)screen_width / window_width, down = (float)SCREEN_HEIGHT / window_height;
	*scale = across < down ? across : down;
	*x = (float)(int)((screen_width - window_width * *scale) / 2);
	*y = (float)(int)((SCREEN_HEIGHT - window_height * *scale) / 2);
}

void ctr_show(C3D_Tex *texture, int width, int height, int vsync) {
	/* Two triangles: which corner each vertex is, 1 right and 2 bottom. */
	static const u8 corners[6] = {0, 2, 1, 1, 2, 3};
	CtrVertex *v = (CtrVertex *)ctr_frame_alloc(sizeof(CtrVertex) * 12);
	int i, k;
	if (!v) return;
	memset(v, 0, sizeof(CtrVertex) * 12);
	for (i = 0; i < 2; ++i) {
		float x, y, scale;
		place_window(i ? BOTTOM_WIDTH : TOP_WIDTH, &x, &y, &scale);
		for (k = 0; k < 6; ++k) {
			CtrVertex *p = &v[i * 6 + k];
			int right = corners[k] & 1, below = corners[k] >> 1;
			p->x = x + (right ? window_width * scale : 0);
			p->y = y + (below ? window_height * scale : 0);
			p->color = 0xFFFFFFFF;
			p->u = right ? (float)width / texture->width : 0;
			p->v = below ? (float)height / texture->height : 0;
		}
	}
	for (i = 0; i < 2; ++i) {
		float m[16] = {0};
		int across = i ? BOTTOM_WIDTH : TOP_WIDTH;
		/* The screen's left is the memory's top, and its top the memory's right. */
		m[1] = -2.0f / across;
		m[4] = -2.0f / SCREEN_HEIGHT;
		m[12] = m[13] = 1;
		m[14] = -0.5f;
		m[15] = 1;
		C3D_RenderTargetClear(screens[i], C3D_CLEAR_COLOR, 0x000000FF, 0);
		C3D_FrameDrawOn(screens[i]);
		ctr_bind_shader(v);
		ctr_set_transform(m);
		ctr_set_vector(ctr_uniforms.tint, 1, 1, 1, 1);
		C3D_BoolUnifSet(GPU_VERTEX_SHADER, ctr_uniforms.lighting, false);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C3D_CullFace(GPU_CULL_NONE);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
		ctr_set_texture(texture);
		C3D_DrawArrays(GPU_TRIANGLES, i * 6, 6);
	}
	ctr_frame_end();
	wait_vsync = vsync;
}

int ctr_texture_side(int n) {
	int side = 8;
	while (side < n) side *= 2;
	return side <= 1024 ? side : 0;
}

/* ------------------------------------------------------------------ input */

#define QUEUE_SIZE 256
#define REPEAT_AFTER 400
#define REPEAT_EVERY 60
#define SCAN_EVERY 4
#define CLOSE_AFTER 1500

static CtrEvent queue[QUEUE_SIZE];
static int queue_head, queue_count;
static u32 held;
static int touch_button, touch_x, touch_y;
static double last_scan, closing_since;

static const struct {
	u32 keys;
	int vk, repeats;
	unsigned text;
} buttons[] = {
	{KEY_LEFT, 0x25, 1, 0}, {KEY_UP, 0x26, 1, 0}, {KEY_RIGHT, 0x27, 1, 0}, {KEY_DOWN, 0x28, 1, 0},
	{KEY_A, 0x0D, 0, 0}, {KEY_B, 0x1B, 0, 0}, {KEY_X, 0x20, 0, ' '}, {KEY_Y, 0x09, 0, 0},
	{KEY_ZL, 0x21, 1, 0}, {KEY_ZR, 0x22, 1, 0}
};
#define BUTTON_COUNT (sizeof(buttons) / sizeof(buttons[0]))
static double repeat_at[BUTTON_COUNT];
static u8 key_is_down[BUTTON_COUNT];
static double wheel_at;

static CtrEvent *push(int type) {
	CtrEvent *e;
	if (queue_count == QUEUE_SIZE) return NULL;
	e = &queue[(queue_head + queue_count++) % QUEUE_SIZE];
	memset(e, 0, sizeof(*e));
	e->type = type;
	e->x = touch_x;
	e->y = touch_y;
	return e;
}

static void push_key(int down, int vk, unsigned text, int repeat) {
	CtrEvent *e = push(down ? CTR_KEY_DOWN : CTR_KEY_UP);
	if (!e) return;
	e->vk = vk;
	e->text = down ? text : 0;
	e->repeat = repeat;
}

int ctr_next_event(CtrEvent *event) {
	if (!queue_count) return 0;
	*event = queue[queue_head];
	queue_head = (queue_head + 1) % QUEUE_SIZE;
	--queue_count;
	return 1;
}

/* The system's keyboard, over the app. What was typed arrives as key presses. */
static void type_text(void) {
	static char text[512];
	SwkbdState keyboard;
	const char *s = text;
	/* It has the GPU for itself. */
	ctr_frame_end();
	swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 100);
	text[0] = 0;
	if (swkbdInputText(&keyboard, text, sizeof(text)) != SWKBD_BUTTON_RIGHT) return;
	while (*s) {
		uint32_t code;
		ssize_t length = decode_utf8(&code, (const uint8_t *)s);
		int vk = 0;
		if (length <= 0) break;
		s += length;
		if (code >= 'a' && code <= 'z') vk = (int)code - 'a' + 'A';
		else if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == ' ') vk = (int)code;
		push_key(1, vk, code, 0);
		push_key(0, vk, 0, 0);
	}
}

static void read_touch(u32 down) {
	if (down & KEY_TOUCH) {
		touchPosition at;
		float x, y, scale;
		int wx, wy;
		hidTouchRead(&at);
		place_window(BOTTOM_WIDTH, &x, &y, &scale);
		wx = (int)((at.px + 0.5f - x) / scale);
		wy = (int)((at.py + 0.5f - y) / scale);
		if (wx < 0) wx = 0;
		if (wy < 0) wy = 0;
		if (wx >= window_width) wx = window_width - 1;
		if (wy >= window_height) wy = window_height - 1;
		if (!touch_button || wx != touch_x || wy != touch_y) {
			touch_x = wx;
			touch_y = wy;
			push(CTR_MOTION);
		}
		if (!touch_button) {
			CtrEvent *e = push(CTR_BUTTON_DOWN);
			touch_button = down & KEY_L ? 3 : 1;
			if (e) e->button = touch_button;
		}
	} else if (touch_button) {
		CtrEvent *e = push(CTR_BUTTON_UP);
		if (e) e->button = touch_button;
		touch_button = 0;
		push(CTR_LEAVE); /* nothing points anywhere now */
	}
}

static void read_wheel(u32 down, double now) {
	int notch = 0;
	if (down & KEY_CSTICK_UP) notch = 1;
	if (down & KEY_CSTICK_DOWN) notch = -1;
	if (down & KEY_R) {
		if (down & KEY_UP) notch = 1;
		if (down & KEY_DOWN) notch = -1;
	}
	if (!notch) {
		wheel_at = 0;
	} else if (now >= wheel_at) {
		CtrEvent *e = push(CTR_WHEEL);
		if (e) e->wheel = notch;
		wheel_at = now + REPEAT_EVERY * 2;
	}
}

void ctr_poll(void) {
	double now = ctr_now();
	u32 down, pressed;
	size_t i;
	if (now - last_scan < SCAN_EVERY) return;
	last_scan = now;
	if (closing_since) {
		if (now - closing_since > CLOSE_AFTER) exit(0);
		return;
	}
	/* The HOME menu may take over here, and return much later. */
	if (!aptMainLoop()) {
		closing_since = ctr_now();
		push(CTR_QUIT);
		return;
	}
	if (!is_open) return;
	hidScanInput();
	down = hidKeysHeld();
	pressed = down & ~held;
	held = down;
	now = ctr_now();
	read_touch(down);
	read_wheel(down, now);
	for (i = 0; i < BUTTON_COUNT; ++i) {
		int is_down = (down & buttons[i].keys) != 0;
		/* With R, up and down are the wheel. */
		if ((down & KEY_R) && (buttons[i].keys & (KEY_UP | KEY_DOWN))) is_down = 0;
		if (is_down && !key_is_down[i]) {
			push_key(1, buttons[i].vk, buttons[i].text, 0);
			repeat_at[i] = now + REPEAT_AFTER;
		} else if (!is_down && key_is_down[i]) {
			push_key(0, buttons[i].vk, 0, 0);
		} else if (is_down && buttons[i].repeats && now >= repeat_at[i]) {
			push_key(1, buttons[i].vk, buttons[i].text, 1);
			repeat_at[i] = now + REPEAT_EVERY;
		}
		key_is_down[i] = (u8)is_down;
	}
	if (pressed & KEY_START) push(CTR_QUIT);
	if (pressed & KEY_SELECT) type_text();
}

/* ------------------------------------------------------------------ time */

double ctr_now(void) {
	return (double)svcGetSystemTick() / CPU_TICKS_PER_MSEC;
}

void ctr_sleep(int milliseconds) {
	double end = ctr_now() + milliseconds;
	/* In a long wait the HOME button still works. */
	while (is_open && end - ctr_now() > 50) {
		svcSleepThread(20 * 1000000LL);
		ctr_poll();
	}
	milliseconds = (int)(end - ctr_now());
	if (milliseconds > 0) svcSleepThread(milliseconds * 1000000LL);
	else svcSleepThread(0); /* lets other threads run */
}

void ctr_wait_event(int milliseconds) {
	double end = ctr_now() + milliseconds;
	ctr_poll();
	while (!queue_count && ctr_now() < end) {
		svcSleepThread(5 * 1000000LL);
		ctr_poll();
	}
}

/* The C library has none that runs: Lua's os.clock() is this. */
clock_t clock(void) {
	static double first;
	double now = ctr_now();
	if (!first) first = now;
	return (clock_t)((now - first) * CLOCKS_PER_SEC / 1000);
}
