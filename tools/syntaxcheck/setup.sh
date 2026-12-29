#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Rebuilds the syntax check mirror. Call again after changes in the repository.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
: "${SYNTAXCHECK_DIR:=${TMPDIR:-/tmp}/cnc-syntaxcheck}"
# Since phase 7 of the alignment the byte-identical libraries (WWDebug, WWLib, WWMath,
# WWSaveLoad, WWDownload, Compression, Lib/) live under Code/ instead of duplicated in both trees.
# The mirror takes in both sources, so all -I lists stay unchanged: under
# tree/Libraries/... a complete tree is there again. Checked for overlaps.
# Since phase 8 step 7 (2026-09-23) all code is under Code/, <tree>/Code no longer exists.
# SYNTAXCHECK_SOURCE is therefore only an optional second source folder (default: none).
: "${SYNTAXCHECK_SHARED:=$HERE/../../Code}"
mkdir -p "$SYNTAXCHECK_DIR"
rm -rf "$SYNTAXCHECK_DIR/tree"
python3 "$HERE/mktree.py"  "$SYNTAXCHECK_SHARED" "$SYNTAXCHECK_DIR/tree"
[ -n "${SYNTAXCHECK_SOURCE:-}" ] && python3 "$HERE/mktree.py" "$SYNTAXCHECK_SOURCE" "$SYNTAXCHECK_DIR/tree"
python3 "$HERE/mkalias.py" "$SYNTAXCHECK_DIR/tree"
python3 "$HERE/patches.py" "$SYNTAXCHECK_DIR/tree"
python3 "$HERE/gen_fwd.py" "$SYNTAXCHECK_DIR/tree" "$SYNTAXCHECK_DIR/shim"

# Shims for includes with backslash paths (Windows spelling)
mkdir -p "$SYNTAXCHECK_DIR/shim2/gameengine/include/common" "$SYNTAXCHECK_DIR/shim2/anchor/a/b/c"
printf '#include "Common/Debug.h"\n' > "$SYNTAXCHECK_DIR/shim2/gameengine/include/common/debug.h"
printf '#include "argv.h"\n'         > "$SYNTAXCHECK_DIR/shim/..\\wwlib\\argv.h"
printf '#include "rect.h"\n'         > "$SYNTAXCHECK_DIR/shim/..\\wwmath\\rect.h"
printf '#include "Lib/BaseType.h"\n' > "$SYNTAXCHECK_DIR/shim/Lib\\BaseType.h"
# Two-phase lookup in templates: add "this->" in the mirror, guided by clang.
# A handful of files is enough to touch all affected headers once.
export SYNTAXCHECK_DIR SYNTAXCHECK_SOURCE
for f in Common/renderdevice assetmgr render2d vertmaterial pointgr mesh segline sphereobj visrasterizer streak; do
  python3 "$HERE/fixmirror.py" "Renderer/WW3D2/$f.cpp" >/dev/null 2>&1 || true
done

# Vulkan headers and volk for the Vulkan files in WW3D2 (in vcpkg on Windows)
"$HERE/../vulkan/header_holen.sh" "$SYNTAXCHECK_DIR/vulkan"

echo "Mirror ready under $SYNTAXCHECK_DIR"
