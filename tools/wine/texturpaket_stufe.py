#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""UHD level from the Wine test data for testing the texture package (tools/wine/texturpaket_test.sh).

Reads the textures (Art\\Textures and Art\\Terrain, TGA) from the archives of a test data folder and writes them
four times as large (pixels quadrupled, so halving with a box filter gives exactly the original again) to
<data folder>\\Texturstufen\\UHD\\TexturesUHD.big. Terrain tiles get the ID ZHTS4 like the levels of the
project. One texture (default testwater, the water texture of the test map) additionally goes into the level as a DXT1 DDS with
a full mip chain: the package then takes this version, and the test also checks the engine's DDS path
(and the sky tiling by the original size, W3DWater).

    python3 tools/wine/texturpaket_stufe.py <data folder> [--dds testwater] [--mod <folder>]

With --mod the same texture additionally goes in original size as a loose DXT1 DDS to <folder>\\Art\\Textures: a mod
that replaces a texture of the package (the engine then takes the mod's file unreduced, line TEXTUREPACK replaced).
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'assets'))
import texture_inventory as inv  # noqa: E402
import build_texture_tiers as tiers  # noqa: E402

FACTOR = 4


def tga(rgba, ident=b''):
    h, w = rgba.shape[:2]
    bgra = rgba[::-1, :, [2, 1, 0, 3]]		# bottom row first, BGRA
    head = struct.pack('<BBBHHBHHHHBB', len(ident), 0, 2, 0, 0, 0, 0, 0, w, h, 32, 8)
    return head + ident + tiers.np.ascontiguousarray(bgra).tobytes()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('data')
    ap.add_argument('--dds', default='testwater', help='texture that goes into the level as a DXT1 DDS')
    ap.add_argument('--mod', help='folder for a mod with this texture in original size')
    a = ap.parse_args()
    if not tiers.HAVE_IMAGING:
        print('numpy and Pillow missing')
        return 2
    np = tiers.np
    files, _ = inv.effective_files(a.data)
    entries = []
    for name in sorted(files):
        if not name.endswith('.tga') or not (name.startswith('art\\textures\\') or name.startswith('art\\terrain\\')):
            continue
        rgba = tiers.decode(files[name][1].read(name), name)
        big = np.repeat(np.repeat(rgba, FACTOR, axis=0), FACTOR, axis=1)
        stem = name.rsplit('\\', 1)[-1][:-4]
        if name.startswith('art\\textures\\') and stem == a.dds:
            if a.mod:
                mod = os.path.join(a.mod, 'Art', 'Textures')
                os.makedirs(mod, exist_ok=True)
                with open(os.path.join(mod, stem + '.dds'), 'wb') as f:
                    f.write(tiers.encode_dds(tiers.build_mips(rgba, 'DXT1', 'none'), 'DXT1'))
                print(f'Mod: {stem}.dds {rgba.shape[1]}x{rgba.shape[0]} to {mod}')
            levels = tiers.build_mips(big, 'DXT1', 'none')
            entries.append((name[:-4] + '.dds', tiers.encode_dds(levels, 'DXT1')))
            continue
        entries.append((name, tga(big, b'ZHTS4' if name.startswith('art\\terrain\\') else b'')))
    out = os.path.join(a.data, 'Texturstufen', 'UHD')
    os.makedirs(out, exist_ok=True)
    tiers.write_big(os.path.join(out, 'TexturesUHD.big'), entries)
    print(f'UHD level: {len(entries)} textures to {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
