#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Bug hunt with clang: all files under Code/ with selected warnings that almost always show real
# errors (swapped memset arguments, sizeof on pointers, delete on void*, delete/delete[]
# mixed up, missing return, self-assignment, wrong parenthesising, ...). List of warnings in
# befunde_warnungen.txt. Output: one "file|message" per finding without line number, sorted. The editor models
# (MapEditorTests, GuiEditorTests, BabylonTests) are checked strictly with g++ and clang by the gate, RenderUnitTests
# needs DirectXTex; those four are missing here. A file with errors is a finding of its own ("does not compile here"):
# clang reports no warnings after a fatal error.
#
# Usage: tools/syntaxcheck/befunde.sh <output file>   (build the mirror with setup.sh first)
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${SYNTAXCHECK_DIR:=${TMPDIR:-/tmp}/cnc-syntaxcheck}"
export SYNTAXCHECK_DIR
SYNTAXCHECK_WARNINGS="$(cat "$HERE/befunde_warnungen.txt")"
export SYNTAXCHECK_WARNINGS
(cd "$ROOT/Code" && find Core Renderer GameEngine Platform App Tests \( -name '*.cpp' -o -name '*.CPP' \) \
		-not -path 'Platform/SdlDevice/*' -not -path 'Platform/SoftwareAudio/*' -not -path 'Tests/SoftwareAudioTests/*' -not -path 'App/Posix*' -not -path 'Tests/SdlDeviceTests/*' \
		-not -path 'Tests/MapEditorTests/*' -not -path 'Tests/GuiEditorTests/*' -not -path 'Tests/BabylonTests/*' -not -path 'Tests/RenderUnitTests/*' | LC_ALL=C sort) \
	| tr '\n' '\0' \
	| xargs -0 -P "$(nproc)" -I{} bash -c '"$0/check.sh" "$1" 2>&1 | grep -E "(warning|error):"' "$HERE" {} \
	| sed -E "s#^$SYNTAXCHECK_DIR/tree/##; s#^([^:]+):[0-9]+:[0-9]+: warning: #\1|#; s#^([^:]+):[0-9]+:[0-9]+: (fatal )?error: .*#\1|does not compile here#" \
	| awk -F'|' '{ print tolower($1) "|" $2 }' \
	| LC_ALL=C sort -u > "$1"
