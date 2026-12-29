#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Builds the map editor without Windows: MapEditor.exe (Qt 6) and MapEditorEngine.dll with the MinGW cross compiler,
# on the engine libraries of tools/wine/build_game.sh. Qt (qtbase, qtsvg) is built from source on the first run and
# kept in the work folder. The result runs under Wine (tools/wine/run_mapeditor.sh).
#
# Usage:   tools/wine/build_mapeditor.sh [--nur-qt] [work folder]
#   work folder  the same as with build_game.sh: default ${TMPDIR:-/tmp}/cnc-wine (also CNC_WINE_DIR)
#   --nur-qt    only fetch and build Qt
#   JOBS=<n>    parallel compilations (default: cores)
# Result:  <work folder>/mapeditor/MapEditor.exe with MapEditorEngine.dll, Qt DLLs, plugins, Shaders\ and dxcompiler.dll.
#          Next to it the GUI editor GuiEditor.exe (same DLL, same Qt; tools/wine/run_guieditor.sh).
#
# First run: engine like build_game.sh (15 to 25 minutes), Qt about 20 to 30 minutes on four cores (3 GB).
# After that make compiles only what has changed (-MMD, also changed headers).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ME="$ROOT/Code/Tools/Editors/MapEditor"

NURQT=0
OUT="${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"
while [ $# -gt 0 ]; do
	case "$1" in
		--nur-qt) NURQT=1 ;;
		-h|--help) sed -n 2,14p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		-*) echo "Unknown switch: $1"; exit 2 ;;
		*) OUT="$1" ;;
	esac
	shift
done
JOBS="${JOBS:-$(nproc)}"
mkdir -p "$OUT" || exit 1
OUT="$(cd "$OUT" && pwd)"

CXX=x86_64-w64-mingw32-g++-posix
command -v $CXX >/dev/null || { echo "Tool missing: $CXX (see tools/linux_einrichten.sh)"; exit 2; }
CC=${CXX/g++/gcc}
for t in cmake ninja git g++ make python3; do
	command -v "$t" >/dev/null || { echo "Tool missing: $t (see tools/linux_einrichten.sh)"; exit 2; }
done

# --- Qt: qtbase and qtsvg, once for Linux (moc, rcc, ... for the cross build) and for Windows -----------
# Ready-made Qt packages for MinGW come through the installer from download.qt.io, which is not reachable behind the proxy of the
# cloud environment; the sources come from github.com/qt. Only Widgets, Gui, Core and Svg
# are needed, without OpenGL, network, SQL and printing.
QT_TAG=v6.8.3
Q="$OUT/qt"
QTFLAGS="-DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF -DBUILD_SHARED_LIBS=ON -DCMAKE_BUILD_TYPE=Release
         -DINPUT_opengl=no -DFEATURE_opengl=OFF -DFEATURE_dbus=OFF -DFEATURE_sql=OFF -DFEATURE_network=OFF
         -DFEATURE_printsupport=OFF -DFEATURE_testlib=OFF -DFEATURE_icu=OFF -DFEATURE_vulkan=OFF
         -DFEATURE_system_zlib=OFF -DFEATURE_system_pcre2=OFF -DFEATURE_system_png=OFF -DFEATURE_system_jpeg=OFF
         -DFEATURE_system_freetype=OFF -DFEATURE_system_harfbuzz=OFF"
qt_bauen() {
	local stamp="$Q/.stand-$QT_TAG"
	[ -f "$stamp" ] && [ -f "$Q/win/bin/Qt6Widgets.dll" ] && [ -x "$Q/host/libexec/rcc" ] && return 0
	echo "Building Qt $QT_TAG (once, about 20 to 30 minutes) ..."
	local n
	for n in qtbase qtsvg; do
		[ -d "$Q/src/$n/.git" ] || {
			mkdir -p "$Q/src"
			git -c advice.detachedHead=false clone -q --depth 1 --branch "$QT_TAG" "https://github.com/qt/$n.git" "$Q/src/$n" || {
				echo "Cloning $n ($QT_TAG) failed"; return 1; }
		}
	done
	cat > "$Q/mingw.cmake" <<E
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32 $Q/win)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
E
	{
		# Linux tools: without a window system, only what moc/rcc/uic need
		cmake -G Ninja -S "$Q/src/qtbase" -B "$Q/build-host" -DCMAKE_INSTALL_PREFIX="$Q/host" $QTFLAGS \
			-DFEATURE_xcb=OFF -DFEATURE_xlib=OFF -DFEATURE_wayland=OFF -DFEATURE_glib=OFF -DFEATURE_fontconfig=OFF \
			-DFEATURE_libudev=OFF -DFEATURE_evdev=OFF -DFEATURE_linuxfb=OFF -DFEATURE_xkbcommon=OFF \
			-DFEATURE_eglfs=OFF -DFEATURE_egl=OFF &&
		cmake --build "$Q/build-host" -j"$JOBS" && cmake --install "$Q/build-host" &&
		cmake -G Ninja -S "$Q/src/qtbase" -B "$Q/build-win" -DCMAKE_INSTALL_PREFIX="$Q/win" \
			-DCMAKE_TOOLCHAIN_FILE="$Q/mingw.cmake" -DQT_HOST_PATH="$Q/host" $QTFLAGS &&
		cmake --build "$Q/build-win" -j"$JOBS" && cmake --install "$Q/build-win" &&
		cmake -G Ninja -S "$Q/src/qtsvg" -B "$Q/build-svg" -DCMAKE_INSTALL_PREFIX="$Q/win" -DCMAKE_PREFIX_PATH="$Q/win" \
			-DCMAKE_TOOLCHAIN_FILE="$Q/mingw.cmake" -DQT_HOST_PATH="$Q/host" -DCMAKE_BUILD_TYPE=Release \
			-DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF &&
		cmake --build "$Q/build-svg" -j"$JOBS" && cmake --install "$Q/build-svg"
	} > "$Q/build.log" 2>&1 || { echo "Building Qt failed, see $Q/build.log"; return 1; }
	touch "$stamp"
}
mkdir -p "$Q"
qt_bauen || exit 1
echo "Qt ready: $Q"
[ "$NURQT" = 1 ] && exit 0

# --- Engine libraries: build_game.sh builds them (a second run without changes costs seconds) -------
"$HERE/build_game.sh" "$OUT" || { echo "Building the engine failed (build_game.sh)"; exit 1; }
[ -f "$OUT/schalter.sh" ] || { echo "$OUT/schalter.sh missing: build_game.sh too old"; exit 1; }
# CXX, FLAGS, INC, DEVFLAGS, LIBS, T and DEPS exactly as with the game
. "$OUT/schalter.sh"

W="$OUT/mapeditor-obj"
Z="$OUT/mapeditor"
mkdir -p "$W" "$Z"
# The resources (texts, icons) as a C++ source; rcc writes only if something has changed.
"$Q/host/libexec/rcc" -name MapEditor "$ME/App/Resources/MapEditor.qrc" -o "$W/qrc_neu.cpp" || exit 1
cmp -s "$W/qrc_neu.cpp" "$W/qrc_MapEditor.cpp" || mv "$W/qrc_neu.cpp" "$W/qrc_MapEditor.cpp"
rm -f "$W/qrc_neu.cpp"
"$Q/host/libexec/rcc" -name GuiEditor "$ROOT/Code/Tools/Editors/GuiEditor/App/Resources/GuiEditor.qrc" -o "$W/qrc_neu.cpp" || exit 1
cmp -s "$W/qrc_neu.cpp" "$W/qrc_GuiEditor.cpp" || mv "$W/qrc_neu.cpp" "$W/qrc_GuiEditor.cpp"
rm -f "$W/qrc_neu.cpp"
# moc for the classes with Q_OBJECT (signals, models); only rewrite what has changed.
MOCS=""
for h in $(grep -l "Q_OBJECT" "$ME"/App/*.h "$ME"/App/*/*.h 2>/dev/null); do
	n="moc_$(basename "$h" .h).cpp"
	MOCS="$MOCS $n"
	"$Q/host/libexec/moc" "$h" -o "$W/$n.neu" || exit 1
	cmp -s "$W/$n.neu" "$W/$n" || mv "$W/$n.neu" "$W/$n"
	rm -f "$W/$n.neu"
done
for f in "$W"/moc_*.cpp; do
	[ -e "$f" ] || continue
	case " $MOCS " in *" $(basename "$f") "*) ;; *) rm -f "$f" ;; esac
done

# As the MSVC build: the editor code strict (warnings are errors), the engine DLL with the switches of the engine.
STRENG="-std=c++20 -O1 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -I $ME -I $ROOT/Code/Tools/Editors"
QT_INC="-isystem $Q/win/include -isystem $Q/win/include/QtCore -isystem $Q/win/include/QtGui
        -isystem $Q/win/include/QtWidgets -isystem $Q/win/include/QtSvg"
KOMPR="-isystem $T/Core/Compression -isystem $T/Core -isystem $T/Core/WWLib"
MK="$W/Makefile"
regel() { # <object> <source> <switches...>
	local o="$1" f="$2"; shift 2
	printf '%s: %s\n\t@$(CXX) %s -MMD -MP -c "%s" -o $@ 2> $@.err || { echo "MISSING %s"; rm -f $@; }\n' "$o" "$f" "$*" "$f" "$f"
}
DLLOBJ=""
APPOBJ=""
GEOBJ=""
GE="$ROOT/Code/Tools/Editors/GuiEditor"
{
	echo "CXX := $CXX"
	for f in "$ME"/Engine/*.cpp; do
		o="$W/engine/$(basename "$f" .cpp).o"; DLLOBJ="$DLLOBJ $o"
		regel "$o" "$f" "$(echo $FLAGS $INC $DEVFLAGS) -include $T/Platform/ForceOrder.h -I $ME -DMAPEDITOR_ENGINE_BUILD"
	done
	# The map model packs maps with the compression library of the game; it comes as objects of its own
	# into the exe, not from libengine.a (the engine replaces the global operator new, hence the DLL).
	for f in "$T"/Core/Compression/CompressionManager.cpp "$T"/Core/Compression/EAC/*.cpp; do
		o="$W/kompr/$(basename "$f" .cpp).o"; APPOBJ="$APPOBJ $o"
		regel "$o" "$f" "-std=c++20 -O1 -w $(echo $KOMPR)"
	done
	for f in "$ME"/Model/*.cpp "$ME"/Core/*.cpp; do
		o="$W/kern/$(basename "$(dirname "$f")")_$(basename "$f" .cpp).o"; APPOBJ="$APPOBJ $o"
		regel "$o" "$f" "$STRENG $(echo $KOMPR)"
	done
	for f in "$ME"/App/*.cpp "$ME"/App/SelfTests/*.cpp "$ME"/App/Windows/*.cpp; do
		o="$W/app/$(basename "$f" .cpp).o"; APPOBJ="$APPOBJ $o"
		regel "$o" "$f" "$STRENG $(echo $QT_INC) -DUNICODE -D_UNICODE"
	done
	for f in "$W"/moc_*.cpp; do
		[ -e "$f" ] || continue
		o="$W/app/$(basename "$f" .cpp).o"; APPOBJ="$APPOBJ $o"
		regel "$o" "$f" "-std=c++20 -O1 -I $ME -I $ROOT/Code/Tools/Editors $(echo $QT_INC) -DUNICODE -D_UNICODE"
	done
	# Shared parts of both editors (Code/Tools/Editors/EditorCommon): into both exes.
	for f in "$ROOT"/Code/Tools/Editors/EditorCommon/*.cpp; do
		o="$W/common/$(basename "$f" .cpp).o"; APPOBJ="$APPOBJ $o"; GEOBJ="$GEOBJ $o"
		regel "$o" "$f" "$STRENG $(echo $QT_INC) -DUNICODE -D_UNICODE"
	done
	# The GUI editor uses the same engine DLL and the same Qt; search its sources before those of the map editor.
	for f in "$GE"/App/*.cpp; do
		o="$W/guieditor/$(basename "$f" .cpp).o"; GEOBJ="$GEOBJ $o"
		regel "$o" "$f" "-I $GE $STRENG $(echo $QT_INC) -DUNICODE -D_UNICODE"
	done
	# Layout model and core of the GUI editor (without engine and Qt), with the field rules of the game.
	for f in "$GE"/Model/*.cpp "$GE"/Core/*.cpp "$ROOT"/Code/Core/EngineCore/Engine/WndFields.cpp; do
		o="$W/guieditor/model_$(basename "$f" .cpp).o"; GEOBJ="$GEOBJ $o"
		regel "$o" "$f" "-I $GE $STRENG -I $ROOT/Code/GameEngine -I $ROOT/Code/Core/EngineCore"
	done
	o="$W/guieditor/qrc_GuiEditor.o"; GEOBJ="$GEOBJ $o"
	regel "$o" "$W/qrc_GuiEditor.cpp" "-std=c++20 -O1 $(echo $QT_INC)"
	o="$W/app/qrc_MapEditor.o"; APPOBJ="$APPOBJ $o"
	regel "$o" "$W/qrc_MapEditor.cpp" "-std=c++20 -O1 $(echo $QT_INC)"
	echo "OBJS :=$(printf '%s\n' $DLLOBJ $APPOBJ $GEOBJ | sort -u | tr '\n' ' ')"
	echo 'all: $(OBJS)'
	echo '-include $(OBJS:.o=.d)'
} > "$MK"
mkdir -p "$W/engine" "$W/kompr" "$W/kern" "$W/app" "$W/guieditor" "$W/common"
echo "Compiling the editor ($JOBS processes) ..."
make -s -k -f "$MK" -j"$JOBS" all > "$W/build.log" 2>&1
if grep -q '^MISSING' "$W/build.log"; then
	echo "Not compilable:"
	grep '^MISSING' "$W/build.log" | sed "s|$ROOT/||"
	for e in $(grep '^MISSING' "$W/build.log" | cut -d' ' -f2-); do
		find "$W" -name "$(basename "$e" .cpp).o.err" -exec head -20 {} \;
	done
	exit 1
fi

# --- Linking: the DLL statically against the engine like the game, the exe against Qt ---------------------------------
$CXX -shared -o "$Z/MapEditorEngine.dll" $DLLOBJ \
	-Wl,--start-group "$OUT/libdevice.a" "$OUT/libengine.a" "$DEPS/lib/libDirectXTex.a" -Wl,--end-group \
	$LIBS -static -static-libgcc -static-libstdc++ 2> "$W/link-dll.log" || {
	echo "Linking the DLL failed, missing symbols: $(grep -c 'undefined reference' "$W/link-dll.log") (see $W/link-dll.log)"
	exit 1; }
$CXX -mwindows -o "$Z/MapEditor.exe" $APPOBJ -L"$Q/win/lib" -lQt6Widgets -lQt6Svg -lQt6Gui -lQt6Core -lz -ldwmapi \
	2> "$W/link-exe.log" || { echo "Linking the exe failed (see $W/link-exe.log)"; exit 1; }
$CXX -mwindows -o "$Z/GuiEditor.exe" $GEOBJ -L"$Q/win/lib" -lQt6Widgets -lQt6Svg -lQt6Gui -lQt6Core \
	2> "$W/link-guieditor.log" || { echo "Linking the GUI editor failed (see $W/link-guieditor.log)"; exit 1; }

# --- Runtime next to the exe: Qt, plugins, MinGW runtime, shaders ------------------------------------------------
for d in Qt6Core Qt6Gui Qt6Widgets Qt6Svg; do cp -u "$Q/win/bin/$d.dll" "$Z/"; done
for p in platforms/qwindows iconengines/qsvgicon imageformats/qsvg styles/qmodernwindowsstyle; do
	mkdir -p "$Z/$(dirname "$p")"
	cp -u "$Q/win/plugins/$p.dll" "$Z/$(dirname "$p")/"
done
for d in libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll; do
	f="$($CXX -print-file-name="$d")"
	[ -f "$f" ] || f="$(find /usr/lib/gcc/x86_64-w64-mingw32 /usr/x86_64-w64-mingw32 -name "$d" -path '*posix*' 2>/dev/null | head -1)"
	[ -f "$f" ] || f="$(find /usr/x86_64-w64-mingw32 -name "$d" 2>/dev/null | head -1)"
	[ -f "$f" ] || { echo "MinGW runtime missing: $d"; exit 1; }
	cp -u "$f" "$Z/"
done
rm -rf "$Z/Shaders" && cp -r "$ROOT/Data/Shaders" "$Z/Shaders"
# Shader compiler of the Vulkan renderer (-vulkan), as next to the game (build_game.sh)
DXC_DLL="$(ls -d /opt/dxc-*/dxcompiler.dll 2>/dev/null | sort | tail -1)"
if [ -n "$DXC_DLL" ]; then cp -u "$DXC_DLL" "$Z/"; else echo "Note: dxcompiler.dll not found (/opt/dxc-*), -vulkan falls back to Direct3D 11"; fi
# Textures of the detail levels (ground detail, rock, water), as with the game next to the exe
rm -rf "$Z/ProjectData" && mkdir -p "$Z/ProjectData" && cp -r "$ROOT/Data/Textures" "$Z/ProjectData/Textures"
echo "Done: $Z/MapEditor.exe"
