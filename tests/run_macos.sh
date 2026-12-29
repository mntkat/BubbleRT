#!/bin/bash
# Runs the tests of a macOS build: tests/run_macos.sh [build folder]. build.sh does it, and it can be run
# on another Mac that was given the build folder, tests, lib and README.md.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/build}"
LOGS="$OUT/test-logs"
mkdir -p "$LOGS"
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy

# The tests do not depend on each other, so they run at once. What each prints is kept together.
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
