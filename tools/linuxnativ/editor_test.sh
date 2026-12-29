#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Self-tests of the map editor and the GUI editor with the engine: a native build with BUILD_MAPEDITOR_APP
# draws the 3D view and the window layouts into the editors' X11 windows under Xvfb (Mesa lavapipe), with
# generated test data.
#
# Usage:   tools/linuxnativ/editor_test.sh <build folder> [work folder]
#     default work folder: $TMPDIR/gzh-editor-test; pictures and logs stay there
# Exit status 0 if both self-tests pass, or if the build has no editors (Qt 6 not installed).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
[ $# -ge 1 ] || { sed -n 6,13p "$0" | sed 's/^# \{0,1\}//'; exit 2; }
EDITORS="$(cd "$1" && pwd)/Code/Tools/MapEditor" || exit 2
WORK="${2:-${TMPDIR:-/tmp}/gzh-editor-test}"

if [ ! -x "$EDITORS/MapEditor" ]; then
	echo "result: skipped, the build has no editors"
	exit 0
fi
command -v xvfb-run > /dev/null || { echo "missing tool: xvfb-run" >&2; exit 2; }

mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"
rm -rf "$WORK/mapdata" "$WORK/guidata" "$WORK/mapeditor" "$WORK/guieditor" "$WORK/config" "$WORK/userdata" "$WORK/runtime"
python3 "$ROOT/tools/mapeditor/testdaten.py" "$WORK/mapdata" > "$WORK/testdata.log" 2>&1 &&
	python3 "$ROOT/tools/wine/testdaten/generate.py" "$WORK/guidata" >> "$WORK/testdata.log" 2>&1 ||
	{ echo "FAIL test data -- $WORK/testdata.log"; exit 1; }

# Settings and user folder of its own, the user's stay untouched.
mkdir -p -m 700 "$WORK/config" "$WORK/userdata" "$WORK/runtime"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/userdata" XDG_RUNTIME_DIR="$WORK/runtime"
unset WAYLAND_DISPLAY QT_QPA_PLATFORM

fail=0
selftest() { # <program> <output folder> <data folder>
	local log="$WORK/$2.log"
	if timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" "$EDITORS/$1" --selftest "$WORK/$2" --data "$WORK/$3" > "$log" 2>&1 &&
		grep -q '^ok ' "$log"; then
		echo "ok $1: $(grep -E 'images, ' "$log" | tail -n 1)"
	else
		echo "FAIL $1 -- $log"
		grep -E '^FAIL|images, ' "$log" | head -n 10
		fail=1
	fi
}
selftest MapEditor mapeditor mapdata
selftest GuiEditor guieditor guidata
if [ $fail -eq 0 ]; then echo "result: both editors pass with the engine"; else echo "result: failure(s), see above"; fi
exit $fail
