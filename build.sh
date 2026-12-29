#!/bin/bash
# Builds BubbleRT and the tests on macOS with Xcode's (or the Command Line Tools') clang: what
# build.bat does on Windows. Output goes to build/. Lua is compiled as C++ so Lua errors unwind
# C++ destructors.
#
#   ./build.sh          release build
#   ./build.sh debug    debug build
#   ./build.sh test     release build, then run the tests
#
# Environment:
#   ARCHS                      architectures, e.g. "arm64 x86_64" for a universal build (this Mac's by default)
#   MACOSX_DEPLOYMENT_TARGET   the oldest macOS to run on (11.0 by default)
#   NPAPI_SDK                  the NPAPI SDK, for the browser plugin (see plugins/npapi/build.sh)

set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
SRC="$ROOT/BubbleRT"
OUT="$ROOT/build"
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}"

if [ "$(uname)" != Darwin ]; then
	echo "build.sh is for macOS; use build.bat on Windows." >&2
	exit 1
fi
if ! xcrun --find clang >/dev/null 2>&1; then
	echo "Cannot find clang. Install the Command Line Tools with: xcode-select --install" >&2
	exit 1
fi
export SDKROOT="${SDKROOT:-$(xcrun --sdk macosx --show-sdk-path)}"
CC="$(xcrun --find clang)"
CXX="$(xcrun --find clang++)"

MODE=release
RUN_TESTS=0
case "${1:-}" in
	"") ;;
	debug) MODE=debug ;;
	test) RUN_TESTS=1 ;;
	*) echo "usage: build.sh [debug|test]" >&2; exit 2 ;;
esac

ARCH_FLAGS=()
for arch in ${ARCHS:-$(uname -m)}; do
	ARCH_FLAGS+=(-arch "$arch")
done
if [ "$MODE" = debug ]; then
	OPT=(-O0 -g -D_DEBUG)
else
	OPT=(-O2 -DNDEBUG)
fi
# As many compilers at once as there are cores, and 2 GB for each.
JOBS="$(sysctl -n hw.ncpu)"
MEMORY_JOBS=$(($(sysctl -n hw.memsize) / 2147483648))
[ "$JOBS" -le "$MEMORY_JOBS" ] || JOBS="$MEMORY_JOBS"
[ "$JOBS" -ge 1 ] || JOBS=1

COMMON=("${ARCH_FLAGS[@]}" "${OPT[@]}" -fvisibility=hidden -Wall)
# The core is C++03, for Visual C++ 2008, which has no snprintf.
CXXFLAGS=("${COMMON[@]}" -std=gnu++03 -Wno-deprecated-declarations -DLUA_USE_POSIX -DLUA_USE_DLOPEN "-DLUAC_STR_SIZE_TYPE=size_t" -I"$SRC/lua5.1.5-main/src")
CFLAGS=("${COMMON[@]}" -std=gnu11 -I"$SRC/extension")
OBJCFLAGS=("${CFLAGS[@]}" -fobjc-arc)

# Compiles one source unless its object is newer than everything it was made from.
compile_one() {
	local n=$(($# - 2)) dep
	local src="${@:n + 1:1}" obj="${@:n + 2:1}"
	if [ -f "$obj" ] && [ -f "$obj.d" ]; then
		local stale=0
		# Make's syntax: "object: a.c b.h \", with "\ " for a space in a path.
		while IFS= read -r dep; do
			if [ -n "$dep" ] && [ ! "$dep" -ot "$obj" ]; then
				stale=1
				break
			fi
		done < <(sed -e 's/^.*\.o: *//' -e 's/ *\\$//' -e 's/^ *//' -e 's/\\ /|/g' "$obj.d" | tr ' |' '\n ')
		[ "$stale" = 0 ] && return 0
	fi
	rm -f "$obj"
	"${@:1:n}" -MMD -MF "$obj.d" -c "$src" -o "$obj"
}
export -f compile_one

# compile_all <objects folder> <compiler> <flags...> -- <sources...>: several at once. An
# object is named after its source and the folder that is in. All are made again when the
# flags change.
compile_all() {
	local dir="$1" flags=() f obj
	shift
	while [ "$1" != -- ]; do
		flags+=("$1")
		shift
	done
	shift
	mkdir -p "$dir"
	if [ "$(cat "$dir/flags" 2>/dev/null)" != "${flags[*]}" ]; then
		find "$dir" -name '*.o' -delete
		printf '%s\n' "${flags[*]}" >"$dir/flags"
	fi
	COMPILED=()
	for f in "$@"; do
		obj="$dir/$(basename "$(dirname "$f")")/$(basename "$f").o"
		mkdir -p "$(dirname "$obj")"
		COMPILED+=("$obj")
	done
	for f in "$@"; do
		printf '%s\0%s\0' "$f" "$dir/$(basename "$(dirname "$f")")/$(basename "$f").o"
	done | xargs -0 -n 2 -P "$JOBS" bash -c 'compile_one "$@"' compile_one "${flags[@]}"
}

OBJ="$OUT/obj-$MODE"
mkdir -p "$OBJ"

echo "Compiling Lua 5.1..."
LUASRC=()
for f in "$SRC/lua5.1.5-main/src/"*.c; do
	case "$(basename "$f")" in lua.c | luac.c | print.c) ;; *) LUASRC+=("$f") ;; esac
done
compile_all "$OBJ/lua" "$CXX" "${CXXFLAGS[@]}" -w -x c++ -- "${LUASRC[@]}"
OBJECTS=("${COMPILED[@]}")
echo "Compiling BubbleRT..."
compile_all "$OBJ/main" "$CXX" "${CXXFLAGS[@]}" -- "$SRC/"{core,script,io,extension,scene,project}/*.cpp \
	"$SRC/main.cpp" "$ROOT/tests/test_main.cpp"
for obj in "${COMPILED[@]}"; do
	case "$obj" in */main.cpp.o | */test_main.cpp.o) ;; *) OBJECTS+=("$obj") ;; esac
done

echo "Linking..."
rm -f "$OBJ/libbubblert.a"
xcrun libtool -static -no_warning_for_no_symbols -o "$OBJ/libbubblert.a" "${OBJECTS[@]}"
"$CXX" "${ARCH_FLAGS[@]}" -o "$OUT/BubbleRT" "$OBJ/main/BubbleRT/main.cpp.o" "$OBJ/libbubblert.a"
"$CXX" "${ARCH_FLAGS[@]}" -o "$OUT/bubblert_tests" "$OBJ/main/tests/test_main.cpp.o" "$OBJ/libbubblert.a"

# The fizzle compiler, from the fizzle repository next to this one, if it is there and newer.
FIZZLE="$ROOT/../fizzle/bin/fizzle.lua"
if [ -f "$FIZZLE" ] && { [ ! -f "$OUT/fizzle.lua" ] || [ "$FIZZLE" -nt "$OUT/fizzle.lua" ]; }; then
	cp -p "$FIZZLE" "$OUT/"
fi

# The core fizzle library (lib/bubblert), installed where every app and build finds it.
mkdir -p "$OUT/libraries"
"$OUT/BubbleRT" build "$ROOT/lib/bubblert/bubblert.fzproj" -o "$OUT/libraries/bubblert.fzl"

# The sample native extension (tests/extensions/sample), plain C against bubblert_extension.h:
# test_extensions/sample is loaded by the tests as an installed extension, and sample_pkg.dylib
# (its classes named Pkg...) goes into a test app package.
EXTOUT="$OUT/test_extensions"
mkdir -p "$EXTOUT/sample/bin"
"$CC" "${CFLAGS[@]}" -dynamiclib -o "$EXTOUT/sample/bin/libsample.dylib" "$ROOT/tests/extensions/sample/sample.c"
"$CC" "${CFLAGS[@]}" '-DSAMPLE_PREFIX="Pkg"' -dynamiclib -o "$EXTOUT/libsample_pkg.dylib" "$ROOT/tests/extensions/sample/sample.c"
cp "$ROOT/tests/extensions/sample/sample.fzext" "$EXTOUT/sample/"

echo "Building SDL 1.2 extension..."
. "$ROOT/extensions/sdl12/build.sh"

echo "Building Renderer extension..."
. "$ROOT/extensions/renderer/build.sh"

echo "Building Box3D extension..."
. "$ROOT/extensions/box3d/build.sh"

echo "Building the browser plugin..."
. "$ROOT/plugins/npapi/build.sh"

echo "Built $OUT/BubbleRT"

# The tests do not depend on each other, so they run at once. What each prints is kept together.
if [ "$RUN_TESTS" = 1 ]; then
	LOGS="$OUT/test-logs"
	mkdir -p "$LOGS"
	export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
	NAMES=(core)
	"$OUT/bubblert_tests" "$ROOT/tests" >"$LOGS/core.log" 2>&1 &
	PIDS=($!)
	for t in sdl12 renderer ui_windows; do
		BUBBLERT_EXTENSIONS="$OUT/extensions" "$OUT/BubbleRT" "$ROOT/tests/extensions/$t.lua" >"$LOGS/$t.log" 2>&1 &
		NAMES+=("$t")
		PIDS+=($!)
	done
	for t in scene physics; do
		"$OUT/BubbleRT" build "$ROOT/tests/extensions/$t/$t.fzproj" -o "$LOGS/$t.fzx" >/dev/null
		BUBBLERT_EXTENSIONS="$OUT/extensions" "$OUT/BubbleRT" run "$LOGS/$t.fzx" >"$LOGS/$t.log" 2>&1 &
		NAMES+=("$t")
		PIDS+=($!)
	done
	# The browser plugin's side of an app, without a browser. The app is given a file and a folder that
	# it must not get at.
	if [ -x "$OUT/npapi/test_player" ]; then
		for t in sandbox input; do
			"$OUT/BubbleRT" build "$ROOT/plugins/npapi/test/$t/$t.fzproj" -o "$OUT/npapi/$t.fzx" >/dev/null
			"$OUT/npapi/test_player" "$OUT/npapi/BubbleRT.plugin/Contents/Resources/runtime" "$OUT/npapi/$t.fzx" \
				"$OUT/npapi/$t.png" 6 -- "$ROOT/README.md" "$LOGS" >"$LOGS/npapi_$t.log" 2>&1 &
			NAMES+=("npapi_$t")
			PIDS+=($!)
		done
	fi
	FAILED=()
	for i in "${!PIDS[@]}"; do
		wait "${PIDS[$i]}" || FAILED+=("${NAMES[$i]}")
		cat "$LOGS/${NAMES[$i]}.log"
	done
	if [ ${#FAILED[@]} -gt 0 ]; then
		echo "Failed: ${FAILED[*]}" >&2
		exit 1
	fi
fi
