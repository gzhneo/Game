#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Sound and video of the native Linux game, without loudspeakers: the game plays into a file (SDL's disk driver)
# with the free test data set and its tones (tools/wine/testdaten/generate.py --sound).
#
# Call:  tools/linuxnativ/sound_test.sh <build folder> <output folder>
#   1. intro video, menu clicks, shell map music and speech, a skirmish: the sound of the headquarters is heard
#      on the left after the view has moved to the right, and on the right after it has moved back past it
#   2. quit while the intro video plays
#   3. the same skirmish with and without sound computes the same game logic (CRC per frame)
# Exit code 0 if all pass. The recordings and logs stay in the output folder.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
[ $# -eq 2 ] || { sed -n 9,14p "$0" | sed 's/^# \{0,1\}//'; exit 2; }
BUILD="$(cd "$1" && pwd)" || exit 2
mkdir -p "$2" || exit 2
OUT="$(cd "$2" && pwd)"
rm -rf "$OUT/data" && python3 "$HERE/../wine/testdaten/generate.py" "$OUT/data" --sound > "$OUT/generate.log" 2>&1 \
	|| { echo "ERROR   test data -- $OUT/generate.log"; exit 1; }
# a runtime folder per run: the single-instance lock of the game
mkdir -p -m 700 "$OUT/runtime" || exit 2
export XDG_RUNTIME_DIR="$OUT/runtime"
failures=0

run() { # <name> <run_game.sh options ...> -- <game switches ...>
	local name=$1 options=()
	shift
	while [ "$1" != -- ]; do options+=("$1"); shift; done
	shift
	rm -rf "$OUT/$name" && cp -r "$OUT/data" "$OUT/$name" || exit 2
	cp "$OUT/$name.script" "$OUT/$name/test.txt" 2>/dev/null
	"$HERE/run_game.sh" --build "$BUILD" --time 300 "${options[@]}" "$OUT/$name" -settingsReadOnly -crcLog run.log "$@" \
		> "$OUT/$name.out" 2>&1
	local rc=$?
	if [ $rc -ne 0 ] || grep -aq "TESTSCRIPT ERROR" "$OUT/$name/run.log"; then
		echo "ERROR   $name: exit code $rc -- $OUT/$name.out, $OUT/$name/native.log, $OUT/$name/run.log"
		grep -a -m3 "TESTSCRIPT ERROR" "$OUT/$name/run.log"
		failures=$((failures + 1))
		return 1
	fi
}

listen() { # <name> <audio_check.py options ...>
	local name=$1
	shift
	if python3 "$HERE/audio_check.py" "$OUT/$name.raw" "$@" > "$OUT/$name.audio" 2>&1; then
		echo "OK      $name: the expected tones are in the recording"
	else
		echo "ERROR   $name: $OUT/$name.raw"
		cat "$OUT/$name.audio"
		failures=$((failures + 1))
	fi
}

printf '%s\r\n' mainMenu 'click MainMenu.wnd:ButtonSkirmish 900' 'window SkirmishGameOptionsMenu.wnd:ButtonStart 900' \
	'click SkirmishGameOptionsMenu.wnd:ButtonStart 900' 'game 1800' 'logic 90' 'scroll key right 25' 'logic 90' \
	'scroll key left 50' 'logic 90' quit > "$OUT/play.script"
run play --menu --video --record "$OUT/play.raw" -- -testScript test.txt \
	&& listen play --expect video,click,music,speech,hum --left-then-right hum

printf '%s\r\n' 'wait 20' quit > "$OUT/quit-video.script"
run quit-video --menu --video --record "$OUT/quit-video.raw" -- -testScript test.txt \
	&& listen quit-video --expect video --absent music,hum

skirmish=(-skirmish TestSkirmish -skirmishAI 2 -skirmishSeed 4 -maxFrames 450 -aiStats 100)
if run logic-sound --record "$OUT/logic-sound.raw" -- "${skirmish[@]}" && run logic-silent -- "${skirmish[@]}"; then
	listen logic-sound --expect hum
	for n in logic-sound logic-silent; do
		grep -aE '^[0-9]+ [0-9A-F]{8}$' "$OUT/$n/run.log" > "$OUT/$n.crc"
	done
	if [ -s "$OUT/logic-sound.crc" ] && cmp -s "$OUT/logic-sound.crc" "$OUT/logic-silent.crc"; then
		echo "OK      the logic computes the same with and without sound ($(wc -l < "$OUT/logic-sound.crc") frames)"
	else
		echo "ERROR   the game logic differs with sound: $OUT/logic-sound.crc, $OUT/logic-silent.crc"
		failures=$((failures + 1))
	fi
fi

if [ $failures -eq 0 ]; then
	echo "Sound test passed"
	exit 0
fi
echo "Sound test FAILED: $failures"
exit 1
