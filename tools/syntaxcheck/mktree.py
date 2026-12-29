#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Builds a symlink mirror of a source tree for the syntax check:
every file as a symlink under its original name and its lower-case name; directories
additionally under lower-case names. Real files already patched in the mirror
(not a symlink) are kept.

Since phase 7 of the alignment the libraries that are byte-identical in both games
live under Code/, the rest under <tree>/Code. So the
script is called twice for the same mirror (see setup.sh): first Code/, then
<tree>/Code. An existing entry is never overwritten -- the first
call wins. The two sources do not overlap (what is under Code/ is in
no tree any more; tools/mdsync/treediff.py --overlap checks that), so the order
decides nothing; it is only fixed so that the mirror stays reproducible.
Since phase 7 part 3 Code/ also fills parts of GameEngine and GameEngineDevice: in the mirror
under tree/GameEngine the common and the tree-specific folders stand side by side again.
Code/Tools faellt wie <Baum>/Code/Tools unter SKIP."""
import os, sys
SRC = os.path.abspath(sys.argv[1])
DST = os.path.abspath(sys.argv[2])
SKIP = {'.git', 'build', 'build-x64', 'Tools'}
for dirpath, dirnames, filenames in os.walk(SRC):
    dirnames[:] = [d for d in dirnames if d not in SKIP]
    rel = os.path.relpath(dirpath, SRC)
    dst_dir = DST if rel == '.' else os.path.join(DST, rel)
    os.makedirs(dst_dir, exist_ok=True)
    base = os.path.basename(dst_dir)
    low = os.path.join(os.path.dirname(dst_dir), base.lower())
    if base.lower() != base and not os.path.lexists(low):
        try: os.symlink(base, low)
        except OSError: pass
    for fn in filenames:
        src = os.path.join(dirpath, fn)
        for name in {fn, fn.lower()}:
            dst = os.path.join(dst_dir, name)
            if not os.path.lexists(dst):
                os.symlink(src, dst)
print("tree ok")
