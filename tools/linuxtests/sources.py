#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Read the source lists of the engine libraries from their CMakeLists (tools/linuxtests/run.sh).

So there is no second list for the Linux test run that could fall behind
the CMake version. Also takes later target_sources() lines into account.

These CMakeLists are under Code/
instead of duplicated in both trees. The mirror lays both sources on top of each other, so the paths
below tree/ stay the same -- reading continues from the mirror.
"""
import os, re, sys

LIBS = ("Core/WWMath",
        "Core/LogicMath",
        "Core/WWLib",
        "Core/WWDebug",
        "Core/WWSaveLoad",
        # WWDownload is removed
        "Core/Compression")


def sources(cmake_text):
    out = []
    # The closing parenthesis may be indented (formerly for WWDownload, whose add_library
    # sat one level deeper). Without \s* the search did not find the end of the list.
    m = re.search(r"add_library\([^\n]*\n(.*?)\n\s*\)", cmake_text, re.S)
    if m:
        out += m.group(1).split("\n")
    for extra in re.finditer(r"target_sources\([^)]*?PRIVATE(.*?)\)", cmake_text, re.S):
        out += extra.group(1).split("\n")
    return [f.strip() for f in out if f.strip() and not f.strip().startswith("#")]


def main():
    tree = sys.argv[1]
    for sub in LIBS:
        p = os.path.join(tree, sub, "CMakeLists.txt")
        if not os.path.isfile(p):
            sys.stderr.write("missing: %s\n" % p)
            return 1
        with open(p, errors="replace") as fh:
            for f in sources(fh.read()):
                full = os.path.join(tree, sub, f)
                if os.path.exists(full):
                    print(full)
    return 0


if __name__ == "__main__":
    sys.exit(main())
