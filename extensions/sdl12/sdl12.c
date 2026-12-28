#include "bubblert_extension.h"
#ifdef _WIN32
#define DECLSPEC __declspec(dllimport)
#endif
#include "SDL.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static FZInterfaceClassdbRegisterClass register_class;
static FZInterfaceClassdbRegisterMethod register_method;
static FZInterfaceVariantAsBool as_bool;
static FZInterfaceVariantAsInt as_int;
static FZInterfaceVariantAsFloat as_float;
static FZInterfaceVariantAsString as_string;
static FZInterfaceVariantSetInt set_int;
static FZInterfaceVariantSetFloat set_float;
static FZInterfaceVariantSetBool set_bool;
static FZInterfaceVariantSetString set_string;
static FZInterfaceVariantSetDictionary set_dictionary;
static FZInterfaceVariantNew new_variant;
static FZInterfaceVariantDestroy destroy_variant;
static FZInterfaceDictionarySet dictionary_set;
static FZInterfaceClassdbInstantiate instantiate;
static FZInterfaceVariantAsObject as_object;
static FZInterfaceVariantSetObject set_object;
static FZInterfaceVariantSetNil set_nil;
static FZInterfaceObjectIsClass is_class;
static FZInterfaceObjectGetExtensionInstance extension_instance;

/* ------------------------------------------------------------------ objects */

/* SDL12Sprite: a decoded BMP or an image made with create_image. */
typedef struct {
	SDL_Surface *surface;
} Sprite;

/* Decoded PCM, as 16-bit stereo frames at MIX_RATE. Playing channels and the
 * SDL12Sound that loaded it each hold a reference; refs change under the audio lock. */
typedef struct {
	Sint16 *frames;
	Uint32 count;
	int refs;
} SoundData;

/* SDL12Sound */
typedef struct {
	SoundData *data;
} Sound;

/* SDL 1.2 has one display surface and one playback device per process. */
static SDL_Surface *screen;
static SDL_Surface *target; /* the image drawing goes to, or NULL for the screen */

#define MIX_RATE 44100
#define MIX_CHANNELS 16
#define MIX_FULL 256

typedef struct {
	SoundData *data;
	Uint32 position;
	int volume; /* 0 to MIX_FULL */
	int loop;
} Channel;

static int audio_open;
static Channel channels[MIX_CHANNELS];
static int master_volume = MIX_FULL;
static Sint32 *mix_buffer;
static int mix_frames;
static SoundData *wav_clip; /* the clip play_wav last started */
static int wav_channel = -1;

static void release_sound(SoundData *data) {
	if (data && --data->refs == 0) {
		free(data->frames);
		free(data);
	}
}

static void free_channel(Channel *channel) {
	release_sound(channel->data);
	channel->data = NULL;
}

static FZClassInstancePtr create_sprite(void *userdata, FZObjectPtr object) {
	return calloc(1, sizeof(Sprite));
}

static void free_sprite(void *userdata, FZClassInstancePtr instance) {
	Sprite *sprite = (Sprite *)instance;
	if (sprite) {
		if (sprite->surface && sprite->surface == target) target = NULL;
		SDL_FreeSurface(sprite->surface);
		free(sprite);
	}
}

static FZClassInstancePtr create_sound(void *userdata, FZObjectPtr object) {
	return calloc(1, sizeof(Sound));
}

static void free_sound(void *userdata, FZClassInstancePtr instance) {
	Sound *sound = (Sound *)instance;
	if (sound) {
		SDL_LockAudio();
		release_sound(sound->data);
		SDL_UnlockAudio();
		free(sound);
	}
}

#define METHOD(name) static void name(void *userdata, FZClassInstancePtr instance, \
		const FZConstVariantPtr *args, FZInt argc, FZVariantPtr result, FZCallError *error)

static void fail(FZVariantPtr result, const char *message) {
	SDL_SetError("%s", message);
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

static Sprite *sprite_arg(FZConstVariantPtr arg) {
	FZObjectPtr object = as_object(arg);
	Sprite *sprite = object && is_class(object, "SDL12Sprite") ? (Sprite *)extension_instance(object) : NULL;
	return sprite && sprite->surface ? sprite : NULL;
}

static Sound *sound_arg(FZConstVariantPtr arg) {
	FZObjectPtr object = as_object(arg);
	Sound *sound = object && is_class(object, "SDL12Sound") ? (Sound *)extension_instance(object) : NULL;
	return sound && sound->data ? sound : NULL;
}

/* Wraps a surface in a new SDL12Sprite, or frees it and returns nil. */
static void return_sprite(FZVariantPtr result, SDL_Surface *surface) {
	FZObjectPtr object = instantiate("SDL12Sprite");
	Sprite *sprite;
	set_object(result, object);
	sprite = object ? (Sprite *)extension_instance(object) : NULL;
	if (!sprite) {
		set_nil(result);
		SDL_FreeSurface(surface);
		SDL_SetError("Cannot allocate an SDL12Sprite");
		return;
	}
	sprite->surface = surface;
}

/* ------------------------------------------------------------------ window */

METHOD(open_window) {
	FZInt w = as_int(args[0]), h = as_int(args[1]);
	int length;
	char *title;
	/* A 32-bit surface has a Uint16 pitch and SDL_Rect uses Sint16 coordinates. */
	if (w < 1 || w >= 16384 || h < 1 || h > 32767) {
		fail(result, "Window dimensions are outside the SDL 1.2 surface range");
		return;
	}
	if (!screen && SDL_WasInit(SDL_INIT_VIDEO)) {
		fail(result, "SDL video is already in use");
		return;
	}
	title = copy_string(args[2], &length);
	if (!title) {
		fail(result, "Cannot allocate the window title");
		return;
	}
	screen = SDL_SetVideoMode((int)w, (int)h, 32, SDL_SWSURFACE);
	if (screen) SDL_WM_SetCaption(title, NULL);
	else SDL_QuitSubSystem(SDL_INIT_VIDEO);
	free(title);
	set_bool(result, screen != NULL);
}

static void close_video(void) {
	if (screen) SDL_QuitSubSystem(SDL_INIT_VIDEO);
	screen = NULL;
}

METHOD(close_window) {
	close_video();
}

METHOD(set_title) {
	int length;
	char *title;
	if (!screen) {
		fail(result, "Open an SDL window before setting its title");
		return;
	}
	title = copy_string(args[0], &length);
	if (!title) {
		fail(result, "Cannot allocate the window title");
		return;
	}
	SDL_WM_SetCaption(title, NULL);
	free(title);
	set_bool(result, 1);
}

/* ------------------------------------------------------------------ drawing */

/* Where clear, fill_rect, blend_rect, draw_sprite and get_pixel go. */
static SDL_Surface *drawing_surface(FZVariantPtr result) {
	SDL_Surface *surface = target ? target : screen;
	if (!surface) fail(result, "Open an SDL window or draw to an image first");
	return surface;
}

static int rect_args(const FZConstVariantPtr *args, SDL_Rect *rect, FZVariantPtr result) {
	FZInt x = as_int(args[0]), y = as_int(args[1]);
	FZInt w = as_int(args[2]), h = as_int(args[3]);
	if (x < -32768 || x > 32767 || y < -32768 || y > 32767 ||
			w < 0 || w > 65535 || h < 0 || h > 65535) {
		fail(result, "Rectangle is outside the SDL 1.2 coordinate range");
		return 0;
	}
	rect->x = (Sint16)x;
	rect->y = (Sint16)y;
	rect->w = (Uint16)w;
	rect->h = (Uint16)h;
	return 1;
}

static int rgb_arg(FZConstVariantPtr arg, FZInt *rgb, FZVariantPtr result) {
	*rgb = as_int(arg);
	if (*rgb < 0 || *rgb > 0xffffff) {
		fail(result, "Color must be an RGB integer from 0 to 0xffffff");
		return 0;
	}
	return 1;
}

/* clear(rgb) and fill_rect(x, y, width, height, rgb). */
METHOD(fill) {
	SDL_Rect rect;
	SDL_Rect *area = NULL;
	FZInt rgb;
	SDL_Surface *surface = drawing_surface(result);
	if (!surface || !rgb_arg(args[argc - 1], &rgb, result)) return;
	if (argc == 5) {
		if (!rect_args(args, &rect, result)) return;
		area = &rect;
	}
	set_bool(result, SDL_FillRect(surface, area,
			SDL_MapRGB(surface->format, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb)) == 0);
}

static Uint32 read_pixel(SDL_Surface *surface, int x, int y) {
	Uint8 *p = (Uint8 *)surface->pixels + y * surface->pitch + x * surface->format->BytesPerPixel;
	switch (surface->format->BytesPerPixel) {
		case 1: return *p;
		case 2: return *(Uint16 *)p;
		case 3: return SDL_BYTEORDER == SDL_BIG_ENDIAN ? (p[0] << 16) | (p[1] << 8) | p[2] : p[0] | (p[1] << 8) | (p[2] << 16);
		default: return *(Uint32 *)p;
	}
}

static void write_pixel(SDL_Surface *surface, int x, int y, Uint32 pixel) {
	Uint8 *p = (Uint8 *)surface->pixels + y * surface->pitch + x * surface->format->BytesPerPixel;
	switch (surface->format->BytesPerPixel) {
		case 1: *p = (Uint8)pixel; break;
		case 2: *(Uint16 *)p = (Uint16)pixel; break;
		case 3:
			if (SDL_BYTEORDER == SDL_BIG_ENDIAN) {
				p[0] = (Uint8)(pixel >> 16); p[1] = (Uint8)(pixel >> 8); p[2] = (Uint8)pixel;
			} else {
				p[0] = (Uint8)pixel; p[1] = (Uint8)(pixel >> 8); p[2] = (Uint8)(pixel >> 16);
			}
			break;
		default: *(Uint32 *)p = pixel;
	}
}

/* blend_rect(x, y, width, height, rgb, alpha): fill_rect, mixed with what is
 * there by alpha from 0 (unchanged) to 1 (opaque). */
METHOD(blend_rect) {
	SDL_Rect rect, clip;
	FZInt rgb;
	FZFloat alpha = as_float(args[5]);
	int a, x, y, x0, y0, x1, y1;
	SDL_Surface *surface = drawing_surface(result);
	if (!surface || !rgb_arg(args[4], &rgb, result) || !rect_args(args, &rect, result)) return;
	if (!(alpha >= 0 && alpha <= 1)) {
		fail(result, "Alpha must be between 0 and 1");
		return;
	}
	a = (int)(alpha * 255 + 0.5);
	if (a == 255) {
		set_bool(result, SDL_FillRect(surface, &rect,
				SDL_MapRGB(surface->format, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb)) == 0);
		return;
	}
	SDL_GetClipRect(surface, &clip);
	x0 = rect.x > clip.x ? rect.x : clip.x;
	y0 = rect.y > clip.y ? rect.y : clip.y;
	x1 = rect.x + rect.w < clip.x + clip.w ? rect.x + rect.w : clip.x + clip.w;
	y1 = rect.y + rect.h < clip.y + clip.h ? rect.y + rect.h : clip.y + clip.h;
	if (a > 0 && x0 < x1 && y0 < y1) {
		int r = (int)(rgb >> 16) & 255, g = (int)(rgb >> 8) & 255, b = (int)rgb & 255;
		if (SDL_LockSurface(surface) < 0) {
			set_bool(result, 0);
			return;
		}
		for (y = y0; y < y1; ++y) {
			for (x = x0; x < x1; ++x) {
				Uint8 pr, pg, pb;
				SDL_GetRGB(read_pixel(surface, x, y), surface->format, &pr, &pg, &pb);
				write_pixel(surface, x, y, SDL_MapRGB(surface->format,
						(Uint8)(pr + (r - pr) * a / 255), (Uint8)(pg + (g - pg) * a / 255),
						(Uint8)(pb + (b - pb) * a / 255)));
			}
		}
		SDL_UnlockSurface(surface);
	}
	set_bool(result, 1);
}

/* get_pixel(x, y): the drawing surface's 0xRRGGBB there, or -1 outside it. */
METHOD(get_pixel) {
	FZInt x = as_int(args[0]), y = as_int(args[1]);
	Uint8 r, g, b;
	SDL_Surface *surface = target ? target : screen;
	set_int(result, -1);
	if (!surface) {
		SDL_SetError("Open an SDL window or draw to an image first");
		return;
	}
	if (x < 0 || y < 0 || x >= surface->w || y >= surface->h) return;
	if (SDL_LockSurface(surface) < 0) return;
	SDL_GetRGB(read_pixel(surface, (int)x, (int)y), surface->format, &r, &g, &b);
	SDL_UnlockSurface(surface);
	set_int(result, (r << 16) | (g << 8) | b);
}

/* create_image(width, height): a black off-screen SDL12Sprite to draw on. */
METHOD(create_image) {
	FZInt w = as_int(args[0]), h = as_int(args[1]);
	SDL_Surface *surface;
	if (w < 1 || w >= 16384 || h < 1 || h > 32767) {
		SDL_SetError("Image dimensions are outside the SDL 1.2 surface range");
		return;
	}
	surface = SDL_CreateRGBSurface(SDL_SWSURFACE, (int)w, (int)h, 32, 0xff0000, 0xff00, 0xff, 0);
	if (!surface) return;
	SDL_FillRect(surface, NULL, 0);
	return_sprite(result, surface);
}

/* draw_to(sprite) sends drawing to an image; draw_to_screen() sends it back. */
METHOD(draw_to) {
	Sprite *sprite = sprite_arg(args[0]);
	if (!sprite) {
		fail(result, "Expected a loaded SDL12Sprite");
		return;
	}
	target = sprite->surface;
	set_bool(result, 1);
}

METHOD(draw_to_screen) {
	target = NULL;
}

METHOD(sprite_width) {
	Sprite *sprite = sprite_arg(args[0]);
	set_int(result, sprite ? sprite->surface->w : -1);
}

METHOD(sprite_height) {
	Sprite *sprite = sprite_arg(args[0]);
	set_int(result, sprite ? sprite->surface->h : -1);
}

METHOD(present) {
	if (!screen) fail(result, "Open an SDL window before presenting");
	else set_bool(result, SDL_Flip(screen) == 0);
}

METHOD(get_ticks) {
	set_int(result, (FZInt)SDL_GetTicks());
}

/* ------------------------------------------------------------------ events */

static void field(FZVariantPtr dict, FZVariantPtr key, FZVariantPtr value, const char *name) {
	set_string(key, name, -1);
	dictionary_set(dict, key, value);
}

static void int_field(FZVariantPtr dict, FZVariantPtr key, FZVariantPtr value, const char *name, int n) {
	set_int(value, n);
	field(dict, key, value, name);
}

METHOD(poll_event) {
	SDL_Event event;
	FZVariantPtr key, value;
	const char *type;
	if (!screen || !SDL_PollEvent(&event)) return;
	set_dictionary(result);
	key = new_variant();
	value = new_variant();
	switch (event.type) {
		case SDL_QUIT: type = "quit"; break;
		case SDL_VIDEOEXPOSE: type = "expose"; break;
		case SDL_KEYDOWN:
		case SDL_KEYUP:
			type = event.type == SDL_KEYDOWN ? "key_down" : "key_up";
			set_string(value, SDL_GetKeyName(event.key.keysym.sym), -1);
			field(result, key, value, "key");
			int_field(result, key, value, "sym", event.key.keysym.sym);
			int_field(result, key, value, "mod", event.key.keysym.mod);
			break;
		case SDL_MOUSEMOTION:
			type = "mouse_motion";
			int_field(result, key, value, "x", event.motion.x);
			int_field(result, key, value, "y", event.motion.y);
			int_field(result, key, value, "dx", event.motion.xrel);
			int_field(result, key, value, "dy", event.motion.yrel);
			break;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			type = event.type == SDL_MOUSEBUTTONDOWN ? "mouse_down" : "mouse_up";
			int_field(result, key, value, "button", event.button.button);
			int_field(result, key, value, "x", event.button.x);
			int_field(result, key, value, "y", event.button.y);
			break;
		default:
			type = "other";
			int_field(result, key, value, "code", event.type);
	}
	set_string(value, type, -1);
	field(result, key, value, "type");
	destroy_variant(key);
	destroy_variant(value);
}

/* ------------------------------------------------------------------ BMP files */

static Uint32 read_le32(const Uint8 *p) {
	return p[0] | ((Uint32)p[1] << 8) | ((Uint32)p[2] << 16) | ((Uint32)p[3] << 24);
}

static void write_le32(Uint8 *p, Uint32 value) {
	value = SDL_SwapLE32(value);
	memcpy(p, &value, sizeof(value));
}

/* Check the dimensions and padded rows before SDL allocates a surface. Present
 * SDL 1.2's decoder with a classic 40-byte RGB header, even for V4/V5 images
 * or files with a gap before their pixels. Its palette reader starts at byte 54. */
static SDL_Surface *decode_bmp(Uint8 *data, int length) {
	Uint32 header, pixels, width, stride, colors = 0, palette_bytes;
	Sint32 height;
	int depth;
	Uint8 *start;
	SDL_RWops *stream;
	if (length < 54 || memcmp(data, "BM", 2)) goto invalid;
	header = read_le32(data + 14);
	pixels = read_le32(data + 10);
	if (pixels > (Uint32)length || pixels < 54 || header < 40 || header > pixels - 14) goto invalid;
	if (data[26] != 1 || data[27] || read_le32(data + 30) != 0) goto invalid;
	depth = data[28] | (data[29] << 8);
	if (depth != 1 && depth != 4 && depth != 8 && depth != 16 && depth != 24 && depth != 32) goto invalid;
	width = read_le32(data + 18);
	height = (Sint32)read_le32(data + 22);
	if (!width || width >= 16384 || !height || height < -32767 || height > 32767) goto invalid;
	stride = ((width * depth + 31) / 32) * 4;
	if ((Uint32)abs(height) > ((Uint32)length - pixels) / stride) goto invalid;
	if (depth <= 8) {
		colors = read_le32(data + 46);
		if (!colors) colors = 1u << depth;
		if (colors > (1u << depth)) goto invalid;
	}
	palette_bytes = colors * 4;
	if (palette_bytes > pixels - 14 - header) goto invalid;
	start = data + pixels - palette_bytes - 54;
	memmove(start + 54, data + 14 + header, palette_bytes);
	memmove(start, data, 54);
	write_le32(start + 10, 54 + palette_bytes);
	write_le32(start + 14, 40);
	write_le32(start + 46, colors);
	stream = SDL_RWFromConstMem(start, length - (int)(start - data));
	return stream ? SDL_LoadBMP_RW(stream, 1) : NULL;
invalid:
	SDL_SetError("Expected a complete uncompressed Windows RGB BMP within the SDL surface size limits");
	return NULL;
}

METHOD(load_bmp) {
	FZInt key = as_int(args[1]);
	int length;
	Uint8 *data;
	SDL_Surface *surface;
	if (key < -1 || key > 0xffffff) {
		SDL_SetError("Transparent color must be -1 or an RGB integer from 0 to 0xffffff");
		return;
	}
	data = (Uint8 *)copy_string(args[0], &length);
	if (!data) {
		SDL_SetError("Cannot allocate the BMP data");
		return;
	}
	surface = decode_bmp(data, length);
	free(data);
	if (!surface) return;
	if (key >= 0 && SDL_SetColorKey(surface, SDL_SRCCOLORKEY,
			SDL_MapRGB(surface->format, (Uint8)(key >> 16), (Uint8)(key >> 8), (Uint8)key)) < 0) {
		SDL_FreeSurface(surface);
		return;
	}
	return_sprite(result, surface);
}

/* save_bmp(sprite): the image as the bytes of a Windows BMP file, or nil. */
METHOD(save_bmp) {
	Sprite *sprite = sprite_arg(args[0]);
	SDL_Surface *surface;
	SDL_RWops *stream;
	Uint8 *buffer;
	size_t capacity;
	int written;
	if (!sprite) {
		SDL_SetError("Expected a loaded SDL12Sprite");
		return;
	}
	surface = sprite->surface;
	/* SDL writes 8-bit images with their palette and everything else as 24-bit rows. */
	capacity = 54 + 256 * 4 + (size_t)((surface->w * 4 + 3) & ~3) * (size_t)surface->h;
	buffer = (Uint8 *)malloc(capacity);
	stream = buffer ? SDL_RWFromMem(buffer, (int)capacity) : NULL;
	if (!stream) {
		free(buffer);
		SDL_SetError("Cannot allocate the BMP data");
		return;
	}
	if (SDL_SaveBMP_RW(surface, stream, 0) == 0) {
		written = SDL_RWtell(stream);
		if (written > 0) set_string(result, (const char *)buffer, written);
	}
	SDL_RWclose(stream);
	free(buffer);
}

METHOD(draw_sprite) {
	FZInt x = as_int(args[1]), y = as_int(args[2]);
	SDL_Rect dest = {0};
	Sprite *sprite;
	SDL_Surface *surface = drawing_surface(result);
	if (!surface) return;
	sprite = sprite_arg(args[0]);
	if (!sprite) {
		fail(result, "Expected a loaded SDL12Sprite");
		return;
	}
	if (sprite->surface == surface) {
		fail(result, "Cannot draw an image onto itself");
		return;
	}
	if (x < -32768 || x > 32767 || y < -32768 || y > 32767) {
		fail(result, "Sprite position is outside the SDL 1.2 coordinate range");
		return;
	}
	dest.x = (Sint16)x;
	dest.y = (Sint16)y;
	set_bool(result, SDL_BlitSurface(sprite->surface, NULL, surface, &dest) == 0);
}

/* ------------------------------------------------------------------ audio */

/* Locate complete, word-aligned RIFF chunks before handing PCM to SDL. */
static int read_wave(const Uint8 *data, int length, SDL_AudioSpec *spec,
		const Uint8 **samples, Uint32 *size) {
	Uint32 pos = 12, end, bytes;
	if (length < 12 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) return 0;
	end = read_le32(data + 4);
	if (end < 4 || end > (Uint32)length - 8) return 0;
	end += 8;
	while (end - pos >= 8) {
		const Uint8 *chunk = data + pos;
		const Uint8 *body = chunk + 8;
		bytes = read_le32(chunk + 4);
		pos += 8;
		if (bytes > end - pos) return 0;
		if (!memcmp(chunk, "fmt ", 4)) {
			Uint32 rate;
			if (bytes < 16 || body[0] != 1 || body[1] || body[3] || body[15]) return 0;
			if (body[2] != 1 && body[2] != 2) return 0;
			if (body[14] != 8 && body[14] != 16) return 0;
			rate = read_le32(body + 4);
			if (rate < 8000 || rate > 192000) return 0;
			spec->freq = (int)rate;
			spec->channels = body[2];
			spec->format = body[14] == 8 ? AUDIO_U8 : AUDIO_S16LSB;
		} else if (!memcmp(chunk, "data", 4)) {
			int frame_bytes = spec->channels * (spec->format == AUDIO_U8 ? 1 : 2);
			if (!frame_bytes || !bytes || bytes % frame_bytes) return 0;
			*samples = body;
			*size = bytes;
			return 1;
		}
		pos += bytes;
		if (pos == end) break;
		pos += bytes & 1;
	}
	return 0;
}


static int wave_sample(const Uint8 *samples, Uint16 format, int channels_in, Uint32 frame, int channel) {
	if (channel >= channels_in) channel = 0;
	if (format == AUDIO_U8) return ((int)samples[frame * channels_in + channel] - 128) << 8;
	samples += (frame * channels_in + channel) * 2;
	return (Sint16)(samples[0] | (samples[1] << 8));
}

/* Decodes PCM WAV bytes to 16-bit stereo at MIX_RATE, resampling linearly. */
static SoundData *decode_sound(const Uint8 *data, int length) {
	SDL_AudioSpec spec = {0};
	const Uint8 *samples;
	Uint32 size, in_frames, out_frames, i;
	double step;
	SoundData *sound;
	if (!read_wave(data, length, &spec, &samples, &size)) {
		SDL_SetError("Expected mono or stereo 8/16-bit PCM WAV data (8000-192000 Hz)");
		return NULL;
	}
	in_frames = size / (spec.channels * (spec.format == AUDIO_U8 ? 1 : 2));
	step = (double)spec.freq / MIX_RATE;
	out_frames = (Uint32)((double)in_frames / step);
	if (out_frames < 1) out_frames = 1;
	if (out_frames > (1u << 28)) {
		SDL_SetError("The sound is too long");
		return NULL;
	}
	sound = (SoundData *)calloc(1, sizeof(SoundData));
	if (sound) sound->frames = (Sint16 *)malloc(out_frames * 2 * sizeof(Sint16));
	if (!sound || !sound->frames) {
		free(sound);
		SDL_SetError("Cannot allocate the sound");
		return NULL;
	}
	for (i = 0; i < out_frames; ++i) {
		double position = i * step;
		Uint32 a = (Uint32)position, b = a + 1 < in_frames ? a + 1 : a;
		double t = position - a;
		int c;
		if (a >= in_frames) a = b = in_frames - 1;
		for (c = 0; c < 2; ++c) {
			int s0 = wave_sample(samples, spec.format, spec.channels, a, c);
			int s1 = wave_sample(samples, spec.format, spec.channels, b, c);
			sound->frames[i * 2 + c] = (Sint16)(s0 + (s1 - s0) * t);
		}
	}
	sound->count = out_frames;
	sound->refs = 1;
	return sound;
}

/* Runs on SDL's audio thread with the audio lock held. */
static void SDLCALL mix_audio(void *userdata, Uint8 *stream, int len) {
	Sint16 *out = (Sint16 *)stream;
	int frames = len / 4, i, c;
	memset(stream, 0, len);
	if (frames > mix_frames) frames = mix_frames;
	memset(mix_buffer, 0, frames * 2 * sizeof(Sint32));
	for (c = 0; c < MIX_CHANNELS; ++c) {
		Channel *channel = &channels[c];
		Sint32 *mix = mix_buffer;
		int left = frames;
		while (channel->data && left > 0) {
			const Sint16 *source;
			Uint32 n = channel->data->count - channel->position;
			if (n == 0) {
				if (!channel->loop) break;
				channel->position = 0;
				continue;
			}
			if (n > (Uint32)left) n = (Uint32)left;
			source = channel->data->frames + channel->position * 2;
			for (i = 0; i < (int)n * 2; ++i) mix[i] += source[i] * channel->volume;
			mix += n * 2;
			left -= (int)n;
			channel->position += n;
		}
		if (channel->data && !channel->loop && channel->position >= channel->data->count) free_channel(channel);
	}
	for (i = 0; i < frames * 2; ++i) {
		Sint32 v = mix_buffer[i] / MIX_FULL * master_volume / MIX_FULL;
		out[i] = (Sint16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
}

/* The device opens once, as 16-bit stereo at MIX_RATE, and stays open: reopening
 * waveOut for every sound stalled the caller for a large part of a second. */
static int open_device(void) {
	SDL_AudioSpec spec = {0};
	if (audio_open) return 1;
	if (SDL_WasInit(SDL_INIT_AUDIO)) {
		SDL_SetError("SDL audio is already in use");
		return 0;
	}
	spec.freq = MIX_RATE;
	spec.format = AUDIO_S16SYS;
	spec.channels = 2;
	spec.samples = 2048;
	spec.callback = mix_audio;
	mix_frames = spec.samples;
	mix_buffer = (Sint32 *)malloc(mix_frames * 2 * sizeof(Sint32));
	if (!mix_buffer) {
		SDL_SetError("Cannot allocate the mixer");
		return 0;
	}
	/* Without an obtained spec, SDL converts to whatever the device takes. */
	if (SDL_OpenAudio(&spec, NULL) < 0) {
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		free(mix_buffer);
		mix_buffer = NULL;
		return 0;
	}
	audio_open = 1;
	SDL_PauseAudio(0);
	return 1;
}

static void close_device(void) {
	int c;
	if (audio_open) {
		SDL_CloseAudio();
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		audio_open = 0;
	}
	for (c = 0; c < MIX_CHANNELS; ++c) free_channel(&channels[c]);
	free(mix_buffer);
	mix_buffer = NULL;
	release_sound(wav_clip);
	wav_clip = NULL;
	wav_channel = -1;
}

/* The channel the sound now plays on, or -1. */
static int start_channel(SoundData *data, int volume, int loop) {
	int c;
	if (!open_device()) return -1;
	SDL_LockAudio();
	for (c = 0; c < MIX_CHANNELS && channels[c].data; ++c) {}
	if (c < MIX_CHANNELS) {
		channels[c].data = data;
		channels[c].position = 0;
		channels[c].volume = volume;
		channels[c].loop = loop;
		++data->refs;
	}
	SDL_UnlockAudio();
	if (c == MIX_CHANNELS) {
		SDL_SetError("All %d channels are playing", MIX_CHANNELS);
		return -1;
	}
	return c;
}

static int level(FZFloat value) {
	if (!(value > 0)) return 0;
	if (value >= 1) return MIX_FULL;
	return (int)(value * MIX_FULL + 0.5);
}

METHOD(open_audio) {
	set_bool(result, open_device());
}

/* load_sound(bytes): an SDL12Sound to play any number of times, or nil. */
METHOD(load_sound) {
	int length;
	Uint8 *data = (Uint8 *)copy_string(args[0], &length);
	SoundData *decoded;
	FZObjectPtr object;
	Sound *sound;
	if (!data) {
		SDL_SetError("Cannot allocate the WAV data");
		return;
	}
	decoded = decode_sound(data, length);
	free(data);
	if (!decoded) return;
	object = instantiate("SDL12Sound");
	set_object(result, object);
	sound = object ? (Sound *)extension_instance(object) : NULL;
	if (!sound) {
		set_nil(result);
		release_sound(decoded);
		SDL_SetError("Cannot allocate an SDL12Sound");
		return;
	}
	sound->data = decoded;
}

METHOD(sound_length) {
	Sound *sound = sound_arg(args[0]);
	set_float(result, sound ? (FZFloat)sound->data->count / MIX_RATE : -1);
}

/* play_sound(sound, volume = 1, loop = false): the channel, or -1. */
METHOD(play_sound) {
	Sound *sound = sound_arg(args[0]);
	if (!sound) {
		SDL_SetError("Expected a loaded SDL12Sound");
		set_int(result, -1);
		return;
	}
	set_int(result, start_channel(sound->data, level(as_float(args[1])), as_bool(args[2])));
}

METHOD(is_playing) {
	FZInt c = as_int(args[0]);
	int playing = 0;
	if (c >= 0 && c < MIX_CHANNELS) {
		SDL_LockAudio();
		playing = channels[c].data != NULL;
		SDL_UnlockAudio();
	}
	set_bool(result, playing);
}

METHOD(stop_channel) {
	FZInt c = as_int(args[0]);
	if (c >= 0 && c < MIX_CHANNELS) {
		SDL_LockAudio();
		free_channel(&channels[c]);
		SDL_UnlockAudio();
	}
}

METHOD(stop_sounds) {
	int c;
	SDL_LockAudio();
	for (c = 0; c < MIX_CHANNELS; ++c) free_channel(&channels[c]);
	SDL_UnlockAudio();
}

METHOD(set_volume) {
	SDL_LockAudio();
	master_volume = level(as_float(args[0]));
	SDL_UnlockAudio();
}

METHOD(get_volume) {
	set_float(result, (FZFloat)master_volume / MIX_FULL);
}

/* play_wav(bytes) plays one clip, replacing the clip it started before. */
METHOD(play_wav) {
	int length;
	SoundData *decoded;
	Uint8 *data = (Uint8 *)copy_string(args[0], &length);
	if (!data) {
		fail(result, "Cannot allocate the WAV data");
		return;
	}
	decoded = decode_sound(data, length);
	free(data);
	if (!decoded) {
		set_bool(result, 0);
		return;
	}
	if (!open_device()) {
		release_sound(decoded);
		set_bool(result, 0);
		return;
	}
	SDL_LockAudio();
	if (wav_channel >= 0 && channels[wav_channel].data == wav_clip) free_channel(&channels[wav_channel]);
	release_sound(wav_clip);
	SDL_UnlockAudio();
	wav_clip = decoded;
	wav_channel = start_channel(decoded, MIX_FULL, 0);
	set_bool(result, wav_channel >= 0);
}

/* stop_audio() stops every sound and releases the playback device. */
METHOD(stop_audio) {
	close_device();
}

METHOD(get_error) {
	set_string(result, SDL_GetError(), -1);
}

METHOD(delay) {
	FZInt ms = as_int(args[0]);
	if (ms < 0 || ms > INT_MAX) fail(result, "Delay must be between 0 and 2147483647 milliseconds");
	else {
		SDL_Delay((Uint32)ms);
		set_bool(result, 1);
	}
}

/* ------------------------------------------------------------------ registration */

static void initialize(void *library, FZInitializationLevel level_) {
	enum { I = FZ_VARIANT_TYPE_INT, F = FZ_VARIANT_TYPE_FLOAT, S = FZ_VARIANT_TYPE_STRING,
		O = FZ_VARIANT_TYPE_OBJECT, B = FZ_VARIANT_TYPE_BOOL, N = FZ_VARIANT_TYPE_NIL,
		D = FZ_VARIANT_TYPE_DICTIONARY };
	static const int ints[] = {I, I, I, I, I};
	static const int window_args[] = {I, I, S};
	static const int string_arg[] = {S};
	static const int object_arg[] = {O};
	static const int float_arg[] = {F};
	static const int bmp_args[] = {S, I};
	static const int draw_args[] = {O, I, I};
	static const int blend_args[] = {I, I, I, I, I, F};
	static const int play_args[] = {O, F, B};
	static const struct {
		const char *name;
		FZClassMethodCall call;
		int returns, type, argc;
		const int *args;
	} methods[] = {
		{"open_window", open_window, 1, B, 3, window_args},
		{"close_window", close_window, 0, N, 0, NULL},
		{"set_title", set_title, 1, B, 1, string_arg},
		{"clear", fill, 1, B, 1, ints},
		{"fill_rect", fill, 1, B, 5, ints},
		{"blend_rect", blend_rect, 1, B, 6, blend_args},
		{"get_pixel", get_pixel, 1, I, 2, ints},
		{"create_image", create_image, 1, O, 2, ints},
		{"draw_to", draw_to, 1, B, 1, object_arg},
		{"draw_to_screen", draw_to_screen, 0, N, 0, NULL},
		{"sprite_width", sprite_width, 1, I, 1, object_arg},
		{"sprite_height", sprite_height, 1, I, 1, object_arg},
		{"load_bmp", load_bmp, 1, O, 2, bmp_args},
		{"save_bmp", save_bmp, 1, S, 1, object_arg},
		{"draw_sprite", draw_sprite, 1, B, 3, draw_args},
		{"present", present, 1, B, 0, NULL},
		{"poll_event", poll_event, 1, D, 0, NULL},
		{"get_ticks", get_ticks, 1, I, 0, NULL},
		{"open_audio", open_audio, 1, B, 0, NULL},
		{"load_sound", load_sound, 1, O, 1, string_arg},
		{"sound_length", sound_length, 1, F, 1, object_arg},
		{"play_sound", play_sound, 1, I, 3, play_args},
		{"is_playing", is_playing, 1, B, 1, ints},
		{"stop_channel", stop_channel, 0, N, 1, ints},
		{"stop_sounds", stop_sounds, 0, N, 0, NULL},
		{"set_volume", set_volume, 0, N, 1, float_arg},
		{"get_volume", get_volume, 1, F, 0, NULL},
		{"play_wav", play_wav, 1, B, 1, string_arg},
		{"stop_audio", stop_audio, 0, N, 0, NULL},
		{"delay", delay, 1, B, 1, ints},
		{"get_error", get_error, 1, S, 0, NULL}
	};
	FZClassCreationInfo cls = {0};
	FZVariantPtr opaque_key, full_volume, no_loop;
	FZConstVariantPtr bmp_defaults[1], play_defaults[2];
	size_t i;
	if (level_ != FZ_INITIALIZATION_CORE) return;
	cls.is_abstract = 1;
	if (!register_class(library, "SDL12", "Object", &cls)) return;
	cls.is_abstract = 0;
	cls.create_instance_func = create_sprite;
	cls.free_instance_func = free_sprite;
	if (!register_class(library, "SDL12Sprite", "RefCounted", &cls)) return;
	cls.create_instance_func = create_sound;
	cls.free_instance_func = free_sound;
	if (!register_class(library, "SDL12Sound", "RefCounted", &cls)) return;
	opaque_key = new_variant();
	set_int(opaque_key, -1);
	bmp_defaults[0] = opaque_key;
	full_volume = new_variant();
	set_float(full_volume, 1.0);
	no_loop = new_variant();
	set_bool(no_loop, 0);
	play_defaults[0] = full_volume;
	play_defaults[1] = no_loop;
	for (i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
		FZClassMethodInfo m = {0};
		m.name = methods[i].name;
		m.call_func = methods[i].call;
		m.method_flags = FZ_METHOD_FLAG_STATIC;
		m.has_return_value = methods[i].returns;
		m.return_type = methods[i].type;
		m.argument_count = methods[i].argc;
		m.argument_types = methods[i].args;
		if (m.call_func == load_bmp) {
			m.default_argument_count = 1;
			m.default_arguments = bmp_defaults;
		} else if (m.call_func == play_sound) {
			m.default_argument_count = 2;
			m.default_arguments = play_defaults;
		}
		register_method(library, "SDL12", &m);
	}
	destroy_variant(opaque_key);
	destroy_variant(full_volume);
	destroy_variant(no_loop);
}

static void deinitialize(void *library, FZInitializationLevel level_) {
	if (level_ == FZ_INITIALIZATION_CORE) {
		close_device();
		close_video();
		target = NULL;
	}
}

#define LOAD(var, type, name) do { var = (type)get_proc(name); if (!var) return 0; } while (0)

FZ_EXTENSION_EXPORT FZBool sdl12_extension_init(FZInterfaceGetProcAddress get_proc,
		FZLibraryPtr library, FZInitialization *init) {
	FZInterfaceGetVersion get_version;
	FZVersion version;
	const SDL_version *sdl = SDL_Linked_Version();
	LOAD(get_version, FZInterfaceGetVersion, "get_version");
	get_version(&version);
	if (version.major != FZ_EXTENSION_API_VERSION_MAJOR || sdl->major != 1 || sdl->minor != 2) return 0;
	LOAD(register_class, FZInterfaceClassdbRegisterClass, "classdb_register_class");
	LOAD(register_method, FZInterfaceClassdbRegisterMethod, "classdb_register_method");
	LOAD(as_bool, FZInterfaceVariantAsBool, "variant_as_bool");
	LOAD(as_int, FZInterfaceVariantAsInt, "variant_as_int");
	LOAD(as_float, FZInterfaceVariantAsFloat, "variant_as_float");
	LOAD(as_string, FZInterfaceVariantAsString, "variant_as_string");
	LOAD(set_bool, FZInterfaceVariantSetBool, "variant_set_bool");
	LOAD(set_int, FZInterfaceVariantSetInt, "variant_set_int");
	LOAD(set_float, FZInterfaceVariantSetFloat, "variant_set_float");
	LOAD(set_string, FZInterfaceVariantSetString, "variant_set_string");
	LOAD(set_dictionary, FZInterfaceVariantSetDictionary, "variant_set_dictionary");
	LOAD(new_variant, FZInterfaceVariantNew, "variant_new");
	LOAD(destroy_variant, FZInterfaceVariantDestroy, "variant_destroy");
	LOAD(dictionary_set, FZInterfaceDictionarySet, "dictionary_set");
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
