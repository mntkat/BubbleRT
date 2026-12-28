#ifdef __APPLE__
/* SDL's own Mac settings, but with the drivers that this folder has (sdl_cocoa.m and
 * sdl_coreaudio.c): SDL's use parts of macOS that are long gone. */
#include "SDL_config_macosx.h"
#undef SDL_AUDIO_DRIVER_DISK
#undef SDL_CDROM_MACOSX
#define SDL_CDROM_DISABLED 1
#undef SDL_JOYSTICK_IOKIT
#define SDL_JOYSTICK_DISABLED 1
#undef SDL_VIDEO_DRIVER_DGA
#undef SDL_VIDEO_DRIVER_X11
#undef SDL_VIDEO_OPENGL
#undef SDL_VIDEO_OPENGL_GLX
#undef SDL_ASSEMBLY_ROUTINES
#else
/* Use SDL's WinDIB and waveOut drivers with the Windows SDK shipped with VC2008. */
#include "SDL_config_win32.h"
#undef SDL_VIDEO_DRIVER_DDRAW
#undef SDL_AUDIO_DRIVER_DSOUND
/* sdl_embed_win32.c, under the name of a driver of another system that SDL tries first. */
#define SDL_VIDEO_DRIVER_QUARTZ 1
#endif
