#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Builds the layout model and the core of the GUI editor (Code/Tools/Editors/GuiEditor/Model, Core), the tests (Code/Tests/GuiEditorTests)
# and the command-line tool WndTool on Linux, and puts the test layouts from tools/wine/testdaten
# (gen_wnd.py) into <work folder>/wnd.
#
#   tools/guieditor/linux_build.sh [--sanitize | --mingw] [work folder]
#
#   (none)      native with g++ and strict warnings (-Werror)
#   --sanitize  native with clang, AddressSanitizer and UBSan
#   --mingw     Windows programs with the MinGW cross compiler, to run under Wine
#
# Then:  <work folder>/GuiEditorTests <work folder>/wnd
# Exit code 0 on success.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
MODE=native
case "${1:-}" in
	--sanitize) MODE=sanitize; shift ;;
	--mingw) MODE=mingw; shift ;;
esac
WORK="${1:-${TMPDIR:-/tmp}/cnc-guieditor-$MODE}"
mkdir -p "$WORK/obj"

EXE=""
LINK=()
case $MODE in
	native)   CXX=g++; OPT=(-O1 -g) ;;
	sanitize) CXX=clang++; OPT=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer) ;;
	mingw)    CXX=x86_64-w64-mingw32-g++; OPT=(-O1); EXE=.exe; LINK=(-static) ;;
esac
STRICT=(-std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -I "$ROOT/Code/Tools/Editors/GuiEditor"
	-I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore")

objs=()
pids=()
build() {	# source, object name, switches...
	local src=$1 name=$2; shift 2
	"$CXX" "${OPT[@]}" "$@" -c "$src" -o "$WORK/obj/$name.o" 2> "$WORK/obj/$name.log" &
	pids+=($!)
	objs+=("$WORK/obj/$name.o")
}
for f in WndLayout WndCheck; do
	build "$ROOT/Code/Tools/Editors/GuiEditor/Model/$f.cpp" "model_$f" "${STRICT[@]}"
done
for f in WndEdit WndArrange WndScheme WndDiff Document; do
	build "$ROOT/Code/Tools/Editors/GuiEditor/Core/$f.cpp" "core_$f" "${STRICT[@]}"
done
# The game's reading rules that work without the engine.
build "$ROOT/Code/Core/EngineCore/Engine/WndFields.cpp" "engine_WndFields" -std=c++20 -w -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore"
build "$ROOT/Code/Tests/GuiEditorTests/GuiEditorTests.cpp" "tests" "${STRICT[@]}"
build "$ROOT/Code/Tools/Editors/GuiEditor/Tool/WndTool.cpp" "tool" "${STRICT[@]}"
fail=0
for p in "${pids[@]}"; do wait "$p" || fail=1; done
if [ $fail != 0 ]; then
	cat "$WORK"/obj/*.log
	exit 1
fi
lib=("$WORK/obj/model_WndLayout.o" "$WORK/obj/model_WndCheck.o" "$WORK/obj/core_WndEdit.o" "$WORK/obj/core_WndScheme.o"
	"$WORK/obj/core_WndDiff.o" "$WORK/obj/core_WndArrange.o" "$WORK/obj/core_Document.o"
	"$WORK/obj/engine_WndFields.o")
"$CXX" "${OPT[@]}" -o "$WORK/GuiEditorTests$EXE" "$WORK/obj/tests.o" "${lib[@]}" "${LINK[@]}"
"$CXX" "${OPT[@]}" -o "$WORK/WndTool$EXE" "$WORK/obj/tool.o" "${lib[@]}" "${LINK[@]}"

# Test layouts as the game reads them under Wine.
rm -rf "$WORK/wnd" && mkdir -p "$WORK/wnd"
python3 - "$ROOT/tools/wine/testdaten" "$WORK/wnd" <<'PY'
import os, sys
sys.path.insert(0, sys.argv[1])
import gen_wnd
for rel, text in gen_wnd.window_files().items():
    path = os.path.join(sys.argv[2], rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(text.replace('\r\n', '\n').replace('\n', '\r\n').encode('latin-1'))
PY
echo "Fertig: $WORK/GuiEditorTests$EXE, $WORK/WndTool$EXE, Testlayouts in $WORK/wnd"
