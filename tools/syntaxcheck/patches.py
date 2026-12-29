#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Harness patches in the symlink mirror: MSVC peculiarities that clang does not accept.
Changes ONLY the mirror, never the repository."""
import os, sys, shutil
T = os.path.abspath(sys.argv[1])
def unlink_copy(rel):
    p = os.path.join(T, rel)
    if os.path.islink(p):
        real = os.path.realpath(p); os.unlink(p); shutil.copy(real, p)
    return p
def sub(rel, pairs):
    p = unlink_copy(rel)
    s = open(p, errors='replace').read()
    for a, b in pairs:
        s = s.replace(a, b)
    open(p, 'w').write(s)
W = 'Core/'
# clang and g++ in the MinGW target do not know structured exception handling (__try/__except).
# For the check the call without a guard is enough -- the exception path is not checked.
sub(W+'WWLib/thread.cpp', [("""		__try {
			tc->Thread_Function();
		} __except(tc->ExceptionHandler(GetExceptionCode(), GetExceptionInformation())) {};""",
                            """		tc->Thread_Function();	/* mirror: __try/__except removed */""")])
print("patches ok")
