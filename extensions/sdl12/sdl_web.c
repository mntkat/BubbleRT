/* sdl_web.c - SDL 1.2's video and audio drivers and its timer for a web page, over extensions/web. The
 * screen is a 32-bit software surface that is copied to a canvas. There are no threads: the browser asks
 * for the sound, buffer by buffer, while the app waits.
 */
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
#include "../web/web_host.h"
#include <emscripten.h>

struct SDL_PrivateVideoData {
	void *pixels;
	Uint32 *rgba; /* what the canvas is given */
	int open;
	int hidden_cursor;
};

struct WMcursor {
	int unused;
};

/* ------------------------------------------------------------------ keys */

static SDLKey key_of(int vk, int location) {
	static const struct { int vk; SDLKey key; } keys[] = {
		{0x08, SDLK_BACKSPACE}, {0x09, SDLK_TAB}, {0x0C, SDLK_CLEAR}, {0x13, SDLK_PAUSE}, {0x14, SDLK_CAPSLOCK},
		{0x1B, SDLK_ESCAPE}, {0x20, SDLK_SPACE}, {0x21, SDLK_PAGEUP}, {0x22, SDLK_PAGEDOWN}, {0x23, SDLK_END},
		{0x24, SDLK_HOME}, {0x25, SDLK_LEFT}, {0x26, SDLK_UP}, {0x27, SDLK_RIGHT}, {0x28, SDLK_DOWN},
		{0x2C, SDLK_PRINT}, {0x2D, SDLK_INSERT}, {0x2E, SDLK_DELETE}, {0x5D, SDLK_MENU}, {0x6A, SDLK_KP_MULTIPLY},
		{0x6B, SDLK_KP_PLUS}, {0x6D, SDLK_KP_MINUS}, {0x6E, SDLK_KP_PERIOD}, {0x6F, SDLK_KP_DIVIDE},
		{0x90, SDLK_NUMLOCK}, {0x91, SDLK_SCROLLOCK}, {0xBA, SDLK_SEMICOLON}, {0xBB, SDLK_EQUALS}, {0xBC, SDLK_COMMA},
		{0xBD, SDLK_MINUS}, {0xBE, SDLK_PERIOD}, {0xBF, SDLK_SLASH}, {0xC0, SDLK_BACKQUOTE}, {0xDB, SDLK_LEFTBRACKET},
		{0xDC, SDLK_BACKSLASH}, {0xDD, SDLK_RIGHTBRACKET}, {0xDE, SDLK_QUOTE}, {0xE2, SDLK_LESS}
	};
	int right = location == 2, i;
	if (vk >= 'A' && vk <= 'Z') return (SDLKey)(vk - 'A' + SDLK_a);
	if (vk >= '0' && vk <= '9') return (SDLKey)(vk - '0' + SDLK_0);
	if (vk >= 0x60 && vk <= 0x69) return (SDLKey)(vk - 0x60 + SDLK_KP0);
	if (vk >= 0x70 && vk <= 0x7E) return (SDLKey)(vk - 0x70 + SDLK_F1);
	switch (vk) {
		case 0x0D: return location == 3 ? SDLK_KP_ENTER : SDLK_RETURN;
		case 0x10: return right ? SDLK_RSHIFT : SDLK_LSHIFT;
		case 0x11: return right ? SDLK_RCTRL : SDLK_LCTRL;
		case 0x12: return right ? SDLK_RALT : SDLK_LALT;
		case 0x5B: case 0x5C: return right ? SDLK_RSUPER : SDLK_LSUPER;
	}
	for (i = 0; i < (int)SDL_arraysize(keys); ++i) {
		if (keys[i].vk == vk) return keys[i].key;
	}
	return SDLK_UNKNOWN;
}

static void send_key(const WebEvent *e) {
	SDL_keysym key;
	SDL_memset(&key, 0, sizeof(key));
	key.scancode = (Uint8)e->vk;
	key.sym = key_of(e->vk, e->location);
	if (e->type == WEB_KEY_DOWN && SDL_TranslateUNICODE) {
		key.unicode = (Uint16)(e->text < 0x10000 ? e->text : 0);
		if (e->vk == 0x08 || e->vk == 0x09 || e->vk == 0x0D || e->vk == 0x1B) key.unicode = (Uint16)e->vk;
	}
	SDL_PrivateKeyboard(e->type == WEB_KEY_DOWN ? SDL_PRESSED : SDL_RELEASED, &key);
}

/* ------------------------------------------------------------------ video */

static int video_init(SDL_VideoDevice *device, SDL_PixelFormat *format) {
	format->BitsPerPixel = 32;
	format->BytesPerPixel = 4;
	format->Rmask = 0xff0000;
	format->Gmask = 0xff00;
	format->Bmask = 0xff;
	device->info.wm_available = 1;
	web_screen_size(&device->info.current_w, &device->info.current_h);
	return 0;
}

static SDL_Rect **list_modes(SDL_VideoDevice *device, SDL_PixelFormat *format, Uint32 flags) {
	return format->BitsPerPixel == 32 ? (SDL_Rect **)-1 : NULL; /* any size */
}

static void free_pixels(SDL_VideoDevice *device) {
	SDL_free(device->hidden->pixels);
	SDL_free(device->hidden->rgba);
	device->hidden->pixels = NULL;
	device->hidden->rgba = NULL;
}

static SDL_Surface *set_video_mode(SDL_VideoDevice *device, SDL_Surface *current, int width, int height, int bpp,
		Uint32 flags) {
	struct SDL_PrivateVideoData *d = device->hidden;
	free_pixels(device);
	d->pixels = SDL_calloc((size_t)width * (size_t)height, 4);
	d->rgba = (Uint32 *)SDL_calloc((size_t)width * (size_t)height, 4);
	if (!d->pixels || !d->rgba || !SDL_ReallocFormat(current, 32, 0xff0000, 0xff00, 0xff, 0)) {
		free_pixels(device);
		current->pixels = NULL;
		SDL_OutOfMemory();
		return NULL;
	}
	if (!d->open) d->open = web_canvas_open(width, height, 0);
	web_canvas_resize(width, height, width, height);
	current->flags = flags & (SDL_NOFRAME | SDL_RESIZABLE);
	current->w = width;
	current->h = height;
	current->pitch = (Uint16)(width * 4);
	current->pixels = d->pixels;
	SDL_PrivateAppActive(1, SDL_APPACTIVE);
	return current;
}

static void update_rects(SDL_VideoDevice *device, int count, SDL_Rect *rects) {
	SDL_Surface *screen = device->screen;
	Uint32 *out = device->hidden->rgba;
	int x, y;
	if (!screen || !screen->pixels || !out) return;
	for (y = 0; y < screen->h; ++y) {
		const Uint32 *in = (const Uint32 *)((const Uint8 *)screen->pixels + (size_t)y * screen->pitch);
		for (x = 0; x < screen->w; ++x) {
			Uint32 c = in[x];
			*out++ = 0xff000000u | (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff);
		}
	}
	web_canvas_put(device->hidden->rgba, screen->w, screen->h);
	web_yield();
}

static void video_quit(SDL_VideoDevice *device) {
	free_pixels(device);
	if (device->screen) device->screen->pixels = NULL;
	if (device->hidden->open) web_canvas_close();
	device->hidden->open = 0;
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

static void set_caption(SDL_VideoDevice *device, const char *title, const char *icon) {
	if (title) web_set_title(title);
}

/* The browser has an arrow, or none. */
static WMcursor *create_cursor(SDL_VideoDevice *device, Uint8 *data, Uint8 *mask, int w, int h, int hot_x, int hot_y) {
	return (WMcursor *)SDL_calloc(1, sizeof(WMcursor));
}
static void free_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	SDL_free(cursor);
}
static int show_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	web_set_cursor(cursor ? 0 : -1);
	return 1;
}

static void init_keymap(SDL_VideoDevice *device) {
}

static void pump_events(SDL_VideoDevice *device) {
	WebEvent e;
	web_yield();
	while (SDL_VideoSurface && web_next_event(&e)) {
		switch (e.type) {
			case WEB_KEY_DOWN:
			case WEB_KEY_UP:
				send_key(&e);
				break;
			case WEB_MOTION:
				if (!(SDL_GetAppState() & SDL_APPMOUSEFOCUS)) SDL_PrivateAppActive(1, SDL_APPMOUSEFOCUS);
				SDL_PrivateMouseMotion(0, 0, (Sint16)e.x, (Sint16)e.y);
				break;
			case WEB_BUTTON_DOWN:
			case WEB_BUTTON_UP:
				SDL_PrivateMouseButton(e.type == WEB_BUTTON_DOWN ? SDL_PRESSED : SDL_RELEASED, (Uint8)e.button, 0, 0);
				break;
			case WEB_WHEEL: {
				Uint8 button = e.wheel > 0 ? SDL_BUTTON_WHEELUP : SDL_BUTTON_WHEELDOWN;
				int notches = e.wheel > 0 ? e.wheel : -e.wheel;
				while (notches-- > 0) {
					SDL_PrivateMouseButton(SDL_PRESSED, button, 0, 0);
					SDL_PrivateMouseButton(SDL_RELEASED, button, 0, 0);
				}
				break;
			}
			case WEB_LEAVE: SDL_PrivateAppActive(0, SDL_APPMOUSEFOCUS); break;
			case WEB_FOCUS_GAINED: SDL_PrivateAppActive(1, SDL_APPINPUTFOCUS); break;
			case WEB_FOCUS_LOST: SDL_PrivateAppActive(0, SDL_APPINPUTFOCUS); break;
			case WEB_QUIT: SDL_PrivateQuit(); break;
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
	device->SetCaption = set_caption;
	device->CreateWMCursor = create_cursor;
	device->FreeWMCursor = free_cursor;
	device->ShowWMCursor = show_cursor;
	device->InitOSKeymap = init_keymap;
	device->PumpEvents = pump_events;
	device->free = delete_video;
	return device;
}

VideoBootStrap QZ_bootstrap = {"web", "Web page canvas", web_available, create_video};

/* ------------------------------------------------------------------ audio */

/* In sdl_web.js, which calls web_audio_mix for each buffer that it plays. */
int web_audio_open(SDL_AudioDevice *device, int rate, int channels, int samples);
void web_audio_close(void);

struct SDL_PrivateAudioData {
	Uint8 *mixed;
};

/* What SDL's thread does for a buffer on other systems. */
EMSCRIPTEN_KEEPALIVE const Uint8 *web_audio_mix(SDL_AudioDevice *device) {
	Uint8 *out = device->hidden->mixed;
	SDL_memset(out, device->spec.silence, device->spec.size);
	if (!device->enabled || device->paused) return out;
	if (device->convert.needed) {
		SDL_memset(device->convert.buf, device->spec.silence, device->convert.len);
		device->spec.callback(device->spec.userdata, device->convert.buf, device->convert.len);
		SDL_ConvertAudio(&device->convert);
		SDL_memcpy(out, device->convert.buf, SDL_min((Uint32)device->convert.len_cvt, device->spec.size));
	} else {
		device->spec.callback(device->spec.userdata, out, device->spec.size);
	}
	return out;
}

static void close_audio(SDL_AudioDevice *device) {
	web_audio_close();
	SDL_free(device->hidden->mixed);
	device->hidden->mixed = NULL;
}

static int open_audio(SDL_AudioDevice *device, SDL_AudioSpec *spec) {
	/* SDL converts from what was asked for. */
	spec->format = AUDIO_S16SYS;
	if (spec->channels > 2) spec->channels = 2;
	SDL_CalculateAudioSpec(spec);
	device->hidden->mixed = (Uint8 *)SDL_malloc(spec->size);
	if (!device->hidden->mixed) {
		SDL_OutOfMemory();
		return -1;
	}
	if (!web_audio_open(device, spec->freq, spec->channels, spec->samples)) {
		SDL_SetError("The browser cannot play sound");
		return -1;
	}
	return 1; /* no thread is needed */
}

/* The browser only mixes while the app waits, so never while it holds the lock. */
static void audio_nothing(SDL_AudioDevice *device) {
}

static int audio_available(void) {
	return 1;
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
	device->OpenAudio = open_audio;
	device->CloseAudio = close_audio;
	device->LockAudio = audio_nothing;
	device->UnlockAudio = audio_nothing;
	device->free = delete_audio;
	return device;
}

AudioBootStrap COREAUDIO_bootstrap = {"web", "Web Audio", audio_available, create_audio};

/* ------------------------------------------------------------------ time */

static double start;

void SDL_StartTicks(void) {
	start = emscripten_get_now();
}

Uint32 SDL_GetTicks(void) {
	return (Uint32)(emscripten_get_now() - start);
}

void SDL_Delay(Uint32 milliseconds) {
	web_sleep(milliseconds > 0x7fffffff ? 0x7fffffff : (int)milliseconds);
}

/* SDL_SetTimer is not supported; the extension does not use it. */
int SDL_SYS_TimerInit(void) {
	return 0;
}

void SDL_SYS_TimerQuit(void) {
}

int SDL_SYS_StartTimer(void) {
	SDL_SetError("There are no timers in a web page");
	return -1;
}

void SDL_SYS_StopTimer(void) {
}
