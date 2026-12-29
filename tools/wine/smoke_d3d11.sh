#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Direct3D 11 smoke test under Wine without game data: device, flip swap chain, clear, read-back probe and
# D3DCompile of all shaders from Data/Shaders/sm4 (d3d11_smoke.cpp). Builds the test program with MinGW.
#
# Usage:   tools/wine/smoke_d3d11.sh [work dir]     (default ${TMPDIR:-/tmp}/cnc-wine)
# Exit code 0: device and read-back probe fine. Output also in <work dir>/smoke_d3d11.log.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/game_env.sh"
gzh_wine_only "Direct3D 11"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}}"
mkdir -p "$OUT"
CXX=x86_64-w64-mingw32-g++-posix
command -v $CXX >/dev/null || CXX=x86_64-w64-mingw32-g++
$CXX -std=c++20 -O1 -o "$OUT/d3d11_smoke.exe" "$HERE/d3d11_smoke.cpp" -ld3d11 -ldxgi -ld3dcompiler -ldxguid -luuid \
	-static -static-libgcc -static-libstdc++ -mconsole || exit 2
export WINEPREFIX="${WINEPREFIX_CNC:-$OUT/wineprefix}" WINEDEBUG="${WINEDEBUG:--all,err+all}"
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
N=$((100 + RANDOM % 800))
Xvfb ":$N" -screen 0 1280x720x24 >/dev/null 2>&1 &
XPID=$!
sleep 1
DISPLAY=":$N" timeout 120 "$WINE" "$OUT/d3d11_smoke.exe" "$(printf '%s' "$ROOT/Data/Shaders/sm4" | sed 's|^/|Z:\\|; s|/|\\|g')" 2>&1 | tee "$OUT/smoke_d3d11.log"
RC=${PIPESTATUS[0]}
kill $XPID 2>/dev/null
exit $RC
