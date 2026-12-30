/* ctr_host.h - what the extensions and the launcher share on a Nintendo 3DS: the two screens, frames
 * on the GPU, input and time.
 *
 * An app has one window, an image that both screens show, scaled to fit: the top one to look at, and
 * the bottom one to touch. An extension draws the image into a texture and gives that to ctr_show.
 */
#ifndef CTR_HOST_H
#define CTR_HOST_H

#include <3ds.h>
#include <citro3d.h>

/* ------------------------------------------------------------------ the screens */

/* What the shader (ctr_shader.v.pica) takes: the Renderer's RdVertex. */
typedef struct {
	float x, y, z;
	float nx, ny, nz;
	u32 color; /* 0xAARRGGBB */
	float u, v; /* v = 0 is the top of a texture */
} CtrVertex;

typedef struct {
	int transform, normal, light_dir, light_color, ambient, tint; /* vectors */
	int lighting; /* a bool */
} CtrUniforms;
extern CtrUniforms ctr_uniforms;

/* Starts the GPU for a window of that size. Returns 0 if it cannot, or if one is open. */
int ctr_screens_open(int width, int height);
void ctr_screens_close(void);
void ctr_screens_resize(int width, int height);

/* Drawing is between these. Both may be called again without harm. Beginning waits until the GPU is
 * done with the last frame. */
void ctr_frame_begin(void);
void ctr_frame_end(void);
/* Begins a frame with room in it for some more drawing and that many bytes of vertices or indices,
 * which are returned: memory that the GPU reads, for this frame. May end the frame before that and
 * begin another, so set the target after it. NULL when there is no memory. */
void *ctr_frame_alloc(size_t bytes);
/* Frees linear memory when the GPU no longer uses it. */
void ctr_free_later(void *linear);

/* Sets the shader, and its vertices: an array of CtrVertex in linear memory. */
void ctr_bind_shader(const CtrVertex *vertices);
/* Sets a transform, column-major as the Renderer's. Clip-space z goes from -w (near) to 0. */
void ctr_set_transform(const float *m);
void ctr_set_vector(int uniform, float x, float y, float z, float w);
/* Colors come from the vertices, times the texture if there is one. */
void ctr_set_texture(C3D_Tex *texture);

/* Ends the frame with a texture's top-left width by height pixels on both screens. */
void ctr_show(C3D_Tex *texture, int width, int height, int vsync);

/* The smallest texture side that n fits: a power of two from 8, or 0 if there is none. */
int ctr_texture_side(int n);

/* ------------------------------------------------------------------ input */

enum { CTR_KEY_DOWN = 1, CTR_KEY_UP, CTR_MOTION, CTR_BUTTON_DOWN, CTR_BUTTON_UP, CTR_WHEEL, CTR_LEAVE, CTR_QUIT };

typedef struct {
	int type;
	int vk; /* a Windows virtual key code */
	unsigned text; /* the character that the key types, or 0 */
	int repeat;
	int x, y; /* in the window */
	int button; /* 1 left, 3 right */
	int wheel; /* notches, up is positive */
} CtrEvent;

/* Reads the buttons and the touch screen, and lets the system in: the HOME menu, sleeping and closing.
 * An app that goes on for long after CTR_QUIT from the HOME menu is ended here. */
void ctr_poll(void);
/* Takes the oldest event. Returns 0 if there is none. */
int ctr_next_event(CtrEvent *event);

/* ------------------------------------------------------------------ time */

double ctr_now(void); /* milliseconds */
void ctr_sleep(int milliseconds);
void ctr_wait_event(int milliseconds); /* no longer than until there is input */

#endif
