#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Example folder with .big and .zip archives for comparing the file systems.

Each archive tests one peculiarity of the old precedence rule or of the mod ranks (loose files above the
archives of the mod folder); the expected lists are in pruefen.sh. The paths are under gzhtest/ and
art/textures/gzhtest_*.dds, so that the game does not read them as game data.

    beispiel.py <target folder>      creates <target>/spiel, <target>/mod and <target>/single.zip
"""
import os
import struct
import sys
import zipfile


def big(path, files):
    """files: list (name in the archive, content as bytes)."""
    header = 16 + sum(8 + len(name) + 1 for name, _ in files)
    table, data, offset = b"", b"", header
    for name, content in files:
        table += struct.pack(">II", offset, len(content)) + name.encode("ascii") + b"\0"
        data += content
        offset += len(content)
    blob = b"BIGF" + struct.pack("<I", header + len(data)) + struct.pack(">II", len(files), header) + table + data
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(blob)


def main():
    ziel = sys.argv[1]
    spiel = os.path.join(ziel, "spiel")
    mod = os.path.join(ziel, "mod")
    t = b"x"
    # base archives: the alphabetically first wins; "Data\INI\INIZH.big" comes before "INIZH.big",
    # but Zero Hour deletes it before the search run
    big(os.path.join(spiel, "INIZH.big"), [("gzhtest\\a.txt", t), ("gzhtest\\b.txt", t)])
    big(os.path.join(spiel, "Data", "INI", "INIZH.big"), [("gzhtest\\a.txt", t)])
    # "A1.big" before "a\b.big": '1' sorts before '\'
    big(os.path.join(spiel, "A1.big"), [("gzhtest\\n1.txt", t)])
    big(os.path.join(spiel, "a", "b.big"), [("gzhtest\\n1.txt", t), ("gzhtest\\n2.txt", t)])
    # the old search does not descend into folders with a dot in the name
    big(os.path.join(spiel, "Mod.v2", "x.big"), [("gzhtest\\versteckt.txt", t)])
    # Generals archives under Zero Hour: after all others
    big(os.path.join(spiel, "ZH_Generals", "INI.big"), [("gzhtest\\b.txt", t), ("gzhtest\\g.txt", t)])
    # damaged archive: is not used
    with open(os.path.join(spiel, "Broken.big"), "wb") as f:
        f.write(b"XXXX0000")
    # texture package (from HD): the alphabetically later archive wins; an archive with different content is rejected
    # entirely, one without a manifest stays out; an old level folder is not read
    paket = os.path.join(spiel, "Texturstufen", "Paket")
    manifest = ("texturpaket.txt", b"TEXTUREPACK 1 UHD\r\nart\\textures\\gzhtest_t.dds 4 4\r\nart\\textures\\gzhtest_h.dds 4 4\r\n")
    big(os.path.join(paket, "gzh_a.big"), [manifest, ("art\\textures\\gzhtest_t.dds", t), ("Art\\Textures\\gzhtest_h.dds", t)])
    big(os.path.join(paket, "gzh_b.big"), [manifest, ("art\\textures\\gzhtest_t.dds", t)])
    big(os.path.join(paket, "bad.big"), [manifest, ("art\\textures\\gzhtest_s.dds", t), ("gzhtest\\bad.txt", t)])
    big(os.path.join(paket, "nomanifest.big"), [("art\\textures\\gzhtest_o.dds", t)])
    big(os.path.join(spiel, "Texturstufen", "HD", "alt.big"), [("art\\textures\\gzhtest_alt.dds", t)])
    # mod folder: above the package; its own package is above its archives and loose files
    big(os.path.join(mod, "m.big"), [("gzhtest\\b.txt", t), ("art\\textures\\gzhtest_t.dds", t)])
    big(os.path.join(mod, "Texturstufen", "Paket", "mt.big"), [manifest, ("art\\textures\\gzhtest_t.dds", t)])
    # ZIP in the mod folder (stored and deflate); loose files of the mod are above all its archives
    with zipfile.ZipFile(os.path.join(mod, "z.zip"), "w") as z:
        z.writestr("gzhtest/z.txt", t, compress_type=zipfile.ZIP_STORED)
        z.writestr("gzhtest/l.txt", t * 100, compress_type=zipfile.ZIP_DEFLATED)
    os.makedirs(os.path.join(mod, "GzhTest"), exist_ok=True)
    for name in ("l.txt", "nur.txt"):
        with open(os.path.join(mod, "GzhTest", name), "wb") as f:
            f.write(t)
    # damaged ZIP in the mod folder: is not used
    with open(os.path.join(mod, "Broken.zip"), "wb") as f:
        f.write(b"PK\x03\x04broken")
    # mod as a single ZIP (-mod <file.zip>)
    with zipfile.ZipFile(os.path.join(ziel, "single.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("gzhtest/b.txt", t)
        z.writestr("gzhtest/e.txt", t)


if __name__ == "__main__":
    main()
