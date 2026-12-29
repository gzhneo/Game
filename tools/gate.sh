#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Gate before a commit; runs without a Windows machine.
#
# Meant for any work on the existing code base: what fails here
# also fails under MSVC. The reverse does **not** hold -- a green run does not replace
# the Windows build, ctest, the replay determinism check and the image comparison.
#
#   tools/gate.sh           fast (about 5 minutes): engine and unit tests, metrics
#   tools/gate.sh --full    additionally syntax check, clang bug hunt and shaders (about 20 minutes)
#   tools/gate.sh --editor  additionally the self-tests of the map editor and the GUI editor under Wine
#                           (tools/wine/build_mapeditor.sh, run_mapeditor.sh, run_guieditor.sh; the first build with engine and Qt takes about 45 minutes). With --full
#                           alone it runs as soon as Qt and the engine are built in the output folder.
#
# Return value 0 if everything passes. Requirements: see tools/linux_einrichten.sh
# and tools/linuxtests/README.md.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
FULL=0
EDITOR=0
for a in "$@"; do
	case "$a" in
		--full) FULL=1 ;;
		--editor) EDITOR=1 ;;
		*) echo "Unknown switch: $a"; exit 2 ;;
	esac
done

# The default folders carry a checksum of the checkout path: two worktrees must not test each other's
# sources. A second run in the same folder is refused; flock holds the lock itself, so programs that
# outlive the run (wineserver) do not keep it.
TREE_ID="$(printf '%s' "$ROOT" | cksum | cut -d ' ' -f 1)"
WORK="${GATE_DIR:-${TMPDIR:-/tmp}/cnc-gate-$TREE_ID}"
mkdir -p "$WORK"
if [ -z "${GATE_LOCKED:-}" ] && command -v flock > /dev/null; then
	GATE_LOCKED=1 flock -n -E 75 -o "$WORK/gate.lock" "$0" "$@"
	result=$?
	[ "$result" = 75 ] && echo "Another gate run uses $WORK (set GATE_DIR for a second one)."
	exit "$result"
fi
# The game test scripts switch to the native game with this; every step here chooses for itself.
unset GZH_NATIVE GZH_NATIVE_DEBUG
fails=0
step() { printf '\n=== %s\n' "$1"; }
ok()   { printf '   OK   %s\n' "$1"; }
bad()  { printf '   ERROR %s\n' "$1"; fails=$((fails + 1)); }

# ------------------------------------------------------------------------------------------------
step "EngineTests (native, g++ for Linux)"
# The target depends on no engine header and needs neither Wine nor assets. The engine building blocks
# live under Code/GameEngine for both games, the test itself under
# Code/Tests/EngineTests (as in the CMake version). There are no headers in the
# tree any more; the former search path GeneralsMD/Code/GameEngine/Include is gone.
if g++ -std=c++20 -O1 -pthread \
      -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/Core" -I "$ROOT/Code/Core/WWLib" \
      -o "$WORK/enginetests" \
      "$ROOT/Code/Tests/EngineTests/EngineTests.cpp" \
      "$ROOT"/Code/Core/EngineCore/Engine/*.cpp "$ROOT/Code/Core/LogicMath/LogicMath.cpp" -lz 2> "$WORK/enginetests.log"; then
	if "$WORK/enginetests" > "$WORK/enginetests.out" 2>&1; then
		ok "$(tail -1 "$WORK/enginetests.out")"
	else
		bad "EngineTests failed -- $WORK/enginetests.out"
	fi
else
	bad "EngineTests do not compile -- $WORK/enginetests.log"
fi

# ------------------------------------------------------------------------------------------------
step "EngineTests under AddressSanitizer/UBSan and ThreadSanitizer (clang)"
# Memory errors, undefined behavior and data races in the job system, log and watchdog. clang instead of
# g++: its UBSan found the overflow in SimRandom::valueInRange that g++ did not show, and the TSan of
# g++ 13 does not intercept pthread_mutex_clocklock (std::timed_mutex::try_lock_for) and then reports
# false races.
san_src=("$ROOT/Code/Tests/EngineTests/EngineTests.cpp" "$ROOT"/Code/Core/EngineCore/Engine/*.cpp "$ROOT/Code/Core/LogicMath/LogicMath.cpp")
for san in address,undefined thread; do
	if clang++ -std=c++20 -O1 -g -pthread -fsanitize=$san -fno-sanitize-recover=undefined -fno-omit-frame-pointer \
	      -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/Core" -I "$ROOT/Code/Core/WWLib" -o "$WORK/enginetests_${san%%,*}" "${san_src[@]}" -lz \
	      2> "$WORK/enginetests_${san%%,*}.log" \
	   && (cd "$WORK" && "./enginetests_${san%%,*}" > "enginetests_${san%%,*}.out" 2>&1); then
		ok "$san: $(tail -1 "$WORK/enginetests_${san%%,*}.out")"
	else
		bad "$san -- $WORK/enginetests_${san%%,*}.out (Build: .log)"
		grep -m3 -E "ERROR: AddressSanitizer|runtime error|LeakSanitizer|WARNING: ThreadSanitizer|FAILED" "$WORK/enginetests_${san%%,*}.out"
	fi
done

# ------------------------------------------------------------------------------------------------
step "WWLibTests: thread, mutex and timer classes, Windows names on POSIX (clang with ASan/UBSan and TSan)"
wwlib_src=("$ROOT/Code/Tests/WWLibTests/WWLibTests.cpp" "$ROOT/Code/Core/WWLib/mutex.cpp" "$ROOT/Code/Core/WWLib/thread.cpp" "$ROOT/Code/Core/WWLib/systimer.cpp" "$ROOT/Code/Core/WWLib/crc.cpp" "$ROOT/Code/Core/WWLib/realcrc.cpp" "$ROOT/Code/Core/WWLib/rawfile.cpp" "$ROOT/Code/Core/WWLib/wwstring.cpp")
for san in address,undefined thread; do
	if clang++ -std=c++20 -O1 -g -pthread -fsanitize=$san -fno-sanitize-recover=undefined -fno-omit-frame-pointer -w \
	      -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/Core" -I "$ROOT/Code/Core/WWLib" -I "$ROOT/Code/Core/WWDebug" \
	      -o "$WORK/wwlibtests_${san%%,*}" "${wwlib_src[@]}" 2> "$WORK/wwlibtests_${san%%,*}.log" \
	   && (cd "$WORK" && "./wwlibtests_${san%%,*}" > "wwlibtests_${san%%,*}.out" 2>&1); then
		ok "$san: $(tail -1 "$WORK/wwlibtests_${san%%,*}.out")"
	else
		bad "$san -- $WORK/wwlibtests_${san%%,*}.out (Build: .log)"
		grep -m3 -E "ERROR: AddressSanitizer|runtime error|WARNING: ThreadSanitizer|FAIL" "$WORK/wwlibtests_${san%%,*}.out"
	fi
done

# ------------------------------------------------------------------------------------------------
step "SoftwareAudioTests: the software mixer behind XAudio2 (clang with ASan/UBSan and TSan)"
# Mixes into memory, no sound device and no SDL. The CMake step below runs the same tests in the two presets.
MIXER="$ROOT/Code/Platform/SoftwareAudio"
for san in address,undefined thread; do
	if clang++ -std=c++20 -O1 -g -pthread -fsanitize=$san -fno-sanitize-recover=undefined -fno-omit-frame-pointer -w \
	      -I "$MIXER" -I "$MIXER/compat" -I "$ROOT/Code/Core" -o "$WORK/mixertests_${san%%,*}" \
	      "$ROOT/Code/Tests/SoftwareAudioTests/SoftwareAudioTests.cpp" "$MIXER/SoftwareAudio.cpp" "$MIXER/X3DAudio.cpp" \
	      2> "$WORK/mixertests_${san%%,*}.log" \
	   && "$WORK/mixertests_${san%%,*}" > "$WORK/mixertests_${san%%,*}.out" 2>&1; then
		ok "$san: $(tail -1 "$WORK/mixertests_${san%%,*}.out")"
	else
		bad "$san -- $WORK/mixertests_${san%%,*}.out (build: .log)"
		grep -m3 -E "ERROR: AddressSanitizer|runtime error|WARNING: ThreadSanitizer|FAIL" "$WORK/mixertests_${san%%,*}.out"
	fi
done

# ------------------------------------------------------------------------------------------------
step "NetworkTests: UDP sockets, adapter queries and port mapping on POSIX (clang with ASan/UBSan and TSan)"
# UdpSocket, PosixNetwork and PortMapper against each other and a router of the test's own on the
# loopback; nothing leaves the machine. The IPv6 checks need a kernel with IPv6 and report when it is
# missing. PreRTS.h next to the test stands in for the engine header.
net_src=("$ROOT/Code/Tests/NetworkTests/NetworkTests.cpp" "$ROOT"/Code/GameEngine/GameNetwork/{PortMapper,PosixNetwork,SecuritySoftware,UdpSocket,UdpSocketPosix}.cpp "$ROOT"/Code/Core/EngineCore/Engine/{PortMapping,NetAddress}.cpp)
for san in address,undefined thread; do
	if clang++ -std=c++20 -O1 -g -pthread -fsanitize=$san -fno-sanitize-recover=undefined -fno-omit-frame-pointer -w \
	      -I "$ROOT/Code/Tests/NetworkTests" -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/Core" -I "$ROOT/Code/Core/WWLib" \
	      -o "$WORK/networktests_${san%%,*}" "${net_src[@]}" 2> "$WORK/networktests_${san%%,*}.log" \
	   && (cd "$WORK" && timeout 300 "./networktests_${san%%,*}" > "networktests_${san%%,*}.out" 2>&1); then
		ok "$san: $(tail -1 "$WORK/networktests_${san%%,*}.out")$(grep -q 'has no IPv6' "$WORK/networktests_${san%%,*}.out" && echo ' (no IPv6 on this system)')"
	else
		bad "$san -- $WORK/networktests_${san%%,*}.out (Build: .log)"
		grep -m3 -E "ERROR: AddressSanitizer|runtime error|LeakSanitizer|WARNING: ThreadSanitizer|FAIL" "$WORK/networktests_${san%%,*}.out"
	fi
done

# ------------------------------------------------------------------------------------------------
step "File system under load (ThreadSanitizer)"
# Eight readers search and read files from real .big files (position-exact, without a lock per archive),
# while a mounter mounts and unmounts layers; every read checks the bytes against the
# layer that the index named. Uses the TSan program of the previous step.
if [ -x "$WORK/enginetests_thread" ] \
   && (cd "$WORK" && timeout 300 ./enginetests_thread --vfs-last 100000 > vfslast.out 2>&1) \
   && ! grep -q "WARNING: ThreadSanitizer" "$WORK/vfslast.out"; then
	ok "$(grep -m1 accesses "$WORK/vfslast.out" | sed 's/^ *//')"
else
	bad "Lasttest -- $WORK/vfslast.out"
	grep -m3 -E "WARNING: ThreadSanitizer|FAILED" "$WORK/vfslast.out"
fi

# ------------------------------------------------------------------------------------------------
step "MapEditorTests: map model of the new editor (g++ strict, clang with ASan/UBSan)"
# Code/Tools/Editors/MapEditor/Model with the game's compression library; without game data and graphics.
# The Windows build (MinGW under Wine) runs with --full.
for me_mode in native sanitize; do
	me_flag=""
	[ $me_mode = sanitize ] && me_flag=--sanitize
	if "$HERE/mapeditor/linux_build.sh" $me_flag "$WORK/mapeditor-$me_mode" > "$WORK/mapeditor-$me_mode.log" 2>&1 \
	   && (cd "$WORK/mapeditor-$me_mode" && ./MapEditorTests > run.txt 2>&1); then
		ok "$me_mode: $(tail -1 "$WORK/mapeditor-$me_mode/run.txt")"
	else
		bad "$me_mode -- $WORK/mapeditor-$me_mode.log, $WORK/mapeditor-$me_mode/run.txt"
		grep -m5 -E "error|FAILED|ERROR|runtime error" "$WORK/mapeditor-$me_mode.log" "$WORK/mapeditor-$me_mode/run.txt" 2>/dev/null
	fi
done

# ------------------------------------------------------------------------------------------------
step "GuiEditorTests: layout model of the GUI editor (g++ strict, clang with ASan/UBSan, test layouts)"
# Code/Tools/Editors/GuiEditor/Model without the engine; the test layouts from tools/wine/testdaten must be written back
# byte for byte and pass the check without errors (also with WndTool).
for ge_mode in native sanitize; do
	ge_flag=""
	[ $ge_mode = sanitize ] && ge_flag=--sanitize
	ge_dir="$WORK/guieditor-$ge_mode"
	if "$HERE/guieditor/linux_build.sh" $ge_flag "$ge_dir" > "$ge_dir.log" 2>&1 \
	   && (cd "$ge_dir" && ./GuiEditorTests wnd > run.txt 2>&1 && ./WndTool --roundtrip wnd >> run.txt 2>&1 \
	       && ./WndTool --check wnd >> run.txt 2>&1); then
		ok "$ge_mode: $(grep -E 'checks,' "$ge_dir/run.txt"); WndTool: $(tail -1 "$ge_dir/run.txt")"
	else
		bad "$ge_mode -- $ge_dir.log, $ge_dir/run.txt"
		grep -m5 -E "error|FAILED|ERROR|runtime error|differently" "$ge_dir.log" "$ge_dir/run.txt" 2>/dev/null
	fi
done

# ------------------------------------------------------------------------------------------------
step "BabylonTests: translation tool (g++ strict, clang with ASan/UBSan)"
# Code/Tools/Editors/Babylon/Model and Core: main.db byte-exact like the original, Generals.str, .csf against the
# game's reader, tables .xlsx/.ods/.csv, round trip of the project texts Data/Text; plus the round trip
# .csf -> Generals.str -> main.db -> .csf with BabylonTool (tools/babylon/rundlauf.py). The Windows build (MinGW
# under Wine) runs with --full.
for bb_mode in native sanitize; do
	bb_flag=""
	[ $bb_mode = sanitize ] && bb_flag=--sanitize
	bb_dir="$WORK/babylon-$bb_mode"
	if "$HERE/babylon/linux_build.sh" $bb_flag "$bb_dir" > "$bb_dir.log" 2>&1 \
	   && (cd "$bb_dir" && ./BabylonTests "$ROOT" > run.txt 2>&1) \
	   && python3 "$HERE/babylon/rundlauf.py" "$bb_dir/BabylonTool" "$bb_dir/rundlauf" >> "$bb_dir/run.txt" 2>&1; then
		ok "$bb_mode: $(tail -2 "$bb_dir/run.txt" | tr '\n' ' ')"
	else
		bad "$bb_mode -- $bb_dir.log, $bb_dir/run.txt"
		grep -m5 -E "error|FAILED|ERROR|runtime error" "$bb_dir.log" "$bb_dir/run.txt" 2>/dev/null
	fi
done

# ------------------------------------------------------------------------------------------------
step "Babylon user interface: self-test without a screen (system Qt 6)"
# Build with the distribution's Qt, self-test with QT_QPA_PLATFORM=offscreen; images under $WORK/babylon-gui/selftest.
"$HERE/babylon/gui_linux.sh" "$WORK/babylon-gui" > "$WORK/babylon-gui.log" 2>&1
bb_rc=$?
if [ $bb_rc = 0 ]; then
	ok "$(tail -1 "$WORK/babylon-gui.log")"
elif [ $bb_rc = 2 ]; then
	echo "   NOTE did not run: $(tail -1 "$WORK/babylon-gui.log")"
else
	bad "Build or self-test -- $WORK/babylon-gui.log"
	grep -m8 -E "FAIL|error" "$WORK/babylon-gui.log"
fi

# ------------------------------------------------------------------------------------------------
step "Map editor user interface: self-test without a screen (system Qt 6, without engine)"
# Start, map and settings page in light/dark and German/English; images under $WORK/mapeditor-gui/selftest.
"$HERE/mapeditor/gui_linux.sh" "$WORK/mapeditor-gui" > "$WORK/mapeditor-gui.log" 2>&1
me_rc=$?
if [ $me_rc = 0 ]; then
	ok "$(tail -1 "$WORK/mapeditor-gui.log")"
elif [ $me_rc = 2 ]; then
	echo "   NOTE did not run: $(tail -1 "$WORK/mapeditor-gui.log")"
else
	bad "Build or self-test -- $WORK/mapeditor-gui.log"
	tail -8 "$WORK/mapeditor-gui.log"
fi

# ------------------------------------------------------------------------------------------------
step "GUI editor user interface: self-test without a screen (system Qt 6, without engine)"
# Test layouts in model and tree, properties, language and theme, editing, saving, comparing;
# images under $WORK/guieditor-gui/selftest. Drawing by the game is checked by --editor under Wine.
"$HERE/guieditor/gui_linux.sh" "$WORK/guieditor-gui" > "$WORK/guieditor-gui.log" 2>&1
gg_rc=$?
if [ $gg_rc = 0 ]; then
	ok "$(tail -1 "$WORK/guieditor-gui.log")"
elif [ $gg_rc = 2 ]; then
	echo "   NOTE did not run: $(tail -1 "$WORK/guieditor-gui.log")"
else
	bad "Build or self-test -- $WORK/guieditor-gui.log"
	tail -8 "$WORK/guieditor-gui.log"
fi

# ------------------------------------------------------------------------------------------------
# The UnitTests exist once (no longer per tree).
step "UnitTests (MinGW-Cross-Build, Wine)"
if LINUXTESTS_DIR="$WORK/linuxtests" "$HERE/linuxtests/run.sh" > "$WORK/unittests.out" 2>&1; then
	ok "$(grep -E '^All .* tests passed' "$WORK/unittests.out" || echo 'completed')"
else
	bad "UnitTests -- $WORK/unittests.out"
	grep -E '^\[FAIL\]|FAILED|error:|undefined reference' "$WORK/unittests.out" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Core libraries native: every file compiles with g++ and clang without Windows headers, libraries archive"
# WWDebug, WWLib, WWMath, WWSaveLoad, Compression, Monocypher and EngineCore against the tree itself (no mirror,
# no -fpermissive, no -fms-extensions); the Lib headers must be self-contained. strtok_r.cpp is
# guarded by _WIN32 and compiles to an empty object (the C library has the function).
if "$HERE/linuxnativ/build_core.sh" --out "$WORK/linuxnativ" lib wwdebug wwlib wwmath wwsaveload compression monocypher logicmath enginecore \
      > "$WORK/linuxnativ.out" 2>&1; then
	ok "$(tail -1 "$WORK/linuxnativ.out")"
else
	bad "native Core build -- $WORK/linuxnativ.out"
	grep -E 'FAIL|failed|result:' "$WORK/linuxnativ.out" | head -8
fi
if g++ -std=c++20 -Wall -Wextra -Wshadow -Wconversion -Wpedantic -I "$ROOT/Code/Core" "$HERE/linuxnativ/compat_test.cpp" -o "$WORK/compat_test" \
      > "$WORK/compat_test.log" 2>&1 && "$WORK/compat_test" > "$WORK/compat_test.out" 2>&1; then
	ok "$(tail -1 "$WORK/compat_test.out")"
else
	bad "compat self-test -- $WORK/compat_test.log, $WORK/compat_test.out"
fi

# ------------------------------------------------------------------------------------------------
step "CMake on Linux: presets linux-release (GCC) and linux-clang-debug configure, build and pass ctest"
# The real CMake targets (the games GZHNeo and GZHNeoZH, engine libraries, renderer, editor models, Babylon,
# Rendezvous, VfsDump, tests).
# LinuxRenderTests draws through Vulkan (lavapipe, validation layer) with shaders compiled by libdxcompiler.so;
# it fails here if a component of the renderer is missing. The step above stays: it also
# compiles files that are in no CMake list and checks that the Lib headers are self-contained.
if "$HERE/linuxnativ/cmake_build.sh" --out "$WORK/cmake-linux" > "$WORK/cmake-linux.out" 2>&1; then
	ok "$(tail -1 "$WORK/cmake-linux.out")"
else
	bad "CMake build on Linux -- $WORK/cmake-linux.out"
	grep -E 'FAIL|error|result:' "$WORK/cmake-linux.out" | head -8
fi

# ------------------------------------------------------------------------------------------------
step "Native game: main menu and a short skirmish under Xvfb, Vulkan validation layer on"
# The Zero Hour program of the CMake step (preset linux-release) with generated test data: main menu, skirmish
# setup, a match for a few seconds, save, load, quit. A crash report or a validation message fails the run. The script
# counts its commands, so a run that ends early fails too.
if python3 "$HERE/wine/testdaten/generate.py" "$WORK/native-data" > "$WORK/native-game.log" 2>&1; then
	printf 'mainMenu\r\nclickIf MainMenu.wnd:ButtonSinglePlayer 60\r\nclick MainMenu.wnd:ButtonSkirmish 900\r\nclick SkirmishGameOptionsMenu.wnd:ButtonStart 900\r\ngame 1800\r\nlogic 100\r\nsave gate.sav\r\nload gate.sav\r\ngame 1800\r\nlogic 30\r\nquit\r\n' \
		> "$WORK/native-data/gate.txt"
	rm -f "$WORK/native-data/gate.log"
	"$HERE/linuxnativ/run_game.sh" --build "$WORK/cmake-linux/linux-release" --menu --validation --time 300 "$WORK/native-data" \
		-settingsReadOnly -crcLog gate.log -testScript gate.txt > "$WORK/native-game.log" 2>&1
	rc=$?
	done_commands=$(grep -ac "TESTSCRIPT OK line" "$WORK/native-data/gate.log" 2>/dev/null)
	if [ $rc -eq 0 ] && [ "$done_commands" = 11 ] && ! grep -aq "TESTSCRIPT ERROR" "$WORK/native-data/gate.log"; then
		ok "exit code 0, $done_commands of 11 commands"
	else
		bad "native game: exit code $rc, ${done_commands:-0} of 11 commands -- $WORK/native-game.log, $WORK/native-data"
		grep -a -m3 "TESTSCRIPT ERROR" "$WORK/native-data/gate.log" 2>/dev/null
		tail -5 "$WORK/native-game.log"
	fi
	# Every model and DDS texture of the test data loads, then a whole match of two computer players on the town map
	# (transports, garrisons, collapsing houses, research, artillery), logic only.
	rm -f "$WORK/native-data/models.txt" "$WORK/native-data/town.log"
	"$HERE/linuxnativ/run_game.sh" --build "$WORK/cmake-linux/linux-release" --time 120 "$WORK/native-data" \
		-settingsReadOnly -modelCheck models.txt > "$WORK/native-models.log" 2>&1
	rc=$?
	summary=$(grep -a "rejected total" "$WORK/native-data/models.txt" 2>/dev/null)
	if [ $rc -eq 0 ] && echo "$summary" | grep -q "unreadable 0 .*rejected total 0"; then
		ok "models: $(echo "$summary" | tr -d '\r' | sed 's/^MODELCHECK //')"
	else
		bad "models: exit code $rc, ${summary:-no result} -- $WORK/native-models.log, $WORK/native-data/models.txt"
	fi
	"$HERE/linuxnativ/run_game.sh" --build "$WORK/cmake-linux/linux-release" --time 120 "$WORK/native-data" \
		-settingsReadOnly -runner -skirmish TestTown -skirmishAI 2 -skirmishSeed 4 -maxFrames 5000 -aiStats 1000 -crcLog town.log > "$WORK/native-town.log" 2>&1
	rc=$?
	if [ $rc -eq 0 ] && grep -aq "^AIVICTORY" "$WORK/native-data/town.log"; then
		ok "town map: $(grep -a "^AIVICTORY" "$WORK/native-data/town.log" | tr -d '\r')"
	else
		bad "town map: exit code $rc, no victory within 5000 frames -- $WORK/native-town.log, $WORK/native-data/town.log"
		tail -5 "$WORK/native-town.log"
	fi
else
	bad "test data for the native game -- $WORK/native-game.log"
fi

# ------------------------------------------------------------------------------------------------
step "Editors with the engine, native: self-tests of map editor and GUI editor, views in X11 windows under Xvfb"
if "$HERE/linuxnativ/editor_test.sh" "$WORK/cmake-linux/linux-release" "$WORK/editor-engine" > "$WORK/editor-engine.out" 2>&1; then
	ok "$(tail -1 "$WORK/editor-engine.out")"
else
	bad "editors with the engine -- $WORK/editor-engine.out"
	grep -E 'FAIL|result:' "$WORK/editor-engine.out" | head -8
fi

# ------------------------------------------------------------------------------------------------
step "Native game: the game tests against the Linux build (generals smoke, menu, replay, map.ini, save/load, ray tracing self-test, sound)"
# The scripts of the Wine tests with GZH_NATIVE. --full adds the other game, the leak check with a user map and
# the debug replay comparison (preset linux-clang-debug). The LAN tests stay outside the gate (tools/wine/lan_*.sh).
NATIVE_RELEASE="$WORK/cmake-linux/linux-release"
NATIVE_DEBUG="$WORK/cmake-linux/linux-clang-debug"
native_test() { # <name> <build folder> <command ...>
	local name="$1" build="$2"
	shift 2
	if GZH_NATIVE="$build" timeout 2400 "$@" > "$WORK/native-$name.log" 2>&1; then
		ok "$name: $(tail -1 "$WORK/native-$name.log")"
	else
		bad "$name -- $WORK/native-$name.log"
		tail -5 "$WORK/native-$name.log"
	fi
}
native_test smoke-generals "$NATIVE_RELEASE" "$HERE/wine/smoketest.sh" --generals
native_test menu "$NATIVE_RELEASE" "$HERE/wine/menuetest.sh"
native_test replay "$NATIVE_RELEASE" "$HERE/wine/replaytest.sh"
native_test map-ini "$NATIVE_RELEASE" "$HERE/wine/map_ini_limits.sh"
native_test save-load "$NATIVE_RELEASE" "$HERE/wine/speichern_laden.sh" "$WORK/native-save-load"
native_test ray-tracing "$NATIVE_RELEASE" "$HERE/linuxnativ/rt_selftest.sh" "$NATIVE_RELEASE" "$WORK/native-rt"
# intro video, music, speech, menu clicks and positional sound, recorded to a file; same logic with and without
native_test sound "$NATIVE_RELEASE" "$HERE/linuxnativ/sound_test.sh" "$NATIVE_RELEASE" "$WORK/native-sound"
if [ "$FULL" = 1 ]; then
	native_test menu-generals "$NATIVE_RELEASE" "$HERE/wine/menuetest.sh" --generals
	GZH_NATIVE_DEBUG="$NATIVE_DEBUG" native_test replay-generals "$NATIVE_RELEASE" "$HERE/wine/replaytest.sh" --generals
	native_test save-load-generals "$NATIVE_RELEASE" "$HERE/wine/speichern_laden.sh" --generals "$WORK/native-save-load-generals"
	native_test user-map-leaks "$NATIVE_DEBUG" "$HERE/wine/lecks_benutzerkarte.sh" "$WORK/native-leaks"
fi

# ------------------------------------------------------------------------------------------------
step "SDL window package: native build, tests with ASan/UBSan (drivers dummy, offscreen, X11 under Xvfb)"
# Window, input, clipboard, message boxes and Vulkan surface of the Linux build without renderer and game data.
# Release build and ctest of the same test run in the CMake step above.
SDL_PREFIX="${GZH_SDL3_PREFIX:-/opt/sdl3-3.4.22}"
SDL_SRC="$ROOT/Code/Platform/SdlDevice"
if [ ! -f "$SDL_PREFIX/include/SDL3/SDL.h" ]; then
	bad "SDL3 missing in $SDL_PREFIX (tools/linux_einrichten.sh builds it)"
elif ! GZH_SDL3_PREFIX="$SDL_PREFIX" "$HERE/linuxnativ/build_core.sh" --out "$WORK/linuxnativ-sdl" sdldevice app softwareaudio media \
      > "$WORK/linuxnativ-sdl.out" 2>&1; then
	bad "native build of the window package and the Linux entry -- $WORK/linuxnativ-sdl.out"
	grep -E 'FAIL|failed|result:' "$WORK/linuxnativ-sdl.out" | head -8
elif ! clang++ -std=c++20 -O1 -g -pthread -mavx2 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined \
      -fno-omit-frame-pointer -I "$ROOT/Code/Platform" -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" \
      -I "$ROOT/Code/Core" -I "$ROOT/Code/Core/WWLib" -I "$ROOT/Code/Core/WWDebug" -I "$ROOT/Code/Core/WWMath" \
      -I "$ROOT/Code/Renderer" -I "$SDL_PREFIX/include" -o "$WORK/sdldevicetests" \
      "$ROOT/Code/Tests/SdlDeviceTests/SdlDeviceTests.cpp" "$SDL_SRC"/Common/{SdlAppWindow,SdlProgram,SdlSystem,SdlWindow}.cpp \
      "$SDL_SRC"/GameClient/{SdlCursorFile,SdlEvents,SdlKeyQueue,SdlMouseQueue,SdlTextSession,SdlWindowCalls}.cpp \
      -L "$SDL_PREFIX/lib" -lSDL3 -Wl,-rpath,"$SDL_PREFIX/lib" -ldl > "$WORK/sdldevicetests.log" 2>&1; then
	bad "SdlDeviceTests do not compile -- $WORK/sdldevicetests.log"
else
	for driver in dummy offscreen x11; do
		runner=()
		[ "$driver" = x11 ] && runner=(xvfb-run -a)
		if (cd "$WORK" && timeout 120 "${runner[@]}" ./sdldevicetests --driver "$driver") > "$WORK/sdldevicetests_$driver.out" 2>&1; then
			ok "$(tail -1 "$WORK/sdldevicetests_$driver.out")"
		else
			bad "SdlDeviceTests on $driver -- $WORK/sdldevicetests_$driver.out"
			grep -m5 -E "FAIL|ERROR: |runtime error|checks" "$WORK/sdldevicetests_$driver.out"
		fi
	done
fi

# ------------------------------------------------------------------------------------------------
step "Network packets: round trip, differential test against the reference, fuzzing (Wine)"
# Round trip against tools/fuzz/netpacket/golden.txt (wire format unchanged), random sequences
# write and read against the reference state of the serialization (REF_COMMIT in run.sh) and fuzzing
# of NetPacket; every input ends before a locked page.
# Fast 50,000 inputs and 2,000 sequences, --full 500,000 and 20,000.
NET_ITER=50000
NET_DIFF=2000
[ "$FULL" = 1 ] && NET_ITER=500000 && NET_DIFF=20000
if NETPACKET_DIFF="$NET_DIFF" LINUXTESTS_DIR="$WORK/linuxtests" "$HERE/fuzz/netpacket/run.sh" "$NET_ITER" > "$WORK/netpacket.out" 2>&1 \
	&& grep -q "^fuzz: .* no fault" "$WORK/netpacket.out" && grep -q "^diff: .* 0 differences" "$WORK/netpacket.out" \
	&& grep -q "^leaks: .* 0 leaking" "$WORK/netpacket.out" && grep -q "^fuzz leaks: 0 " "$WORK/netpacket.out"; then
	ok "$(grep '^round trip' "$WORK/netpacket.out"); $(grep '^leaks' "$WORK/netpacket.out"); $(grep '^diff' "$WORK/netpacket.out" | sed -E 's/ \(seed [0-9]+\)//'); $(grep '^fuzz' "$WORK/netpacket.out" | paste -sd ';')"
else
	bad "Netzpakete -- $WORK/netpacket.out"
	grep -E '^\[FAIL\]|page fault|failed|not compilable|Unhandled' "$WORK/netpacket.out" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Network packets, native Linux build: round trip against the same golden.txt and fuzzing (clang with ASan/UBSan)"
if LINUXTESTS_DIR="$WORK/linuxtests" "$HERE/fuzz/netpacket/run.sh" --native "$NET_ITER" > "$WORK/netpacket-native.out" 2>&1 \
	&& grep -q "^fuzz: .* no fault" "$WORK/netpacket-native.out" \
	&& grep -q "^leaks: .* 0 leaking" "$WORK/netpacket-native.out" && grep -q "^fuzz leaks: 0 " "$WORK/netpacket-native.out"; then
	ok "$(grep '^round trip' "$WORK/netpacket-native.out"); $(grep '^leaks' "$WORK/netpacket-native.out"); $(grep '^fuzz' "$WORK/netpacket-native.out" | paste -sd ';')"
else
	bad "native network packets -- $WORK/netpacket-native.out"
	grep -E '^\[FAIL\]|runtime error|ERROR: AddressSanitizer|failed|not compile' "$WORK/netpacket-native.out" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Texts in the code English, no markers"
# Strings with German words or identifiers (R-nn, E-n.n, TODO nn) fail; fixed
# keys that tools evaluate are in tools/refactor/texte_schluessel.txt.
if python3 "$HERE/refactor/texte_im_code.py" > "$WORK/texte.txt" 2>&1; then
	ok "$(tail -1 "$WORK/texte.txt")"
else
	bad "new German texts or markers in strings -- $WORK/texte.txt"
	head -10 "$WORK/texte.txt"
fi

# ------------------------------------------------------------------------------------------------
step "No references to to-do, finding or plan numbers in the published files"
if python3 "$HERE/refactor/nummern_im_text.py" > "$WORK/nummern.txt" 2>&1; then
	ok "$(tail -1 "$WORK/nummern.txt")"
else
	bad "References to numbers -- $WORK/nummern.txt"
	head -10 "$WORK/nummern.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Published tools, tests and data in English"
if python3 "$HERE/refactor/englisch_im_werkzeug.py" > "$WORK/englisch.txt" 2>&1; then
	ok "$(tail -1 "$WORK/englisch.txt")"
else
	bad "German text in published files -- $WORK/englisch.txt"
	head -10 "$WORK/englisch.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Debug output after a condition in braces (MSVC C4390 in the release build)"
# In the release build WWDEBUG_SAY/DEBUG_LOG are empty: "if (x) WWDEBUG_SAY((...));" becomes an empty statement, MSVC
# reports C4390 and aborts with /WX; clang does not report that for macros. StateMachine.cpp: the places are in
# a block that only debug builds compile.
leer=$(grep -rnE '^\s*(\}\s*)?(if|else if|for|while)\s*\(.*\)\s*(WWDEBUG_SAY|WWDEBUG_WARNING|DEBUG_LOG)\(\(|^\s*(\}\s*)?else\s+(WWDEBUG_SAY|WWDEBUG_WARNING|DEBUG_LOG)\(\(' \
	"$ROOT/Code" --include=*.cpp --include=*.h | grep -v '/StateMachine\.cpp:' || true)
if [ -z "$leer" ]; then
	ok "no debug output without braces after if/else/for/while"
else
	bad "debug output without braces after a condition (C4390 in the release build)"
	echo "$leer" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Replay command tool reads the reference replays"
# tools/fuzz/replaycmd: read the format and write it back unchanged; the command numbers from MessageStream.h.
# grep without -q: it reads the whole list, otherwise replaycmd.py aborts under pipefail with
# BrokenPipeError depending on timing (flaky under load).
if python3 "$HERE/fuzz/replaycmd/replaycmd.py" selftest $(find "$ROOT/tests/replays" -name '*.rep' | sort) > "$WORK/replaycmd.txt" 2>&1 \
	&& python3 "$HERE/fuzz/replaycmd/replaycmd.py" types | grep '^1092 MSG_SET_REPLAY_CAMERA$' > /dev/null; then
	ok "$(grep -c '^OK' "$WORK/replaycmd.txt") replays read and written back equal"
else
	bad "Replay format or command numbers -- $WORK/replaycmd.txt"
	grep -v '^OK' "$WORK/replaycmd.txt" | head -5
fi

step "INI tables with a terminating entry"
# FieldParse tables and name lists of the list parsers end with nullptr; otherwise an
# unknown field or an unknown name in an INI file reads on past the array.
if python3 "$HERE/refactor/tabellenende.py" > "$WORK/tabellenende.txt" 2>&1; then
	ok "$(tail -1 "$WORK/tabellenende.txt")"
else
	bad "Table without terminating entry -- $WORK/tabellenende.txt"
	head -10 "$WORK/tabellenende.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Shader slot table: renderslots.h equal to slots.hlsli, no slots as numbers"
if python3 "$HERE/render/plaetze_pruefen.py" > "$WORK/plaetze.txt" 2>&1; then
	ok "$(tail -1 "$WORK/plaetze.txt")"
else
	bad "Platztabelle -- $WORK/plaetze.txt"
	head -10 "$WORK/plaetze.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Renderer layers: Common, D3D11 and Vulkan do not include each other, the rest of Code/ includes none of the layers"
if python3 "$HERE/refactor/renderer_schichten.py" > "$WORK/schichten.txt" 2>&1; then
	ok "$(tail -1 "$WORK/schichten.txt")"
else
	bad "Layers of the renderer -- $WORK/schichten.txt"
	grep VERSTOSS "$WORK/schichten.txt" | head -10
fi

# ------------------------------------------------------------------------------------------------
step "Project texts of the game (Data/Text): languages complete, identifiers used"
if python3 "$HERE/refactor/projekttexte.py" > "$WORK/projekttexte.txt" 2>&1; then
	ok "$(tail -1 "$WORK/projekttexte.txt")"
else
	bad "Projekttexte -- $WORK/projekttexte.txt"
	head -10 "$WORK/projekttexte.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Interface names: inventory matches the code"
# Names that the code expects of the game content as fixed values; a new hard-wired name should show up in the inventory.
if python3 "$HERE/inhalt/schnittstellen.py" --pruefen > "$WORK/schnittstellen.txt" 2>&1; then
	ok "$(tail -1 "$WORK/schnittstellen.txt")"
else
	bad "Inventory outdated -- $WORK/schnittstellen.txt"
	head -10 "$WORK/schnittstellen.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Rendezvous server: Linux build and self-test"
if "$HERE/rendezvous/build_linux.sh" "$WORK/gzh-rendezvous" > "$WORK/rendezvous.txt" 2>&1 \
	&& "$WORK/gzh-rendezvous" --selftest >> "$WORK/rendezvous.txt" 2>&1; then
	ok "$(tail -1 "$WORK/rendezvous.txt")"
else
	bad "Rendezvous server -- $WORK/rendezvous.txt"
	tail -5 "$WORK/rendezvous.txt"
fi

# ------------------------------------------------------------------------------------------------
step "File system: VfsDump against the old precedence rule"
if "$HERE/dateisystem/pruefen.sh" "$WORK/dateisystem" > "$WORK/dateisystem.txt" 2>&1; then
	ok "$(tail -1 "$WORK/dateisystem.txt")"
else
	bad "File system -- $WORK/dateisystem.txt"
	tail -8 "$WORK/dateisystem.txt"
fi

# ------------------------------------------------------------------------------------------------
step "The game logic calls its own math functions (LogicMath)"
if python3 "$HERE/determinism/mathcheck.py" --selftest > "$WORK/mathcheck.txt" 2>&1 &&
	python3 "$HERE/determinism/mathcheck.py" >> "$WORK/mathcheck.txt" 2>&1; then
	ok "$(tail -1 "$WORK/mathcheck.txt")"
else
	bad "Direct math calls in the logic libraries, or the check is broken -- $WORK/mathcheck.txt"
	tail -20 "$WORK/mathcheck.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Logic ID matches the reference replays (tests/replays)"
if python3 "$HERE/determinism/logikkennung.py" --pruefen > "$WORK/logikkennung.txt" 2>&1; then
	ok "$(tail -1 "$WORK/logikkennung.txt")"
else
	bad "$(tail -1 "$WORK/logikkennung.txt")"
fi

# ------------------------------------------------------------------------------------------------
step "Map editor, GUI editor and Babylon: every text has a German translation"
if python3 "$HERE/mapeditor/lang_check.py" > "$WORK/lang.txt" 2>&1; then
	ok "$(tr '\n' ' ' < "$WORK/lang.txt")"
else
	bad "Translations are missing in Code/Tools/<editor>/App/Resources/de.lang -- $WORK/lang.txt"
	head -10 "$WORK/lang.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Layers under Code/: Core, Renderer, GameEngine, Platform, above them App, Games, Tools, Tests"
# An include line only points into the same or a lower layer; the known deviations are listed with
# a reason in tools/schichten/ausnahmen.txt. A new deviation or a stale exception fails.
if python3 "$HERE/schichten/pruefen.py" > "$WORK/schichten.txt" 2>&1; then
	ok "$(tail -1 "$WORK/schichten.txt")"
else
	bad "Layering -- $WORK/schichten.txt"
	head -10 "$WORK/schichten.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Game folders contain only their three files"
# The code lives once under Code/; Code/Games/Generals and Code/Games/ZeroHour contain only
# parameters, GameEdition.cpp and the program icon; Generals/ and GeneralsMD/ do not exist in the
# top-level directory any more.
if python3 "$ROOT/tools/mdsync/treediff.py" --overlap > "$WORK/overlap.txt" 2>&1; then
	ok "$(tail -1 "$WORK/overlap.txt")"
else
	bad "Game folders -- $WORK/overlap.txt"
	head -5 "$WORK/overlap.txt"
fi

# ------------------------------------------------------------------------------------------------
step "Texture tier tool, self-test"
# Without EA data: BIG archives, DDS header, selection and fallback rules; with numpy and Pillow also
# enlarging, mip chain, 1-bit alpha, DXT encoding, color matching of the AI and mouse cursors (otherwise skipped).
# Plus the AI set from existing results (ki_satz.py) and the metrics old/new against SD
# (stufen_kennzahlen.py, needs numpy and Pillow).
if python3 "$ROOT/tools/assets/build_texture_tiers.py" --selftest > "$WORK/texture_tiers.txt" 2>&1 \
   && python3 "$ROOT/tools/assets/ki_satz.py" --selftest >> "$WORK/texture_tiers.txt" 2>&1 \
   && { ! python3 -c "import numpy, PIL" 2> /dev/null \
        || python3 "$ROOT/tools/assets/stufen_kennzahlen.py" --selftest >> "$WORK/texture_tiers.txt" 2>&1; }; then
	ok "$(grep -cE "^(Self-test: passed|Selbsttest: bestanden)" "$WORK/texture_tiers.txt") self-tests passed (tiers, AI set, metrics)"
else
	bad "Self-test -- $WORK/texture_tiers.txt"
	grep FAILED "$WORK/texture_tiers.txt" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Texture package tool, self-test"
# Without EA data: selection of the highest version, original sizes in the manifest, exclusions; with numpy and
# Pillow also completing the mip chain.
if python3 "$ROOT/tools/assets/build_texture_package.py" --selftest > "$WORK/texture_package.txt" 2>&1; then
	ok "$(tail -1 "$WORK/texture_package.txt")"
else
	bad "Self-test -- $WORK/texture_package.txt"
	grep FAILED "$WORK/texture_package.txt" | head -5
fi

# ------------------------------------------------------------------------------------------------
step "Device layer: GPU_ enumerations correspond to the D3D11 headers (tools/vulkan/gputypes_erzeugen.py)"
if python3 "$HERE/vulkan/gputypes_erzeugen.py" --pruefen > "$WORK/gputypes.txt" 2>&1; then
	ok "$(tail -1 "$WORK/gputypes.txt")"
else
	bad "gputypes -- $WORK/gputypes.txt"
	tail -3 "$WORK/gputypes.txt"
fi

step "Vulkan: shader variants to SPIR-V (DXC), modules under the validation layer"
step "Vulkan: shader variants to SPIR-V (DXC), modules under the validation layer"
# Every variant that the D3D11 backend builds, with DXC (Wine) to SPIR-V, spirv-val, binding ranges;
# then every module in Mesa lavapipe with VK_LAYER_KHRONOS_validation. About 20 seconds.
if "$HERE/vulkan/pruefen.sh" "$WORK/vulkan" > "$WORK/vulkan.txt" 2>&1; then
	ok "$(grep -E '^[0-9]+ variants' "$WORK/vulkan.txt" | head -1); $(grep -E 'Module auf' "$WORK/vulkan.txt" | tail -1); $(tail -1 "$WORK/vulkan.txt")"
else
	bad "Vulkan -- $WORK/vulkan.txt"
	grep -E 'ERROR|Error|missing|not found' "$WORK/vulkan.txt" | head -8
fi

# ------------------------------------------------------------------------------------------------
if [ "$FULL" = "1" ]; then
	step "Compile shaders (glslangValidator)"
	shader_fails=0
	# One shared data folder for both games (Data/), only shader model 4 (sm4/).
	for f in "$ROOT"/Data/Shaders/sm4/*.hlsl; do
		[ -e "$f" ] || continue
		case "$f" in *.vs.hlsl) stage=vert ;; *.ps.hlsl) stage=frag ;; *) continue ;; esac
		if ! (cd "$(dirname "$f")" && glslangValidator -D -V -e main -S "$stage" "$(basename "$f")" \
		      -o /dev/null > /dev/null 2>&1); then
			echo "   $f"
			shader_fails=$((shader_fails + 1))
		fi
	done
	[ "$shader_fails" = "0" ] && ok "all shaders compile" || bad "$shader_fails shaders do not compile"

	step "Syntax check (clang, --target=x86_64-w64-mingw32)"
	# One pass over Code/ (formerly one per tree, so the shared files
	# twice; the number is halved compared to the old state).
	export SYNTAXCHECK_DIR="$WORK/sc"
	"$ROOT/tools/syntaxcheck/setup.sh" > /dev/null 2>&1
	# File list as an array: paths with spaces stay whole (the code has none any more, but tools should handle them).
	# The SDL window package and the Linux program entry need SDL, which MinGW does not have.
	mapfile -t files < <(cd "$ROOT/Code" && find Core Renderer GameEngine Platform App -not -path 'Core/EngineCore/*' \
	        -not -path 'Platform/SdlDevice/*' -not -path 'Platform/SoftwareAudio/*' -not -path 'Tests/SoftwareAudioTests/*' \
	        -not -path 'App/Posix*' \
	        \( -name '*.cpp' -o -name '*.CPP' \) 2>/dev/null | LC_ALL=C sort)
	(cd "$ROOT" && "$ROOT/tools/syntaxcheck/checkall.sh" "${files[@]}") 2>&1 \
	    | grep -E '^FAIL|fertig' > "$WORK/syntax.txt"
	n=$(grep -c '^FAIL' "$WORK/syntax.txt")
	# Part of the code base fundamentally does not compile with clang/MinGW (old MSVC constructs,
	# older MinGW headers). These files are in tools/syntaxcheck/baseline.txt; only a file
	# that is not there makes the gate fail.
	baseline="$ROOT/tools/syntaxcheck/baseline.txt"
	sed -n 's/^FAIL //p' "$WORK/syntax.txt" | LC_ALL=C sort > "$WORK/syntax_fail.txt"
	grep -v '^#' "$baseline" | LC_ALL=C sort > "$WORK/syntax_base.txt"
	neu=$(LC_ALL=C comm -23 "$WORK/syntax_fail.txt" "$WORK/syntax_base.txt")
	behoben=$(LC_ALL=C comm -13 "$WORK/syntax_fail.txt" "$WORK/syntax_base.txt")
	if [ -n "$neu" ]; then
		bad "newly not compilable (single check: tools/syntaxcheck/check.sh <path>):"
		printf '%s\n' "$neu" | sed 's/^/          /'
	else
		ok "$n files that do not compile, all known (tools/syntaxcheck/baseline.txt)"
	fi
	if [ -n "$behoben" ]; then
		echo "   NOTE these pass now, remove them from baseline.txt:"
		printf '%s\n' "$behoben" | sed 's/^/          /'
	fi

	step "Fuzzer with the game logic loaded: map.ini, .map, replays, save games, LAN lobby, network game (MinGW, Wine)"
	# map.ini: all block parsers and module field parsers; .map: map list, sides, scripts, triggers
	# (tools/fuzz/engine/README.md)
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" ini 200000 1 > "$WORK/inifuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/inifuzz.txt")"
	else
		bad "INI-Fuzzer -- $WORK/inifuzz.txt"
		grep -v '^$' "$WORK/inifuzz.txt" | tail -12
	fi
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" map 50000 1 > "$WORK/mapfuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/mapfuzz.txt")"
	else
		bad "Karten-Fuzzer -- $WORK/mapfuzz.txt"
		grep -v '^$' "$WORK/mapfuzz.txt" | tail -12
	fi
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" replay 100000 1 > "$WORK/replayfuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/replayfuzz.txt")"
	else
		bad "Replay-Fuzzer -- $WORK/replayfuzz.txt"
		grep -v '^$' "$WORK/replayfuzz.txt" | tail -12
	fi
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" net 100000 1 > "$WORK/netfuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/netfuzz.txt")"
	else
		bad "Netzspiel-Fuzzer -- $WORK/netfuzz.txt"
		grep -v '^$' "$WORK/netfuzz.txt" | tail -12
	fi
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" lan 100000 1 > "$WORK/lanfuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/lanfuzz.txt")"
	else
		bad "LAN-Lobby-Fuzzer -- $WORK/lanfuzz.txt"
		grep -v '^$' "$WORK/lanfuzz.txt" | tail -12
	fi
	# several players of a network game in one process over the loopback interface
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" lockstep 1 1 > "$WORK/lockstep.txt" 2>&1; then
		ok "Lockstep: $(grep -c '  ok:' "$WORK/lockstep.txt") checks passed"
	else
		bad "Lockstep-Test -- $WORK/lockstep.txt"
		grep -E 'FAILED|differs|Harness:' "$WORK/lockstep.txt" | head -12
	fi
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" save 100000 1 > "$WORK/savefuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/savefuzz.txt")"
	else
		bad "Spielstand-Fuzzer -- $WORK/savefuzz.txt"
		grep -v '^$' "$WORK/savefuzz.txt" | tail -12
	fi
	# W3D models and DDS textures (WW3D2), seeds from its own specification (w3dseeds.py)
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" w3d 20000 1 > "$WORK/w3dfuzz.txt" 2>&1; then
		ok "$(grep '^[0-9]* inputs' "$WORK/w3dfuzz.txt")"
	else
		bad "W3D-Fuzzer -- $WORK/w3dfuzz.txt"
		grep -v '^$' "$WORK/w3dfuzz.txt" | tail -12
	fi
	# Transport over real UDP sockets under Wine: delivery, network emulator
	if ENGINEFUZZ_DIR="$WORK/enginefuzz" "$ROOT/tools/fuzz/engine/run.sh" udp 1 1 > "$WORK/udptest.txt" 2>&1; then
		ok "$(grep '^UdpTest:' "$WORK/udptest.txt")"
	else
		bad "UdpTest -- $WORK/udptest.txt"
		grep -E 'FAILED|UdpTest' "$WORK/udptest.txt" | tail -12
	fi

	step "MapEditorTests als Windows-Programm (MinGW, Wine)"
	if "$HERE/mapeditor/linux_build.sh" --mingw "$WORK/mapeditor-mingw" > "$WORK/mapeditor-mingw.log" 2>&1 \
	   && (cd "$WORK/mapeditor-mingw" && WINEPREFIX="$WORK/mapeditor-mingw/wineprefix" WINEDEBUG=-all \
	       env -u TMPDIR "$(command -v wine64 || echo /usr/lib/wine/wine64)" MapEditorTests.exe > run.txt 2>&1); then
		ok "$(tail -1 "$WORK/mapeditor-mingw/run.txt")"
	else
		bad "MinGW -- $WORK/mapeditor-mingw.log, $WORK/mapeditor-mingw/run.txt"
	fi

	step "GuiEditorTests als Windows-Programm (MinGW, Wine)"
	if "$HERE/guieditor/linux_build.sh" --mingw "$WORK/guieditor-mingw" > "$WORK/guieditor-mingw.log" 2>&1 \
	   && (cd "$WORK/guieditor-mingw" && WINEPREFIX="$WORK/guieditor-mingw/wineprefix" WINEDEBUG=-all \
	       env -u TMPDIR "$(command -v wine64 || echo /usr/lib/wine/wine64)" GuiEditorTests.exe wnd > run.txt 2>&1); then
		ok "$(tail -1 "$WORK/guieditor-mingw/run.txt")"
	else
		bad "MinGW -- $WORK/guieditor-mingw.log, $WORK/guieditor-mingw/run.txt"
	fi

	step "BabylonTests als Windows-Programm (MinGW, Wine)"
	if "$HERE/babylon/linux_build.sh" --mingw "$WORK/babylon-mingw" > "$WORK/babylon-mingw.log" 2>&1 \
	   && (cd "$WORK/babylon-mingw" && WINEPREFIX="$WORK/babylon-mingw/wineprefix" WINEDEBUG=-all \
	       env -u TMPDIR "$(command -v wine64 || echo /usr/lib/wine/wine64)" BabylonTests.exe > run.txt 2>&1); then
		ok "$(tail -1 "$WORK/babylon-mingw/run.txt")"
	else
		bad "MinGW -- $WORK/babylon-mingw.log, $WORK/babylon-mingw/run.txt"
	fi

	step "Babylon with real spreadsheet programs (LibreOffice, Gnumeric; Apache OpenOffice, if fetched)"
	# tools/babylon/office_test.sh: export, office fills and saves, read back in. Apache OpenOffice
	# is fetched once into $WORK/openoffice by tools/babylon/openoffice_holen.sh.
	if command -v soffice > /dev/null && python3 -c "import uno" 2> /dev/null; then
		bb_aoo=()
		[ -x "$WORK/openoffice/opt/openoffice4/program/soffice" ] && bb_aoo=(--openoffice "$WORK/openoffice/opt/openoffice4/program")
		if "$HERE/babylon/office_test.sh" "${bb_aoo[@]}" "$WORK/babylon-office" > "$WORK/babylon-office.txt" 2>&1; then
			ok "$(tail -1 "$WORK/babylon-office.txt")"
		else
			bad "$WORK/babylon-office.txt"
			grep -m8 FAIL "$WORK/babylon-office.txt"
		fi
	else
		echo "   NOTE did not run: LibreOffice with python3-uno is missing"
	fi

	step "Fuzzing der Dateileser (libFuzzer, ASan, UBSan; 60 s je Ziel)"
	# Compression, W3D chunks, WAV, .big directory, string tables, TGA, maps (map model of the new editor); findings end up under $WORK/fuzz/funde (tools/fuzz/linux/run.sh).
	if FUZZ_DIR="$WORK/fuzz" "$ROOT/tools/fuzz/linux/run.sh" 60 > "$WORK/fuzz.txt" 2>&1; then
		ok "$(grep -c '^   OK' "$WORK/fuzz.txt") targets without finding"
	else
		bad "Fuzzing -- $WORK/fuzz.txt"
		grep -E "runtime error|ERROR" "$WORK/fuzz.txt" | head -6
	fi

	step "Bug hunt with clang warnings (memory, parenthesising, return)"
	# Selected warnings that are almost always real errors (tools/syntaxcheck/befunde.sh); known,
	# classified findings are in befunde_baseline.txt.
	"$ROOT/tools/syntaxcheck/befunde.sh" "$WORK/befunde.txt"
	grep -v '^#' "$ROOT/tools/syntaxcheck/befunde_baseline.txt" | LC_ALL=C sort > "$WORK/befunde_base.txt"
	neu=$(LC_ALL=C comm -23 "$WORK/befunde.txt" "$WORK/befunde_base.txt")
	if [ -n "$neu" ]; then
		bad "new clang findings (single check: SYNTAXCHECK_WARNINGS=\"\$(cat tools/syntaxcheck/befunde_warnungen.txt)\" tools/syntaxcheck/check.sh <path>):"
		printf '%s\n' "$neu" | sed 's/^/          /'
	else
		ok "$(wc -l < "$WORK/befunde.txt") findings, all known (tools/syntaxcheck/befunde_baseline.txt)"
	fi
fi

# ------------------------------------------------------------------------------------------------
WINE_DIR="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine-$TREE_ID}"
if [ "$FULL" = "1" ]; then
	step "Menu run: game under Wine, test script through the main menu, LAN and skirmish menus"
	# Test scripts and -noRealInput ignore the real mouse; the main menu must still appear
	# (tools/wine/menuetest.sh, unter Windows tools/abnahme/menu_test.py). The build is incremental.
	if ! CNC_WINE_DIR="$WINE_DIR" timeout 3600 "$ROOT/tools/wine/build_game.sh" > "$WORK/spiel-bau.txt" 2>&1; then
		bad "Bau -- $WORK/spiel-bau.txt"
		tail -12 "$WORK/spiel-bau.txt"
	else
		SPIEL_GEBAUT=1
		if CNC_WINE_DIR="$WINE_DIR" "$ROOT/tools/wine/menuetest.sh" > "$WORK/menuetest.txt" 2>&1; then
			ok "$(tail -1 "$WORK/menuetest.txt")"
		else
			bad "$WORK/menuetest.txt"
			cat "$WORK/menuetest.txt"
		fi
	fi
	if [ "${SPIEL_GEBAUT:-0}" = 1 ]; then
		step "Save and load: after loading the game computes as without saving (CRC per frame)"
		# tools/wine/speichern_laden.sh: skirmish of two computer players, once straight through, once saved and loaded at frame 608;
		# saved and loaded; on a deviation the first differing objects are in the result.
		if CNC_WINE_DIR="$WINE_DIR" "$ROOT/tools/wine/speichern_laden.sh" "$WORK/speichern_laden" > "$WORK/speichern_laden.txt" 2>&1; then
			ok "$(tail -1 "$WORK/speichern_laden.txt")"
		else
			bad "$WORK/speichern_laden.txt"
			head -40 "$WORK/speichern_laden.txt"
		fi
		# The new AI keeps more state (focus enemy, posting pass, idle clock); a late save covers it.
		if CNC_WINE_DIR="$WINE_DIR" "$ROOT/tools/wine/speichern_laden.sh" --ki N1,N2 "$WORK/speichern_laden_ki" 3008 600 > "$WORK/speichern_laden_ki.txt" 2>&1; then
			ok "$(tail -1 "$WORK/speichern_laden_ki.txt")"
		else
			bad "$WORK/speichern_laden_ki.txt"
			head -40 "$WORK/speichern_laden_ki.txt"
		fi
		step "Exercise scene: one fight (tools/ki/ki_szene.py) of the new AI against the classic AI under Wine"
		# One game of the scene gefecht_frei on the test map; fails without a number in the log or on an error line.
		if CNC_WINE_DIR="$WINE_DIR" python3 "$ROOT/tools/ki/ki_szene.py" run gefecht_frei --ki N1,K2 --out "$WORK/szene" > "$WORK/szene.txt" 2>&1; then
			ok "$(tail -1 "$WORK/szene.txt")"
		else
			bad "$WORK/szene.txt"
			tail -10 "$WORK/szene.txt"
		fi
	fi
	step "Vulkan-only version: build without Direct3D 11 (GZH_RENDER_D3D11=0) and start under Wine"
	# Own output folder next to that of the standard build; linked without d3d11, dxgi and d3dcompiler. Without Vulkan under Wine no
	# layer starts and the smoke test fails.
	VK_WINE_DIR="${WINE_DIR}-nur-vulkan"
	if ! CNC_WINE_DIR="$VK_WINE_DIR" timeout 3600 "$ROOT/tools/wine/build_game.sh" --nur-vulkan > "$WORK/vulkan-bau.txt" 2>&1; then
		bad "Bau -- $WORK/vulkan-bau.txt"
		tail -12 "$WORK/vulkan-bau.txt"
	elif CNC_WINE_DIR="$VK_WINE_DIR" "$ROOT/tools/wine/smoketest.sh" --frames 60 > "$WORK/vulkan-start.txt" 2>&1; then
		ok "$(tail -1 "$WORK/vulkan-start.txt")"
	else
		bad "$WORK/vulkan-start.txt"
		tail -20 "$WORK/vulkan-start.txt"
	fi
fi

if [ "$EDITOR" = "1" ] || { [ "$FULL" = "1" ] && [ -f "$WINE_DIR/qt/win/bin/Qt6Widgets.dll" ] && [ -f "$WINE_DIR/libengine.a" ]; }; then
	step "Map editor: build and self-test under Wine (engine, 3D view, image content)"
	# Only builds what has changed (make with -MMD), then checks the FAIL lines, crashes and
	# the return value of the self-test (tools/wine/README.md).
	if ! "$ROOT/tools/wine/build_mapeditor.sh" "$WINE_DIR" > "$WORK/mapeditor-bau.txt" 2>&1; then
		bad "Bau -- $WORK/mapeditor-bau.txt"
		tail -12 "$WORK/mapeditor-bau.txt"
	elif CNC_WINE_DIR="$WINE_DIR" "$ROOT/tools/wine/run_mapeditor.sh" > "$WORK/mapeditor-lauf.txt" 2>&1; then
		ok "$(tail -1 "$WORK/mapeditor-lauf.txt")"
	else
		bad "Self-test -- $WORK/mapeditor-lauf.txt"
		tail -12 "$WORK/mapeditor-lauf.txt"
	fi
	if [ -f "$WINE_DIR/mapeditor/GuiEditor.exe" ]; then
		step "GUI editor: self-test under Wine (the game's window system, layouts from the test data)"
		if CNC_WINE_DIR="$WINE_DIR" "$ROOT/tools/wine/run_guieditor.sh" > "$WORK/guieditor-lauf.txt" 2>&1; then
			ok "$(tail -1 "$WORK/guieditor-lauf.txt")"
		else
			bad "Self-test -- $WORK/guieditor-lauf.txt"
			tail -12 "$WORK/guieditor-lauf.txt"
		fi
	fi
elif [ "$FULL" = "1" ]; then
	step "Map editor: self-test under Wine"
	echo "   NOTE did not run: Qt or engine missing in $WINE_DIR. Run tools/gate.sh --editor"
	echo "           (or tools/wine/build_mapeditor.sh) once, then the step runs with --full."
fi

# ------------------------------------------------------------------------------------------------
printf '\n'
if [ "$fails" = "0" ]; then
	echo "Gate passed. Windows build, ctest, replay CRC and image comparison are still pending."
	exit 0
fi
echo "Gate NOT passed: $fails step(s) failed."
exit 1
