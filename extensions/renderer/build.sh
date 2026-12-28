# Called by the root build.sh, with its compiler, flags and compile_all.
# ANGLE's libraries (OpenGL ES) are loaded at run time, so only system frameworks are linked.
RENDERER="$ROOT/extensions/renderer"
RENDERER_OUT="$OUT/extensions/renderer"
mkdir -p "$RENDERER_OUT/bin"
compile_all "$OBJ/renderer" "$CC" "${OBJCFLAGS[@]}" -- \
	"$RENDERER"/{renderer.c,rd_gl.c,rd_font_coretext.c,rd_cocoa.m,rd_gl_cocoa.m,rd_metal.m}
"$CC" "${ARCH_FLAGS[@]}" -dynamiclib -install_name @rpath/libbubblert_renderer.dylib \
	-o "$RENDERER_OUT/bin/libbubblert_renderer.dylib" "${COMPILED[@]}" \
	-framework Cocoa -framework Metal -framework QuartzCore -framework CoreText -framework OpenGL
cp "$RENDERER/renderer.fzext" "$RENDERER_OUT/"
