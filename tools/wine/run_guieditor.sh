#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Self-test of the GUI editor under Wine and Xvfb: GuiEditor.exe --selftest with the test data of the game
# (tools/wine/testdaten/generate.py, with window layouts and images), engine DLL and window system.
# Run tools/wine/build_mapeditor.sh first (it builds GuiEditor.exe too).
#
# Usage:  tools/wine/run_guieditor.sh [--zeit <s>] [--bilder <folder>] [--vulkan]
#   --vulkan          the editor's engine renders with Vulkan (-vulkan on the command line)
#   --zeit <s>        time limit (default 300 s)
#   --bilder <folder> where images, selftest.log and engine.log go (default <work dir>/guieditor-lauf)
#   CNC_WINE_DIR      work folder of the build (default ${TMPDIR:-/tmp}/cnc-wine)
# Exit code 0 only if the self-test runs to its closing line, ends with 0, reports no FAIL line
# and Wine reports no crash.

set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
gzh_wine_only "the GUI editor under Wine"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"
SCHALTER=""
ZEIT=300
BILDER=""
while [ $# -gt 0 ]; do
	case "$1" in
		--zeit) ZEIT="$2"; shift ;;
		--vulkan) SCHALTER="-vulkan" ;;
		--bilder) BILDER="$2"; shift ;;
		-h|--help) sed -n 2,11p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "Unknown switch: $1"; exit 2 ;;
	esac
	shift
done
Z="$OUT/mapeditor"
[ -f "$Z/GuiEditor.exe" ] || { echo "$Z/GuiEditor.exe missing: run tools/wine/build_mapeditor.sh first"; exit 2; }
[ -n "$BILDER" ] || BILDER="$OUT/guieditor-lauf"
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)
WINESERVER=$(command -v wineserver || echo /usr/lib/wine/wineserver64)
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
command -v Xvfb >/dev/null || { echo "Xvfb missing (package xvfb)"; exit 2; }

# Fresh test data and an empty image folder: no remainder of an earlier run counts.
DATEN="$OUT/guieditor-daten"
rm -rf "$DATEN" "$BILDER"
python3 "$ROOT/tools/wine/testdaten/generate.py" "$DATEN" > /dev/null || { echo "Generating test data failed"; exit 1; }
mkdir -p "$BILDER"
BILDER="$(cd "$BILDER" && pwd)"
win() { echo "Z:$(echo "$1" | tr / '\\')"; }

export WINEPREFIX="${WINEPREFIX_CNC:-$OUT/wineprefix}"
export WINEDEBUG="${WINEDEBUG:--all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=d}"
export LIBGL_ALWAYS_SOFTWARE=1
export GALLIUM_DRIVER=llvmpipe
export MESA_GL_VERSION_OVERRIDE=4.5
export MESA_GLSL_VERSION_OVERRIDE=450
mkdir -p "$WINEPREFIX"
# A wineserver from a previous run with the same work dir may still be ending; if Wine starts meanwhile,
# the program once did not get to its first output. So wait first (at most 30 s).
T_WS=$SECONDS
timeout 30 "$WINESERVER" -w >/dev/null 2>&1
WS_WARTEN=$((SECONDS - T_WS))

for _ in $(seq 1 50); do
	N=$((100 + RANDOM % 800))
	[ -e "/tmp/.X11-unix/X$N" ] || [ -e "/tmp/.X$N-lock" ] || break
done
Xvfb ":$N" -screen 0 1600x1000x24 > "$BILDER/xvfb.log" 2>&1 &
XPID=$!
for _ in $(seq 1 50); do [ -e "/tmp/.X11-unix/X$N" ] && break; sleep 0.1; done
export DISPLAY=":$N"
LOG="$BILDER/wine.log"
echo "wineserver waited for before the start: $WS_WARTEN s" > "$BILDER/start.txt"
# Relative paths as with a call by hand, from a folder from which they point elsewhere than from the data folder: the
# engine makes the data folder the working folder, the self-test must resolve them beforehand.
START="$Z/aufruf/unten"
mkdir -p "$START"
cd "$START" || exit 2
rel() { python3 -c 'import os,sys; print(os.path.relpath(sys.argv[1], sys.argv[2]).replace("/", "\\"))' "$1" "$START"; }
"$WINE" "$Z/GuiEditor.exe" --selftest "$(rel "$BILDER")" --data "$(rel "$DATEN")" $SCHALTER > "$LOG" 2>&1 &
WPID=$!
T0=$SECONDS
while kill -0 "$WPID" 2>/dev/null && [ $((SECONDS - T0)) -lt "$ZEIT" ]; do sleep 1; done
if kill -0 "$WPID" 2>/dev/null; then
	echo "Time limit ($ZEIT s) reached" | tee -a "$LOG"
	if command -v import >/dev/null; then import -display ":$N" -window root "$BILDER/zeitlimit.png" 2>/dev/null; fi
	"$WINESERVER" -k >/dev/null 2>&1
	kill "$WPID" 2>/dev/null; sleep 1; kill -9 "$WPID" 2>/dev/null
	RC=124
else
	wait "$WPID"; RC=$?
fi
"$WINESERVER" -k >/dev/null 2>&1
kill "$XPID" 2>/dev/null

# The self-test closes with "<n> images, <m> failed"; if the line is missing, it did not run to the end.
FINISHED=$(grep -c -E '^[0-9]+ images, [0-9]+ failed' "$LOG")
[ "$FINISHED" -gt 0 ] || echo "Self-test did not run to the end (closing line missing)"
OK=$(grep -c '^ok' "$LOG")
FAIL=$(grep -c '^FAIL' "$LOG")
ABSTURZ=$(grep -c -E 'Unhandled (page fault|exception)|starting debugger' "$LOG")
grep -E '^FAIL|Unhandled|starting debugger' "$LOG" | sed "s|Z:$BILDER/||g" | head -40
echo "Self-test: $OK ok, $FAIL FAIL, crashes $ABSTURZ, return code $RC (log $LOG, images $BILDER)"
[ "$RC" = 0 ] && [ "$FAIL" = 0 ] && [ "$ABSTURZ" = 0 ] && [ "$OK" -gt 0 ] && [ "$FINISHED" -gt 0 ]
