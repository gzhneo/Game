#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Determinism test with the test data set under Wine (without EA data).
#
# Usage:  tools/wine/replaytest.sh [--frames N] [--generals] [--ki list] [--seed N]
#   --ki list    value for -skirmishAI (default 2 = two classic AIs; "N1,K2" = new AI against classic,
#                "E1,M2" = new AI Easy against Medium)
#   --seed N     random seed of the game (default 4; seed 1 gives both slots the same side and a long game)
#   --karte name map (default TestSkirmish; TestWeit has eight start slots, e.g. --ki "N1,K2,N3,K4,E1,K2m,M3,K4e")
#   1. record a skirmish with -runner (release build): replay (.rep) and CRC history (.crc)
#   2. play the same replay twice in the release build: CRC history must match the recording
#   3. the same replay as a watched game (-watchTest): catching up and waiting for data change nothing
#   4. play the same replay in the debug build (if built): release and debug must compute the same
# Work folders: CNC_WINE_DIR (release, default ${TMPDIR:-/tmp}/cnc-wine), CNC_WINE_DEBUG_DIR (default /tmp/cnc-wine-debug).
# GZH_NATIVE=<CMake release build> tests the native Linux game, GZH_NATIVE_DEBUG=<CMake debug build> its debug build.
# The reference replays under tests/replays belong to EA maps and run only under Windows with the game data.
# Return value 0 if all comparisons are equal.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
if gzh_native; then
	REL="$GZH_NATIVE"
	DBG="${GZH_NATIVE_DEBUG:-}"
else
	REL="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"
	DBG="${CNC_WINE_DEBUG_DIR:-/tmp/cnc-wine-debug}"
fi
FRAMES=3000
SKI=2
SEED=4
MAP=TestSkirmish
RUNOPT=()
KIND=zh
EXE=GZHNeoZH.exe
GDIR=game
while [ $# -gt 0 ]; do
	case "$1" in
		--frames) FRAMES="$2"; shift ;;
		--ki) SKI="$2"; shift ;;
		--seed) SEED="$2"; shift ;;
		--karte) MAP="$2"; shift ;;
		--generals) RUNOPT+=(--generals); KIND=generals; EXE=GZHNeo.exe; GDIR=game-generals ;;
		-h|--help) sed -n 2,16p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "unbekannte Option $1"; exit 2 ;;
	esac
	shift
done
fail=0
prep() {	# build folder -> data folder (freshly generated)
	local d="$1/replaytest-$KIND"
	gzh_native && d="$1/game-tests/replaytest-$KIND"
	mkdir -p "$(dirname "$d")"
	rm -rf "$d" && python3 "$HERE/testdaten/generate.py" "$d" > /dev/null || { echo "Generator failed" >&2; exit 1; }
	echo "$d"
}
play() {	# build folder data folder switches...
	local out="$1" d="$2"; shift 2
	GZH_NATIVE="${GZH_NATIVE:+$out}" CNC_WINE_DIR="$out" "$HERE/run_game.sh" "${RUNOPT[@]}" --zeit 900 "$d" -runner "$@" > "$d/play.out" 2>&1
	local rc=$?
	[ $rc -eq 0 ] || echo "  return code $rc ($d/play.out)"
	return $rc
}
crcs() { tr -d '\r' < "$1" | grep -E '^[0-9]+ [0-9A-F]{8}$'; }
# comparison: common section equal, and the run covers the recording
same() {	# reference run label
	crcs "$1" > "$1.werte"; crcs "$2" > "$2.werte"
	local n=$(wc -l < "$1.werte") m=$(wc -l < "$2.werte")
	if [ "$n" -gt 0 ] && [ "$m" -ge "$n" ] && head -n "$n" "$2.werte" | cmp -s - "$1.werte"; then
		echo "  OK   $3: $n CRC values equal (last frame $(tail -1 "$1.werte" | cut -d' ' -f1))"
	else
		echo "  ERROR $3: recording $n values, run $m values"
		diff <(head -n "$n" "$2.werte") "$1.werte" | head -4
		fail=1
	fi
}

echo "== Recording (release, $FRAMES frames)"
RD=$(prep "$REL")
play "$REL" "$RD" -skirmish "$MAP" -skirmishAI "$SKI" -skirmishSeed "$SEED" -maxFrames "$FRAMES" -recordReplay rec.rep -crcLog rec.crc -crcLogInterval 30 || fail=1
[ -s "$RD/rec.rep" ] || { echo "  ERROR no replay"; exit 1; }
echo "  Replay $(stat -c %s "$RD/rec.rep") Byte, Ende: $(grep -a 'END\|AIVICTORY' "$RD/rec.crc" | tr -d '\r' | head -2 | tr '\n' ' ')"

echo "== Playback 1 and 2 (release)"
for i in 1 2; do
	play "$REL" "$RD" -replay "$(gzh_game_path "$RD/rec.rep")" -crcLog play$i.crc -crcLogInterval 30 || fail=1
	same "$RD/rec.crc" "$RD/play$i.crc" "Playback $i against recording"
done

echo "== Playback as a watched game (release, -watchTest: data arrives in bursts, catching up and waiting)"
play "$REL" "$RD" -replay "$(gzh_game_path "$RD/rec.rep")" -watchTest 300 -crcLog live.crc -crcLogInterval 30 || fail=1
same "$RD/rec.crc" "$RD/live.crc" "Spectator playback against recording"
grep -a "LIVE complete" "$RD/live.crc" | tr -d '\r' | sed 's/^/  /'
grep -aq "LIVE complete" "$RD/live.crc" || { echo "  ERROR the spectator playback did not reach the end of the stream"; fail=1; }

if gzh_native; then
	DEBUG_EXE="${DBG:+$DBG/GeneralsMD/Code/Main/${EXE%.exe}}"
	[ "$KIND" = generals ] && DEBUG_EXE="${DBG:+$DBG/Generals/Code/Main/${EXE%.exe}}"
else
	DEBUG_EXE="$DBG/$GDIR/$EXE"
fi
if [ -n "$DEBUG_EXE" ] && [ -f "$DEBUG_EXE" ]; then
	echo "== Playback in the debug build"
	DD=$(prep "$DBG")
	cp "$RD/rec.rep" "$DD/rec.rep"
	play "$DBG" "$DD" -replay "$(gzh_game_path "$DD/rec.rep")" -crcLog play.crc -crcLogInterval 30 || fail=1
	same "$RD/rec.crc" "$DD/play.crc" "Debug playback against release recording"
else
	echo "== Debug build missing (${DEBUG_EXE:-GZH_NATIVE_DEBUG not set}): comparison release/debug skipped"
fi
[ $fail -eq 0 ] && echo "Determinism test passed" || echo "Determinism test FAILED"
exit $fail
