#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Vulkan check without Windows: all shader variants with DXC to SPIR-V,
# spirv-val and binding ranges (shader_spirv.py), then every module loaded in a Vulkan device with the
# validation layer (modulpruefung.cpp; Mesa lavapipe in the cloud environment), finally the ray query
# probe (rayquery_probe.cpp; skipped with a clear line when the device has no ray queries).
#
# Usage:   tools/vulkan/pruefen.sh [work dir]     (default ${TMPDIR:-/tmp}/cnc-vulkan)
# Exit code 0: all fine. Prerequisites: tools/linux_einrichten.sh (DXC unter /opt,
# Wine, spirv-tools, libvulkan-dev, mesa-vulkan-drivers, vulkan-validationlayers).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-${TMPDIR:-/tmp}/cnc-vulkan}"
mkdir -p "$OUT"
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-cnc}" WINEDEBUG="${WINEDEBUG:--all}"

rm -rf "$OUT/spirv"
python3 "$HERE/shader_spirv.py" --out "$OUT/spirv" || exit 1
g++ -std=c++20 -O1 -Wall -Wextra -Werror -o "$OUT/modulpruefung" "$HERE/modulpruefung.cpp" -lvulkan || exit 2
"$OUT/modulpruefung" "$OUT/spirv" || exit 1
g++ -std=c++20 -O1 -Wall -Wextra -Werror -o "$OUT/rayquery_probe" "$HERE/rayquery_probe.cpp" -lvulkan || exit 2
"$OUT/rayquery_probe" "$OUT/spirv"
rc=$?
# Exit code 3 of the probe: the device offers no ray queries (a line says why); not an error.
[ "$rc" = 3 ] && rc=0
exit "$rc"
