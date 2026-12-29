#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Image series under Wine (with GZH_NATIVE=<CMake build folder>: of the native build) for pixel-identical before/after comparisons: the same skirmish
# with the free test data, fixed time steps, one backbuffer image every N logic frames.
#
# Usage:  tools/vulkan/bildserie_wine.sh <data folder> <image folder> [game switches ...]
#   <data folder>   created with tools/wine/testdaten/generate.py
#   <image folder>  is emptied; afterwards shot_NNNNNN.bmp
#   CNC_WINE_DIR    work folder of the build (tools/wine/build_game.sh), default ${TMPDIR:-/tmp}/cnc-wine
#   BILD_KARTE      map of the skirmish (default TestSkirmish)
#   BILD_FRAMES     last logic frame (default 240), BILD_ABSTAND frames between two images (default 60)
# Further switches are appended (for example -effects none, -vulkan). Comparing two folders:
#   python3 tools/render/compare_shots.py <reference> <new> --threshold 0 --max-diff-ratio 0 --min-psnr 0
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tools/wine/game_env.sh"
DATEN="${1:?Usage: bildserie_wine.sh <data folder> <image folder> [switches ...]}"
BILDER="${2:?image folder missing}"
shift 2
# The folder is emptied: never one that holds the current folder, the repository, the home or the temp folder.
for keep in "$PWD" "$ROOT" "$HOME" "${TMPDIR:-/tmp}"; do
	case "$(realpath -m "$keep")/" in "$(realpath -m "$BILDER")"/*) echo "$BILDER contains $keep and is not emptied"; exit 2 ;; esac
done
rm -rf "$BILDER" && mkdir -p "$BILDER" || exit 2
BILDER="$(cd "$BILDER" && pwd)"
SHOTDIR="$(gzh_game_path "$BILDER")"
"$ROOT/tools/wine/run_game.sh" --zeit "${BILD_ZEIT:-1800}" "$DATEN" -skirmish "${BILD_KARTE:-TestSkirmish}" -skirmishAI 2 -skirmishSeed 1 \
	-fixedTimeStep -maxFrames "${BILD_FRAMES:-240}" -shotEvery "${BILD_ABSTAND:-60}" -shotDir "$SHOTDIR" "$@"
rc=$?
n=$(ls "$BILDER"/*.bmp 2>/dev/null | wc -l)
echo "Image series: $n images in $BILDER (exit code $rc)"
[ "$rc" = 0 ] && [ "$n" -gt 0 ]
