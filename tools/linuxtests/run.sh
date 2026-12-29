#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Run the UnitTests on Linux.
#
# Builds Code/Tests/UnitTests with the MinGW cross compiler against the real
# Windows headers and runs the resulting .exe under Wine. So the tests of the
# aligned libraries (WWMath, WWLib, Compression) can be followed without a Windows machine too --
# unlike tools/syntaxcheck, here things are really linked and executed.
#
# Usage:  tools/linuxtests/run.sh   (since phase 8 step 6/7 without a tree argument: one test, one Code/)
# Prerequisites: g++-mingw-w64-x86-64, libz-mingw-w64-dev, wine64, clang (for the mirror)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${LINUXTESTS_DIR:-${TMPDIR:-/tmp}/cnc-linuxtests}"
CXX=x86_64-w64-mingw32-g++

command -v $CXX >/dev/null || { echo "$CXX missing (apt-get install g++-mingw-w64-x86-64)"; exit 2; }
command -v wine64 >/dev/null || [ -x /usr/lib/wine/wine64 ] || { echo "wine64 missing (apt-get install wine64)"; exit 2; }
[ -f /usr/x86_64-w64-mingw32/include/zlib.h ] || { echo "zlib for MinGW missing (apt-get install libz-mingw-w64-dev)"; exit 2; }
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)

# Fresh object folder: an object left from an earlier run would hide a source that no longer compiles.
rm -rf "$OUT/obj"
mkdir -p "$OUT/obj"

# 1. Mirror with the case aliases (the same tool as the syntax check).
# Since phase 8 step 7 all code is under Code/; the mirror now comes only from there.
export SYNTAXCHECK_DIR="$OUT/mirror"
export SYNTAXCHECK_SHARED="$ROOT/Code"
"$ROOT/tools/syntaxcheck/setup.sh" >/dev/null || exit 1
T="$OUT/mirror/tree"

# 2. System headers that the source spells differently from how MinGW stores them (EXCPT.H, TCHAR.H)
python3 "$HERE/sysalias.py" "$ROOT/Code" "$OUT/sysalias" || exit 1

INC="-I $HERE/shim -I $OUT/sysalias -I $OUT/mirror/shim -I $OUT/mirror/shim2/anchor/a/b/c
     -I $T/GameEngine -I $T/Core/EngineCore -I $T/Platform
     -I $T/Core -I $T/Renderer -I $T/Core/WWLib
     -I $T/Core/WWMath -I $T/Core/WWDebug
     -I $T/Core/WWSaveLoad -I $T/Core -I $T/Core/Compression"
# -include bits/stdc++.h: Lib/BaseType.h defines min/max as a macro; the STL must be there beforehand.
# -D_cdecl: MSVC knows the spelling without a double underscore, MinGW does not.
# WWDownload (EA FTP patch download) is removed.
FLAGS="-std=c++20 -w -DWIN32 -D_WINDOWS -DNOMINMAX -D_WIN32_WINNT=0x0A00 -D_cdecl=__cdecl -include bits/stdc++.h"

# 3. Compile the libraries. The source lists come from the CMakeLists, so that no
#    second truth arises here. What MinGW does not compile (old MSVC constructs) stays
#    out and is named at the end; if any of it is missing when linking, it shows up there.
python3 "$HERE/sources.py" "$T" > "$OUT/sources.txt" || exit 1
: > "$OUT/skipped.txt"
n_ok=0
for f in $(cat "$OUT/sources.txt"); do
	o="$OUT/obj/$(echo "$f" | md5sum | cut -c1-12)-$(basename "$f" | tr '[:upper:]' '[:lower:]').o"
	if $CXX $FLAGS $INC -c "$f" -o "$o" 2>/dev/null; then
		n_ok=$((n_ok + 1))
	else
		rm -f "$o"
		echo "$f" >> "$OUT/skipped.txt"
	fi
done
rm -f "$OUT/libengine.a"
x86_64-w64-mingw32-ar rcs "$OUT/libengine.a" "$OUT"/obj/*.o || exit 1
echo "Libraries: $n_ok compiled, $(wc -l < "$OUT/skipped.txt") left out (MSVC constructs foreign to MinGW)"
# Only this one is known not to compile; anything else is a real error in the libraries.
unexpected=$(grep -v '/wwtracy\.cpp$' "$OUT/skipped.txt")
[ -z "$unexpected" ] || { echo "Libraries: does not compile:"; echo "$unexpected"; exit 1; }

# 4. The test target itself -- sources as in Code/Tests/UnitTests/CMakeLists.txt
# The test sources lie only once in the repo (one test, two trees); since phase 7 part 5 of the
# alignment under Code/Tests/UnitTests, included from both trees with the same list.
TESTSRC="$ROOT/Code/Tests/UnitTests/UnitTests.cpp
         $ROOT/Code/Tests/UnitTests/UnitTestStubs.cpp
         $T/GameEngine/Common/Bezier/BezierSegment.cpp
         $T/GameEngine/Common/Bezier/BezFwdIterator.cpp
         $T/GameEngine/Common/System/AsciiString.cpp
         $T/GameEngine/Common/Replay/crc.cpp
         $T/Platform/XAudio2Device/WavParser.cpp
         $HERE/poolstubs.cpp"
# -static: otherwise the .exe looks for libstdc++-6.dll/libgcc_s_seh-1.dll/libwinpthread-1.dll and
# Wine aborts with 53 before a test runs.
$CXX $FLAGS $INC -o "$OUT/UnitTests.exe" $TESTSRC "$OUT/libengine.a" -lz -lwinmm \
	-static -static-libgcc -static-libstdc++ || {
	echo "Linking failed -- see $OUT/skipped.txt"; exit 1; }

# 4b. RenderUnitTests: format, state and FVF conversion of the render backend (no device, no WW3D2),
#     terrain tiles from TGA and DDS. DDS and BC1/BC7 need DirectXTex for MinGW; that is built by
#     tools/wine/build_game.sh --nur-deps once into the Wine work folder (CNC_WINE_DIR, otherwise under $OUT).
WINE_DIR="${CNC_WINE_DIR:-$OUT/wine}"
"$ROOT/tools/wine/build_game.sh" --nur-deps "$WINE_DIR" > "$OUT/deps.txt" 2>&1 || {
	cat "$OUT/deps.txt"; echo "RenderUnitTests: DirectXTex for MinGW missing"; exit 1; }
$CXX $FLAGS $INC -I $T/Renderer/WW3D2 -I $T/Renderer/WW3D2/Animation -I $T/Renderer/WW3D2/Buffers -I $T/Renderer/WW3D2/Effects -I $T/Renderer/WW3D2/Material -I $T/Renderer/WW3D2/Mesh -I $T/Renderer/WW3D2/Render2D -I $T/Renderer/WW3D2/Scene -I $T/Renderer/WW3D2/System -I "$ROOT/tools/wine/compat" -I "$WINE_DIR/compat" \
	-I "$WINE_DIR/deps/include" -o "$OUT/RenderUnitTests.exe" \
	"$ROOT/Code/Tests/RenderUnitTests/RenderUnitTests.cpp" "$ROOT/Code/Tests/RenderUnitTests/RenderUnitTestStubs.cpp" \
	$T/Renderer/WW3D2/Common/renderformat.cpp $T/Renderer/WW3D2/Common/renderstates.cpp \
	$T/Renderer/WW3D2/Common/renderfvf.cpp $T/Renderer/WW3D2/Common/rtclassify.cpp $T/Renderer/WW3D2/Common/cloudfield.cpp $T/Renderer/WW3D2/Common/snowfield.cpp $T/Renderer/WW3D2/Common/lightsources.cpp $T/Renderer/WW3D2/Common/skylight.cpp $T/Renderer/WW3D2/Common/smokerecord.cpp $T/Renderer/WW3D2/Vulkan/vulkanrequirements.cpp $T/Renderer/WW3D2/Vulkan/vulkanspirv.cpp \
	$T/Platform/W3DDevice/GameClient/Terrain/TerrainTileImage.cpp \
	"$OUT/libengine.a" "$WINE_DIR/deps/lib/libDirectXTex.a" -lz -lwinmm -lole32 -luuid \
	-static -static-libgcc -static-libstdc++ || {
	echo "RenderUnitTests: Linking failed"; exit 1; }

# 5. Ausfuehren
export WINEPREFIX="${WINEPREFIX:-$OUT/wineprefix}"
export WINEDEBUG=-all
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
rc=0
"$WINE" "$OUT/UnitTests.exe" || rc=1
"$WINE" "$OUT/RenderUnitTests.exe" || rc=1
exit $rc
