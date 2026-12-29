#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Sourced by the game test scripts. The same script tests the Wine build or, with
# GZH_NATIVE=<CMake build folder> (presets linux-*), the native Linux game. Every start goes through
# tools/wine/run_game.sh; what else differs between the two is here.

if [ -n "${GZH_NATIVE:-}" ]; then
	[ -d "$GZH_NATIVE" ] || { echo "GZH_NATIVE: $GZH_NATIVE is not a folder" >&2; exit 2; }
	GZH_NATIVE="$(cd "$GZH_NATIVE" && pwd)"
	export GZH_NATIVE
fi

gzh_native() { [ -n "${GZH_NATIVE:-}" ]; }

# For the tests of what only exists on Windows.
gzh_wine_only() { # <what>
	gzh_native || return 0
	echo "$(basename "$0"): $1 does not exist natively; unset GZH_NATIVE to run it under Wine" >&2
	exit 2
}

# Folder for the test data of a script: beside the build that is tested.
gzh_work_dir() {
	if gzh_native; then echo "$GZH_NATIVE/game-tests"; else echo "${CNC_WINE_DIR:-${TMPDIR:-/tmp}/cnc-wine}"; fi
}

# The folder with Shaders and ProjectData of the build.
gzh_build_data() { # [wine build folder]
	if gzh_native; then echo "$GZH_NATIVE/GeneralsMD/Code/Main"; else echo "${1:-$(gzh_work_dir)}/game"; fi
}

# True if GZH_NATIVE is a debug build (assertions, debug log, leak report).
gzh_native_debug_build() { grep -q '^CMAKE_BUILD_TYPE:[A-Z]*=Debug$' "$GZH_NATIVE/CMakeCache.txt" 2>/dev/null; }

# Ends the script unless the build to test is a debug build.
gzh_require_debug_build() { # <wine build folder>
	if gzh_native; then
		[ -x "$GZH_NATIVE/GeneralsMD/Code/Main/GZHNeoZH" ] && gzh_native_debug_build && return 0
		echo "no native debug build in $GZH_NATIVE (preset linux-debug or linux-clang-debug)"
	else
		[ -f "$1/game/GZHNeoZH.exe" ] && return 0
		echo "no debug build in $1 (tools/wine/build_game.sh --debug)"
	fi
	exit 2
}

# The user data folder of a game run (Options.ini, Replays, Maps, Mods). Natively it lies in the data
# folder of the run, under Wine in the prefix.
gzh_user_folder() { # <data folder> <wine prefix> [game folder name]
	if gzh_native; then
		echo "$1/user"
	else
		echo "$2/drive_c/users/${WINEUSER_CNC:-$(id -un)}/Documents/GZH Neo/${3:-Zero Hour}"
	fi
}

# A path of this machine as the game takes it.
gzh_game_path() { if gzh_native; then printf '%s' "$1"; else printf 'Z:%s' "${1//\//\\}"; fi; }

# Removes what a run put into a data folder, before the folder is used by another build.
gzh_unlink_build() { # <data folder>
	rm -f "$1/GZHNeoZH.exe" "$1/GZHNeoZH" "$1/GZHNeo.exe" "$1/GZHNeo" "$1/Shaders" "$1/ProjectData" \
		"$1/libdxcompiler.so" "$1/dxcompiler.dll"
}

# Links files of the build into a data folder; existing files stay. A link to another build is set again,
# otherwise the old one would run silently. A real ProjectData folder in the data folder stays; what it
# lacks is linked file by file.
gzh_link_build() { # <build folder> <data folder> <name>...
	local G=$1 DATA=$2 n f
	shift 2
	for n in "$@"; do
		[ -e "$G/$n" ] || continue
		if [ -L "$DATA/$n" ]; then
			[ "$(readlink "$DATA/$n")" = "$G/$n" ] || ln -sfn "$G/$n" "$DATA/$n"
		elif [ ! -e "$DATA/$n" ]; then
			ln -s "$G/$n" "$DATA/$n"
		elif [ "$n" = ProjectData ] && [ -d "$DATA/$n" ]; then
			(cd "$G/$n" && find . -type f) | while read -r f; do
				if [ -L "$DATA/$n/$f" ]; then
					[ "$(readlink "$DATA/$n/$f")" = "$G/$n/$f" ] || ln -sfn "$G/$n/$f" "$DATA/$n/$f"
				elif [ ! -e "$DATA/$n/$f" ]; then
					mkdir -p "$(dirname "$DATA/$n/$f")" && ln -s "$G/$n/$f" "$DATA/$n/$f"
				fi
			done
		fi
	done
}

# HardwareHint = no in Options.ini and Settings.ini of a user folder: the CPU hint dialog otherwise waits
# for a click. Only this line is set or added; existing values and line endings stay.
# CNC_HARDWARE_HINT=1 leaves the files untouched (for testing the hint).
gzh_hardware_hint() { # <user folder>
	[ -n "${CNC_HARDWARE_HINT:-}" ] && return 0
	python3 - "$1/Options.ini" <<'PYEOF'
import os, re, sys
p = sys.argv[1]
os.makedirs(os.path.dirname(p), exist_ok=True)
b = open(p, 'rb').read() if os.path.exists(p) else b''
eol = b'\r\n' if b'\r\n' in b or not b else b'\n'
if re.search(rb'(?im)^[ \t]*HardwareHint[ \t]*=', b):
    n = re.sub(rb'(?im)^([ \t]*HardwareHint[ \t]*=)[^\r\n]*', rb'\1 no', b)
else:
    n = b + (b'' if not b or b.endswith(b'\n') else eol) + b'HardwareHint = no' + eol
if n != b:
    open(p, 'wb').write(n)
# Since Settings.ini exists the game only reads there (Options.ini only on the first start): set
# [General] HardwareHint = no there.
s = os.path.join(os.path.dirname(p), 'Settings.ini')
if os.path.exists(s):
    b = open(s, 'rb').read()
    eol = b'\r\n' if b'\r\n' in b else b'\n'
    m = re.search(rb'(?im)^[ \t]*\[[ \t]*General[ \t]*\][ \t]*(?=\r?$)', b)
    if re.search(rb'(?im)^[ \t]*HardwareHint[ \t]*=', b):
        n = re.sub(rb'(?im)^([ \t]*HardwareHint[ \t]*=)[^\r\n]*', rb'\1 no', b)
    elif m:
        n = b[:m.end()] + eol + b'HardwareHint = no' + b[m.end():]
    else:
        n = b + (b'' if not b or b.endswith(b'\n') else eol) + eol + b'[General]' + eol + b'HardwareHint = no' + eol
    if n != b:
        open(s, 'wb').write(n)
PYEOF
}
