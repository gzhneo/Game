#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Source list of the game for tools/wine/build_game.sh, read from the CMakeLists.

  quellen.py <mirror>          one line per file "<group> <file>"

Groups: wwdebug wwlib wwmath wwsaveload compression logicmath (libraries), ww3d2, engine (engine and GameEngine),
device (GameEngineDevice), main (Code/App). The group determines the additional switches
(build_game.sh). Left out is what the Wine build replaces (AUSGELASSEN)."""
import os, re, sys

WWV = "Core/"
BIBLIOTHEKEN = (
    ("wwdebug", WWV + "WWDebug"),
    ("wwlib", WWV + "WWLib"),
    ("wwmath", WWV + "WWMath"),
    ("wwsaveload", WWV + "WWSaveLoad"),
    ("compression", "Core/Compression"),
    ("logicmath", WWV + "LogicMath"),
)

# there is no FFmpeg and XAudio2 under MinGW; GZH_NULL_MEDIA substitutes silent classes
# (Platform/NullMedia).
AUSGELASSEN = {
    "Platform/VideoDevice/FFmpeg/FFmpegFile.cpp",
    "Platform/VideoDevice/FFmpeg/FFmpegVideoPlayer.cpp",
    "Platform/XAudio2Device/Mp3Parser.cpp",
    "Platform/XAudio2Device/XAudio2AudioManager.cpp",
    # compiled once per game with its own title (build_game.sh)
    "App/CpuCheck.cpp",
    # the program entry of the Linux build (App/CMakeLists.txt, branch without WIN32)
    "App/PosixMain.cpp",
    "App/PosixCpuCheck.cpp",
    # the local file system for platforms other than Windows
    "Platform/PosixDevice/Common/PosixLocalFile.cpp",
    "Platform/PosixDevice/Common/PosixLocalFileSystem.cpp",
    # text of the platforms without GDI
    "Renderer/WW3D2/Render2D/fontraster.cpp",
}


def ohne_kommentare(text):
    return "\n".join(z for z in text.split("\n") if not z.strip().startswith("#"))


def lesen(tree, rel):
    with open(os.path.join(tree, rel), errors="replace") as fh:
        return ohne_kommentare(fh.read())


def liste(text):
    """Files from add_library/add_executable and target_sources (PRIVATE)."""
    out = []
    for m in re.finditer(r"(?:add_library|add_executable)\([^\n]*\n(.*?)\n\s*\)", text, re.S):
        out += m.group(1).split("\n")
    for m in re.finditer(r"target_sources\([^)]*?PRIVATE(.*?)\)", text, re.S):
        out += m.group(1).split("\n")
    return [f.strip() for f in out if f.strip()]


def main():
    tree = sys.argv[1]
    gesehen = set()

    def ausgeben(gruppe, rel):
        if rel in gesehen or rel in AUSGELASSEN or not rel.lower().endswith(".cpp"):
            return
        # the SDL window package and the software mixer are for platforms other than Windows
        if rel.startswith(("Platform/SdlDevice/", "Platform/SoftwareAudio/")):
            return
        gesehen.add(rel)
        print(gruppe, os.path.join(tree, rel))

    for gruppe, sub in BIBLIOTHEKEN:
        for f in liste(lesen(tree, sub + "/CMakeLists.txt")):
            ausgeben(gruppe, sub + "/" + f)
    for f in liste(lesen(tree, "Renderer/WW3D2/CMakeLists.txt")):
        ausgeben("ww3d2", "Renderer/WW3D2/" + f)
    # EngineCore (Code/Core/EngineCore): building blocks without engine header, paths relative to Code/Core/EngineCore
    for f in liste(lesen(tree, "Core/EngineCore/CMakeLists.txt")):
        ausgeben("engine", "Core/EngineCore/" + f)
    # GameEngine: several libraries in one file, paths with ${SHARED_GAMEENGINE_DIR}
    text = lesen(tree, "GameEngine/CMakeLists.txt")
    for m in re.finditer(r"\$\{SHARED_GAMEENGINE_DIR\}/([^\"\n)]+?\.cpp)", text):
        ausgeben("engine", "GameEngine/" + m.group(1))
    text = lesen(tree, "Platform/CMakeLists.txt")
    for m in re.finditer(r"\$\{SHARED_PLATFORM_DIR\}/([^\"\n)]+?\.cpp)", text):
        ausgeben("device", "Platform/" + m.group(1))
    for f in liste(lesen(tree, "App/CMakeLists.txt")):
        ausgeben("main", "App/" + f)
    return 0


if __name__ == "__main__":
    sys.exit(main())
