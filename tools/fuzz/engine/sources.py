#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Sources for tools/fuzz/engine/run.sh from the CMakeLists.

  sources.py <mirror> engine   EngineCore and GameEngine (Code/Core/EngineCore, Code/GameEngine/CMakeLists.txt)
  sources.py <mirror> device   WW3D2 and the W3D parts of GameEngineDevice (drawing modules and what
                                they need; nothing is rendered)

Left out is what the harness replaces itself or what MinGW does not compile (AUSGELASSEN)."""
import re, sys

AUSGELASSEN = {
    # assertions, log and crash dialog: the harness counts assertions instead of showing a dialog
    "GameEngine/Common/System/Debug.cpp",
    # MinGW headers do not know SetThreadDescription and EfficiencyClass; the harness needs neither
    "Core/EngineCore/Engine/CpuTopology.cpp",
    "Core/EngineCore/Engine/ThreadRole.cpp",
    # needs the external library DirectXTex
    "Renderer/WW3D2/Material/texutil.cpp",
}


def engine(tree):
    # EngineCore (Code/Core/EngineCore): sources relative to Code/Core/EngineCore
    text = open(tree + "/Core/EngineCore/CMakeLists.txt", errors="replace").read()
    for m in re.finditer(r"^\s*(Engine/[^\s)]+\.cpp)", text, re.M):
        yield "Core/EngineCore/" + m.group(1)
    text = open(tree + "/GameEngine/CMakeLists.txt", errors="replace").read()
    for m in re.finditer(r"\$\{SHARED_GAMEENGINE_DIR\}/([^\s)]+\.cpp)", text):
        yield "GameEngine/" + m.group(1)


def device(tree):
    text = open(tree + "/Platform/CMakeLists.txt", errors="replace").read()
    for m in re.finditer(r"\$\{SHARED_PLATFORM_DIR\}/(W3DDevice/[^\s)]+\.cpp)", text):
        yield "Platform/" + m.group(1)
    # W3DDisplay puts the window on the chosen screen
    yield "Platform/Win32Device/Common/Win32Monitors.cpp"
    text = open(tree + "/Renderer/WW3D2/CMakeLists.txt", errors="replace").read()
    m = re.search(r"add_library\(WW3D2[^\n]*\n(.*?)\n\s*\)", text, re.S)
    for line in m.group(1).split("\n"):
        f = line.strip()
        if f.endswith(".cpp") and not f.startswith("#"):
            yield "Renderer/WW3D2/" + f


def main():
    tree, kind = sys.argv[1], sys.argv[2]
    seen = set()
    for rel in (engine(tree) if kind == "engine" else device(tree)):
        if rel in seen or rel in AUSGELASSEN:
            continue
        seen.add(rel)
        print(tree + "/" + rel)
    return 0


if __name__ == "__main__":
    sys.exit(main())
