/* sdl_vk.h - SDL's keys for Windows' virtual key codes, which web pages and the 3DS send. */
#ifndef SDL_VK_H
#define SDL_VK_H

#include "SDL_keysym.h"
#include "SDL_stdinc.h"

/* location: 1 left, 2 right, 3 the number pad, or 0. */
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

#endif
