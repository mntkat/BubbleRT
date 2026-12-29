# Called by the root build.sh when it builds for a macOS before 10.9, with its compilers and flags.
#
# Today's clang and linker still make programs for Mac OS X 10.6 (64-bit Intel), but the SDK has only
# today's libraries. So what they have and 10.6 does not is made here, and linked into everything:
#
#   compat.c          C functions
#   compat_cxx.cpp    libc++, from its headers, over the libstdc++ that 10.6 has
#   compat_objc.m     ARC, and methods of AppKit
#   compat_text.c     Core Text
#
# A symbol that is missing all the same stops a program from starting, or ends it when it is called:
# check_symbols.sh, on the old Mac or with a copy of its libraries, finds them.
COMPAT="$ROOT/extensions/macos/old"

case " ${ARCHS:-x86_64} " in
	" x86_64 ") ;;
	*) echo "Mac OS X before 10.9 needs ARCHS=x86_64." >&2; exit 2 ;;
esac
# The first 64-bit Intel Macs have a Core 2, without SSE4.
ARCH_FLAGS=(-arch x86_64 -march=core2)
COMPAT_CFLAGS=(-Wno-incompatible-library-redeclaration -Wno-unguarded-availability-new)
COMPAT_CXXFLAGS=(-nostdinc++ -isystem "$SDKROOT/usr/include/c++/v1" "-Wno-#warnings")
# clang++ would link the libc++ that 10.6 does not have.
CXX_LINK=("$CC" "$COMPAT/libstdc++.6.tbd")

build_compat() {
	compile_all "$OBJ/compat" "$CC" "${CFLAGS[@]}" -- "$COMPAT/compat.c"
	COMPAT_C=("${COMPILED[@]}")
	compile_all "$OBJ/compat_cxx" "$CXX" "${CXXFLAGS[@]}" -Wno-c++11-extensions -- "$COMPAT/compat_cxx.cpp"
	COMPAT_CXX=("${COMPILED[@]}")
	compile_all "$OBJ/compat_objc" "$CC" "${CFLAGS[@]}" -Wno-deprecated-declarations -- "$COMPAT/compat_objc.m"
	COMPAT_OBJC=("${COMPILED[@]}" "${COMPAT_C[@]}" -framework OpenGL)
	compile_all "$OBJ/compat_text" "$CC" "${CFLAGS[@]}" -Wno-deprecated-declarations -- "$COMPAT/compat_text.c"
	COMPAT_TEXT=("${COMPILED[@]}")
}
