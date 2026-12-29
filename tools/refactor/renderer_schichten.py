# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Layers of the renderer: include rules between Common/, D3D11/ and Vulkan/ under WW3D2.

Rules:
  - Common/ includes neither D3D11/ nor Vulkan/, nor their system headers (d3d11*.h, dxgi*.h, d3dcompiler.h or
    vulkan/*.h, volk.h, vk_mem_alloc.h); dxgiformat.h (format numbers only) is neutral;
  - D3D11/ includes nothing from Vulkan/ and Vulkan/ nothing from D3D11/ (with system headers);
  - the rest of Code/ (scene classes in WW3D2, engine, platform, tools) includes neither layer and none of
    their system headers, so that every layer can be taken out of the build (GZH_RENDER_D3D11, GZH_RENDER_VULKAN).
    Excepted are Code/Tests/ (the tests of the layers) and the named places in AUSSERHALB.
Which file belongs to which layer is told by its folder; if it still lies flat in WW3D2, by the table
tools/refactor/renderer_ordner.tsv. So the check works the same before the move (against the table) and after it.
Known violations are listed below as named exceptions; an exception that no longer occurs is reported and is to
be removed from the list.

The folder WW3D2 is searched for (today Code/Libraries/Source/WWVegas/WW3D2, later Code/Renderer/WW3D2) or set with --ww3d2.

Usage:  python3 tools/refactor/renderer_schichten.py [--ww3d2 <path>]
Return value 0: no violations except the exceptions; 1: new violations or an outdated exception.
"""
import argparse
import os
import re
import subprocess
import sys

WURZEL = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WW3D2 = "Code/Libraries/Source/WWVegas/WW3D2"
TABELLE = os.path.join(WURZEL, "tools", "refactor", "renderer_ordner.tsv")
SCHICHTEN = ("Common", "D3D11", "Vulkan")
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]')
API = (
    ("D3D11", re.compile(r"^(?:d3d11[\w]*|dxgi(?!format)[\w]*|d3dcompiler|d3dcommon)\.h$", re.I)),
    ("Vulkan", re.compile(r"^(?:vulkan/.*|volk\.h|vk_mem_alloc\.h)$", re.I)),
)
VERBOTEN = {"Common": {"D3D11", "Vulkan"}, "D3D11": {"Vulkan"}, "Vulkan": {"D3D11"}}

# Violations inside the layers (includer, included head).
AUSNAHMEN = {
}
# Outside the layers (path below Code/, included head): queries of the machine that load their DLL at runtime and work in
# every build, and window systems that make a Vulkan surface.
AUSSERHALB = {
    ("Tools/Editors/MapEditor/Engine/EngineRenderWindowXcb.cpp", "vulkan.h"):
        "window system of the editors' X11 windows (Linux only): makes the VkSurfaceKHR, libvulkan loaded dynamically",
    ("Core/EngineCore/Engine/TextureTier.cpp", "vulkan_core.h"):
        "the same query where there is no DXGI: declarations only, libvulkan.so.1 loaded dynamically",
    ("Core/EngineCore/Engine/TextureTier.cpp", "dxgi1_4.h"):
        "graphics memory for the automatic texture level, dxgi.dll loaded dynamically (Core cannot ask the renderer)",
    ("Core/EngineCore/Engine/TextureTier.cpp", "d3d11.h"):
        "UMA flag via a device without a window, d3d11.dll loaded dynamically, in every build (Windows always has d3d11.dll)",
}


def finde_ww3d2(dateien, vorgabe=None):
    """Folder of WW3D2: --ww3d2, otherwise the one folder named WW3D2 under Code/ with rendercore.h or Common/rendercore.h."""
    if vorgabe:
        return vorgabe.rstrip("/")
    kandidaten = set()
    for p in dateien:
        if p.startswith("Code/") and (p.endswith("/WW3D2/rendercore.h") or p.endswith("/WW3D2/Common/rendercore.h")):
            kandidaten.add(p[:p.index("/WW3D2/") + len("/WW3D2")])
    if len(kandidaten) != 1:
        sys.exit("Folder WW3D2 not found unambiguously (%s); please give --ww3d2 <path>" % ", ".join(sorted(kandidaten)) or "none")
    return kandidaten.pop()


def tabelle():
    t = {}
    with open(TABELLE, encoding="utf-8") as f:
        for z in f:
            z = z.rstrip("\n")
            if z and not z.startswith("#"):
                teile = z.split("\t")
                if len(teile) >= 2:
                    t[teile[0]] = teile[1]
    return t


def verfolgt(ordner):
    """Files below the folder: from git, or from the file system where the tree is not a repository."""
    r = subprocess.run(["git", "ls-files", "--", ordner], cwd=WURZEL, capture_output=True, text=True)
    if r.returncode == 0 and r.stdout:
        return [p for p in r.stdout.splitlines() if p]
    return sorted(os.path.relpath(os.path.join(d, f), WURZEL).replace(os.sep, "/")
                  for d, _, fs in os.walk(os.path.join(WURZEL, ordner)) for f in fs)


def dateien():
    return verfolgt(WW3D2)


def alle_dateien():
    return verfolgt("Code")


def schicht_von(pfad, t):
    rest = pfad[len(WW3D2) + 1:]
    if "/" in rest and rest.split("/")[0] in SCHICHTEN:
        return rest.split("/")[0], False
    z = t.get(rest)
    return (z, True) if z in SCHICHTEN else (None, False)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ww3d2", help="folder of WW3D2 (default: found)")
    a = ap.parse_args()
    global WW3D2
    WW3D2 = finde_ww3d2(alle_dateien(), a.ww3d2)
    t = tabelle()
    liste = dateien()
    # head name -> layer (by folder or table)
    kopf = {}
    simuliert = 0
    for p in liste:
        s, sim = schicht_von(p, t)
        simuliert += sim
        if s:
            kopf[p.rsplit("/", 1)[-1]] = s
    verstoesse, ausnahmen = [], set()
    aussen = set()
    schichtkoepfe = {k for k, v in kopf.items() if v in ("D3D11", "Vulkan")}
    for p in alle_dateien():
        if p.startswith(WW3D2 + "/") or p.startswith("Code/Tests/") or not p.endswith((".cpp", ".c", ".h", ".hpp", ".inl")):
            continue
        with open(os.path.join(WURZEL, p), encoding="latin-1") as f:
            zeilen = f.read().splitlines()
        for nr, z in enumerate(zeilen, 1):
            m = INCLUDE.match(z)
            if not m:
                continue
            text = m.group(1)
            name = text.rsplit("/", 1)[-1]
            if name not in schichtkoepfe and not any(muster.match(text) for _, muster in API):
                continue
            schluessel = (p[len("Code/"):], name)
            if schluessel in AUSSERHALB:
                aussen.add(schluessel)
                continue
            verstoesse.append("%s:%d: outside the layers, includes %s" % (p, nr, text))
    for p in liste:
        if not p.endswith((".cpp", ".h", ".inl")):
            continue
        s, _ = schicht_von(p, t)
        name = p.rsplit("/", 1)[-1]
        with open(os.path.join(WURZEL, p), encoding="latin-1") as f:
            zeilen = f.read().splitlines()
        for nr, z in enumerate(zeilen, 1):
            m = INCLUDE.match(z)
            if not m:
                continue
            text = m.group(1)
            ziel = kopf.get(text.rsplit("/", 1)[-1])
            if ziel is None:
                for api, muster in API:
                    if muster.match(text):
                        ziel = api
            if not ziel:
                continue
            if s is None:
                if ziel != "Common":
                    verstoesse.append("%s:%d: outside the layers, includes %s (%s)" % (p, nr, text, ziel))
                continue
            if ziel not in VERBOTEN[s]:
                continue
            schluessel = (name, text.rsplit("/", 1)[-1])
            if schluessel in AUSNAHMEN:
                ausnahmen.add(schluessel)
                continue
            verstoesse.append("%s:%d: %s/ includes %s (%s)" % (p, nr, s, text, ziel))
    print("Layers: %d files in Common, D3D11 and Vulkan%s" % (
        sum(1 for p in liste if schicht_von(p, t)[0]), " (%d of them still flat, by the table)" % simuliert if simuliert else ""))
    for v in verstoesse:
        print("VERSTOSS", v)
    for k in sorted(ausnahmen):
        print("Exception  %s -> %s: %s" % (k[0], k[1], AUSNAHMEN[k]))
    for k in sorted(set(AUSNAHMEN) - ausnahmen):
        print("Exception no longer occurs, please remove from the list: %s -> %s" % k)
    for k in sorted(aussen):
        print("Outside %s -> %s: %s" % (k[0], k[1], AUSSERHALB[k]))
    for k in sorted(set(AUSSERHALB) - aussen):
        print("Place outside no longer occurs, please remove from the list: %s -> %s" % k)
    print("%d violations, %d named exceptions, %d named places outside" % (len(verstoesse), len(ausnahmen), len(aussen)))
    veraltet = (set(AUSNAHMEN) - ausnahmen) | (set(AUSSERHALB) - aussen)
    return 1 if verstoesse or veraltet else 0


if __name__ == "__main__":
    sys.exit(main())
