# Called by the root build.sh, with its compiler, flags and compile_all.
# Box3D (BubbleRT/box3d-lite) is part of the library. Its AVX2 code would need a check of the processor.
B3="$SRC/box3d-lite"
BOX3D_OUT="$OUT/extensions/box3d"
mkdir -p "$BOX3D_OUT/bin"
compile_all "$OBJ/box3d" "$CC" "${CFLAGS[@]}" -ffp-contract=off -DBOX3D_DISABLE_AVX2 -I"$B3/include" -I"$B3/src" -- \
	"$B3"/src/*.c "$ROOT/extensions/box3d/box3d_ext.c"
"$CC" "${ARCH_FLAGS[@]}" -dynamiclib -install_name @rpath/libbubblert_box3d.dylib \
	-o "$BOX3D_OUT/bin/libbubblert_box3d.dylib" "${COMPILED[@]}" \
	${COMPAT_C[@]+"${COMPAT_C[@]}"}
cp "$ROOT/extensions/box3d/box3d.fzext" "$B3/LICENSE" "$BOX3D_OUT/"
