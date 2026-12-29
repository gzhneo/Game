#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Checks an unpacked or staged Linux package (tools/linuxnativ/package.sh).

  package_check.py <package folder> <source folder> [build folder]

Fails on
  - a file that is neither a program, a library, a licence or a document nor byte for byte the project's own file
    under Data/ at the matching place (so neither game data of EA nor test data can be in the package),
  - a library search path of a program or library that is not relative to it ($ORIGIN),
  - a symbolic link that leaves the package,
  - a path of the source or build folder inside any file.
"""
import filecmp
import os
import subprocess
import sys

PROGRAMS = {
    "Generals/GZHNeo", "ZeroHour/GZHNeoZH", "Editors/MapEditor", "Editors/GuiEditor", "Editors/Babylon",
    "Editors/libMapEditorEngine.so", "lib/libSDL3.so.0", "lib/libdxcompiler.so",
}
DOCUMENTS = {"README.md", "LICENSE.md", "NOTICE.md", "ASSET_CREDITS.md"}
# folder in the package below a program folder -> folder under Data/
DATA = {
    "Shaders": "Shaders",
    "ProjectData/INI": "INI",
    "ProjectData/Text": "Text",
    "ProjectData/Network": "Network",
    "ProjectData/Textures": "Textures",
    "ProjectData/Inhalt/FreierBoden": "FreierBoden",
    "ProjectData/Inhalt/FreieStrassen": "FreieStrassen",
    "ProjectData/Inhalt/BaeumeFrei": "BaeumeFrei",
}


def data_source(rel, source):
    program_folder, _, rest = rel.partition("/")
    if program_folder not in ("Generals", "ZeroHour", "Editors"):
        return None
    for prefix, folder in DATA.items():
        if rest.startswith(prefix + "/"):
            return os.path.join(source, "Data", folder, rest[len(prefix) + 1:])
    return None


def search_paths(path):
    out = subprocess.run(["objdump", "-p", path], capture_output=True, text=True, check=True).stdout
    for line in out.splitlines():
        words = line.split()
        if len(words) == 2 and words[0] in ("RPATH", "RUNPATH"):
            yield from words[1].split(":")


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    package = os.path.realpath(sys.argv[1])
    source = os.path.realpath(sys.argv[2])
    foreign = [os.path.realpath(p).encode() for p in sys.argv[2:]]
    errors = []
    files = 0
    found = set()
    for folder, folders, names in os.walk(package):
        for name in folders + names:
            path = os.path.join(folder, name)
            rel = os.path.relpath(path, package).replace(os.sep, "/")
            if os.path.islink(path):
                target = os.path.realpath(path)
                if not target.startswith(package + os.sep) or not os.path.exists(target):
                    errors.append("link leaves the package or is broken: " + rel)
                continue
            if not os.path.isfile(path):
                continue
            files += 1
            found.add(rel)
            if rel in PROGRAMS:
                for entry in search_paths(path):
                    if not entry.startswith("$ORIGIN"):
                        errors.append("library search path %r in %s" % (entry, rel))
            elif rel not in DOCUMENTS and not rel.startswith("licenses/"):
                original = data_source(rel, source)
                if not original or not os.path.isfile(original) or not filecmp.cmp(path, original, shallow=False):
                    errors.append("not a file of the project: " + rel)
            with open(path, "rb") as f:
                content = f.read()
            for p in foreign:
                if p + b"/" in content:
                    errors.append("path of the build machine in " + rel)
                    break
    for required in ("Generals/GZHNeo", "ZeroHour/GZHNeoZH", "lib/libSDL3.so.0", "lib/libdxcompiler.so", "LICENSE.md"):
        if required not in found:
            errors.append("missing: " + required)
    for e in errors[:40]:
        print("FAIL " + e)
    print("package check: %d files, %d error(s)" % (files, len(errors)))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
