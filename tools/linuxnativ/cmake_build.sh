#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Native Linux CMake build: configures each Linux preset of CMakePresets.json in its own folder,
# builds everything the preset covers (the games GZHNeo and GZHNeoZH with the engine libraries, the renderer,
# MapEditorModel/Core, GuiEditorModel, BabylonModel, the tools that use them, and the tests) and runs ctest.
# Where Qt 6 is installed, the GCC presets also build the editors (editor_test.sh runs them).
#
#   cmake_build.sh [options] [preset...]
#     presets: linux-debug linux-release linux-clang-debug linux-clang-release
#              (default: linux-release linux-clang-debug, so both compilers and both configurations run)
#     --out DIR   work folder; each preset gets a subfolder (default $TMPDIR/gzh-cmake-linux)
#     -j N        parallel jobs (default: number of CPUs)
# Exit status 0 if every preset configures, builds and passes all tests.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"

OUT="${TMPDIR:-/tmp}/gzh-cmake-linux"
JOBS="$(nproc)"
PRESETS=()
while [ $# -gt 0 ]; do
	case "$1" in
		--out) OUT="$2"; shift ;;
		-j) JOBS="$2"; shift ;;
		-*) echo "unknown option: $1" >&2; exit 2 ;;
		*) PRESETS+=("$1") ;;
	esac
	shift
done
[ ${#PRESETS[@]} -eq 0 ] && PRESETS=(linux-release linux-clang-debug)

for t in cmake ninja ctest; do
	command -v "$t" > /dev/null || { echo "missing tool: $t" >&2; exit 2; }
done

mkdir -p "$OUT"
fail=0
cd "$ROOT" || exit 2
for p in "${PRESETS[@]}"; do
	dir="$OUT/$p"
	rm -rf "$dir"
	# The editors (built where Qt 6 is installed) only with GCC: one compiler is enough for them.
	extra=()
	case "$p" in *clang*) extra=(-DBUILD_MAPEDITOR_APP=OFF) ;; esac
	if ! cmake --preset "$p" -B "$dir" "${extra[@]}" > "$OUT/$p.configure.log" 2>&1; then
		echo "FAIL $p: configure -- $OUT/$p.configure.log"
		tail -n 15 "$OUT/$p.configure.log"
		fail=1; continue
	fi
	if ! cmake --build "$dir" -j "$JOBS" > "$OUT/$p.build.log" 2>&1; then
		echo "FAIL $p: build -- $OUT/$p.build.log"
		grep -E 'error|FAILED|undefined reference' "$OUT/$p.build.log" | head -n 15
		fail=1; continue
	fi
	if ! ctest --test-dir "$dir" --output-on-failure > "$OUT/$p.ctest.log" 2>&1; then
		echo "FAIL $p: ctest -- $OUT/$p.ctest.log"
		tail -n 25 "$OUT/$p.ctest.log"
		fail=1; continue
	fi
	echo "ok $p: $(grep -E 'tests passed' "$OUT/$p.ctest.log")"
done

if [ $fail -eq 0 ]; then
	echo "result: ${#PRESETS[@]} preset(s) configured, built and tested, 0 failure(s)"
else
	echo "result: failure(s), see above"
fi
exit $fail
