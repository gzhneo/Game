#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Menu test under Wine: a test sequence must get through the main menu without any real mouse move (test
# sequences and -noRealInput ignore the real mouse). Same sequences as tools/abnahme/menu_test.py:
#   LAN       mainMenu, click ButtonMultiplayer, click ButtonNetwork, window LanLobbyMenu.wnd:ButtonHost
#   LAN_ohne  the same with -noRealInput
#   Skirmish  mainMenu, clickIf ButtonSinglePlayer, click ButtonSkirmish, window SkirmishGameOptionsMenu.wnd:ButtonStart
#             (the test data has no campaign: single player is disabled and Skirmish sits in the main panel)
#
#   tools/wine/menuetest.sh [--generals]
# Needs the build of tools/wine/build_game.sh (CNC_WINE_DIR as for run_game.sh) or GZH_NATIVE. Exit code 0 if every run ends
# with 0, logs one OK line per command and no TESTSCRIPT ERROR.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
OUT="$(gzh_work_dir)"
RUNOPT=()
KIND=zh
[ "${1:-}" = --generals ] && RUNOPT+=(--generals) && KIND=generals
DATA="$OUT/menuetest-$KIND"
rm -rf "$DATA" && python3 "$HERE/testdaten/generate.py" "$DATA" --mehrspielerskript > /dev/null || { echo "Generator failed"; exit 1; }

lan='mainMenu\r\nclick MainMenu.wnd:ButtonMultiplayer 900\r\nclick MainMenu.wnd:ButtonNetwork 900\r\nwindow LanLobbyMenu.wnd:ButtonHost 900\r\nquit\r\n'
skirmish='mainMenu\r\nclickIf MainMenu.wnd:ButtonSinglePlayer 60\r\nclick MainMenu.wnd:ButtonSkirmish 900\r\nwindow SkirmishGameOptionsMenu.wnd:ButtonStart 900\r\nquit\r\n'
shortcut='mainMenu\r\nclickIf MainMenu.wnd:ButtonSinglePlayer 60\r\nclick MainMenu.wnd:ButtonSkirmish 900\r\nclick SkirmishGameOptionsMenu.wnd:ButtonStart 900\r\ngame 1800\r\nlogic 10\r\nwindow GenPowersShortcutBar.wnd:ButtonCommand2 900\r\nwindow GenPowersShortcutBar.wnd:ButtonScrollUp 900\r\nclick GenPowersShortcutBar.wnd:ButtonScrollUp 900\r\nwindow GenPowersShortcutBar.wnd:ButtonScrollDown 900\r\nclick GenPowersShortcutBar.wnd:ButtonScrollDown 900\r\nwheel 1 GenPowersShortcutBar.wnd:ButtonParent2\r\nwindow GenPowersShortcutBar.wnd:ButtonScrollDown 900\r\nwheel -1 GenPowersShortcutBar.wnd:ButtonParent2\r\nclick GenPowersShortcutBar.wnd:ButtonCollapse 900\r\nclick GenPowersShortcutBar.wnd:ButtonCollapse 900\r\nwindow GenPowersShortcutBar.wnd:ButtonCommand2 900\r\nquit\r\n'
# Observer against two allied AIs, saved and loaded. The rules of victory are only added with two parties, and an observer is
# none, also not after loading.
observer='mainMenu\r\nclickIf MainMenu.wnd:ButtonSinglePlayer 60\r\nclick MainMenu.wnd:ButtonSkirmish 900\r\nwindow SkirmishGameOptionsMenu.wnd:ButtonStart 900\r\nselect SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate0 -1\r\nselect SkirmishGameOptionsMenu.wnd:ComboBoxPlayer1 4\r\nselect SkirmishGameOptionsMenu.wnd:ComboBoxPlayer2 5\r\nselect SkirmishGameOptionsMenu.wnd:ComboBoxTeam1 1\r\nselect SkirmishGameOptionsMenu.wnd:ComboBoxTeam2 1\r\nwait 10\r\nclick SkirmishGameOptionsMenu.wnd:ButtonStart 900\r\ngame 1800\r\nlogic 60\r\nsave observer.sav\r\nload observer.sav\r\ngame 1800\r\nlogic 30\r\nquit\r\n'
fails=0
lauf() {
	local name=$1 ablauf=$2 erwartet=$3; shift 3
	printf "$ablauf" > "$DATA/$name.txt"
	"$HERE/run_game.sh" "${RUNOPT[@]}" --menue --zeit 600 "$DATA" -settingsReadOnly \
		-crcLog "$name.log" -testScript "$name.txt" "$@" > "$DATA/$name.out" 2>&1
	local rc=$?
	local okzahl fehler
	okzahl=$(grep -ac "TESTSCRIPT OK line" "$DATA/$name.log" 2>/dev/null)
	fehler=$(grep -a -m1 "TESTSCRIPT ERROR" "$DATA/$name.log" 2>/dev/null)
	if [ $rc -eq 0 ] && [ "${okzahl:-0}" -ge "$erwartet" ] && [ -z "$fehler" ]; then
		echo "OK      $name: exit code 0, $okzahl of $erwartet commands"
	else
		echo "ERROR   $name: exit code $rc, ${okzahl:-0} of $erwartet commands ${fehler#*TESTSCRIPT } -- $DATA/$name.log"
		fails=$((fails + 1))
	fi
}
lauf LAN "$lan" 5
lauf LAN_ohne "$lan" 5 -noRealInput
lauf Skirmish "$skirmish" 5
lauf ShortcutBar "$shortcut" 18
lauf Observer "$observer" 17	# "wait" reports nothing
if [ $fails -eq 0 ]; then
	echo "Menu test passed ($KIND)"
	exit 0
fi
echo "Menu test FAILED ($KIND): $fails run(s)"
exit 1
