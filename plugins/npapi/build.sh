# Called by the root build.sh, with its compiler, flags and compile_all, once the runtime is built.
# Builds build/npapi/BubbleRT.plugin, which has a copy of the runtime in it.
#
# The headers are the NPAPI SDK's (https://github.com/projg2/npapi-sdk): $NPAPI_SDK, or npapi-sdk next
# to BubbleRT or in the home folder.
NPAPI="$ROOT/plugins/npapi"
NPAPI_HEADERS=
for dir in "${NPAPI_SDK:-}" "$ROOT/../npapi-sdk" "$HOME/npapi-sdk"; do
	if [ -n "$dir" ] && [ -f "$dir/headers/npfunctions.h" ]; then
		NPAPI_HEADERS="$dir/headers"
		break
	fi
done
if [ -z "$NPAPI_HEADERS" ]; then
	echo "No NPAPI SDK, so the browser plugin is left out (see NPAPI_SDK in plugins/npapi/build.sh)."
else
	NPAPI_OUT="$OUT/npapi/BubbleRT.plugin/Contents"
	NPAPI_RUNTIME="$NPAPI_OUT/Resources/runtime"
	NPAPI_FLAGS=(-isystem "$NPAPI_HEADERS")
	# A runtime that is in use keeps its old files: they are replaced, not written over.
	rm -rf "$OUT/npapi/BubbleRT.plugin"
	mkdir -p "$NPAPI_OUT/MacOS" "$NPAPI_RUNTIME"
	compile_all "$OBJ/npapi" "$CC" "${OBJCFLAGS[@]}" "${NPAPI_FLAGS[@]}" -- "$NPAPI"/{npapi,player}.m
	"$CC" "${ARCH_FLAGS[@]}" -bundle -o "$NPAPI_OUT/MacOS/BubbleRTPlugin" "${COMPILED[@]}" -framework Cocoa
	"$CC" "${OBJCFLAGS[@]}" "${NPAPI_FLAGS[@]}" -I"$NPAPI" -o "$OUT/npapi/test_player" "$NPAPI/test/test_player.m" \
		"$NPAPI/player.m" -framework Cocoa
	cp "$NPAPI/Info.plist" "$NPAPI_OUT/"
	cp "$OUT/BubbleRT" "$NPAPI_RUNTIME/"
	[ ! -f "$OUT/fizzle.lua" ] || cp "$OUT/fizzle.lua" "$NPAPI_RUNTIME/"
	cp -R "$OUT/libraries" "$OUT/extensions" "$NPAPI_RUNTIME/"
fi
