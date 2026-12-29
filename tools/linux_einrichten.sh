#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Provide the tool chain for the gate without Windows (Debian/Ubuntu, as root: apt-get, /opt).
#
# The repository itself has no package dependencies (C++ with CMake, built under Windows
# with MSVC). What is installed here is needed only by the Linux-side checks:
#
#   tools/gate.sh          engine and unit tests, alignment figure
#   tools/linuxtests/      UnitTests als MinGW-Cross-Build, ausgefuehrt unter Wine
#   tools/syntaxcheck/     clang with MinGW headers, -fsyntax-only
#   tools/refactor/texte_im_code.py  word lists (English, German) for the text check
#   sanitizer runs of the EngineTests  clang runtime (libclang-rt-18-dev)
#   tools/wine/            build and start the game under Wine: Xvfb, Mesa software OpenGL (llvmpipe for Wine's
#                          Direct3D 11), X11 libraries; x11-apps/imagemagick for screenshots;
#                          ninja-build for the Qt build of the map editor (tools/wine/build_mapeditor.sh)
#   tools/assets/blender/  Blender under /opt (call `blender`, variable BLENDER); libegl for EEVEE
#   tools/wine/klicktest.sh  xdotool for click tests of the menus
#   tools/wine/lan_zwei.sh   iproute2 (ip netns) for the LAN game of two instances
#   tools/vulkan/          Vulkan check: Mesa lavapipe, validation layer, spirv-tools,
#                          Vulkan headers and loader; DXC (dxc.exe from the NuGet package, under Wine) to /opt
#   tools/mapeditor/gui_linux.sh  map editor natively with the system Qt 6 and CMake (self-test without a display)
#   tools/linuxnativ/      native Linux build of the game: FFmpeg (the system libraries, via pkg-config), the
#                          ALSA, PulseAudio and PipeWire headers SDL3 is built against, the D-Bus and IBus headers for its input
#                          method support (IBus, Fcitx), SDL3, DirectXTex (with DirectXMath, DirectX-Headers
#                          and sal.h), Vulkan headers with volk and the memory allocator, the DirectX Shader
#                          Compiler as a shared library (all to /opt), FreeType and fontconfig with the
#                          Liberation fonts
#   tools/babylon/         translation tool: system Qt 6 for the self-test of the interface without a
#                          display, LibreOffice Calc with python3-uno and Gnumeric for the practical test of the
#                          tables (office_test.sh)
#
# The environment variables (BLENDER, WINEPREFIX, WINEDEBUG) go to $CLAUDE_ENV_FILE if set, otherwise to
# stdout to be taken over into the shell. Repeated runs install only what is missing.
set -euo pipefail

umgebung() {
	if [ -n "${CLAUDE_ENV_FILE:-}" ]; then echo "$1" >> "$CLAUDE_ENV_FILE"; else echo "$1"; fi
}

PKGS="clang mingw-w64-x86-64-dev g++-mingw-w64-x86-64 libz-mingw-w64-dev wine64 glslang-tools wamerican-large wngerman libclang-rt-18-dev xvfb libgl1-mesa-dri libglx-mesa0 libx11-6 libxext6 libfreetype6 x11-apps x11-utils imagemagick ninja-build libegl1 libegl-mesa0 xdotool iproute2 mesa-vulkan-drivers vulkan-tools vulkan-validationlayers spirv-tools libvulkan-dev qt6-base-dev qt6-svg-dev cmake libreoffice-calc python3-uno gnumeric libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev libfreetype-dev libfontconfig-dev fonts-liberation pkg-config libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libibus-1.0-dev ffmpeg libxcb1-dev"

# Idempotent: install only what is missing (the container state is
# cached after the hook, a second run is then a no-op).
missing=""
for p in $PKGS; do
	dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "ok installed" || missing="$missing $p"
done

if [ -n "$missing" ]; then
	export DEBIAN_FRONTEND=noninteractive
	apt-get update -qq || true
	# shellcheck disable=SC2086
	apt-get install -y --no-install-recommends $missing
fi

# Blender for the scripts under tools/assets/blender/; the same version as there under Windows.
BLENDER=/opt/blender-5.2.2-linux-x64/blender
if [ ! -x "$BLENDER" ]; then
	curl -sSfL https://download.blender.org/release/Blender5.2/blender-5.2.2-linux-x64.tar.xz | tar -xJ -C /opt ||
		echo "Blender not installed" >&2
fi
ln -sf "$BLENDER" /usr/local/bin/blender
umgebung "export BLENDER=$BLENDER"

# DXC for tools/vulkan/shader_spirv.py: the same version as the vcpkg port directx-dxc of the baseline
# (vcpkg.json), as a Windows program from the NuGet package; it runs under Wine.
DXC_VERSION=1.9.2602.24
DXC_SHA256=4e4cef12283f7875a3602b9f5dc04f153c77cfa216559f58881305f59f8f7e2f
DXC_DIR=/opt/dxc-$DXC_VERSION
if [ ! -f "$DXC_DIR/dxc.exe" ]; then
	dxc_tmp=$(mktemp -d)
	if curl -sSfL -o "$dxc_tmp/dxc.nupkg" \
			"https://api.nuget.org/v3-flatcontainer/microsoft.direct3d.dxc/$DXC_VERSION/microsoft.direct3d.dxc.$DXC_VERSION.nupkg" \
		&& echo "$DXC_SHA256  $dxc_tmp/dxc.nupkg" | sha256sum -c --quiet; then
		mkdir -p "$DXC_DIR"
		python3 - "$dxc_tmp/dxc.nupkg" "$DXC_DIR" <<'PY'
import os, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for name in z.namelist():
    base = os.path.basename(name)
    if (name.startswith("build/native/bin/x64/") and base in ("dxc.exe", "dxcompiler.dll", "dxil.dll")) \
            or (os.path.dirname(name) == "" and base.upper().startswith("LICEN")):
        with open(os.path.join(sys.argv[2], base), "wb") as f:
            f.write(z.read(name))
PY
	else
		echo "DXC not installed" >&2
	fi
	rm -rf "$dxc_tmp"
fi

# SDL3 for the window, input, sound and dialogs of the native Linux build (the distribution has no package):
# the release archive, pinned by its checksum, built as a shared library into its own folder. The marker
# names the sound drivers, the input methods and the patch, so that a copy built without them is built again;
# it is only written when the library contains IBus and Fcitx support.
# Without it the tests of the window package are left out; a failure here does not stop the setup.
SDL_VERSION=3.4.22
SDL_SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
SDL_DIR=/opt/sdl3-$SDL_VERSION
# SDL frees the text of a composition when the X11 input method server goes away, but keeps its length, and
# the next key typed dereferences the freed pointer. The build fails if the line to patch is not found.
sdl_patch() { # <source folder>
	local f="$1/src/video/x11/SDL_x11keyboard.c"
	sed -i 's/^\( *\)data->preedit_text = NULL;$/&\n\1data->preedit_length = 0;/' "$f" && grep -q 'preedit_length = 0;' <(grep -A3 'data->preedit_text = NULL;' "$f")
}
if [ ! -f "$SDL_DIR/.complete-sound-ime-xim" ]; then
	rm -rf "$SDL_DIR"
	sdl_tmp=$(mktemp -d)
	if curl -sSfL -o "$sdl_tmp/sdl.tar.gz" \
			"https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz" \
		&& echo "$SDL_SHA256  $sdl_tmp/sdl.tar.gz" | sha256sum -c --quiet \
		&& tar -xzf "$sdl_tmp/sdl.tar.gz" -C "$sdl_tmp" \
		&& sdl_patch "$sdl_tmp/SDL3-$SDL_VERSION" \
		&& cmake -S "$sdl_tmp/SDL3-$SDL_VERSION" -B "$sdl_tmp/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_INSTALL_PREFIX="$SDL_DIR" -DCMAKE_INSTALL_LIBDIR=lib \
			-DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF > "$sdl_tmp/log" 2>&1 \
		&& cmake --build "$sdl_tmp/build" >> "$sdl_tmp/log" 2>&1 \
		&& cmake --install "$sdl_tmp/build" >> "$sdl_tmp/log" 2>&1; then
		touch "$SDL_DIR/.complete"
		# configure leaves an input method out without a word when its headers are missing
		if grep -qF org.freedesktop.IBus "$SDL_DIR/lib/libSDL3.so" && grep -qF org.fcitx.Fcitx "$SDL_DIR/lib/libSDL3.so"; then
			touch "$SDL_DIR/.complete-sound-ime-xim"
		else
			echo "SDL3 built without IBus or Fcitx support" >&2
		fi
	else
		echo "SDL3 not installed" >&2
		tail -n 20 "$sdl_tmp/log" >&2 2>/dev/null || true
	fi
	rm -rf "$sdl_tmp"
fi

# The libraries of the Vulkan renderer for the native Linux build. Same revisions as the MinGW build
# (tools/wine/build_game.sh) and tools/vulkan/header_holen.sh, each archive pinned by its checksum.
# Without them the renderer is left out of the native build; a failure here does not stop the setup.
holen() { # <target file> <sha256> <url>
	curl -sSfL -o "$1" "$3" && echo "$2  $1" | sha256sum -c --quiet
}
entpacken() { # <archive> <folder>: the content of the single top folder of a source archive
	mkdir -p "$2" && tar -xzf "$1" -C "$2" --strip-components=1
}

# DirectXTex (texture conversion on the CPU) with DirectXMath and DirectX-Headers; sal.h, which the
# DirectX headers include, comes from the .NET runtime (all MIT). Static libraries in their own prefix.
DXTEX_DIR=/opt/directxtex-oct2025
dxtex_bauen() { # <work folder>
	local w="$1" name
	holen "$w/math.tar.gz" 8ac7f060d7fcc971d77c5a9f3ff98548ecf119c144a7c2dd9d21f4b66ba94cd4 \
		https://github.com/microsoft/DirectXMath/archive/refs/tags/apr2025.tar.gz || return 1
	holen "$w/headers.tar.gz" 24a0b7d8079a2dbbc90753c0d8bc812040d052acce2302e69a97c5d873b313b8 \
		https://github.com/microsoft/DirectX-Headers/archive/refs/tags/v1.619.5.tar.gz || return 1
	holen "$w/tex.tar.gz" d3de2f2de6209dcd468e3d29612488034601cdcc22f6f9976a836ace75f84991 \
		https://github.com/microsoft/DirectXTex/archive/refs/tags/oct2025.tar.gz || return 1
	mkdir -p "$DXTEX_DIR/include"
	holen "$DXTEX_DIR/include/sal.h" e26ee611231a859b5a800eb2e1606e7ca03b8e3981d7c98cf1ca20c89b658b68 \
		https://raw.githubusercontent.com/dotnet/runtime/v9.0.2/src/coreclr/pal/inc/rt/sal.h || return 1
	for name in math headers tex; do entpacken "$w/$name.tar.gz" "$w/$name" || return 1; done
	local o="-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$DXTEX_DIR -DCMAKE_PREFIX_PATH=$DXTEX_DIR -DCMAKE_INSTALL_LIBDIR=lib"
	# shellcheck disable=SC2086
	cmake -S "$w/math" -B "$w/build/math" $o -DBUILD_TESTING=OFF && cmake --install "$w/build/math" &&
		cmake -S "$w/headers" -B "$w/build/headers" $o -DDXHEADERS_BUILD_TEST=OFF -DDXHEADERS_BUILD_GOOGLE_TEST=OFF &&
		cmake --build "$w/build/headers" && cmake --install "$w/build/headers" &&
		cmake -S "$w/tex" -B "$w/build/tex" $o -DBUILD_TOOLS=OFF -DBUILD_SAMPLE=OFF -DBC_USE_OPENMP=OFF \
			-DCMAKE_POSITION_INDEPENDENT_CODE=ON && cmake --build "$w/build/tex" && cmake --install "$w/build/tex" &&
		mkdir -p "$DXTEX_DIR/licenses" && cp "$w/math/LICENSE" "$DXTEX_DIR/licenses/DirectXMath" &&
		cp "$w/headers/LICENSE" "$DXTEX_DIR/licenses/DirectX-Headers" && cp "$w/tex/LICENSE" "$DXTEX_DIR/licenses/DirectXTex"
}
if [ ! -f "$DXTEX_DIR/.complete" ]; then
	dep_tmp=$(mktemp -d)
	if dxtex_bauen "$dep_tmp" > "$dep_tmp/log" 2>&1; then
		touch "$DXTEX_DIR/.complete"
	else
		echo "DirectXTex not installed" >&2
		tail -n 20 "$dep_tmp/log" >&2 2>/dev/null || true
	fi
	rm -rf "$dep_tmp"
fi

# Vulkan headers (Apache-2.0/MIT), volk (MIT) and the Vulkan Memory Allocator (MIT), headers and volk.c only.
VKDEPS_DIR=/opt/vulkan-deps-1.4.357.0
vkdeps_holen() { # <work folder>
	local w="$1"
	holen "$w/headers.tar.gz" e87dce08116151f6b6d7de6b6faf41498e87e6cf848ff16fa3bd5402190ad4a3 \
		https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.4.357.0.tar.gz || return 1
	holen "$w/volk.tar.gz" 6400c7b23e24d17e4f04bac49b55b06c4e87677d33398e90344743ec73560ca6 \
		https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.357.0.tar.gz || return 1
	holen "$w/vma.tar.gz" 822aa850c6ce77346ae96a8a1d351d52e77e85929f35363849a0a4e638e0a2a1 \
		https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v3.4.0.tar.gz || return 1
	entpacken "$w/headers.tar.gz" "$VKDEPS_DIR/Vulkan-Headers" && entpacken "$w/volk.tar.gz" "$VKDEPS_DIR/volk" &&
		entpacken "$w/vma.tar.gz" "$VKDEPS_DIR/VulkanMemoryAllocator"
}
if [ ! -f "$VKDEPS_DIR/.complete" ]; then
	dep_tmp=$(mktemp -d)
	if vkdeps_holen "$dep_tmp" > "$dep_tmp/log" 2>&1; then
		touch "$VKDEPS_DIR/.complete"
	else
		echo "Vulkan headers, volk or the memory allocator not installed" >&2
		tail -n 20 "$dep_tmp/log" >&2 2>/dev/null || true
	fi
	rm -rf "$dep_tmp"
fi

# DirectX Shader Compiler as libdxcompiler.so (NCSA): the release the vcpkg port directx-dxc takes under Linux,
# same version as the dxc.exe above.
DXCLIB_DIR=/opt/dxcompiler-linux-$DXC_VERSION
DXCLIB_SHA256=928b3e9986d11dc4279050e02340950c29bcbd1e5efb9d3ded9669dade37639d
if [ ! -f "$DXCLIB_DIR/.complete" ]; then
	dep_tmp=$(mktemp -d)
	if holen "$dep_tmp/dxc.tar.gz" "$DXCLIB_SHA256" \
			"https://github.com/microsoft/DirectXShaderCompiler/releases/download/v$DXC_VERSION/linux_dxc_2026_05_26.x86_64.tar.gz" \
		&& mkdir -p "$DXCLIB_DIR" \
		&& tar -xzf "$dep_tmp/dxc.tar.gz" -C "$DXCLIB_DIR" ./lib/libdxcompiler.so ./include ./LICENSE-LLVM.txt ./LICENSE-MS.txt; then
		touch "$DXCLIB_DIR/.complete"
	else
		echo "DXC library not installed" >&2
	fi
	rm -rf "$dep_tmp"
fi

# Otherwise Wine creates its prefix anew on every run and writes to stderr while doing so.
umgebung 'export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-cnc}"'
umgebung 'export WINEDEBUG=-all'

echo "Check tools ready: $(x86_64-w64-mingw32-g++ --version | head -1)"
