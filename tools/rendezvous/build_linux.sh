#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Builds the rendezvous server gzh-rendezvous on Linux (or macOS) with g++/clang++, without CMake.
# Usage: tools/rendezvous/build_linux.sh [output file]   (default: ./gzh-rendezvous)
# Then: ./gzh-rendezvous --selftest ; for operation see Code/Tools/Server/Rendezvous/README.md
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${1:-./gzh-rendezvous}"
CXX="${CXX:-g++}"
E="$ROOT/Code/Core/EngineCore/Engine"
"$CXX" -std=c++20 -O2 -pthread -Wall -Wextra -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/Core" \
	"$ROOT/Code/Tools/Server/Rendezvous/main.cpp" "$E/Wire.cpp" "$E/Rendezvous.cpp" "$E/RendezvousServer.cpp" \
	"$E/InviteCode.cpp" "$E/NetAddress.cpp" "$E/AddressBudget.cpp" "$E/PacketSeal.cpp" "$E/Monocypher.cpp" -o "$OUT"
echo "gebaut: $OUT"
