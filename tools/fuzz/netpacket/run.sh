#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Net packet tests: round trip of all command types against golden.txt and fuzzing of NetPacket
# (MinGW build, runs under Wine; mirror and libraries from tools/linuxtests/run.sh), or with --native the
# Linux build of the same test (clang with ASan/UBSan, without Wine).
#
# Usage:  tools/fuzz/netpacket/run.sh [--native] [iterations] [--write-golden]
#   --native     round trip against golden.txt, leaks and fuzzing with the native build. No differential
#                test: the reference copies WideChar by its size, which is 4 bytes there and 2 on the wire.
#   iterations   fuzz inputs (default 200000; 0 = round trip only)
#   NETPACKET_DIFF=<n>  sequences in the differential test against the EA reference (default 2000, 0 = off)
#   --write-golden  rewrite golden.txt from the current state (only after an intended
#                   format change, look at the difference first)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
LT="$ROOT/tools/linuxtests"
OUT="${LINUXTESTS_DIR:-${TMPDIR:-/tmp}/cnc-linuxtests}"
NATIVE=0
[ "${1:-}" = --native ] && { NATIVE=1; shift; }
ITER="${1:-200000}"
EXTRA="${2:-}"
DIFF="${NETPACKET_DIFF:-2000}"	# sequences in the differential test (0 = off)
CXX=x86_64-w64-mingw32-g++
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)

if [ $NATIVE = 1 ]; then
	D="${TMPDIR:-/tmp}/cnc-netpacket-native"
	[ -n "${LINUXTESTS_DIR:-}" ] && D="$LINUXTESTS_DIR/netpacket-native"
	rm -rf "$D" && mkdir -p "$D/obj" || exit 1
	C="$ROOT/Code"
	G="$C/GameEngine"
	CXX=clang++
	FLAGS=(-std=c++20 -w -O1 -g -pthread -mavx2 -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks
		-fsanitize=address,undefined -fno-sanitize-recover=undefined -DDISABLE_MEMORYPOOL_STACKTRACE -DIG_DEBUG_STACKTRACE
		-I "$G" -I "$C/Core/EngineCore" -I "$C/Core" -I "$C/Renderer" -I "$C/Core/WWLib" -I "$C/Core/WWMath"
		-I "$C/Core/WWDebug" -I "$C/Core/WWSaveLoad" -I "$C/Core/Compression" -I "$C/Platform")
	# the engine building blocks as an archive: the pool stubs replace some of its objects
	for f in "$C"/Core/EngineCore/Engine/*.cpp; do
		printf '%s\0' "$f"
	done | (cd "$D/obj" && xargs -0 -n 1 -P "$(nproc)" $CXX "${FLAGS[@]}" -c) || { echo "EngineCore does not compile"; exit 1; }
	ar rcs "$D/libenginecore.a" "$D"/obj/*.o || exit 1
	# -fno-rtti: the link stubs define key functions of module classes whose base classes are not linked
	$CXX "${FLAGS[@]}" -fno-rtti -o "$D/NetPacketTests" "$HERE/NetPacketTests.cpp" "$HERE/net_stubs.cpp" \
		"$G"/GameNetwork/{NetPacket,NetCommandMsg,NetCommandRef,NetCommandList,NetCommandWrapperList,GameMessageParser,NetworkUtil}.cpp \
		"$G"/Common/Replay/MessageStream.cpp "$G"/Common/System/{NameKeyGenerator,AsciiString,UnicodeString}.cpp \
		"$LT/poolstubs.cpp" "$D/libenginecore.a" -lz -DGZH_NO_PACKET_DIFF || { echo "building NetPacketTests failed"; exit 1; }
	ARGS=("$HERE/golden.txt")
	[ "$EXTRA" = "--write-golden" ] && { echo "golden.txt is written by the Windows build only"; exit 2; }
	[ "$ITER" != "0" ] && ARGS+=(--fuzz "$ITER")
	"$D/NetPacketTests" "${ARGS[@]}"
	exit $?
fi

# mirror and libengine.a as in the unit test run; if they are missing, build there first
if [ ! -f "$OUT/libengine.a" ] || [ ! -d "$OUT/mirror/tree" ]; then
	"$LT/run.sh" >/dev/null 2>&1 || { echo "tools/linuxtests/run.sh failed"; exit 1; }
fi
# bring the mirror up to date (it is a copy of Code/)
SYNTAXCHECK_DIR="$OUT/mirror" SYNTAXCHECK_SHARED="$ROOT/Code" "$ROOT/tools/syntaxcheck/setup.sh" >/dev/null || exit 1
T="$OUT/mirror/tree"
G="$T/GameEngine"
INC="-I $LT/shim -I $OUT/sysalias -I $OUT/mirror/shim -I $OUT/mirror/shim2/anchor/a/b/c
     -I $T/GameEngine -I $T/Core/EngineCore -I $T/Platform
     -I $T/Core -I $T/Renderer -I $T/Core/WWLib
     -I $T/Core/WWMath -I $T/Core/WWDebug
     -I $T/Core/WWSaveLoad -I $T/Core -I $T/Core/Compression"
# -fsanitize=bounds in trap mode: index errors on fixed-size arrays abort (without a runtime library)
FLAGS="-std=c++20 -w -O1 -g -DWIN32 -D_WINDOWS -DNOMINMAX -D_WIN32_WINNT=0x0A00 -D_cdecl=__cdecl -include bits/stdc++.h
       -fsanitize=bounds -fsanitize-undefined-trap-on-error"

# Reference for the differential test: serialisation of NetPacket before the rewrite (EA code with the
# fixes), as a copy in referenz/ (state of commit bc8042d7, so that the test
# runs without history). Renamed textually to RefNetPacket (whole words; NetPacketRouter* stays),
# own include guard.
REF="$OUT/netref"
mkdir -p "$REF"
RENAME_SED='s/\bNetPacket(List|ListIter)?\b/RefNetPacket\1/g'
cat "$HERE/referenz/NetPacket.h" \
	| sed -E -e 's/__NETPACKET_H/__REF_NETPACKET_H/g' -e '/#pragma once/d' -e 's#"NetworkDefs.h"#"GameNetwork/NetworkDefs.h"#' \
	  -e "$RENAME_SED" > "$REF/NetPacket_ref.h" || exit 1
cat "$HERE/referenz/NetPacket.cpp" \
	| sed -E -e 's#"GameNetwork/NetPacket.h"#"NetPacket_ref.h"#' -e 's#"GameNetwork/NetworkUtil.h"#"GameNetwork/networkutil.h"#' \
	  -e "$RENAME_SED" > "$REF/NetPacket_ref.cpp" || exit 1

$CXX $FLAGS $INC -I "$REF" -c "$REF/NetPacket_ref.cpp" -o "$REF/NetPacket_ref.o" || { echo "reference does not compile"; exit 1; }
SRC="$HERE/NetPacketTests.cpp $HERE/NetPacketDiff.cpp $REF/NetPacket_ref.o $HERE/net_stubs.cpp
     $G/GameNetwork/NetPacket.cpp $G/GameNetwork/NetCommandMsg.cpp $G/GameNetwork/NetCommandRef.cpp
     $G/GameNetwork/NetCommandList.cpp $G/GameNetwork/NetCommandWrapperList.cpp $G/GameNetwork/GameMessageParser.cpp $G/GameNetwork/NetworkUtil.cpp
     $G/Common/Replay/MessageStream.cpp $G/Common/System/NameKeyGenerator.cpp
     $G/Common/System/AsciiString.cpp $G/Common/System/UnicodeString.cpp $LT/poolstubs.cpp"
$CXX $FLAGS $INC -I "$REF" -o "$OUT/NetPacketTests.exe" $SRC "$OUT/libengine.a" -lz -lwinmm -lws2_32 \
	-static -static-libgcc -static-libstdc++ || { echo "building NetPacketTests failed"; exit 1; }

export WINEPREFIX="${WINEPREFIX:-$OUT/wineprefix}"
export WINEDEBUG=-all
# Wine 9.0 aborts ("free(): invalid pointer") whenever TMPDIR is set, whatever its value; work dirs are derived above.
unset TMPDIR
ARGS="$HERE/golden.txt"
[ "$EXTRA" = "--write-golden" ] && ARGS="$ARGS --write-golden"
[ "$ITER" != "0" ] && ARGS="$ARGS --fuzz $ITER"
[ "$DIFF" != "0" ] && ARGS="$ARGS --diff $DIFF"
# Wine puts a Unix working directory on Z:, so absolute Unix paths work directly
"$WINE" "$OUT/NetPacketTests.exe" $ARGS
