#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Smoke test: start the game under Wine without EA data (generate a test data set, play a skirmish, check the outcome).
#
# Usage:   tools/wine/smoketest.sh [--generals] [--menue] [--frames N] [--zeit s]
#   Work folder of the build:  CNC_WINE_DIR (default ${TMPDIR:-/tmp}/cnc-wine; debug build: /tmp/cnc-wine-debug)
#   GZH_NATIVE=<CMake build folder> tests the native Linux game instead.
#   --frames N   logic frames (default 300; under llvmpipe about 2.7 frames/s, a skirmish with a winner needs
#                about 1600 frames and -aiStats)
#   --menue      start the main menu with the shell map instead of the skirmish (-quitAfter 60)
# Exit code 0 if the game ends with 0 and the log reports "EXIT code 0".
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
OUT="$(gzh_work_dir)"
FRAMES=300
ZEIT=""
RUNOPT=()
MENUE=0
KIND=zh
while [ $# -gt 0 ]; do
	case "$1" in
		--generals) RUNOPT+=(--generals); KIND=generals ;;
		--menue) RUNOPT+=(--menue); MENUE=1 ;;
		--frames) FRAMES="$2"; shift ;;
		--zeit) ZEIT="$2"; shift ;;
		-h|--help) sed -n 2,11p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "unbekannte Option $1"; exit 2 ;;
	esac
	shift
done
[ -n "$ZEIT" ] || ZEIT=$(( FRAMES / 2 + 300 ))
DATA="$OUT/testdata-$KIND"
rm -rf "$DATA" && python3 "$HERE/testdaten/generate.py" "$DATA" > /dev/null || { echo "Generator failed"; exit 1; }
if [ $MENUE = 1 ]; then
	GAMEARGS=(-quitAfter 60)
else
	GAMEARGS=(-skirmish TestSkirmish -skirmishAI 2 -skirmishSeed 4 -maxFrames "$FRAMES" -aiStats 100)
fi
"$HERE/run_game.sh" "${RUNOPT[@]}" --zeit "$ZEIT" "$DATA" "${GAMEARGS[@]}" -crcLog run.log
rc=$?
echo "Exit code $rc"
# A debug build reports leaked blocks in its debug log and still ends with 0
leaks=$(cat "$DATA"/*DebugLogFile*.txt 2>/dev/null | grep -ac "Leaked a block")
[ "$leaks" -eq 0 ] || echo "$leaks leaked blocks, see $DATA/*DebugLogFile*.txt"
if [ $rc -eq 0 ] && [ "$leaks" -eq 0 ] && grep -q "EXIT code 0" "$DATA/run.log" 2>/dev/null; then
	echo "Smoke test passed ($KIND, ${FRAMES} frames)"
	grep -a "AIVICTORY" "$DATA/run.log" | head -1
	exit 0
fi
echo "Smoke test FAILED -- $DATA/run.log, $DATA/$(gzh_native && echo native || echo wine).log"
exit 1
