#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Native Linux compile check: compiles every source file of a library with g++ and/or clang++ against
# the real tree (no mirror, no Windows headers, no -fpermissive, no -fms-extensions), prints "ok" or the
# first error per file and counts per library. Libraries that compile completely are archived
# (ar), as a static-library check.
#
#   build_core.sh [options] [library...]
#     libraries: wwdebug wwlib wwmath wwsaveload compression monocypher logicmath enginecore lib
#                common gamelogic gameclient gamenetwork posixdevice   (default: the Core libraries)
#                sdldevice (the SDL window package) sdlw3d (its renderer factories) app (the Linux entry);
#                these three need SDL3, found under GZH_SDL3_PREFIX (default: what linux_einrichten.sh installs)
#                softwareaudio (the software mixer behind XAudio2, needs SDL3) media (the sound manager and the video
#                player, needs the FFmpeg development packages)
#                ww3d2 (the renderer with its Vulkan layer) w3ddevice (the W3D device classes);
#                these and sdlw3d need DirectXTex (GZH_DIRECTXTEX_PREFIX) and the Vulkan headers, volk and the
#                memory allocator (GZH_VKDEPS_PREFIX), ww3d2 also FreeType and fontconfig
#     --cc g++|clang++|both   compiler (default both)
#     --out DIR               work folder (default $TMPDIR/gzh-linuxnativ)
#     --warn                  strict warnings (-Wall -Wextra -Wshadow -Wconversion), per-file count
#     --classes               also print the most frequent first error messages
#     --ids                   also print the names the failed files miss (undeclared identifiers and missing
#                             headers, from all errors, counted once per file)
#     --debug                 compile with -D_DEBUG (the Debug configuration of the CMake presets)
#     --quiet                 only the summary
#     -j N                    parallel jobs (default: number of CPUs)
# Exit status 0 if every selected file compiled and every selected library archived.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
C="$ROOT/Code"

if [ "${1:-}" = "--one" ]; then
	# worker: --one <cc> <lang> <objfile> <logfile> <warn> <source>
	cc="$2"; lang="$3"; obj="$4"; log="$5"; warn="$6"; src="$7"
	shift 7
	INC=(-I "$C/GameEngine" -I "$C/Core/EngineCore" -I "$C/Core" -I "$C/Renderer" -I "$C/Core/WWLib" -I "$C/Core/WWMath"
	     -I "$C/Core/WWDebug" -I "$C/Core/WWSaveLoad" -I "$C/Core/Compression")
	case "$src" in */GameLogic/*|*/GameClient/*|*/GameNetwork/*|*/Platform/*) INC+=(-I "$C/Platform") ;; esac
	case "$src" in */SdlDevice/*|*/W3DDevice/*|*/App/Posix*) INC+=(-I "$C/Platform" -I "${GZH_SDL3_PREFIX:-/opt/sdl3-3.4.22}/include" -I "$C/Core/WWDebug" -I "$C/App") ;; esac
	DEF=(-DDISABLE_MEMORYPOOL_STACKTRACE -DG_CODE_BASE)
	case "$src" in */Renderer/*|*/W3DDevice/*|*/SdlGameEngineW3D.cpp)
		INC+=(-I "$C/Platform" -I "$C/Core/Lib/dxcompat")
		R="$C/Renderer/WW3D2"
		for d in "" /Animation /Buffers /Effects /Material /Mesh /Render2D /Scene /System; do INC+=(-I "$R$d"); done
		DXTEX="${GZH_DIRECTXTEX_PREFIX:-/opt/directxtex-oct2025}"; VK="${GZH_VKDEPS_PREFIX:-/opt/vulkan-deps-1.4.357.0}"
		INC+=(-isystem "$DXTEX/include" -isystem "$VK/Vulkan-Headers/include" -I "$VK/volk" -isystem "$VK/VulkanMemoryAllocator/include")
		# shellcheck disable=SC2207
		INC+=($(pkg-config --cflags freetype2 fontconfig 2>/dev/null))
		DEF+=(-DGZH_RENDER_D3D11=0 -DGZH_RENDER_VULKAN=1) ;;
	esac
	# sound and video: the XAudio2 declarations of the software mixer and FFmpeg of the system
	case "$src" in */SoftwareAudio/*|*/XAudio2Device/*|*/VideoDevice/*|*/W3DDevice/*|*/SdlDevice/*|*/App/Posix*)
		INC+=(-I "$C/Platform" -I "$C/Platform/SoftwareAudio" -I "$C/Platform/SoftwareAudio/compat" -I "${GZH_SDL3_PREFIX:-/opt/sdl3-3.4.22}/include")
		# shellcheck disable=SC2207
		INC+=($(pkg-config --cflags libavcodec libavformat libavutil libswscale libswresample 2>/dev/null)) ;;
	esac
	# like the Windows build, the files of the device library see the system types ahead of BaseType.h
	case "$src" in */W3DDevice/*|*/XAudio2Device/*|*/VideoDevice/*|*/SdlGameEngineW3D.cpp) DEF+=(-include "$C/Platform/ForceOrder.h") ;; esac
	if [ "${GZH_DEBUG_BUILD:-0}" = 1 ]; then DEF+=(-D_DEBUG); else DEF+=(-DIG_DEBUG_STACKTRACE); fi
	if [ "$lang" = c ]; then
		CMD=("${cc/++/}" -std=c11 -O0 -c)
		[ "$cc" = "g++" ] && CMD=(gcc -std=c11 -O0 -c)
		[ "$cc" = "clang++" ] && CMD=(clang -std=c11 -O0 -c)
	else
		CMD=("$cc" -std=c++20 -O0 -pthread -c -fno-delete-null-pointer-checks -fno-strict-aliasing -fwrapv -ffp-contract=off)
	fi
	if [ "$warn" = 1 ]; then
		CMD+=(-Wall -Wextra -Wshadow -Wconversion)
	else
		CMD+=(-w)
	fi
	if "${CMD[@]}" "${DEF[@]}" "${INC[@]}" "$src" -o "$obj" > "$log" 2>&1; then
		if [ "$warn" = 1 ]; then n=$(grep -c 'warning:' "$log"); echo "ok ${n} $src"; else echo "ok 0 $src"; fi
	else
		echo "FAIL 0 $src"
	fi
	exit 0
fi

CCS="g++ clang++"
OUT="${TMPDIR:-/tmp}/gzh-linuxnativ"
WARN=0; CLASSES=0; IDS=0; QUIET=0; JOBS="$(nproc)"; LIBS=()
while [ $# -gt 0 ]; do
	case "$1" in
		--cc) case "$2" in both) CCS="g++ clang++" ;; g++|clang++) CCS="$2" ;; *) echo "unknown compiler $2"; exit 2 ;; esac; shift ;;
		--out) OUT="$2"; shift ;;
		--warn) WARN=1 ;;
		--classes) CLASSES=1 ;;
		--ids) IDS=1 ;;
		--quiet) QUIET=1 ;;
		--debug) export GZH_DEBUG_BUILD=1 ;;
		-j) JOBS="$2"; shift ;;
		-*) echo "unknown option $1"; exit 2 ;;
		*) LIBS+=("$1") ;;
	esac
	shift
done
[ ${#LIBS[@]} -eq 0 ] && LIBS=(wwdebug wwlib wwmath wwsaveload compression monocypher logicmath enginecore)

# Source files of a library: the files named in its CMake list, found by path prefix.
lib_sources() {
	case "$1" in
		wwdebug)     python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="wwdebug"{print $2}' ;;
		wwlib)       python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="wwlib"{print $2}' ;;
		wwmath)      python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="wwmath"{print $2}' ;;
		wwsaveload)  python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="wwsaveload"{print $2}' ;;
		compression) python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="compression"{print $2}' ;;
		logicmath)   python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="logicmath"{print $2}' ;;
		monocypher)  echo "$C/Core/Monocypher/monocypher.c" ;;
		enginecore)  python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/Core/EngineCore/' ;;
		# trig.h is part of BaseType.h and not self-contained by design
		lib)         ls "$C"/Core/Lib/*.h | grep -v '/trig.h$' ;;
		common)      python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/GameEngine/Common/' ;;
		gamelogic)   python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/GameEngine/GameLogic/' ;;
		gameclient)  python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/GameEngine/GameClient/' ;;
		gamenetwork) python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/GameEngine/GameNetwork/' ;;
		posixdevice) ls "$C"/Platform/PosixDevice/Common/*.cpp ;;
		sdldevice)   ls "$C"/Platform/SdlDevice/*/*.cpp | grep -v '/SdlGameEngineW3D\.cpp$' ;;
		sdlw3d)      ls "$C"/Platform/SdlDevice/Common/SdlGameEngineW3D.cpp ;;
		app)         ls "$C"/App/Posix*.cpp ;;
		softwareaudio) ls "$C"/Platform/SoftwareAudio/*.cpp ;;
		media)       ls "$C"/Platform/XAudio2Device/*.cpp "$C"/Platform/VideoDevice/FFmpeg/*.cpp ;;
		ww3d2)       python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '$1=="ww3d2"{print $2}' | grep -v '/WW3D2/D3D11/'
		             ls "$C"/Renderer/WW3D2/Render2D/fontraster.cpp ;;
		w3ddevice)   python3 "$ROOT/tools/wine/quellen.py" "$ROOT/Code" | awk '{print $2}' | grep '/Platform/W3DDevice/' | grep -v '/W3DMouse\.cpp$' ;;
		*) echo "unknown library $1" >&2; return 1 ;;
	esac
}

mkdir -p "$OUT"
total_fail=0
printf '%-12s %-8s %6s %6s %6s %6s  %s\n' library compiler files ok failed empty archive
for lib in "${LIBS[@]}"; do
	files="$OUT/$lib.files"
	lib_sources "$lib" > "$files" || exit 2
	for cc in $CCS; do
		d="$OUT/$lib-${cc/++/pp}"
		rm -rf "$d"; mkdir -p "$d"
		jobs_file="$d/jobs.txt"
		: > "$jobs_file"
		i=0
		while IFS= read -r src; do
			[ -z "$src" ] && continue
			i=$((i + 1))
			lang=cpp; case "$src" in *.c) lang=c ;; *.h) lang=h ;; esac
			if [ "$lang" = h ]; then
				# headers: self-contained check, compiled as a C++ translation unit including only the header
				stub="$d/$i.hdr.cpp"; printf '#include "%s"\n' "$src" > "$stub"
				printf '%s\0%s\0%s\0%s\0%s\0%s\0%s\0%s\0' --one "$cc" cpp "$d/$i.o" "$d/$i.log" "$WARN" "$stub" >> "$jobs_file"
			else
				printf '%s\0%s\0%s\0%s\0%s\0%s\0%s\0%s\0' --one "$cc" "$lang" "$d/$i.o" "$d/$i.log" "$WARN" "$src" >> "$jobs_file"
			fi
			printf '%s\t%s\n' "$i" "$src" >> "$d/index.txt"
		done < "$files"
		xargs -0 -n 8 -P "$JOBS" "$0" < "$jobs_file" > "$d/result.txt"
		nfiles=$(wc -l < "$d/index.txt")
		nok=$(grep -c '^ok' "$d/result.txt")
		nfail=$((nfiles - nok))
		archive="-"
		if [ "$nfail" -eq 0 ] && [ "$lib" != lib ]; then
			if ar rcs "$d/lib$lib.a" "$d"/*.o 2>/dev/null; then archive="ok"; else archive="FAILED"; total_fail=$((total_fail + 1)); fi
		elif [ "$lib" != lib ]; then
			archive="no"
		fi
		[ "$nfail" -gt 0 ] && total_fail=$((total_fail + nfail))
		# objects without any symbol: files that are guarded as Windows-only
		nempty=0
		for o in "$d"/*.o; do
			[ -f "$o" ] || continue
			[ -z "$(nm --defined-only "$o" 2>/dev/null | head -1)" ] && nempty=$((nempty + 1))
		done
		printf '%-12s %-8s %6d %6d %6d %6d  %s\n' "$lib" "$cc" "$nfiles" "$nok" "$nfail" "$nempty" "$archive"
		if [ "$QUIET" = 0 ]; then
			# per-file line: ok / first error
			while IFS=$'\t' read -r i src; do
				if grep -q " $src\$" "$d/result.txt" 2>/dev/null && grep -q "^FAIL .* ${src}\$" "$d/result.txt"; then
					msg=$(grep -m1 -E 'error|fatal' "$d/$i.log" | sed -e 's/^[^ ]*: //' | cut -c1-200)
					echo "  FAIL ${src#$ROOT/}: $msg"
				fi
			done < "$d/index.txt"
		fi
		if [ "$WARN" = 1 ]; then
			echo "  warnings: $(awk '$1=="ok"{s+=$2} END{print s+0}' "$d/result.txt") in the compiled files"
		fi
		if [ "$CLASSES" = 1 ] && [ "$nfail" -gt 0 ]; then
			echo "  first-error classes (count, message):"
			for log in "$d"/*.log; do grep -m1 -E 'error|fatal' "$log"; done 2>/dev/null \
				| sed -e 's/^[^ ]* //' -e "s/'[^']*'/'X'/g" -e 's/"[^"]*"/"X"/g' | sort | uniq -c | sort -rn | head -12 | sed 's/^/    /'
		fi
		if [ "$IDS" = 1 ] && [ "$nfail" -gt 0 ]; then
			echo "  missing names (files affected, name):"
			for log in "$d"/*.log; do
				grep -E "error" "$log" | sed -nE \
					-e "s/.*error: '([^']+)' (was not declared in this scope|does not name a type|has not been declared).*/\1/p" \
					-e "s/.*error: (use of undeclared identifier|unknown type name) '([^']+)'.*/\2/p" \
					-e "s/.*error: no (member|type) named '([^']+)' in the global namespace.*/\2/p" \
					-e "s/.*fatal error: '([^']+)' file not found.*/#include <\1>/p" \
					-e "s/.*fatal error: ([^:]+): No such file or directory.*/#include <\1>/p" \
					-e "s/.*error: '(::)?([A-Za-z_0-9]+)' has not been declared.*/\2/p" | sort -u
			done | sort | uniq -c | sort -rn | head -${IDS_TOP:-40} | sed 's/^/    /'
		fi
	done
done
echo "result: $total_fail failure(s)"
[ "$total_fail" -eq 0 ]
