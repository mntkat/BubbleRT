# Called by the root build.sh, with its compiler, flags and compile_all.
# ANGLE's libraries (OpenGL ES) are loaded at run time, so only system frameworks are linked.
RENDERER="$ROOT/extensions/renderer"
RENDERER_OUT="$OUT/extensions/renderer"
mkdir -p "$RENDERER_OUT/bin"
RENDERER_SOURCES=("$RENDERER"/{renderer.c,rd_gl.c,rd_font_coretext.c,rd_cocoa.m,rd_gl_cocoa.m})
# Mac OS X before 10.8 has Core Text inside ApplicationServices, and no version before 10.11 has Metal.
RENDERER_FRAMEWORKS=(-framework ApplicationServices)
if [ "$OLD_MACOS" = 0 ]; then
	RENDERER_SOURCES+=("$RENDERER/rd_metal.m")
	RENDERER_FRAMEWORKS=(-framework CoreText -framework Metal)
fi
compile_all "$OBJ/renderer" "$CC" "${OBJCFLAGS[@]}" -- "${RENDERER_SOURCES[@]}"
"$CC" "${ARCH_FLAGS[@]}" -dynamiclib -install_name @rpath/libbubblert_renderer.dylib \
	-o "$RENDERER_OUT/bin/libbubblert_renderer.dylib" "${COMPILED[@]}" \
	${COMPAT_OBJC[@]+"${COMPAT_OBJC[@]}"} ${COMPAT_TEXT[@]+"${COMPAT_TEXT[@]}"} \
	-framework Cocoa -framework QuartzCore -framework OpenGL "${RENDERER_FRAMEWORKS[@]}"
if [ "$OLD_MACOS" = 1 ]; then
	# The SDK knows only Core Text's later place.
	install_name_tool -change /System/Library/Frameworks/CoreText.framework/Versions/A/CoreText \
		/System/Library/Frameworks/ApplicationServices.framework/Versions/A/Frameworks/CoreText.framework/Versions/A/CoreText \
		"$RENDERER_OUT/bin/libbubblert_renderer.dylib"
fi
cp "$RENDERER/renderer.fzext" "$RENDERER_OUT/"
