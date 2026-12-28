/* sdl_embed_win32.c - SDL 1.2's video driver for an app that is shown inside another program, as in a
 * web page (bubblert_embed.h): a 32-bit software surface without a window. It is only there for such
 * an app; SDL's own drivers do the rest.
 */
#include "SDL_config.h"
#include "SDL_video.h"
#include "SDL_mouse.h"
#include "../../BubbleRT/SDL-1.2-main/src/video/SDL_sysvideo.h"
#include "../../BubbleRT/SDL-1.2-main/src/video/SDL_pixels_c.h"
#include "../../BubbleRT/SDL-1.2-main/src/events/SDL_events_c.h"
#include "../windows/win_embed.h"
#include <math.h>

struct SDL_PrivateVideoData {
	void *pixels;
};

struct WMcursor {
	int unused;
};

/* ------------------------------------------------------------------ keys */

static SDLKey key_of(int vk, int lparam) {
	static const struct { int vk; SDLKey key; } keys[] = {
		{VK_BACK, SDLK_BACKSPACE}, {VK_TAB, SDLK_TAB}, {VK_CLEAR, SDLK_CLEAR}, {VK_PAUSE, SDLK_PAUSE},
		{VK_ESCAPE, SDLK_ESCAPE}, {VK_SPACE, SDLK_SPACE}, {VK_DELETE, SDLK_DELETE}, {VK_INSERT, SDLK_INSERT},
		{VK_UP, SDLK_UP}, {VK_DOWN, SDLK_DOWN}, {VK_LEFT, SDLK_LEFT}, {VK_RIGHT, SDLK_RIGHT},
		{VK_HOME, SDLK_HOME}, {VK_END, SDLK_END}, {VK_PRIOR, SDLK_PAGEUP}, {VK_NEXT, SDLK_PAGEDOWN},
		{VK_DECIMAL, SDLK_KP_PERIOD}, {VK_DIVIDE, SDLK_KP_DIVIDE}, {VK_MULTIPLY, SDLK_KP_MULTIPLY},
		{VK_SUBTRACT, SDLK_KP_MINUS}, {VK_ADD, SDLK_KP_PLUS}, {VK_NUMLOCK, SDLK_NUMLOCK},
		{VK_CAPITAL, SDLK_CAPSLOCK}, {VK_SCROLL, SDLK_SCROLLOCK}, {VK_LWIN, SDLK_LSUPER}, {VK_RWIN, SDLK_RSUPER},
		{VK_HELP, SDLK_HELP}, {VK_SNAPSHOT, SDLK_PRINT}, {VK_CANCEL, SDLK_BREAK}, {VK_APPS, SDLK_MENU},
		{0xBA, SDLK_SEMICOLON}, {0xBB, SDLK_EQUALS}, {0xBC, SDLK_COMMA}, {0xBD, SDLK_MINUS}, {0xBE, SDLK_PERIOD},
		{0xBF, SDLK_SLASH}, {0xC0, SDLK_BACKQUOTE}, {0xDB, SDLK_LEFTBRACKET}, {0xDC, SDLK_BACKSLASH},
		{0xDD, SDLK_RIGHTBRACKET}, {0xDE, SDLK_QUOTE}, {0xE2, SDLK_LESS}
	};
	int extended = lparam & (1 << 24), i;
	if (vk >= 'A' && vk <= 'Z') return (SDLKey)(vk - 'A' + SDLK_a);
	if (vk >= '0' && vk <= '9') return (SDLKey)(vk - '0' + SDLK_0);
	if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return (SDLKey)(vk - VK_NUMPAD0 + SDLK_KP0);
	if (vk >= VK_F1 && vk <= VK_F15) return (SDLKey)(vk - VK_F1 + SDLK_F1);
	if (vk == VK_RETURN) return extended ? SDLK_KP_ENTER : SDLK_RETURN;
	if (vk == VK_CONTROL) return extended ? SDLK_RCTRL : SDLK_LCTRL;
	if (vk == VK_MENU) return extended ? SDLK_RALT : SDLK_LALT;
	if (vk == VK_SHIFT) return ((lparam >> 16) & 0xFF) == 0x36 ? SDLK_RSHIFT : SDLK_LSHIFT;
	for (i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i) {
		if (keys[i].vk == vk) return keys[i].key;
	}
	return SDLK_UNKNOWN;
}

static void send_key(Uint8 state, const EmbedMessage *m) {
	SDL_keysym key;
	SDL_memset(&key, 0, sizeof(key));
	key.scancode = (Uint8)(m->c >> 16);
	key.sym = key_of(m->b, m->c);
	if (state == SDL_PRESSED && SDL_TranslateUNICODE) key.unicode = m->text[0];
	SDL_PrivateKeyboard(state, &key);
}

/* ------------------------------------------------------------------ the mouse */

static Sint16 pixel(double at) {
	return (Sint16)(at < -32768 ? -32768 : at > 32767 ? 32767 : floor(at));
}

static void mouse(const EmbedMessage *m) {
	static int inside, wheel; /* the part of a notch that a fine wheel has turned */
	Uint8 button = 0, state = SDL_PRESSED;
	if (m->a == WM_MOUSELEAVE) {
		inside = 0;
		SDL_PrivateAppActive(0, SDL_APPMOUSEFOCUS);
		return;
	}
	if (!inside) {
		inside = 1;
		SDL_PrivateAppActive(1, SDL_APPMOUSEFOCUS);
	}
	SDL_PrivateMouseMotion(0, 0, pixel(m->x), pixel(m->y));
	switch (m->a) {
		case WM_LBUTTONDOWN: button = SDL_BUTTON_LEFT; break;
		case WM_MBUTTONDOWN: button = SDL_BUTTON_MIDDLE; break;
		case WM_RBUTTONDOWN: button = SDL_BUTTON_RIGHT; break;
		case WM_LBUTTONUP: button = SDL_BUTTON_LEFT; state = SDL_RELEASED; break;
		case WM_MBUTTONUP: button = SDL_BUTTON_MIDDLE; state = SDL_RELEASED; break;
		case WM_RBUTTONUP: button = SDL_BUTTON_RIGHT; state = SDL_RELEASED; break;
		case WM_MOUSEWHEEL:
			for (wheel += m->b; wheel >= WHEEL_DELTA || wheel <= -WHEEL_DELTA; wheel -= wheel > 0 ? WHEEL_DELTA : -WHEEL_DELTA) {
				button = wheel > 0 ? SDL_BUTTON_WHEELUP : SDL_BUTTON_WHEELDOWN;
				SDL_PrivateMouseButton(SDL_PRESSED, button, 0, 0);
				SDL_PrivateMouseButton(SDL_RELEASED, button, 0, 0);
			}
			return;
	}
	if (button) SDL_PrivateMouseButton(state, button, 0, 0);
}

/* ------------------------------------------------------------------ the driver */

static int video_init(SDL_VideoDevice *device, SDL_PixelFormat *format) {
	format->BitsPerPixel = 32;
	format->BytesPerPixel = 4;
	format->Rmask = 0xff0000;
	format->Gmask = 0xff00;
	format->Bmask = 0xff;
	device->info.wm_available = 1;
	device->info.current_w = embed_shared()->width;
	device->info.current_h = embed_shared()->height;
	return 0;
}

static SDL_Rect **list_modes(SDL_VideoDevice *device, SDL_PixelFormat *format, Uint32 flags) {
	return format->BitsPerPixel == 32 ? (SDL_Rect **)-1 : NULL; /* any size */
}

static SDL_Surface *set_video_mode(SDL_VideoDevice *device, SDL_Surface *current, int width, int height, int bpp,
		Uint32 flags) {
	void *pixels = SDL_calloc((size_t)width * (size_t)height, 4);
	if (!pixels || !SDL_ReallocFormat(current, 32, 0xff0000, 0xff00, 0xff, 0)) {
		if (pixels) SDL_free(pixels);
		SDL_OutOfMemory();
		return NULL;
	}
	if (device->hidden->pixels) SDL_free(device->hidden->pixels);
	device->hidden->pixels = pixels;
	current->flags = flags & (SDL_NOFRAME | SDL_RESIZABLE);
	current->w = width;
	current->h = height;
	current->pitch = (Uint16)(width * 4);
	current->pixels = pixels;
	SDL_PrivateAppActive(1, SDL_APPACTIVE);
	return current;
}

static void update_rects(SDL_VideoDevice *device, int count, SDL_Rect *rects) {
	SDL_Surface *screen = device->screen;
	unsigned char *out;
	int slot, y;
	if (!screen || !screen->pixels) return;
	out = embed_begin_frame(screen->w, screen->h, &slot);
	if (!out) return;
	for (y = 0; y < screen->h; ++y) {
		memcpy(out + (size_t)y * screen->w * 4, (const char *)screen->pixels + (size_t)y * screen->pitch, (size_t)screen->w * 4);
	}
	embed_end_frame(slot, screen->w, screen->h, screen->w, screen->h);
}

static void video_quit(SDL_VideoDevice *device) {
	if (device->hidden->pixels) SDL_free(device->hidden->pixels);
	device->hidden->pixels = NULL;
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

/* The host has an arrow, or none. */
static WMcursor *create_cursor(SDL_VideoDevice *device, Uint8 *data, Uint8 *mask, int w, int h, int hot_x, int hot_y) {
	return (WMcursor *)SDL_calloc(1, sizeof(WMcursor));
}
static void free_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	SDL_free(cursor);
}
static int show_cursor(SDL_VideoDevice *device, WMcursor *cursor) {
	embed_send(EMBED_CURSOR, cursor ? 0 : -1, 0, 0, 0, 0);
	return 1;
}

static void init_keymap(SDL_VideoDevice *device) {
}

static void pump_events(SDL_VideoDevice *device) {
	EmbedMessage m;
	/* Without a video mode there is nobody to tell yet. */
	while (SDL_VideoSurface && embed_receive(&m)) {
		if (m.type == EMBED_MOUSE) mouse(&m);
		else if (m.type == EMBED_KEY) send_key(m.a == WM_KEYDOWN || m.a == WM_SYSKEYDOWN ? SDL_PRESSED : SDL_RELEASED, &m);
		else if (m.type == EMBED_FOCUS) SDL_PrivateAppActive(m.a != 0, SDL_APPINPUTFOCUS);
		else if (m.type == EMBED_QUIT) SDL_PrivateQuit();
	}
}

static int available(void) {
	return embed_active();
}

static void delete_device(SDL_VideoDevice *device) {
	SDL_free(device->hidden);
	SDL_free(device);
}

static SDL_VideoDevice *create_device(int index) {
	SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(*device));
	if (device) device->hidden = (struct SDL_PrivateVideoData *)SDL_calloc(1, sizeof(*device->hidden));
	if (!device || !device->hidden) {
		if (device) SDL_free(device);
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
	device->free = delete_device;
	return device;
}

VideoBootStrap QZ_bootstrap = {"embed", "BubbleRT embedded", available, create_device};
