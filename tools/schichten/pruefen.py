#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Schichtpruefung unter Code/.

  python3 tools/schichten/pruefen.py            check (exit code 0: no new deviation)
  python3 tools/schichten/pruefen.py --liste    print all deviations, including the allowed ones

Layers from bottom to top; an include line may only point into the same or a lower layer:
  0 Core (Code/Core: EngineCore, WWLib, WWMath, WWDebug, WWSaveLoad, Lib, LogicMath, Compression, Monocypher)
  1 Renderer (Code/Renderer)
  2 GameEngine (Code/GameEngine; inside this layer nothing is checked)
  3 Platform (Code/Platform)
  4 App, Games, Tools, Tests (on top, include everything)

Every line `#include "..."` in .cpp/.c/.h/.hpp/.inl under Code/ (Latin-1, without comments) is resolved to a file in the
tree: relative to the file, otherwise through the search paths of the layers (library folders, as in the
CMake lists). What does not resolve (system headers) does not count.

Known deviations are listed with a reason in tools/schichten/ausnahmen.txt (file|target|reason, paths relative to
Code/). New deviations make the check fail; so does an exception that no longer occurs
(it then belongs removed from the list).
"""
import os
import re
import subprocess
import sys

HIER = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HIER, "..", ".."))

SCHICHTEN = (("Core/", 0, "Core"), ("Renderer/", 1, "Renderer"), ("GameEngine/", 2, "GameEngine"),
             ("Platform/", 3, "Platform"), ("App/", 4, "App"), ("Games/", 4, "Games"), ("Tools/", 4, "Tools"),
             ("Tests/", 4, "Tests"))
# Search paths in the order of the build lists (relative to Code/); plus the folder of the file.
SUCHPFADE = ("GameEngine", "Core/EngineCore", "Platform", "Core", "Renderer", "Renderer/WW3D2", "Renderer/WW3D2/Animation", "Renderer/WW3D2/Buffers", "Renderer/WW3D2/Effects", "Renderer/WW3D2/Material", "Renderer/WW3D2/Mesh", "Renderer/WW3D2/Render2D", "Renderer/WW3D2/Scene", "Renderer/WW3D2/System", "Core/WWLib",
             "Core/WWMath", "Core/WWDebug", "Core/WWSaveLoad", "Core/Compression", "App")
ENDUNGEN = (".cpp", ".c", ".h", ".hpp", ".inl", ".cc")
INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"')


def schicht(rel):
    for praefix, stufe, name in SCHICHTEN:
        if rel.startswith(praefix):
            return stufe, name
    return 4, rel.split("/")[0]


def ohne_kommentare(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def dateien():
    r = subprocess.run(["git", "ls-files", "Code"], cwd=ROOT, capture_output=True, text=True)
    aus = r.stdout.split("\n") if r.returncode == 0 else []
    if not any(aus):  # the tree is not a repository
        aus = [os.path.relpath(os.path.join(d, f), ROOT).replace(os.sep, "/")
               for d, _, fs in os.walk(os.path.join(ROOT, "Code")) for f in fs]
    return sorted(f[len("Code/"):] for f in aus if f.startswith("Code/"))


def main():
    liste = "--liste" in sys.argv[1:]
    alle = dateien()
    klein = {}
    for f in alle:
        klein.setdefault(f.lower(), f)

    def finde(rel):
        rel = os.path.normpath(rel).replace(os.sep, "/")
        return klein.get(rel.lower())

    abweichungen = []
    for f in alle:
        if not f.lower().endswith(ENDUNGEN):
            continue
        with open(os.path.join(ROOT, "Code", f), encoding="latin-1") as h:
            text = ohne_kommentare(h.read())
        stufe_von, name_von = schicht(f)
        for zeile in text.split("\n"):
            m = INCLUDE.match(zeile)
            if not m:
                continue
            inc = m.group(1).replace("\\", "/")
            ziel = finde(os.path.join(os.path.dirname(f), inc))
            if ziel is None:
                for sp in SUCHPFADE:
                    ziel = finde(os.path.join(sp, inc))
                    if ziel:
                        break
            if ziel is None:
                continue
            stufe_nach, name_nach = schicht(ziel)
            if stufe_nach > stufe_von:
                abweichungen.append((f, ziel, "%s -> %s" % (name_von, name_nach)))

    erlaubt = {}
    with open(os.path.join(HIER, "ausnahmen.txt"), encoding="utf-8") as h:
        for zeile in h:
            zeile = zeile.strip()
            if not zeile or zeile.startswith("#"):
                continue
            datei, ziel, grund = zeile.split("|", 2)
            erlaubt[(datei.lower(), ziel.lower())] = grund
    gesehen, neu = set(), []
    for f, ziel, richtung in abweichungen:
        schluessel = (f.lower(), ziel.lower())
        if schluessel in erlaubt:
            gesehen.add(schluessel)
            if liste:
                print("allowed  %s -> %s (%s; %s)" % (f, ziel, richtung, erlaubt[schluessel]))
        else:
            neu.append((f, ziel, richtung))
    veraltet = [k for k in erlaubt if k not in gesehen]
    for f, ziel, richtung in neu:
        print("NEU      %s -> %s (%s)" % (f, ziel, richtung))
    for f, ziel in veraltet:
        print("OBSOLETE %s -> %s (no longer occurs, remove from ausnahmen.txt)" % (f, ziel))
    print("Layers: %d deviations, %d of them allowed, %d new, %d exceptions obsolete"
          % (len(abweichungen), len(abweichungen) - len(neu), len(neu), len(veraltet)))
    return 1 if (neu or veraltet) else 0


if __name__ == "__main__":
    sys.exit(main())
