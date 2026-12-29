#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Linux package: a release build of both games and, where Qt 6 is installed, the editors, as an archive with one
# folder to unpack. SDL 3 and the shader compiler come along in lib/, everything else is taken from the system
# (package/README.md, which goes into the archive). The archive holds no game data of EA and no test data: every
# file that is not a program, a library, a licence or a document has to be identical to its file under Data/.
#
# Usage:   tools/linuxnativ/package.sh [options]
#     --out DIR     folder for the archive (default: package-linux in the source folder)
#     --build DIR   build folder, reused if it exists (default: $TMPDIR/gzh-package-build)
#     -j N          parallel jobs (default: number of CPUs)
#     --check DIR   only check an unpacked package folder
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"

OUT="$ROOT/package-linux"
BUILD="${TMPDIR:-/tmp}/gzh-package-build"
JOBS="$(nproc)"
CHECK=""
while [ $# -gt 0 ]; do
	case "$1" in
		--out) OUT="$2"; shift ;;
		--build) BUILD="$2"; shift ;;
		-j) JOBS="$2"; shift ;;
		--check) CHECK="$2"; shift ;;
		-h|--help) sed -n 6,16p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done

check() { # <package folder> [build folder]
	python3 -I "$HERE/package_check.py" "$1" "$ROOT" ${2:+"$2"}
}
if [ -n "$CHECK" ]; then check "$CHECK"; exit; fi

for t in cmake ninja strip objdump xz python3; do
	command -v "$t" > /dev/null || { echo "missing tool: $t" >&2; exit 2; }
done

mkdir -p "$BUILD" "$OUT"
BUILD="$(cd "$BUILD" && pwd)"
OUT="$(cd "$OUT" && pwd)"

# No asset folders: nothing gets linked into the build and no path of this machine compiled into the editor.
# The install step replaces the build folder's library paths by the two relative ones.
unset GZH_ASSETS_GENERALS GZH_ASSETS_ZH
echo "Configuring and building in $BUILD ..."
(cd "$ROOT" && cmake --preset linux-release -B "$BUILD" \
	-DGENERALS_ASSETS_DIR= -DGENERALSZH_ASSETS_DIR= \
	-DCMAKE_INSTALL_RPATH='$ORIGIN;$ORIGIN/../lib' \
	-DCMAKE_C_FLAGS="-ffile-prefix-map=$ROOT=." -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$ROOT=.") > "$BUILD/package-configure.log" 2>&1 ||
	{ tail -n 20 "$BUILD/package-configure.log" >&2; exit 1; }
cmake --build "$BUILD" -j "$JOBS" > "$BUILD/package-build.log" 2>&1 ||
	{ grep -E 'error|FAILED|undefined reference' "$BUILD/package-build.log" | head -n 15 >&2; exit 1; }

cached() { # <variable of the CMake cache>
	sed -n "s|^$1:[A-Z]*=||p" "$BUILD/CMakeCache.txt" | head -n 1
}
VERSION="$(sed -n 's/^#define VERSION_TEXT "\(.*\)"/\1/p' "$ROOT/Code/App/BuildVersion.h" | tr -d '\r')"
[ -n "$VERSION" ] || { echo "no VERSION_TEXT in Code/App/BuildVersion.h" >&2; exit 1; }
NAME="GZHNeo-$VERSION-linux-x86_64"
STAGE="$BUILD/package-stage"
PKG="$STAGE/$NAME"
rm -rf "$STAGE"
cmake --install "$BUILD" --prefix "$PKG" > "$BUILD/package-install.log" 2>&1 ||
	{ tail -n 20 "$BUILD/package-install.log" >&2; exit 1; }

# --- Libraries the system does not have: one copy in lib/, the shader compiler linked into the program folders ---
mkdir -p "$PKG/lib" "$PKG/licenses"
SDL_CMAKE="$(cached SDL3_DIR)"
SDL_PREFIX="${SDL_CMAKE%/lib*/cmake/SDL3}"
DXC_PREFIX="$(cached GZH_DXC_LIBRARY_PREFIX)"
DXC_LIBRARY="$DXC_PREFIX/lib/libdxcompiler.so"
[ -f "$SDL_PREFIX/lib/libSDL3.so.0" ] || { echo "libSDL3.so.0 not found below $SDL_PREFIX" >&2; exit 1; }
[ -f "$DXC_LIBRARY" ] || { echo "shader compiler not found (GZH_DXC_LIBRARY_PREFIX)" >&2; exit 1; }
cp -L "$SDL_PREFIX/lib/libSDL3.so.0" "$PKG/lib/libSDL3.so.0"
cp -L "$DXC_LIBRARY" "$PKG/lib/libdxcompiler.so"
for d in Generals ZeroHour Editors; do
	[ -d "$PKG/$d" ] && ln -sfn ../lib/libdxcompiler.so "$PKG/$d/libdxcompiler.so"
done

# --- Licence texts of what is linked in or shipped -------------------------------------------------------------
licence() { # <name in licenses/> <file>
	[ -f "$2" ] || { echo "licence text missing: $2" >&2; exit 1; }
	cp "$2" "$PKG/licenses/$1"
}
DXTEX="$(cached GZH_DIRECTXTEX_PREFIX)"
VKDEPS="$(cached GZH_VKDEPS_PREFIX)"
licence SDL3.txt "$SDL_PREFIX/share/licenses/SDL3/LICENSE.txt"
licence DirectXShaderCompiler-LLVM.txt "$DXC_PREFIX/LICENSE-LLVM.txt"
licence DirectXShaderCompiler-MS.txt "$DXC_PREFIX/LICENSE-MS.txt"
for n in DirectXTex DirectXMath DirectX-Headers; do
	licence "$n.txt" "$DXTEX/licenses/$n"
done
licence Vulkan-Headers.md "$VKDEPS/Vulkan-Headers/LICENSE.md"
for f in "$VKDEPS"/Vulkan-Headers/LICENSES/*.txt; do
	licence "Vulkan-Headers-$(basename "$f")" "$f"
done
licence volk.md "$VKDEPS/volk/LICENSE.md"
licence VulkanMemoryAllocator.txt "$VKDEPS/VulkanMemoryAllocator/LICENSE.txt"
licence Monocypher.md "$ROOT/Code/Core/Monocypher/LICENCE.md"
licence OpenLibm.md "$ROOT/Code/Core/LogicMath/openlibm/LICENSE.md"

cp "$HERE/package/README.md" "$PKG/README.md"
find "$PKG" -type f \( -name 'GZHNeo' -o -name 'GZHNeoZH' -o -name 'MapEditor' -o -name 'GuiEditor' -o -name 'Babylon' \
	-o -name '*.so' -o -name '*.so.*' \) -exec strip --strip-unneeded {} +

check "$PKG" "$BUILD"

# The data of the two games is the same: stored once, as hard links.
python3 -I - "$PKG" <<'PY'
import hashlib, os, sys
first = {}
for folder, _, names in os.walk(sys.argv[1]):
    for name in sorted(names):
        path = os.path.join(folder, name)
        if os.path.islink(path) or "ProjectData" not in path:
            continue
        with open(path, "rb") as f:
            key = hashlib.sha256(f.read()).digest()
        if key in first:
            os.remove(path)
            os.link(first[key], path)
        else:
            first[key] = path
PY

ARCHIVE="$OUT/$NAME.tar.xz"
echo "Packing $ARCHIVE ..."
tar -C "$STAGE" --owner=0 --group=0 --sort=name -cf - "$NAME" | xz -T0 > "$ARCHIVE.part"
mv "$ARCHIVE.part" "$ARCHIVE"
echo "Done: $ARCHIVE ($(du -h "$ARCHIVE" | cut -f1))"
[ -d "$PKG/Editors" ] || echo "Note: without editors (Qt 6 not found)."
