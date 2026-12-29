# GZH Neo for Linux

A modernised version of Command & Conquer Generals and Zero Hour, built from the source code Electronic Arts
published under the GNU GPL. Not an official Electronic Arts product and not supported by Electronic Arts.

The Linux version is at an early state. It has only been run with generated test data, in a virtual X server with
Mesa's software Vulkan driver: not yet with the game data of an installation, on a graphics card or on a desktop.

The package contains no game data. You need your own installation of the game.

## Requirements

- x86-64 processor with AVX2 (Intel Core i7-4770 or newer)
- a graphics driver with Vulkan 1.3
- glibc 2.38 and libstdc++ of GCC 13 or newer, and the libraries below in the versions named by their file names

The package is built on Ubuntu 24.04 and has been run there only. Distributions based on it should provide the same
libraries. Others can work only if they have the same library versions (for example `libavcodec.so.60` of FFmpeg 6);
this has not been tried.

On Ubuntu 24.04:

    sudo apt install libavcodec60 libavformat60 libavutil58 libswscale7 libswresample4 \
        libfreetype6 libfontconfig1 zlib1g libvulkan1 mesa-vulkan-drivers fonts-liberation

With the maker's own graphics driver instead of Mesa, `mesa-vulkan-drivers` is not needed. Window, input and sound go
through the X11, Wayland, PulseAudio, PipeWire or ALSA libraries of the desktop.

For the editors (folder `Editors`) in addition:

    sudo apt install libqt6widgets6t64 libqt6gui6t64 libqt6svg6 libxcb1

SDL 3 and the DirectX Shader Compiler are in the folder `lib` of the package.

## Game data

Each game expects the data of its installation in its own folder, beside the program:

| Folder | From the installation of |
|---|---|
| `Generals/` | Generals: all `*.big` files, `Generals.dat`, `Install_Final.bmp`, `00000000.*` and the folder `Data` |
| `ZeroHour/` | Zero Hour: the same files and `langdata.dat`; the `*.big` files of Generals in a folder `ZH_Generals` |

Leave out `PatchData.big`, `PatchWindow.big` and `PatchINI.big`. Copy the files or link to them; nothing in them is
changed. `Data` of the installation and the folders of this package do not overlap.

The Windows setup of GZH Neo also applies some data corrections for Generals. Nothing does that on Linux yet: the
script `tools/assets/setup_assets.py` of the source code makes a corrected copy, it has not been tried on Linux.

Instead of the folder `ZH_Generals`, Zero Hour takes the Generals installation from the switch `-baseGame <folder>`.

## Start

    ZeroHour/GZHNeoZH -win
    Generals/GZHNeo -win

Without `-win` the game runs full screen. Settings, saved games, replays, maps and the shader cache are in
`~/.local/share/GZHNeo` (`$XDG_DATA_HOME/GZHNeo`).

## Editors

    Editors/MapEditor [map file]
    Editors/GuiEditor [window layout]
    Editors/Babylon

The map editor and the GUI editor take the game data from the folders `ZeroHour` or `Generals` beside them. Another
folder is chosen in the map editor's settings, or given to the GUI editor with `--data <folder>` (with
`--game generals` for Generals). Their views of the game need X11. In a Wayland session they run through XWayland.

The map editor's "Test in game" starts the game in a window with the map being edited.

## Licences

GZH Neo is free software under the GNU General Public License version 3 or later, with the additional terms in
`LICENSE.md` and `NOTICE.md`. There is no warranty. The corresponding source code is at
<https://github.com/gzhneo/Game>; the script `tools/linuxnativ/package.sh` there builds this package.

The licence texts of what is linked into the programs or shipped in `lib` are in the folder `licenses`:

- SDL 3.4.22 (zlib License), built from its release with a one-line fix in its X11 input method code, see
  `tools/linux_einrichten.sh` of the source code
- DirectX Shader Compiler 1.9.2602.24 (University of Illinois/NCSA Open Source License)
- DirectXTex, DirectXMath, DirectX-Headers (MIT)
- Vulkan-Headers, volk, Vulkan Memory Allocator (Apache 2.0, MIT)
- Monocypher (BSD 2-Clause or CC0), OpenLibm (permissive)

Not part of the package and taken from the system: FFmpeg (the packages of Ubuntu are built with `--enable-gpl`,
so the combination is covered by the GPL), Qt 6 (LGPL 3), the Vulkan loader, FreeType, fontconfig, zlib. Portions of
this software are copyright (C) The FreeType Project (<https://freetype.org>). All rights reserved.

The origin and licence of every third-party art asset is listed in `ASSET_CREDITS.md`.
