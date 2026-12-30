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
#elif defined(__EMSCRIPTEN__) || defined(__3DS__)
/* WebAssembly, with the drivers in sdl_web.c, or a Nintendo 3DS, with those in sdl_3ds.c. */
#ifndef _SDL_config_h
#define _SDL_config_h
#include "SDL_platform.h"
#define SDL_BYTEORDER 1234
#define SDL_HAS_64BIT_TYPE 1
#define HAVE_ALLOCA_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_STDIO_H 1
#define STDC_HEADERS 1
#define HAVE_STDLIB_H 1
#define HAVE_STDARG_H 1
#define HAVE_STRING_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define HAVE_CTYPE_H 1
#define HAVE_MATH_H 1
#define HAVE_SIGNAL_H 1
#define HAVE_MALLOC 1
#define HAVE_CALLOC 1
#define HAVE_REALLOC 1
#define HAVE_FREE 1
#define HAVE_ALLOCA 1
#define HAVE_GETENV 1
#define HAVE_PUTENV 1
#define HAVE_UNSETENV 1
#define HAVE_QSORT 1
#define HAVE_ABS 1
#define HAVE_MEMSET 1
#define HAVE_MEMCPY 1
#define HAVE_MEMMOVE 1
#define HAVE_MEMCMP 1
#define HAVE_STRLEN 1
#define HAVE_STRLCPY 1
#define HAVE_STRLCAT 1
#define HAVE_STRDUP 1
#define HAVE_STRCHR 1
#define HAVE_STRRCHR 1
#define HAVE_STRSTR 1
#define HAVE_STRTOL 1
#define HAVE_STRTOUL 1
#define HAVE_STRTOLL 1
#define HAVE_STRTOULL 1
#define HAVE_STRTOD 1
#define HAVE_ATOI 1
#define HAVE_ATOF 1
#define HAVE_STRCMP 1
#define HAVE_STRNCMP 1
#define HAVE_STRCASECMP 1
#define HAVE_STRNCASECMP 1
#define HAVE_SSCANF 1
#define HAVE_SNPRINTF 1
#define HAVE_VSNPRINTF 1
#define SDL_CDROM_DISABLED 1
#define SDL_JOYSTICK_DISABLED 1
#define SDL_LOADSO_DISABLED 1
#define SDL_THREADS_DISABLED 1
#define SDL_VIDEO_DRIVER_DUMMY 1
/* That file's, under the names of drivers of another system that SDL tries first. */
#define SDL_VIDEO_DRIVER_QUARTZ 1
#define SDL_AUDIO_DRIVER_COREAUDIO 1
#endif
#else
/* Use SDL's WinDIB and waveOut drivers with the Windows SDK shipped with VC2008. */
#include "SDL_config_win32.h"
#undef SDL_VIDEO_DRIVER_DDRAW
#undef SDL_AUDIO_DRIVER_DSOUND
/* sdl_embed_win32.c, under the name of a driver of another system that SDL tries first. */
#define SDL_VIDEO_DRIVER_QUARTZ 1
#endif
