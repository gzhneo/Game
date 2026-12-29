#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Builds the game without Windows: GZHNeoZH.exe (Zero Hour), optionally GZHNeo.exe (Generals) too, with the
# MinGW cross compiler from the source. Without FFmpeg and XAudio2 (silent classes, GZH_NULL_MEDIA), with
# DirectXTex for MinGW. The results run under Wine (tools/wine/run_game.sh).
#
# Call:  tools/wine/build_game.sh [--debug] [--generals] [--nur-deps] [--nur-vulkan|--nur-d3d11] [output folder]
#   output folder  default ${TMPDIR:-/tmp}/cnc-wine (also CNC_WINE_DIR)
#   --debug     configuration like debug: -D_DEBUG (assertions, DebugLogFile, bounds checks in the memory pool),
#               -O1 -g1. Without it: -O2 -DNDEBUG -DIG_DEBUG_STACKTRACE like the release configuration.
#   --generals  additionally GZHNeo.exe (Generals) to <output folder>/game-generals
#   --nur-deps  only fetch and build DirectXMath, DirectX-Headers and DirectXTex
#   --nur-vulkan, --nur-d3d11  only one device layer of the renderer (like GZH_RENDER_D3D11=OFF and
#               GZH_RENDER_VULKAN=OFF): without the folder WW3D2/D3D11 or WW3D2/Vulkan and without their
#               libraries; use a separate output folder, the switches apply to all files
#   JOBS=<n>    parallel compilations (default: cores)
# Result:  <output folder>/game/GZHNeoZH.exe, with Shaders\ and ProjectData\ next to it.
#
# A second run without changes takes seconds: make with -MMD dependencies, mirror through syncmirror.py.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
LT="$ROOT/tools/linuxtests"

DEBUG=0
GENERALS=0
NURDEPS=0
SCHICHT=beide
OUT="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"
while [ $# -gt 0 ]; do
	case "$1" in
		--debug) DEBUG=1 ;;
		--generals) GENERALS=1 ;;
		--nur-deps) NURDEPS=1 ;;
		--nur-vulkan) SCHICHT=vulkan ;;
		--nur-d3d11) SCHICHT=d3d11 ;;
		-h|--help) sed -n 2,18p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		-*) echo "Unknown switch: $1"; exit 2 ;;
		*) OUT="$1" ;;
	esac
	shift
done
JOBS="${JOBS:-$(nproc)}"
mkdir -p "$OUT" || exit 1
OUT="$(cd "$OUT" && pwd)"
# Two builds in one folder would compile each other's sources (the mirror belongs to one checkout).
if command -v flock > /dev/null; then
	exec 9> "$OUT/build.lock"
	flock -n 9 || { echo "Another build uses $OUT (choose a second folder with CNC_WINE_DIR)."; exit 75; }
fi
# DirectXTex writes <wrl\client.h>; a file name with a backslash does not belong in the repo (invalid under Windows)
mkdir -p "$OUT/compat" && printf '#include <wrl/client.h>\n' > "$OUT/compat/wrl\\client.h"

CXX=x86_64-w64-mingw32-g++-posix
command -v $CXX >/dev/null || CXX=x86_64-w64-mingw32-g++
CC=${CXX/g++/gcc}
AR=x86_64-w64-mingw32-ar
WINDRES=x86_64-w64-mingw32-windres
for t in $CXX $CC $AR $WINDRES cmake git python3 make; do
	command -v "$t" >/dev/null || { echo "Tool missing: $t (see tools/linux_einrichten.sh)"; exit 2; }
done

# --- Dependencies: DirectXMath, DirectX-Headers, DirectXTex (pinned revisions) --------------------------
# MinGW ships neither the new version of DirectXMath nor the D3D12 headers that DirectXTex requires on the
# MinGW branch; all three come from Microsoft (MIT license) and are built with CMake.
DXMATH_TAG=apr2025
DXHEADERS_TAG=v1.619.5
DXTEX_TAG=oct2025
DEPS="$OUT/deps"
holen() { # <Name> <Repo> <Tag>
	[ -d "$OUT/src/$1/.git" ] || {
		mkdir -p "$OUT/src"
		git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "https://github.com/microsoft/$2.git" "$OUT/src/$1" || {
			echo "Cloning $2 ($3) failed"; return 1; }
	}
}
deps_bauen() {
	local stamp="$DEPS/.stand-$DXMATH_TAG-$DXHEADERS_TAG-$DXTEX_TAG"
	[ -f "$stamp" ] && [ -f "$DEPS/lib/libDirectXTex.a" ] && return 0
	holen DirectXMath DirectXMath "$DXMATH_TAG" || return 1
	holen DirectX-Headers DirectX-Headers "$DXHEADERS_TAG" || return 1
	holen DirectXTex DirectXTex "$DXTEX_TAG" || return 1
	cat > "$OUT/mingw-toolchain.cmake" <<E
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_RC_COMPILER $WINDRES)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
E
	local tc="-DCMAKE_TOOLCHAIN_FILE=$OUT/mingw-toolchain.cmake"
	{
		cmake -S "$OUT/src/DirectXMath" -B "$OUT/build/dxmath" $tc -DCMAKE_INSTALL_PREFIX="$DEPS" -DBUILD_TESTING=OFF &&
		cmake --install "$OUT/build/dxmath" &&
		cmake -S "$OUT/src/DirectX-Headers" -B "$OUT/build/dxheaders" $tc -DCMAKE_INSTALL_PREFIX="$DEPS" \
			-DDXHEADERS_BUILD_TEST=OFF -DDXHEADERS_BUILD_GOOGLE_TEST=OFF -DBUILD_SHARED_LIBS=OFF &&
		cmake --build "$OUT/build/dxheaders" -j"$JOBS" && cmake --install "$OUT/build/dxheaders" &&
		# library only: without tools, samples, Direct3D 11/12 runtime part and OpenMP
		cmake -S "$OUT/src/DirectXTex" -B "$OUT/build/dxtex" $tc -DCMAKE_PREFIX_PATH="$DEPS" -DCMAKE_INSTALL_PREFIX="$DEPS" \
			-DCMAKE_BUILD_TYPE=Release -DBUILD_TOOLS=OFF -DBUILD_SAMPLE=OFF -DBUILD_DX11=OFF -DBUILD_DX12=OFF \
			-DBC_USE_OPENMP=OFF -DCMAKE_CXX_FLAGS="-I$HERE/compat -I$OUT/compat" &&
		cmake --build "$OUT/build/dxtex" -j"$JOBS" && cmake --install "$OUT/build/dxtex"
	} > "$OUT/deps.log" 2>&1 || { echo "Building the dependencies failed, see $OUT/deps.log"; return 1; }
	touch "$stamp"
}
deps_bauen || exit 1
# Vulkan headers and volk: headers only, volk loads vulkan-1.dll at run time (under Wine winevulkan)
"$ROOT/tools/vulkan/header_holen.sh" "$OUT/src" || exit 1
echo "Dependencies ready: $DEPS"
[ "$NURDEPS" = 1 ] && exit 0

# --- mirror with the upper/lower case aliases (like tools/fuzz/engine/run.sh) ------------------------
export SYNTAXCHECK_DIR="$OUT/mirror-neu"
export SYNTAXCHECK_SHARED="$ROOT/Code"
"$ROOT/tools/syntaxcheck/setup.sh" >/dev/null || { echo "Building the mirror failed"; exit 1; }
mkdir -p "$OUT/mirror"
python3 "$ROOT/tools/fuzz/engine/syncmirror.py" "$OUT/mirror-neu" "$OUT/mirror" || exit 1
python3 "$LT/sysalias.py" "$ROOT/Code" "$OUT/sysalias" || exit 1
T="$OUT/mirror/tree"

INC="-I $HERE/compat -I $OUT/compat -I $LT/shim -I $OUT/sysalias -I $OUT/mirror/shim -I $OUT/mirror/shim2/anchor/a/b/c
     -I $T/GameEngine -I $T/Core/EngineCore -I $T/Platform
     -I $T/Core -I $T/Renderer -I $T/Core/WWLib
     -I $T/Core/WWMath -I $T/Core/WWDebug
     -I $T/Core/WWSaveLoad -I $T/Core -I $T/Core/Compression"
# Definitions like the root CMakeLists. -fno-delete-null-pointer-checks: MemoryPoolObject::deleteInstance checks
# this for null, GCC would otherwise remove the check. -fno-strict-aliasing and -fwrapv: the legacy code
# relies on MSVC behavior (pointer reinterpretation, overflow). -ffp-contract=off: no FMA contraction,
# like /fp:precise. No -mavx2: Wine hosts are not necessarily AVX2-capable.
BASIS="-std=c++20 -w -fpermissive -fms-extensions -finput-charset=cp1252 -fno-delete-null-pointer-checks
       -fno-strict-aliasing -fwrapv -ffp-contract=off
       -DWIN32 -D_WINDOWS -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
       -D_CRT_SECURE_NO_WARNINGS -D_CRT_NONSTDC_NO_DEPRECATE -DDISABLE_MEMORYPOOL_STACKTRACE
       -D_cdecl=__cdecl -include bits/stdc++.h -DGZH_NULL_MEDIA"
case "$SCHICHT" in
	vulkan) BASIS="$BASIS -DGZH_RENDER_D3D11=0 -DGZH_RENDER_VULKAN=1" ;;
	d3d11) BASIS="$BASIS -DGZH_RENDER_D3D11=1 -DGZH_RENDER_VULKAN=0" ;;
esac
if [ "$DEBUG" = 1 ]; then
	FLAGS="$BASIS -O1 -g1 -D_DEBUG"
	KONF=debug
else
	FLAGS="$BASIS -O2 -g1 -DNDEBUG -DIG_DEBUG_STACKTRACE"
	KONF=release
fi
# WW3D2, GameEngineDevice and Main: Windows headers up front (like ForceOrder.h in the MSVC build), DirectXTex, Vulkan headers,
# volk and VMA (one line: the value ends up in the makefile that way)
DEVFLAGS="-I $T/Renderer/WW3D2 -I $T/Renderer/WW3D2/Animation -I $T/Renderer/WW3D2/Buffers -I $T/Renderer/WW3D2/Effects -I $T/Renderer/WW3D2/Material -I $T/Renderer/WW3D2/Mesh -I $T/Renderer/WW3D2/Render2D -I $T/Renderer/WW3D2/Scene -I $T/Renderer/WW3D2/System -I $T/App -include windows.h -include mmsystem.h -D_USE_MATH_DEFINES -I $DEPS/include -isystem $OUT/src/Vulkan-Headers/include -I $OUT/src/volk -isystem $OUT/src/VulkanMemoryAllocator/include"

python3 "$HERE/quellen.py" "$T" > "$OUT/quellen.txt" || exit 1
# Leave out a device layer, like the list in Code/Renderer/WW3D2/CMakeLists.txt
case "$SCHICHT" in
	vulkan) sed -i '\|/Renderer/WW3D2/D3D11/|d' "$OUT/quellen.txt" ;;
	d3d11) sed -i '\|/Renderer/WW3D2/Vulkan/|d' "$OUT/quellen.txt" ;;
esac
# GameEdition.cpp fixes the game; the engine is the same for both games
echo "edition-zh $ROOT/Code/Games/ZeroHour/GameEdition.cpp" >> "$OUT/quellen.txt"
echo "edition-gen $ROOT/Code/Games/Generals/GameEdition.cpp" >> "$OUT/quellen.txt"

# Makefile with dependencies (-MMD): after the first run only what changes is recompiled.
# -MP creates an empty target for every header: without it, after removing a header (e.g. when
# switching versions) the old object stayed because make could not build the missing target (-k skips it).
# Other switches: everything anew.
if [ "$(cat "$OUT/flags.txt" 2>/dev/null)" != "$KONF $(echo $FLAGS)" ]; then
	rm -rf "$OUT/obj"
	echo "$KONF $(echo $FLAGS)" > "$OUT/flags.txt"
fi
gruppenflags() {
	case "$1" in
		wwlib) echo "-DREGEX_MALLOC -DSTDC_HEADERS" ;;
		wwmath) echo "-DG_CODE_BASE" ;;
		ww3d2|device|main) echo "$DEVFLAGS" ;;
	esac
}
MK="$OUT/Makefile"
{
	echo "CXX := $CXX"
	echo "FLAGS := $(echo $FLAGS) -include $HERE/compat/gzh_mingw_compat.h"
	echo "INC := $(echo $INC)"
	objs=""
	while read -r gruppe f; do
		o="$OUT/obj/$gruppe/$(echo "$f" | md5sum | cut -c1-12).o"
		objs="$objs $o"
		# Paths with spaces (none under Code/ today) do not work as a prerequisite; the
		# -MMD file supplies the dependency after the first compilation
		dep="$f"; case "$f" in *" "*) dep="" ;; esac
		printf '%s: %s\n\t@mkdir -p $(@D)\n\t@$(CXX) $(FLAGS) $(INC) %s -MMD -MP -c "%s" -o $@ 2> $@.err || { echo "FAILED %s"; rm -f $@; }\n' \
			"$o" "$dep" "$(gruppenflags "$gruppe")" "$f" "$f"
	done < "$OUT/quellen.txt"
	echo "OBJS :=$objs"
	echo 'all: $(OBJS)'
	echo '-include $(OBJS:.o=.d)'
} > "$MK"
# Recompile objects whose -MMD file names a file that no longer exists (renamed header):
# older .d files without -MP left make standing there with "No rule to make target", the old object was linked.
python3 - "$OUT/obj" <<'PYEOF'
import os, sys
for wurzel, _, dateien in os.walk(sys.argv[1]):
	for name in dateien:
		if not name.endswith('.d'):
			continue
		d = os.path.join(wurzel, name)
		with open(d, encoding='latin-1') as f:
			text = f.read().replace('\\\n', ' ')
		ziel, _, rest = text.partition(': ')
		# Spaces in the path appear as "\ " in the file
		pfade = [x.replace('\0', ' ') for x in rest.split('\n', 1)[0].replace('\\ ', '\0').split()]
		if any(not os.path.exists(x) for x in pfade):
			for alt in (d, d[:-2] + '.o'):
				if os.path.exists(alt):
					os.remove(alt)
PYEOF
echo "Compiling ($KONF, $JOBS processes) ..."
make -s -k -f "$MK" -j"$JOBS" all > "$OUT/build.log" 2>&1
if grep -q 'No rule to make target' "$OUT/build.log"; then
	grep 'No rule to make target' "$OUT/build.log"
	exit 1
fi
grep '^FAILED' "$OUT/build.log" | sed 's|.*/tree/||' > "$OUT/fehlt.txt"
if [ -s "$OUT/fehlt.txt" ]; then
	echo "Not compilable: $(wc -l < "$OUT/fehlt.txt") file(s), messages in obj/**/*.o.err:"
	cat "$OUT/fehlt.txt"
	exit 1
fi

# --- libraries per group; engine libraries as one group when linking ------------------------------
# The order in which the linker picks up objects determines the order of static
# initialization (comment in Code/Games/GameTargets.cmake): the objects therefore go into one archive in the order of the
# source lists and are linked as --start-group, like with CMake.
objliste() { # <group...>
	while read -r gruppe f; do
		for g in "$@"; do
			[ "$gruppe" = "$g" ] && echo "$OUT/obj/$gruppe/$(echo "$f" | md5sum | cut -c1-12).o"
		done
	done < "$OUT/quellen.txt"
}
archiv() { # <name> <group...>
	local name="$1"; shift
	rm -f "$OUT/lib$name.a"
	objliste "$@" | xargs -n 200 $AR qc "$OUT/lib$name.a" && x86_64-w64-mingw32-ranlib "$OUT/lib$name.a"
}
archiv engine engine wwdebug wwlib wwmath wwsaveload compression logicmath || exit 1
archiv device device ww3d2 || exit 1

# --- Program: WinMain, CpuCheck, resources per game ------------------------------------------------------
LIBS="-lz -lwinmm -lws2_32 -lwsock32 -limm32 -lole32 -loleaut32 -luuid -lshell32 -lcomdlg32 -ladvapi32 -lgdi32
      -luser32 -lkernel32 -ldbghelp -lversion -lshlwapi -ldxguid -ldsound"
# Direct3D 11 only with its layer; without it, linking shows that nothing else needs it
[ "$SCHICHT" = vulkan ] || LIBS="$LIBS -ld3d11 -ldxgi -ld3dcompiler"
# The switches for further targets on the same libraries (tools/wine/build_mapeditor.sh)
{
	printf 'CXX=%q\n' "$CXX"
	printf 'FLAGS=%q\n' "$(echo $FLAGS) -include $HERE/compat/gzh_mingw_compat.h"
	printf 'INC=%q\n' "$(echo $INC)"
	printf 'DEVFLAGS=%q\n' "$(echo $DEVFLAGS)"
	printf 'LIBS=%q\n' "$(echo $LIBS)"
	printf 'T=%q\nDEPS=%q\n' "$T" "$DEPS"
} > "$OUT/schalter.sh"
spiel_bauen() { # <exe> <title> <game folder> <edition group> <target folder>
	local exe="$1" titel="$2" spiel="$3" ed="$4" ziel="$5"
	local w="$OUT/main-$exe"
	mkdir -p "$w" "$ziel"
	# CpuCheck without AVX2 (no -mavx2 in the whole build); the title appears in the error window
	$CXX $FLAGS -mxsave -include "$HERE/compat/gzh_mingw_compat.h" $INC $DEVFLAGS -DGAME_EDITION_NAME="\"$titel\"" -c "$T/App/CpuCheck.cpp" -o "$w/CpuCheck.o" 2> "$w/CpuCheck.err" || {
		echo "CpuCheck.cpp failed, see $w/CpuCheck.err"; return 1; }
	local res=""
	# RTS.RC: icon, manifest, version info; the build also works without it
	if $WINDRES --input-format=rc -O coff -I "$T/App" -I "$spiel" -I "$T/GameEngine" \
		-DGAME_FILE_DESCRIPTION="\\\"GZH Neo - $titel\\\"" -DGAME_EXE_FILE="\\\"$exe\\\"" \
		"$T/App/RTS.RC" "$w/RTS.res.o" 2> "$w/RTS.rc.err"; then res="$w/RTS.res.o"
	else echo "Note: RTS.RC not compiled ($w/RTS.rc.err), exe without resources"; fi
	local mainobj edobj
	mainobj="$(grep '^main ' "$OUT/quellen.txt" | grep WinMain | cut -d' ' -f2)"
	mainobj="$OUT/obj/main/$(echo "$mainobj" | md5sum | cut -c1-12).o"
	edobj="$OUT/obj/$ed/$(echo "$spiel/GameEdition.cpp" | md5sum | cut -c1-12).o"
	# Order like with CMake: Main, then the engine libraries as a group, GameEdition after
	$CXX -o "$ziel/$exe" "$mainobj" "$w/CpuCheck.o" $res "$edobj" \
		-Wl,--start-group "$OUT/libdevice.a" "$OUT/libengine.a" "$DEPS/lib/libDirectXTex.a" -Wl,--end-group \
		$LIBS -static -static-libgcc -static-libstdc++ -mwindows 2> "$w/link.log" || {
		echo "Linking $exe failed, missing symbols: $(grep -c 'undefined reference' "$w/link.log") (see $w/link.log)"
		return 1; }
	# Shaders and project data like the post-build steps in Code/App/CMakeLists.txt
	rm -rf "$ziel/Shaders" "$ziel/ProjectData"
	mkdir -p "$ziel/ProjectData"
	cp -r "$ROOT/Data/Shaders" "$ziel/Shaders"
	cp -r "$ROOT/Data/INI" "$ziel/ProjectData/INI"
	cp -r "$ROOT/Data/Textures" "$ziel/ProjectData/Textures"
	cp -r "$ROOT/Data/Text" "$ziel/ProjectData/Text"
	cp -r "$ROOT/Data/Network" "$ziel/ProjectData/Network"
	# Shader compiler of the Vulkan renderer (like the post-build step; under Linux from the hook's NuGet package)
	local dxc
	dxc="$(ls -d /opt/dxc-*/dxcompiler.dll 2>/dev/null | sort | tail -1)"
	rm -f "$ziel/dxcompiler.dll"
	if [ "$SCHICHT" = d3d11 ]; then :
	elif [ -n "$dxc" ]; then cp "$dxc" "$ziel/"
	else echo "Note: dxcompiler.dll not found (/opt/dxc-*), -vulkan falls back to Direct3D 11"; fi
	echo "Fertig: $ziel/$exe ($(du -h "$ziel/$exe" | cut -f1))"
}
spiel_bauen GZHNeoZH.exe "Zero Hour" "$ROOT/Code/Games/ZeroHour" edition-zh "$OUT/game" || exit 1
if [ "$GENERALS" = 1 ]; then
	spiel_bauen GZHNeo.exe "Generals" "$ROOT/Code/Games/Generals" edition-gen "$OUT/game-generals" || exit 1
fi
