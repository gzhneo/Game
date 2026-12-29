#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# A map.ini (sent by the host with every map) must not change GameData values that size buffers allocated before the
# map, nor the network values. Four short skirmishes on the same map, each with another map.ini:
#   none      no map.ini
#   allowed   MaxLineBuildObjects below the game's value: applies, nothing is reported
#   sizes     every protected value too large: each one is reported, the match runs to its end
#   broken    a value too large, then a line that cannot be read: the start is refused, the program ends in order
#
#   tools/wine/map_ini_limits.sh
#
# Needs the build of tools/wine/build_game.sh (CNC_WINE_DIR as for run_game.sh) or GZH_NATIVE.
# Exit code 0 if all four runs behave as described.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
OUT="$(gzh_work_dir)/map-ini"
MAP=TestSkirmish
BAD=100000
KEPT="MaxTranslucentObjects MaxTerrainTracks MaxRoadSegments MaxRoadVertex MaxRoadIndex MaxRoadTypes
	NetworkFPSHistoryLength NetworkLatencyHistoryLength NetworkRunAheadMetricsTime NetworkCushionHistoryLength
	NetworkRunAheadSlack NetworkKeepAliveDelay NetworkDisconnectTime NetworkPlayerTimeoutTime
	NetworkDisconnectScreenNotifyTime MaxLineBuildObjects"
rm -rf "$OUT" && mkdir -p "$OUT"
python3 "$HERE/testdaten/generate.py" "$OUT/data" > /dev/null || { echo "Generator failed"; exit 1; }

run() { # <name> <GameData lines>...
	local name=$1 D="$OUT/$1"
	shift
	cp -r "$OUT/data" "$D"
	[ $# -eq 0 ] || { printf 'GameData\r\n'; printf '  %s\r\n' "$@"; printf 'End\r\n'; } > "$D/Maps/$MAP/map.ini"
	"$HERE/run_game.sh" --zeit 300 "$D" -settingsReadOnly -runner -skirmish $MAP -skirmishAI 2 -skirmishSeed 4 \
		-maxFrames 60 -crcLog run.log > "$D/play.out" 2>&1
	echo $? > "$D/rc"
}
sizes=()
for name in $KEPT; do sizes+=("$name = $BAD"); done
run none &
run allowed "MaxLineBuildObjects = 5" &
run sizes "NumberGlobalLights = $BAD" "${sizes[@]}" &
run broken "MaxLineBuildObjects = 20000000" "NoSuchField = 1" &
wait

fail=0
bad() { echo "ERROR $1"; fail=1; }
reported() { grep -ac '^MAPINI GameData' "$OUT/$1/run.log" 2>/dev/null; }
for name in none allowed sizes; do
	[ "$(cat "$OUT/$name/rc")" = 0 ] && grep -aq "EXIT code 0" "$OUT/$name/run.log" || bad "$name: exit code $(cat "$OUT/$name/rc"), $OUT/$name/play.out"
done
for name in none allowed; do
	[ "$(reported $name)" = 0 ] || bad "$name: $(reported $name) values reported, expected none"
done
for name in $KEPT; do
	grep -aq "^MAPINI GameData $name = $BAD not allowed" "$OUT/sizes/run.log" || bad "sizes: $name not reported"
done
# A refused start still ends the program in order; a crash is a signal (from 128) or a crash report.
rc=$(cat "$OUT/broken/rc")
[ "$rc" -lt 124 ] && ! grep -aqi "crash report" "$OUT/broken/play.out" "$OUT/broken"/*.log || bad "broken: exit code $rc, $OUT/broken/play.out"
grep -aq "^MAPINI GameData MaxLineBuildObjects" "$OUT/broken/run.log" || bad "broken: MaxLineBuildObjects not reported"
[ $fail = 0 ] && echo "map.ini test passed: $(reported sizes) values kept" || echo "map.ini test FAILED"
exit $fail
