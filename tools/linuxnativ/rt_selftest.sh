#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Ray tracing self-test of the render core (-rtSelfTest) in the native Linux game with Mesa's software Vulkan driver:
# one triangle, as many instances as a frame can hold, a cutout and the colors that water reflects.
#
# Call:  tools/linuxnativ/rt_selftest.sh <build folder> <output folder> [options of run_game.sh, such as --validation]
# Exit code 0 if the game ends in order and reports the self-test as ok.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
[ $# -ge 2 ] || { sed -n 6,11p "$0" | sed 's/^# \{0,1\}//'; exit 2; }
BUILD="$1"
OUT="$2"
shift 2
rm -rf "$OUT/data" && mkdir -p "$OUT"
python3 "$HERE/../wine/testdaten/generate.py" "$OUT/data" > /dev/null || { echo "Generator failed"; exit 1; }
"$HERE/run_game.sh" --build "$BUILD" --time 300 "$@" "$OUT/data" -settingsReadOnly -vulkan -rtSelfTest -runner \
	-skirmish TestSkirmish -skirmishAI 2 -skirmishSeed 4 -maxFrames 10 -crcLog run.log > "$OUT/play.out" 2>&1
rc=$?
result="$(grep -ah '^RAYTRACING' "$OUT/data/run.log" | head -1)"
if [ $rc = 0 ] && [[ "$result" == "RAYTRACING selftest ok"* ]]; then
	echo "$result"
	exit 0
fi
echo "ERROR exit code $rc, ${result:-no RAYTRACING line in $OUT/data/run.log}, output $OUT/play.out"
exit 1
