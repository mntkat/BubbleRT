#!/bin/bash
# Checks that an old macOS has every library, and every function and variable, that a build for it uses.
#
#   check_symbols.sh build/macos-10.6 <folder>
#
# The folder has copies of the old Mac's /usr/lib and /System/Library/Frameworks, or as many as are used.
# Objective-C methods are not checked: a class says only when it is asked whether it has one.
set -euo pipefail

BUILD="$1"
OLD="$2"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
FAILED=0

find "$OLD" -type f | while IFS= read -r f; do nm -arch x86_64 -gU "$f" 2>/dev/null || true; done |
	awk 'NF > 2 {print $3}' | sort -u >"$WORK/has"
[ -s "$WORK/has" ] || { echo "No libraries in $OLD" >&2; exit 2; }

for f in "$BUILD/BubbleRT" "$BUILD/bubblert_tests" "$BUILD"/extensions/*/bin/*.dylib; do
	otool -L "$f" | sed -n 's/^	\(\/[^ ]*\) .*/\1/p' | while IFS= read -r library; do
		# Versions/A/Name, or Name, which is a link to it.
		short="$(printf '%s' "$library" | sed 's/Versions\/[^/]*\///g')"
		[ -f "$OLD$library" ] || [ -f "$OLD$short" ] || echo "$(basename "$f"): no library $library"
	done >"$WORK/missing"
	# SDL's own functions are in the library beside it.
	# A weak one may be missing: the code looks first.
	nm -m "$f" | awk '/\(undefined\)/ && !/ weak / && !/_SDL_/ {for (i = 1; i < NF; ++i) if ($i == "external") print $(i + 1)}' | sort -u | comm -23 - "$WORK/has" | sed "s/^/$(basename "$f"): no symbol /" >>"$WORK/missing"
	if [ -s "$WORK/missing" ]; then
		cat "$WORK/missing"
		FAILED=1
	fi
done
[ "$FAILED" = 1 ] || echo "Nothing is missing."
exit "$FAILED"
