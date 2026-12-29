#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Check of the game folders (phase 8 step 7, decision P8-8).

All code lives once under Code/. Per game only a
small folder (Code/Games/Generals, Code/Games/ZeroHour) stays with exactly three files:

    CMakeLists.txt    Parameter des Spiels (GAME_SUFFIX, GAME_EXE_NAME, ...)
    GameEdition.cpp   fixes the game (getGameEdition())
    Generals.ico      program icon (RTS.RC)

(Until 2026-10-02 WorldBuilder.bmp was also there, the start image of the old WorldBuilder; it is removed.)

The check keeps it so: every further file in a game folder is an error, as is a
revived folder Generals/ or GeneralsMD/ in the root directory (old tree <tree>/Code or
old game folder <tree>/Spiel). The game folder is a search path of the game
(symbol); a header put there would possibly hide one under Code/, and
new code belongs under Code/ anyway.

Formerly (until phase 8 step 6) the tool compared Generals/Code against GeneralsMD/Code and delivered the
alignment figure; both no longer have a purpose (earlier version in the Git history).

Usage:  python tools/mdsync/treediff.py              check (return 0 good, 1 finding)
         python tools/mdsync/treediff.py --overlap    the same (name from the time of the trees; tools/gate.sh)
Only reads, writes nothing.
"""
import argparse, os, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SPIELE = ("Code/Games/Generals", "Code/Games/ZeroHour")
ALTE_BAEUME = ("Generals", "GeneralsMD")
ERLAUBT = {"cmakelists.txt", "gameedition.cpp", "generals.ico"}


def befunde():
    out = []
    for name in SPIELE:
        spiel = os.path.join(ROOT, *name.split("/"))
        if not os.path.isdir(spiel):
            out.append(f"{name} missing")
            continue
        gefunden = set()
        for dp, dn, fn in os.walk(spiel):
            for d in dn:
                out.append(f"subfolder {os.path.relpath(os.path.join(dp, d), ROOT)} (game folder is flat)")
            for f in fn:
                if f.lower() in ERLAUBT and dp == spiel:
                    gefunden.add(f.lower())
                else:
                    out.append(f"unexpected file {os.path.relpath(os.path.join(dp, f), ROOT)}")
            dn[:] = []
        for f in sorted(ERLAUBT - gefunden):
            out.append(f"{name}: {f} missing")
    for baum in ALTE_BAEUME:
        if os.path.exists(os.path.join(ROOT, baum)):
            out.append(f"{baum}/ exists again in the root directory (code belongs under Code/, the game folders "
                       "are under Code/Games/)")
    return [b.replace("\\", "/") for b in out]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--overlap", action="store_true", help="like without a switch (for tools/gate.sh)")
    ap.parse_args()
    b = befunde()
    for z in b:
        print(z)
    if b:
        print(f"{len(b)} findings in the game folders")
        return 1
    print(f"Game folders clean: {', '.join(SPIELE)} with {len(ERLAUBT)} files each, "
          "no Generals/ or GeneralsMD/ in the root directory")
    return 0


if __name__ == "__main__":
    sys.exit(main())
