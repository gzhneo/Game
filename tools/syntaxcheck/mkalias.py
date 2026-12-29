#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Adds to the mirror a symlink for every include spelling used in the sources
(Windows includes are case-insensitive, Linux is not)."""
import os, re, sys
T = os.path.abspath(sys.argv[1])
spellings = set()
inc = re.compile(r'#\s*include\s*[<"]([^">]+)[">]')
for dirpath, dirnames, filenames in os.walk(T):
    dirnames[:] = [d for d in dirnames if not os.path.islink(os.path.join(dirpath, d))]
    for fn in filenames:
        p = os.path.join(dirpath, fn)
        if not fn.lower().endswith(('.h', '.hpp', '.cpp', '.inl')): continue
        try: text = open(p, errors='replace').read()
        except OSError: continue
        for m in inc.finditer(text):
            spellings.add(m.group(1).replace('\\', '/'))
made = 0
# index of all files per directory by lower-case name
index = {}
for dirpath, dirnames, filenames in os.walk(T):
    dirnames[:] = [d for d in dirnames if not os.path.islink(os.path.join(dirpath, d))]
    index[dirpath] = {f.lower(): f for f in filenames}
for dirpath, files in list(index.items()):
    for sp in spellings:
        if '/' in sp: continue
        real = files.get(sp.lower())
        if real and real != sp:
            dst = os.path.join(dirpath, sp)
            if not os.path.lexists(dst):
                os.symlink(os.path.join(dirpath, real), dst); made += 1
print("aliases", made)

# Spellings with a subdirectory: resolve per include root.
#
# The resolution must be able to backtrack. For "WWLIB/ffactory.h" the loop below creates a
# real directory "WWLIB" (makedirs); if the correct "WWLib" sits next to it, there are two
# candidates that differ only in spelling. A plain next() took the
# first from os.listdir -- and so for "WWLib/RefCount.h" it hit the real directory one time,
# the half-empty alias shell another. Since a set was also iterated, the result depended on
# the hash order and thus on the content of the tree: the same source revision could compile
# 25 files in one run and not in the next. Therefore: iterate sorted (reproducible),
# try the exact spelling first and take the next candidate at a dead end.
ROOTS = [T, os.path.join(T, 'Core'), os.path.join(T, 'GameEngine'),
         os.path.join(T, 'Core/EngineCore'),
         os.path.join(T, 'Platform'), os.path.join(T, 'Core'), os.path.join(T, 'Renderer')]


def resolve(cur, parts):
    """Resolve a path in the mirror case-insensitively, with backtracking. None if it does not exist."""
    if not parts:
        return cur
    part, rest = parts[0], parts[1:]
    try:
        entries = os.listdir(cur)
    except OSError:
        return None
    # exact spelling first, then the remaining candidates in fixed order
    cands = [e for e in entries if e == part] + sorted(e for e in entries if e != part and e.lower() == part.lower())
    for e in cands:
        hit = resolve(os.path.join(cur, e), rest)
        if hit is not None:
            return hit
    return None


made2 = 0
for root in ROOTS:
    if not os.path.isdir(root): continue
    for sp in sorted(spellings):
        if '/' not in sp: continue
        dst = os.path.join(root, sp)
        if os.path.lexists(dst): continue
        cur = resolve(root, sp.split('/'))
        if cur is not None:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            if not os.path.lexists(dst):
                os.symlink(cur, dst); made2 += 1
print("path aliases", made2)
