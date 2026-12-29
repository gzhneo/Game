#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Starts the game built with tools/wine/build_game.sh under Wine and Xvfb (software rendering). With
# GZH_NATIVE=<CMake build folder> it starts the native Linux game of that build instead, with the same
# options (tools/linuxnativ/run_game.sh).
#
# Call:  tools/wine/run_game.sh [options] <data folder> [game switches ...]
#   <data folder>   game data (Data\INI, .big archives, Art, ...); the game reads it from its
#                   working directory. The folder is used as the working directory, the exe,
#                   Shaders\, ProjectData\ and dxcompiler.dll (Vulkan) are put in as links.
#   --generals      GZHNeo.exe (Generals) instead of GZHNeoZH.exe
#   --zeit <s>      time limit in seconds (default 120), then the game is terminated (returns 124)
#   --auflosung <W>x<H>   screen of Xvfb (default 1280x720)
#   --menue         without -noshellmap: main menu with shell map (default: without shell map)
#   --log <file>   log file for Wine's output (default <data folder>/wine.log)
#   --fotos <folder> <s>  a screenshot of the Xvfb display every <s> seconds (also in the menu, independent of the game)
#   CNC_WINE_DIR    output folder of the build (default ${TMPDIR:-/tmp}/cnc-wine)
#   WINEDEBUG       Wine messages (default err+all)
# Standardschalter des Spiels: -win -noaudio -novideo -nologo -noshellmap -ignoreAsserts
# Options.ini in the prefix gets HardwareHint = no (otherwise the CPU hint dialog blocks); other values stay.
# (-win: never fullscreen; further switches are appended and apply last).
# Return value: the game's, or 124 on timeout.
# Native game only: GZH_TEST_SOUND=1 starts it with sound, and generate.py then writes the test data with sounds.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
OUT="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"
EXE=GZHNeoZH.exe
GAMEDIR=game
ZEIT=120
RES=1280x720
LOG=""
FOTOS=""
FOTO_TAKT=10
SHELLMAP=-noshellmap
while [ $# -gt 0 ]; do
	case "$1" in
		--generals) EXE=GZHNeo.exe; GAMEDIR=game-generals ;;
		--zeit) ZEIT="$2"; shift ;;
		--auflosung) RES="$2"; shift ;;
		--menue) SHELLMAP= ;;
		--log) LOG="$2"; shift ;;
		--fotos) FOTOS="$2"; FOTO_TAKT="$3"; shift 2 ;;
		-h|--help) sed -n 2,21p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) break ;;
	esac
	shift
done
[ "$#" -ge 1 ] || { echo "Call: $0 [options] <data folder> [game switches ...]"; exit 2; }
[ -d "$1" ] || { echo "Data folder missing: $1 (generate it: python3 tools/wine/testdaten/generate.py <folder>)"; exit 2; }
DATA="$(cd "$1" && pwd)"
[ -d "$DATA/Data/INI" ] || { echo "Warning: $DATA/Data/INI is missing -- no game data set? (tools/wine/testdaten/generate.py <folder>)" >&2; }
shift
if gzh_native; then
	for a in "$@"; do
		case "$a" in -d3d11|-d3d9) echo "$a: there is no Direct3D natively; unset GZH_NATIVE to run it under Wine" >&2; exit 2 ;; esac
	done
	NATIVE=(--build "$GZH_NATIVE" --time "$ZEIT" --resolution "$RES")
	[ "$EXE" = GZHNeo.exe ] && NATIVE+=(--generals)
	[ -z "$SHELLMAP" ] && NATIVE+=(--menu)
	[ -n "$LOG" ] && NATIVE+=(--log "$LOG")
	[ -n "$FOTOS" ] && NATIVE+=(--photos "$FOTOS" "$FOTO_TAKT")
	[ -n "${GZH_TEST_SOUND:-}" ] && NATIVE+=(--sound)
	# the single-instance lock per data folder, so that runs on copies of the data do not block each other
	mkdir -p -m 700 "$DATA/user/runtime" || exit 2
	export XDG_RUNTIME_DIR="$DATA/user/runtime"
	exec "$HERE/../linuxnativ/run_game.sh" "${NATIVE[@]}" "$DATA" "$@"
fi
G="$OUT/$GAMEDIR"
[ -f "$G/$EXE" ] || { echo "$G/$EXE is missing: first run tools/wine/build_game.sh (with --generals for GZHNeo.exe)"; exit 2; }
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)
WINESERVER=$(command -v wineserver || echo /usr/lib/wine/wineserver64)
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
command -v Xvfb >/dev/null || { echo "Xvfb missing (package xvfb)"; exit 2; }
[ -n "$LOG" ] || LOG="$DATA/wine.log"

# Exe and project data next to the game data (links; existing files stay untouched).
gzh_link_build "$G" "$DATA" "$EXE" Shaders ProjectData dxcompiler.dll

export WINEPREFIX="${WINEPREFIX_CNC:-$OUT/wineprefix}"
export WINEDEBUG="${WINEDEBUG:-err+all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=d}"
# Mesa software rendering: Wine's Direct3D 11 runs over OpenGL (llvmpipe) under Xvfb
export LIBGL_ALWAYS_SOFTWARE=1
export GALLIUM_DRIVER=llvmpipe
export MESA_GL_VERSION_OVERRIDE=4.5
export MESA_GLSL_VERSION_OVERRIDE=450
mkdir -p "$WINEPREFIX"

# HardwareHint = no in the user folder of the prefix (see gzh_hardware_hint).
if [ "$EXE" = GZHNeo.exe ]; then OPTDIR_NAME="Generals"; else OPTDIR_NAME="Zero Hour"; fi
gzh_hardware_hint "$(gzh_user_folder "$DATA" "$WINEPREFIX" "$OPTDIR_NAME")"

cd "$DATA" || exit 2
CRASHES_BEFORE=$(ls Crashes 2>/dev/null)
# Own Xvfb (instead of xvfb-run) so that on a time limit a screenshot and the window
# list are produced before quitting: an error dialog of the game ("Technical Difficulties") otherwise waits forever for OK.
for _ in $(seq 1 50); do
	N=$((100 + RANDOM % 800))
	[ -e "/tmp/.X11-unix/X$N" ] || [ -e "/tmp/.X$N-lock" ] || break
done
Xvfb ":$N" -screen 0 "${RES}x24" > "$LOG.xvfb" 2>&1 &
XPID=$!
for _ in $(seq 1 50); do [ -e "/tmp/.X11-unix/X$N" ] && break; sleep 0.1; done
export DISPLAY=":$N"
# for tools that operate the window (klicktest.sh): which display belongs to this run
echo "Anzeige :$N"
"$WINE" "$EXE" -win -noaudio -novideo -nologo $SHELLMAP -ignoreAsserts "$@" > "$LOG" 2>&1 &
WPID=$!
T0=$SECONDS
FPID=""
if [ -n "$FOTOS" ] && command -v import >/dev/null; then
	mkdir -p "$FOTOS"
	( i=0; while kill -0 "$WPID" 2>/dev/null; do sleep "$FOTO_TAKT"; i=$((i + 1)); import -window root "$FOTOS/foto_$(printf %04d $i).png" 2>/dev/null; done ) &
	FPID=$!
fi
while kill -0 "$WPID" 2>/dev/null && [ $((SECONDS - T0)) -lt "$ZEIT" ]; do sleep 0.5; done
if kill -0 "$WPID" 2>/dev/null; then
	echo "Time limit ($ZEIT s) reached" >&2
	{ echo "--- windows at the time limit ---"; xwininfo -root -tree 2>/dev/null | grep -E '"' | grep -v -E 'explorer|Default IME'; } >> "$LOG"
	if command -v import >/dev/null; then import -window root "${LOG%.log}.png" 2>/dev/null && echo "Screenshot: ${LOG%.log}.png" >&2; fi
	"$WINESERVER" -k >/dev/null 2>&1
	kill "$WPID" 2>/dev/null
	sleep 1; kill -9 "$WPID" 2>/dev/null
	RC=124
else
	wait "$WPID"; RC=$?
fi
[ -n "$FPID" ] && kill "$FPID" 2>/dev/null
kill "$XPID" 2>/dev/null
# A crash report also fails a run that went on afterwards (the watchdog writes one for a hang).
CRASHES=$(ls Crashes 2>/dev/null | grep -vxF -e "$CRASHES_BEFORE" -e "")
if [ -n "$CRASHES" ]; then
	for c in $CRASHES; do echo "Crash report: $DATA/Crashes/$c ($(grep -a -m1 '^Reason' "Crashes/$c/Info.txt" 2>/dev/null | tr -d '\r'))" >&2; done
	[ $RC -eq 0 ] && RC=3
fi
echo "Return value $RC, Log: $LOG" >&2
exit $RC
