#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Fuzzer with loaded game logic: builds the whole GameEngine with MinGW (debug configuration,
# memory pool with bounds check) and runs a harness under Wine.
#
# Usage:  tools/fuzz/engine/run.sh <ini|map|replay|save|lan|net|w3d|udp|lockstep> [iterations] [seed]
#          tools/fuzz/engine/run.sh <ini|map|replay|save|lan|net|w3d|udp|lockstep> --run <file>   load one file with a debug log
#   ENGINEFUZZ_DIR=<dir>  work folder for object files and Wine prefix (default /tmp/cnc-enginefuzz)
#   HARNESS_VERBOSE=1     print the debug log and every assertion
#   HARNESS_SECONDS=<n>   end the fuzz loop after n seconds (night run, tools/fuzz/nachtlauf.sh)
#   ENGINEFUZZ_RUN=<dir>  work folder of the run (default <work folder>/run); separate folders allow parallel runs
#   ENGINEFUZZ_NOBUILD=1  do not build, take the existing exe (parallel runs after one build)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LT="$ROOT/tools/linuxtests"
OUT="${ENGINEFUZZ_DIR:-${TMPDIR:-/tmp}/cnc-enginefuzz}"
KIND="${1:-}"
case "$KIND" in
	ini) EXE=IniFuzz ;;
	map) EXE=MapFuzz ;;
	replay) EXE=ReplayFuzz ;;
	save) EXE=SaveFuzz ;;
	lan) EXE=LanFuzz ;;
	net) EXE=NetFuzz ;;
	w3d) EXE=W3DFuzz ;;
	udp) EXE=UdpTest ;;
	lockstep) EXE=LockstepTest ;;
	*) echo "Usage: $0 <ini|map|replay|save|lan|net|w3d|udp|lockstep> [iterations] [seed] | <ini|map|replay|save|lan|net|w3d|udp|lockstep> --run <file>"; exit 2 ;;
esac
ITER="${2:-20000}"
SEED="${3:-1}"
CXX=x86_64-w64-mingw32-g++
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)
command -v $CXX >/dev/null || { echo "$CXX missing"; exit 2; }
mkdir -p "$OUT"

T="$OUT/mirror/tree"
if [ "${ENGINEFUZZ_NOBUILD:-0}" != 1 ]; then
# mirror with the case aliases and system header aliases like tools/linuxtests
# setup.sh rebuilds the mirror; syncmirror.py takes over only what changed, so that make does not
# neu uebersetzt
export SYNTAXCHECK_DIR="$OUT/mirror-neu"
export SYNTAXCHECK_SHARED="$ROOT/Code"
"$ROOT/tools/syntaxcheck/setup.sh" >/dev/null || exit 1
mkdir -p "$OUT/mirror"
python3 "$HERE/syncmirror.py" "$OUT/mirror-neu" "$OUT/mirror" || exit 1
python3 "$LT/sysalias.py" "$ROOT/Code" "$OUT/sysalias" || exit 1

INC="-I $LT/shim -I $OUT/sysalias -I $OUT/mirror/shim -I $OUT/mirror/shim2/anchor/a/b/c
     -I $T/GameEngine -I $T/Core/EngineCore -I $T/Platform
     -I $T/Core -I $T/Renderer -I $T/Core/WWLib
     -I $T/Core/WWMath -I $T/Core/WWDebug
     -I $T/Core/WWSaveLoad -I $T/Core -I $T/Core/Compression"
# Definitions like the debug configuration of the root CMakeLists (_DEBUG: bounds check in the memory pool).
# -fsanitize=bounds in trap mode: index errors on fixed-size arrays abort.
# -fno-delete-null-pointer-checks: MemoryPoolObject::deleteInstance checks this for null;
# MSVC leaves the check in place, GCC would otherwise remove it.
# gzh_mingw_compat.h: what the MinGW headers do not know compared with the Windows SDK (as in the Wine build).
FLAGS="-std=c++20 -w -O1 -g1 -fpermissive -fms-extensions -finput-charset=cp1252
       -DWIN32 -D_WINDOWS -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
       -D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_DEPRECATE -DDISABLE_MEMORYPOOL_STACKTRACE -D_DEBUG
       -D_cdecl=__cdecl -include bits/stdc++.h -include $ROOT/tools/wine/compat/gzh_mingw_compat.h -fsanitize=bounds -fsanitize-undefined-trap-on-error -fno-delete-null-pointer-checks"

# The engine reports its coverage and its comparisons with constants to the harness (Harness.cpp,
# __sanitizer_cov_trace_pc and _cmp); the harness itself stays without.
ENGINE_FLAGS="$FLAGS -fsanitize-coverage=trace-pc,trace-cmp"
# W3D part (drawing modules and what they need): additionally WW3D2, Code/App and the Windows headers
# that the MSVC build gets through the precompiled headers
DEVFLAGS="-I $T/Renderer/WW3D2 -I $T/Renderer/WW3D2/Animation -I $T/Renderer/WW3D2/Buffers -I $T/Renderer/WW3D2/Effects -I $T/Renderer/WW3D2/Material -I $T/Renderer/WW3D2/Mesh -I $T/Renderer/WW3D2/Render2D -I $T/Renderer/WW3D2/Scene -I $T/Renderer/WW3D2/System -I $T/App -include windows.h -include mmsystem.h -D_USE_MATH_DEFINES"
# read terrain tiles as DDS (TerrainTileImage.cpp) with DirectXTex; built once for MinGW as in
# tools/linuxtests/run.sh (Wine work folder CNC_WINE_DIR, otherwise under $OUT)
WINE_DIR="${CNC_WINE_DIR:-$OUT/wine}"
"$ROOT/tools/wine/build_game.sh" --nur-deps "$WINE_DIR" > "$OUT/deps.txt" 2>&1 || {
	cat "$OUT/deps.txt"; echo "DirectXTex for MinGW missing"; exit 1; }
DXTEXFLAGS="-I $ROOT/tools/wine/compat -I $WINE_DIR/compat -I $WINE_DIR/deps/include"
# Vulkan headers, volk and VMA for the Vulkan files in WW3D2 (build_game.sh --nur-deps fetches them too)
DEVFLAGS="$DEVFLAGS -isystem $WINE_DIR/src/Vulkan-Headers/include -I $WINE_DIR/src/volk -isystem $WINE_DIR/src/VulkanMemoryAllocator/include"

# Sources: libraries (as tools/linuxtests) and the GameEngine (from its CMakeLists)
python3 "$LT/sources.py" "$T" > "$OUT/lib_sources.txt" || exit 1
python3 "$HERE/sources.py" "$T" engine > "$OUT/engine_sources.txt" || exit 1
python3 "$HERE/sources.py" "$T" device > "$OUT/device_sources.txt" || exit 1

# Makefile with dependencies (-MMD): after the first run only what has changed is
# recompiled. Paths with spaces do not occur in the lists.
MK="$OUT/Makefile"
# other switches: recompile everything
if [ "$(cat "$OUT/flags.txt" 2>/dev/null)" != "$(echo $ENGINE_FLAGS)" ]; then
	rm -rf "$OUT/obj"
	echo $ENGINE_FLAGS > "$OUT/flags.txt"
fi
# the objects of the current source lists: renamed or removed sources leave old objects
rm -f "$OUT/objects.txt"
{
	echo "CXX := $CXX"
	echo "FLAGS := $(echo $ENGINE_FLAGS)"
	echo "INC := $(echo $INC)"
	echo "DEVFLAGS := $(echo $DEVFLAGS)"
	echo "DXTEXFLAGS := $(echo $DXTEXFLAGS)"
	for kind in lib engine device; do
		extra=""
		[ "$kind" = device ] && extra=' $(DEVFLAGS)'
		objs=""
		while read -r f; do
			fextra="$extra"
			case "$f" in */TerrainTileImage.cpp) fextra="$extra \$(DXTEXFLAGS)" ;; esac
			o="$OUT/obj/$kind/$(echo "$f" | md5sum | cut -c1-12).o"
			objs="$objs $o"
			echo "$o" >> "$OUT/objects.txt"
			printf '%s: %s\n\t@mkdir -p $(@D)\n\t@$(CXX) $(FLAGS) $(INC)%s -MMD -MP -c "%s" -o $@ 2> $@.err || { echo "FAILED %s"; touch $@.skip; rm -f $@; }\n' "$o" "$f" "$fextra" "$f" "$f"
		done < "$OUT/${kind}_sources.txt"
		echo "${kind}_OBJS :=$objs"
	done
	echo 'all: $(lib_OBJS) $(engine_OBJS) $(device_OBJS)'
	echo '-include $(lib_OBJS:.o=.d) $(engine_OBJS:.o=.d) $(device_OBJS:.o=.d)'
} > "$MK"
make -s -k -f "$MK" -j"$(nproc)" all > "$OUT/build.log" 2>&1
grep '^FAILED' "$OUT/build.log" | sed 's|.*/tree/||' > "$OUT/skipped.txt"
echo "Compiled: $(while read -r o; do [ -f "$o" ] && echo "$o"; done < "$OUT/objects.txt" | wc -l) files, not compilable: $(wc -l < "$OUT/skipped.txt")"
rm -f "$OUT/libgameengine.a"
while read -r o; do [ -f "$o" ] && echo "$o"; done < "$OUT/objects.txt" | xargs x86_64-w64-mingw32-ar rcs "$OUT/libgameengine.a" || exit 1

# harness with placeholders; the file systems of the device layer too, the game is Zero Hour
D="$T/Platform/Win32Device/Common"
$CXX $FLAGS $INC $DEVFLAGS -o "$OUT/$EXE.exe" "$HERE/$EXE.cpp" "$HERE/Harness.cpp" "$HERE/stubs.cpp" \
	"$D/Win32LocalFileSystem.cpp" "$D/Win32LocalFile.cpp" "$D/Win32BIGFileSystem.cpp" \
	"$ROOT/Code/Games/ZeroHour/GameEdition.cpp" \
	-Wl,--start-group "$OUT/libgameengine.a" -Wl,--end-group "$WINE_DIR/deps/lib/libDirectXTex.a" \
	-lz -lwinmm -lws2_32 -lole32 -luuid -ldbghelp -lversion -lshlwapi -limm32 -lgdi32 \
	-ld3d11 -ldxgi -ld3dcompiler -ldxguid \
	-static -static-libgcc -static-libstdc++ 2> "$OUT/link.log" || {
	echo "Linking failed, missing symbols: $(grep -c 'undefined reference' "$OUT/link.log")"; exit 1; }
else
	[ -f "$OUT/$EXE.exe" ] || { echo "$OUT/$EXE.exe missing (ENGINEFUZZ_NOBUILD)"; exit 1; }
fi

export WINEPREFIX="${WINEPREFIX:-$OUT/wineprefix}"
export WINEDEBUG=-all
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
# A user map left behind by the map fuzzer (deliberately broken) would be found by every other harness in the
# map list and counted as an assertion (MapCache::addMap); remove it before every run.
rm -rf "$WINEPREFIX"/drive_c/users/*/Documents/"Command and Conquer Generals"*Data/Maps/fuzzmap
# The harness works with relative Windows paths: seeds to $OUT/run, start there
RUN="${ENGINEFUZZ_RUN:-$OUT/run}"
rm -rf "$RUN" && mkdir -p "$RUN" && cp -r "$HERE/seeds" "$RUN/seeds" || exit 1
# a file for reproduction lies outside $RUN: copy it in beforehand
if [ "$ITER" = "--run" ]; then
	cp "$SEED" "$RUN/repro$(printf '%s' "$SEED" | sed 's/.*\(\.[A-Za-z0-9]*\)$/\1/')" || exit 1
	SEED="repro$(printf '%s' "$SEED" | sed 's/.*\(\.[A-Za-z0-9]*\)$/\1/')"
fi
# one object per module with all fields (the harness keeps the fields that load cleanly)
python3 "$HERE/seedgen.py" "$ROOT/Code" "$RUN/seeds/gen" || exit 1
# Some stores load their file in init() themselves; empty is enough, the test data come from seeds/base
mkdir -p "$RUN/Data/INI" && touch "$RUN/Data/INI/ParticleSystem.ini" "$RUN/Data/INI/Animation2D.ini"
# replays: the reference replays from tests/replays, shortened to the head and first commands
mkdir -p "$RUN/seeds/replay"
for r in "$ROOT/tests/replays/x64/e0-alpine-assault-2ai-seed1.rep" "$ROOT/tests/replays/zh/x64/e0zh-green-pastures-2ai-seed1.rep"; do
	[ -f "$r" ] && head -c 16384 "$r" > "$RUN/seeds/replay/$(basename "$r")"
done
# W3D models and DDS textures from our own recipe
python3 "$HERE/w3dseeds.py" "$RUN/seeds/w3d" || exit 1
# small string table for TheGameText (map list); the language is English under Wine
mkdir -p "$RUN/Data/English" && cp "$ROOT/tools/fuzz/seeds/text/small.csf" "$RUN/Data/English/Generals.csf"
# project texts as in the game next to the exe
mkdir -p "$RUN/ProjectData" && cp -r "$ROOT/Data/Text" "$RUN/ProjectData/Text"
cd "$RUN" || exit 1
# With a time limit additionally a hard limit from outside: a Wine process that hangs on exit
# would otherwise hold up the night run (return value 124)
GRENZE=()
[ -n "${HARNESS_SECONDS:-}" ] && GRENZE=(timeout --kill-after=30 $((HARNESS_SECONDS + 600)))
if [ "$ITER" = "--run" ]; then
	"${GRENZE[@]}" "$WINE" "$OUT/$EXE.exe" --run seeds "$SEED" 2> "$RUN/stderr.txt"
else
	"${GRENZE[@]}" "$WINE" "$OUT/$EXE.exe" seeds "$ITER" "$SEED" 2> "$RUN/stderr.txt"
fi
RC=$?
[ $RC -eq 124 ] && echo "Abort from outside after $((HARNESS_SECONDS + 600)) s (process hangs)" >&2
grep -v '^Harness: stack' "$RUN/stderr.txt" >&2
# resolve the call chain of a crash into functions and lines
STACK=$(grep -m1 '^Harness: stack' "$RUN/stderr.txt" | sed 's/^Harness: stack//')
if [ -n "$STACK" ]; then
	echo "Call chain:" >&2
	x86_64-w64-mingw32-addr2line -e "$OUT/$EXE.exe" -f -C -i -p $STACK | sed "s|$T/||" | head -60 >&2
fi
exit $RC
