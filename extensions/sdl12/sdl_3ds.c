/* sdl_3ds.c - SDL 1.2's video and audio drivers and its timer for a Nintendo 3DS, over extensions/3ds.
 * The screen is a 32-bit software surface that is copied to a texture, which both screens show. Sound is
 * mixed in a thread and played by the DSP. That needs the console's DSP firmware in
 * sdmc:/3ds/dspfirm.cdc, as in all homebrew; without it an app runs in silence.
 */
#include "../3ds/ctr_host.h"
#include "SDL_config.h"
#include "SDL_audio.h"
#include "SDL_mouse.h"
#include "SDL_timer.h"
#include "SDL_video.h"
#include "src/audio/SDL_audio_c.h"
#include "src/audio/SDL_sysaudio.h"
#include "src/events/SDL_events_c.h"
#include "src/timer/SDL_systimer.h"
#include "src/timer/SDL_timer_c.h"
#include "src/video/SDL_pixels_c.h"
#include "src/video/SDL_sysvideo.h"
#include "sdl_vk.h"

/* A pixel as the GPU has it: 0xRRGGBBAA. */
#define RED 0xff000000u
#define GREEN 0xff0000u
#define BLUE 0xff00u

struct SDL_PrivateVideoData {
	void *pixels; /* linear memory, as wide as the texture */
	C3D_Tex texture;
};

struct WMcursor {
	int unused;
};

/* ------------------------------------------------------------------ video */

static int always(void) {
	return 1;
}

static int video_init(SDL_VideoDevice *device, SDL_PixelFormat *format) {
	format->BitsPerPixel = 32;
	format->BytesPerPixel = 4;
	format->Rmask = RED;
	format->Gmask = GREEN;
	format->Bmask = BLUE;
	device->info.wm_available = 1;
	device->info.current_w = 400;
	device->info.current_h = 240;
	return 0;
}

static SDL_Rect **list_modes(SDL_VideoDevice *device, SDL_PixelFormat *format, Uint32 flags) {
	return format->BitsPerPixel == 32 ? (SDL_Rect **)-1 : NULL; /* any size, up to 1024 by 1024 */
}

static void close_screen(SDL_VideoDevice *device) {
	struct SDL_PrivateVideoData *d = device->hidden;
	if (!d->pixels) return;
	ctr_screens_close(); /* waits for the GPU */
	C3D_TexDelete(&d->texture);
	linearFree(d->pixels);
	d->pixels = NULL;
}

static SDL_Surface *set_video_mode(SDL_VideoDevice *device, SDL_Surface *current, int width, int height, int bpp,
		Uint32 flags) {
	struct SDL_PrivateVideoData *d = device->hidden;
	/* Smaller textures cannot be copied to. */
	int w = ctr_texture_side(width < 64 ? 64 : width), h = ctr_texture_side(height < 64 ? 64 : height);
	close_screen(device);
	current->pixels = NULL;
	if (!w || !h) {
		SDL_SetError("A window on a 3DS is at most 1024 by 1024");
		return NULL;
	}
	if (!ctr_screens_open(width, height)) {
		SDL_SetError("The GPU is in use, or there is too little memory");
		return NULL;
	}
	if (!C3D_TexInit(&d->texture, (u16)w, (u16)h, GPU_RGBA8)) {
		ctr_screens_close();
		SDL_OutOfMemory();
		return NULL;
	}
	d->pixels = linearAlloc((size_t)w * (size_t)h * 4);
	if (!d->pixels || !SDL_ReallocFormat(current, 32, RED, GREEN, BLUE, 0)) {
		ctr_screens_close();
		C3D_TexDelete(&d->texture);
		linearFree(d->pixels);
		d->pixels = NULL;
		SDL_OutOfMemory();
		return NULL;
	}
	SDL_memset(d->pixels, 0, (size_t)w * (size_t)h * 4);
	C3D_TexSetFilter(&d->texture, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetWrap(&d->texture, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	current->flags = flags & (SDL_NOFRAME | SDL_RESIZABLE);
	current->w = width;
	current->h = height;
	current->pitch = (Uint16)(w * 4);
	current->pixels = d->pixels;
	SDL_PrivateAppActive(1, SDL_APPACTIVE | SDL_APPINPUTFOCUS);
	return current;
}

static void update_rects(SDL_VideoDevice *device, int count, SDL_Rect *rects) {
	SDL_Surface *screen = device->screen;
	struct SDL_PrivateVideoData *d = device->hidden;
	u32 size;
	int rows;
	if (!screen || !d->pixels) return;
	/* The GPU's copy engine makes tiles of the rows. */
	rows = (screen->h + 15) & ~15;
	if (rows > d->texture.height) rows = d->texture.height;
	size = GX_BUFFER_DIM(d->texture.width, rows);
	ctr_frame_begin();
	GSPGPU_FlushDataCache(d->pixels, (u32)screen->pitch * (u32)rows);
	C3D_SyncDisplayTransfer((u32 *)d->pixels, size, (u32 *)d->texture.data, size,
			GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
			GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
			GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
	ctr_show(&d->texture, screen->w, screen->h, 0);
	ctr_poll();
}

static void video_quit(SDL_VideoDevice *device) {
	close_screen(device);
	if (device->screen) device->screen->pixels = NULL;
}

static int set_colors(SDL_VideoDevice *device, int first, int count, SDL_Color *colors) {
	return 0; /* there is no palette */
}

/* All surfaces are in memory. */
static int alloc_surface(SDL_VideoDevice *device, SDL_Surface *surface) {
	return -1;
}
static int lock_surface(SDL_VideoDevice *device, SDL_Surface *surface) {
	return 0;
}
static void surface_nothing(SDL_VideoDevice *device, SDL_Surface *surface) {
}

/* There is no pointer on the screens. */
static WMcursor *create_cursor(SDL_VideoDevice *device, Uint8 *data, Uint8 *mask, int w, int h, int hot_x, int hot_y) {
	return (WMcursor *)SDL_calloc(1, sizeof(WMcursor));
}
static void free_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	SDL_free(cursor);
}
static int show_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	return 1;
}

static void init_keymap(SDL_VideoDevice *device) {
}

static void send_key(const CtrEvent *e) {
	SDL_keysym key;
	SDL_memset(&key, 0, sizeof(key));
	key.scancode = (Uint8)e->vk;
	key.sym = key_of(e->vk, 0);
	if (e->type == CTR_KEY_DOWN && SDL_TranslateUNICODE) {
		key.unicode = (Uint16)(e->text < 0x10000 ? e->text : 0);
		if (e->vk == 0x09 || e->vk == 0x0D || e->vk == 0x1B) key.unicode = (Uint16)e->vk;
	}
	SDL_PrivateKeyboard(e->type == CTR_KEY_DOWN ? SDL_PRESSED : SDL_RELEASED, &key);
}

static void pump_events(SDL_VideoDevice *device) {
	CtrEvent e;
	ctr_poll();
	while (SDL_VideoSurface && ctr_next_event(&e)) {
		switch (e.type) {
			case CTR_KEY_DOWN:
			case CTR_KEY_UP:
				send_key(&e);
				break;
			case CTR_MOTION:
				if (!(SDL_GetAppState() & SDL_APPMOUSEFOCUS)) SDL_PrivateAppActive(1, SDL_APPMOUSEFOCUS);
				SDL_PrivateMouseMotion(0, 0, (Sint16)e.x, (Sint16)e.y);
				break;
			case CTR_BUTTON_DOWN:
			case CTR_BUTTON_UP:
				SDL_PrivateMouseButton(e.type == CTR_BUTTON_DOWN ? SDL_PRESSED : SDL_RELEASED, (Uint8)e.button, 0, 0);
				break;
			case CTR_WHEEL: {
				Uint8 button = e.wheel > 0 ? SDL_BUTTON_WHEELUP : SDL_BUTTON_WHEELDOWN;
				SDL_PrivateMouseButton(SDL_PRESSED, button, 0, 0);
				SDL_PrivateMouseButton(SDL_RELEASED, button, 0, 0);
				break;
			}
			case CTR_LEAVE: SDL_PrivateAppActive(0, SDL_APPMOUSEFOCUS); break;
			case CTR_QUIT: SDL_PrivateQuit(); break;
		}
	}
}

static void delete_video(SDL_VideoDevice *device) {
	SDL_free(device->hidden);
	SDL_free(device);
}

static SDL_VideoDevice *create_video(int index) {
	SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(*device));
	if (device) device->hidden = (struct SDL_PrivateVideoData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device || !device->hidden) {
		SDL_free(device);
		SDL_OutOfMemory();
		return NULL;
	}
	device->VideoInit = video_init;
	device->ListModes = list_modes;
	device->SetVideoMode = set_video_mode;
	device->SetColors = set_colors;
	device->UpdateRects = update_rects;
	device->VideoQuit = video_quit;
	device->AllocHWSurface = alloc_surface;
	device->LockHWSurface = lock_surface;
	device->UnlockHWSurface = surface_nothing;
	device->FreeHWSurface = surface_nothing;
	device->CreateWMCursor = create_cursor;
	device->FreeWMCursor = free_cursor;
	device->ShowWMCursor = show_cursor;
	device->InitOSKeymap = init_keymap;
	device->PumpEvents = pump_events;
	device->free = delete_video;
	return device;
}

VideoBootStrap QZ_bootstrap = {"3ds", "Nintendo 3DS screens", always, create_video};

/* ------------------------------------------------------------------ audio */

#define BUFFERS 2
#define CHANNEL 0
#define THREAD_STACK (32 * 1024)

struct SDL_PrivateAudioData {
	Thread thread;
	volatile int stop;
	RecursiveLock lock; /* held while mixing, and by SDL_LockAudio */
	LightEvent played;
	int has_dsp;
	Uint8 *memory;
	ndspWaveBuf buffers[BUFFERS];
};

static void buffer_played(void *data) {
	LightEvent_Signal(&((struct SDL_PrivateAudioData *)data)->played);
}

static void mix(SDL_AudioDevice *device, Uint8 *out) {
	SDL_memset(out, device->spec.silence, device->spec.size);
	RecursiveLock_Lock(&device->hidden->lock);
	if (device->enabled && !device->paused) {
		if (device->convert.needed) {
			SDL_memset(device->convert.buf, device->spec.silence, device->convert.len);
			device->spec.callback(device->spec.userdata, device->convert.buf, device->convert.len);
			SDL_ConvertAudio(&device->convert);
			SDL_memcpy(out, device->convert.buf, SDL_min((Uint32)device->convert.len_cvt, device->spec.size));
		} else {
			device->spec.callback(device->spec.userdata, out, device->spec.size);
		}
	}
	RecursiveLock_Unlock(&device->hidden->lock);
}

static void audio_thread(void *data) {
	SDL_AudioDevice *device = (SDL_AudioDevice *)data;
	struct SDL_PrivateAudioData *d = device->hidden;
	int i;
	while (!d->stop) {
		if (!d->has_dsp) {
			/* Sounds still take their time. */
			mix(device, d->memory);
			svcSleepThread(device->spec.samples * 1000000000LL / device->spec.freq);
			continue;
		}
		for (i = 0; i < BUFFERS; ++i) {
			ndspWaveBuf *b = &d->buffers[i];
			if (b->status != NDSP_WBUF_DONE && b->status != NDSP_WBUF_FREE) continue;
			mix(device, (Uint8 *)b->data_vaddr);
			DSP_FlushDataCache(b->data_vaddr, device->spec.size);
			ndspChnWaveBufAdd(CHANNEL, b);
		}
		LightEvent_Wait(&d->played);
	}
}

static void close_audio(SDL_AudioDevice *device) {
	struct SDL_PrivateAudioData *d = device->hidden;
	if (d->thread) {
		d->stop = 1;
		LightEvent_Signal(&d->played);
		threadJoin(d->thread, U64_MAX);
		threadFree(d->thread);
		d->thread = NULL;
	}
	if (d->has_dsp) {
		ndspSetCallback(NULL, NULL);
		ndspChnWaveBufClear(CHANNEL);
		ndspExit();
		d->has_dsp = 0;
	}
	linearFree(d->memory);
	d->memory = NULL;
}

static int open_audio(SDL_AudioDevice *device, SDL_AudioSpec *spec) {
	struct SDL_PrivateAudioData *d = device->hidden;
	s32 priority = 0x30;
	int i;
	/* SDL converts from what was asked for. */
	spec->format = AUDIO_S16SYS;
	if (spec->channels > 2) spec->channels = 2;
	SDL_CalculateAudioSpec(spec);
	d->memory = (Uint8 *)linearAlloc(spec->size * BUFFERS);
	if (!d->memory) {
		SDL_OutOfMemory();
		return -1;
	}
	d->stop = 0;
	LightEvent_Init(&d->played, RESET_ONESHOT);
	d->has_dsp = R_SUCCEEDED(ndspInit());
	if (d->has_dsp) {
		ndspSetOutputMode(NDSP_OUTPUT_STEREO);
		ndspChnReset(CHANNEL);
		ndspChnSetInterp(CHANNEL, NDSP_INTERP_LINEAR);
		ndspChnSetRate(CHANNEL, (float)spec->freq);
		ndspChnSetFormat(CHANNEL, spec->channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
		SDL_memset(d->buffers, 0, sizeof(d->buffers));
		for (i = 0; i < BUFFERS; ++i) {
			d->buffers[i].data_vaddr = d->memory + (size_t)i * spec->size;
			d->buffers[i].nsamples = spec->samples;
		}
		ndspSetCallback(buffer_played, d);
	} else {
		fprintf(stderr, "No sound: the DSP firmware is not in sdmc:/3ds/dspfirm.cdc\n");
	}
	/* SDL is not done with the device yet, but it is paused, so the thread mixes silence. It goes before
	 * the app's thread, which may never wait. */
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	d->thread = threadCreate(audio_thread, device, THREAD_STACK, priority - 1, -2, false);
	if (!d->thread) {
		close_audio(device);
		SDL_SetError("Cannot start the audio thread");
		return -1;
	}
	return 1; /* SDL needs no thread of its own */
}

static void lock_audio(SDL_AudioDevice *device) {
	RecursiveLock_Lock(&device->hidden->lock);
}

static void unlock_audio(SDL_AudioDevice *device) {
	RecursiveLock_Unlock(&device->hidden->lock);
}

static void delete_audio(SDL_AudioDevice *device) {
	SDL_free(device->hidden);
	SDL_free(device);
}

static SDL_AudioDevice *create_audio(int index) {
	SDL_AudioDevice *device = (SDL_AudioDevice *)SDL_calloc(1, sizeof(*device));
	if (device) device->hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device || !device->hidden) {
		SDL_OutOfMemory();
		SDL_free(device);
		return NULL;
	}
	RecursiveLock_Init(&device->hidden->lock);
	device->OpenAudio = open_audio;
	device->CloseAudio = close_audio;
	device->LockAudio = lock_audio;
	device->UnlockAudio = unlock_audio;
	device->free = delete_audio;
	return device;
}

AudioBootStrap COREAUDIO_bootstrap = {"3ds", "Nintendo 3DS DSP", always, create_audio};

/* ------------------------------------------------------------------ time */

static double start;

void SDL_StartTicks(void) {
	start = ctr_now();
}

Uint32 SDL_GetTicks(void) {
	return (Uint32)(ctr_now() - start);
}

void SDL_Delay(Uint32 milliseconds) {
	ctr_sleep(milliseconds > 0x7fffffff ? 0x7fffffff : (int)milliseconds);
}

/* SDL_SetTimer is not supported; the extension does not use it. */
int SDL_SYS_TimerInit(void) {
	return 0;
}

void SDL_SYS_TimerQuit(void) {
}

int SDL_SYS_StartTimer(void) {
	SDL_SetError("There are no timers on a 3DS");
	return -1;
}

void SDL_SYS_StopTimer(void) {
}
