#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Starts the native Linux game (CMake build, presets linux-*) in a window under Xvfb with Mesa's software
# Vulkan driver.
#
# Call:  tools/linuxnativ/run_game.sh --build <build folder> [options] <data folder> [game switches ...]
#   <data folder>   game data (Data/INI, .big archives, Art, ...). The game expects its data beside the
#                   program: the program is copied into this folder, Shaders, ProjectData and
#                   libdxcompiler.so are linked into it.
#   --generals      GZHNeo (Generals) instead of GZHNeoZH
#   --time <s>      time limit in seconds (default 120), then the game is terminated (returns 124)
#   --resolution <W>x<H>  screen of Xvfb (default 1280x720)
#   --menu          without -noshellmap: main menu with shell map (default: without shell map)
#   --log <file>    log file for the program's output (default <data folder>/native.log)
#   --photos <folder> <s>  a screenshot of the X display every <s> seconds
#   --sound         sound on (without -noaudio); SDL picks the audio driver, SDL_AUDIO_DRIVER overrides
#   --record <file> sound on, played into <file> by SDL's disk driver: raw 32 bit float, stereo, 44100 Hz
#                   (tools/linuxnativ/audio_check.py)
#   --video         videos and intro on (without -novideo -nologo)
#   --validation    switch on the Vulkan validation layer (GZH_VULKAN_VALIDATION); its messages fail the run
# Default switches of the game: -win -noaudio -novideo -nologo -noshellmap -ignoreAsserts (see --sound, --video)
# -userData <data folder>/user (further switches are appended and apply last).
# Return value: the game's; 124 on timeout; 3 after a crash report or a validation message; 66 after a sanitizer report.
#
# A sanitizer build (presets linux-clang-asan, linux-clang-tsan) is recognised by its CMakeCache: the reports go to
# <log file>.sanitizer.<pid>, the suppressions under sanitizers/ apply and the time limit is GZH_TIME_FACTOR (default 4)
# times as long. ASAN_OPTIONS, UBSAN_OPTIONS and TSAN_OPTIONS of the caller are appended and win.
# GZH_SANITIZER_REPORT_ONLY=1 keeps the game's return value, so that a test of several runs goes on to its later
# steps and collects their reports too (they stay beside the log files).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/../wine/game_env.sh"
BUILD=""
EXE=GZHNeoZH
GAME=GeneralsMD
LIMIT=120
RES=1280x720
LOG=""
PHOTOS=""
INTERVAL=10
SHELLMAP=-noshellmap
VALIDATION=0
NOAUDIO=-noaudio
NOVIDEO="-novideo -nologo"
RECORD=""
[ -n "${GZH_VULKAN_VALIDATION:-}" ] && VALIDATION=1
while [ $# -gt 0 ]; do
	case "$1" in
		--build) BUILD="$2"; shift ;;
		--generals) EXE=GZHNeo; GAME=Generals ;;
		--time) LIMIT="$2"; shift ;;
		--resolution) RES="$2"; shift ;;
		--menu) SHELLMAP= ;;
		--log) LOG="$2"; shift ;;
		--photos) PHOTOS="$2"; INTERVAL="$3"; shift 2 ;;
		--validation) VALIDATION=1 ;;
		--sound) NOAUDIO= ;;
		--record) NOAUDIO=; RECORD="$2"; shift ;;
		--video) NOVIDEO= ;;
		-h|--help) sed -n 2,32p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) break ;;
	esac
	shift
done
[ -n "$BUILD" ] && [ "$#" -ge 1 ] || { echo "Call: $0 --build <build folder> [options] <data folder> [game switches ...]"; exit 2; }
[ -d "$1" ] || { echo "Data folder missing: $1 (generate it: python3 tools/wine/testdaten/generate.py <folder>)"; exit 2; }
DATA="$(cd "$1" && pwd)"
shift
[ -x "$BUILD/$GAME/Code/Main/$EXE" ] || { echo "$BUILD/$GAME/Code/Main/$EXE is missing: build it with CMake first"; exit 2; }
G="$(cd "$BUILD/$GAME/Code/Main" && pwd)"
command -v Xvfb >/dev/null || { echo "Xvfb missing (package xvfb)"; exit 2; }
[ -n "$LOG" ] || LOG="$DATA/native.log"

# The program looks for its data in its own folder, so it has to be a file there, not a link to the build.
rm -f "$DATA/$EXE" && cp "$G/$EXE" "$DATA/$EXE" || exit 2
for n in Shaders ProjectData libdxcompiler.so; do
	[ -e "$G/$n" ] || { echo "$G/$n is missing"; exit 2; }
done
gzh_link_build "$G" "$DATA" Shaders ProjectData libdxcompiler.so

mkdir -p "$DATA/user"
gzh_hardware_hint "$DATA/user"

CRASHES_BEFORE=$(ls "$DATA/user/Crashes" 2>/dev/null)
for _ in $(seq 1 50); do
	N=$((100 + RANDOM % 800))
	[ -e "/tmp/.X11-unix/X$N" ] || [ -e "/tmp/.X$N-lock" ] || break
done
Xvfb ":$N" -screen 0 "${RES}x24" > "$LOG.xvfb" 2>&1 &
XPID=$!
for _ in $(seq 1 50); do [ -e "/tmp/.X11-unix/X$N" ] && break; sleep 0.1; done
export DISPLAY=":$N"
export SDL_VIDEODRIVER=x11
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp}"
[ "$VALIDATION" = 1 ] && export GZH_VULKAN_VALIDATION=1
if [ -n "$RECORD" ]; then
	rm -f "$RECORD"
	export SDL_AUDIO_DRIVER=disk SDL_AUDIO_DISK_OUTPUT_FILE="$(cd "$(dirname "$RECORD")" && pwd)/$(basename "$RECORD")"
	export SDL_AUDIO_FORMAT=F32LE SDL_AUDIO_CHANNELS=2 SDL_AUDIO_FREQUENCY=44100
fi
SANITIZE=$(sed -n 's/^GZH_SANITIZE:[A-Z]*=//p' "$BUILD/CMakeCache.txt" 2>/dev/null)
if [ -n "$SANITIZE" ]; then
	SUPP="$HERE/sanitizers"
	LIMIT=$((LIMIT * ${GZH_TIME_FACTOR:-4}))
	OLD_REPORTS=$(ls "$LOG".sanitizer.* 2>/dev/null)
	# No leak detection of the sanitizer: the program's singletons live until the process ends, and the game has
	# its own leak report (Debug build). The game's signal handler must not replace the sanitizer's.
	export ASAN_OPTIONS="log_path=$LOG.sanitizer:detect_leaks=0:allow_user_segv_handler=0:halt_on_error=0:exitcode=66:${ASAN_OPTIONS:-}"
	export UBSAN_OPTIONS="log_path=$LOG.sanitizer:print_stacktrace=1:suppressions=$SUPP/ubsan.supp:${UBSAN_OPTIONS:-}"
	export TSAN_OPTIONS="log_path=$LOG.sanitizer:exitcode=66:second_deadlock_stack=1:suppressions=$SUPP/tsan.supp:${TSAN_OPTIONS:-}"
fi
if [ -n "$SANITIZE" ] && [ "${GZH_SANITIZER_REPORT_ONLY:-}" = 1 ]; then
	# A report must not change the return value either.
	export ASAN_OPTIONS="$ASAN_OPTIONS:exitcode=0" TSAN_OPTIONS="$TSAN_OPTIONS:exitcode=0"
fi
echo "Display :$N"
"$DATA/$EXE" -win $NOAUDIO $NOVIDEO $SHELLMAP -ignoreAsserts -userData "$DATA/user" "$@" > "$LOG" 2>&1 &
GPID=$!
T0=$SECONDS
FPID=""
if [ -n "$PHOTOS" ] && command -v import >/dev/null; then
	mkdir -p "$PHOTOS"
	( i=0; while kill -0 "$GPID" 2>/dev/null; do sleep "$INTERVAL"; i=$((i + 1)); import -window root "$PHOTOS/photo_$(printf %04d $i).png" 2>/dev/null; done ) &
	FPID=$!
fi
while kill -0 "$GPID" 2>/dev/null && [ $((SECONDS - T0)) -lt "$LIMIT" ]; do sleep 0.5; done
if kill -0 "$GPID" 2>/dev/null; then
	echo "Time limit ($LIMIT s) reached" >&2
	command -v import >/dev/null && import -window root "${LOG%.log}.png" 2>/dev/null && echo "Screenshot: ${LOG%.log}.png" >&2
	kill "$GPID" 2>/dev/null
	sleep 1; kill -9 "$GPID" 2>/dev/null
	wait "$GPID" 2>/dev/null
	RC=124
else
	wait "$GPID"; RC=$?
fi
[ -n "$FPID" ] && kill "$FPID" 2>/dev/null
kill "$XPID" 2>/dev/null
# A crash report also fails a run that went on afterwards (the watchdog writes one for a hang).
CRASHES=$(ls "$DATA/user/Crashes" 2>/dev/null | grep -vxF -e "$CRASHES_BEFORE" -e "")
if [ -n "$CRASHES" ]; then
	for c in $CRASHES; do echo "Crash report: $DATA/user/Crashes/$c" >&2; done
	[ $RC -eq 0 ] && RC=3
fi
if [ "$VALIDATION" = 1 ] && grep -qE "Vulkan-Validation|Validation Error" "$LOG"; then
	echo "Validation messages in $LOG" >&2
	[ $RC -eq 0 ] && RC=3
fi
if [ -n "$SANITIZE" ]; then
	for r in $(ls "$LOG".sanitizer.* 2>/dev/null | grep -vxF -e "$OLD_REPORTS" -e ""); do
		grep -qE "runtime error:|ERROR: AddressSanitizer|WARNING: ThreadSanitizer" "$r" || continue
		echo "Sanitizer report: $r" >&2
		[ "${GZH_SANITIZER_REPORT_ONLY:-}" = 1 ] || RC=66
	done
fi
echo "Return value $RC, Log: $LOG" >&2
exit $RC
