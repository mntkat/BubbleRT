# Called by the root build.sh, with its compiler, flags and compile_all.
SDL="$SRC/SDL-1.2-main"
SDL_EXT="$ROOT/extensions/sdl12"
SDL_OUT="$OUT/extensions/sdl12"
SDL_FLAGS=("-I$SDL_EXT" "-I$SDL/include" "-I$SDL")
mkdir -p "$SDL_OUT/bin"

# SDL itself, with its warnings its own. Its drivers for macOS are the two files here.
compile_all "$OBJ/sdl" "$CC" "${CFLAGS[@]}" "${SDL_FLAGS[@]}" -w -- \
	"$SDL"/src/*.c "$SDL"/src/{events,file,stdlib,cpuinfo}/*.c \
	"$SDL"/src/audio/SDL_{audio,audiocvt,audiodev,mixer,wave}.c "$SDL"/src/audio/dummy/*.c \
	"$SDL"/src/video/*.c "$SDL"/src/video/dummy/*.c \
	"$SDL"/src/cdrom/SDL_cdrom.c "$SDL"/src/cdrom/dummy/*.c "$SDL"/src/joystick/SDL_joystick.c "$SDL"/src/joystick/dummy/*.c \
	"$SDL"/src/loadso/dlopen/*.c "$SDL"/src/thread/SDL_thread.c "$SDL"/src/thread/pthread/*.c \
	"$SDL"/src/timer/SDL_timer.c "$SDL"/src/timer/unix/*.c
SDL_OBJECTS=("${COMPILED[@]}")
compile_all "$OBJ/sdl_macos" "$CC" "${OBJCFLAGS[@]}" "${SDL_FLAGS[@]}" -- "$SDL_EXT"/sdl_cocoa.m "$SDL_EXT"/sdl_coreaudio.c
"$CC" "${ARCH_FLAGS[@]}" -dynamiclib -install_name @loader_path/libSDL.dylib -o "$SDL_OUT/bin/libSDL.dylib" \
	"${SDL_OBJECTS[@]}" "${COMPILED[@]}" ${COMPAT_OBJC[@]+"${COMPAT_OBJC[@]}"} \
	-framework Cocoa -framework QuartzCore -framework AudioToolbox

compile_all "$OBJ/sdl12" "$CC" "${CFLAGS[@]}" "${SDL_FLAGS[@]}" -- "$SDL_EXT/sdl12.c"
"$CC" "${ARCH_FLAGS[@]}" -dynamiclib -install_name @rpath/libbubblert_sdl12.dylib \
	-o "$SDL_OUT/bin/libbubblert_sdl12.dylib" "${COMPILED[@]}" "$SDL_OUT/bin/libSDL.dylib"
cp "$SDL_EXT/sdl12.fzext" "$SDL/COPYING" "$SDL_OUT/"
