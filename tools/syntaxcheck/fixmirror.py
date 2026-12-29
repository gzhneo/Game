#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Patches copies of the mirror headers until clang reports no 'undeclared identifier'
errors any more (MSVC two-phase lookup in templates; for the syntax check only)."""
import os, re, subprocess, sys, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
SCR = os.environ.get('SYNTAXCHECK_DIR', os.path.join(os.environ.get('TMPDIR','/tmp'), 'cnc-syntaxcheck'))
target = sys.argv[1]
TREE = os.path.join(SCR, 'tree')


def in_mirror(f):
    """Path of a reported file in the mirror, None for one outside (system headers, the repository's shim)."""
    p = os.path.normpath(os.path.join(TREE, f))	# an absolute path stays as it is
    return p if p.startswith(TREE + os.sep) else None


def read(f):
    if os.path.islink(f):
        real = os.path.realpath(f); os.unlink(f); shutil.copy(real, f)
    with open(f, encoding='latin-1', newline='') as h:
        return h.read().split('\n')


def write(f, lines):
    with open(f, 'w', encoding='latin-1', newline='') as h:
        h.write('\n'.join(lines))


for it in range(40):
    p = subprocess.run([os.path.join(HERE, 'check.sh'), target], capture_output=True, text=True)
    errs = re.findall(r'^(\S+):(\d+):(\d+): error: use of undeclared identifier', p.stderr, re.M)
    enums = re.findall(r'^(\S+):(\d+):(\d+): error: ISO C\+\+ forbids forward references', p.stderr, re.M)
    for f, l, c in set(enums):
        f = in_mirror(f)
        if f is None:
            continue
        lines = read(f)
        if ';' in lines[int(l)-1] and ':' not in lines[int(l)-1]:
            lines[int(l)-1] = lines[int(l)-1].replace(';', ' : int;', 1)
            write(f, lines)
    if enums:
        print("enum", len(enums)); continue
    if not errs:
        print(p.stderr[-4000:] if p.returncode else "clean")
        break
    # per file only the first error per line, inserted from back to front
    byfile = {}
    for f, l, c in errs:
        byfile.setdefault(f, []).append((int(l), int(c)))
    for f, poss in byfile.items():
        f = in_mirror(f)
        if f is None:
            continue
        lines = read(f)
        for l, c in sorted(set(poss), reverse=True):
            s = lines[l-1]
            lines[l-1] = s[:c-1] + 'this->' + s[c-1:]
        write(f, lines)
    print("iter", it, {k: len(v) for k, v in byfile.items()})
