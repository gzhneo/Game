#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Sets up the stand-alone asset folder for run-time tests.

Copies the required game assets from a legal EA installation into a folder of its own
(real copy, no link), so that tests do not depend on the installation,
and puts our data corrections there as loose files (loose files take precedence over the .big archives
in the game, see FileSystem::openFile). The EA installation is only
read, never changed.

Two profiles:
    --game generals  (default) Generals for GZHNeo.exe
    --game zh        Zero Hour for GZHNeoZH.exe;
                     the Generals base archives that Zero Hour needs in addition end up, as in
                     the EA app installation, in the subfolder ZH_Generals

Key mapping: in the generals profile the script takes over the CommandMap.ini of Zero Hour (from
its archives, --zh-source) as loose files, so that both games have the same shortcuts.
`--generals-tastenbelegung` leaves that out and removes copies written earlier.

Source and target come from --source and --dest or from the environment variables GZH_EA_GENERALS and
GZH_EA_ZH (installation) and GZH_ASSETS_GENERALS and GZH_ASSETS_ZH (copy), see tools/pfade.py.

Usage (repeatable as often as you like):
    python tools/assets/setup_assets.py --source "<Generals installation>" --dest "<Generals copy>"
    python tools/assets/setup_assets.py --game zh --source "<Zero Hour installation>" --dest "<Zero Hour copy>"
    python tools/assets/setup_assets.py                       (environment variables set)
    python tools/assets/setup_assets.py `--generals-tastenbelegung`

Afterwards the post-build step of GZHNeo.exe and GZHNeoZH.exe supplies the build output folders
automatically with hard links/junctions to this folder (cmake/LinkAssets.cmake).
"""
import argparse
import os
import re
import shutil
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import pfade  # noqa: E402

DATA_DIR = "Data"


# --- BIG archive (open EA format: "BIGF", u32BE total size, u32BE count, u32BE body offset,
#     then per entry u32BE offset, u32BE size, NUL-terminated name) ------------------------
def big_entries(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] not in (b"BIGF", b"BIG4"):
        raise ValueError(f"{path}: not a BIG archive")
    _total, num, _body = struct.unpack(">III", data[4:16])
    pos = 16
    entries = {}
    for _ in range(num):
        off, size = struct.unpack(">II", data[pos:pos + 8])
        pos += 8
        end = data.index(b"\0", pos)
        name = data[pos:end].decode("latin-1")
        pos = end + 1
        entries[name.lower()] = (off, size)
    return data, entries


def big_read(path, entry_name):
    data, entries = big_entries(path)
    off, size = entries[entry_name.lower()]
    return data[off:off + size]


# --- Kopieren ---------------------------------------------------------------------------------
def same_file(src, dst):
    if not os.path.exists(dst):
        return False
    s, d = os.stat(src), os.stat(dst)
    return s.st_size == d.st_size and int(s.st_mtime) == int(d.st_mtime)


def copy_file(src, dst, log):
    if same_file(src, dst):
        return False
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)
    log(f"kopiert: {dst}")
    return True


def remove_excluded(path, log):
    """Removes an excluded file that an earlier copy left in the target.
    The target holds its own copies or hard links; os.remove dissolves only this name."""
    if os.path.isfile(path):
        os.remove(path)
        log(f"removed (excluded): {path}")


def copy_tree(src, dst, log, exclude=frozenset()):
    """exclude: relative paths below src, lower case, separated by "/"."""
    n = 0
    for root, _dirs, files in os.walk(src):
        rel = os.path.relpath(root, src)
        for name in files:
            s = os.path.join(root, name)
            d = os.path.join(dst, rel, name) if rel != "." else os.path.join(dst, name)
            relname = name if rel == "." else rel.replace(os.sep, "/") + "/" + name
            if relname.lower() in exclude:
                remove_excluded(d, log)
                continue
            if copy_file(s, d, lambda _m: None):
                n += 1
    log(f"{os.path.basename(src)} folder: {n} files copied/updated")


def copy_bigs(src, dst, exclude, log):
    bigs = sorted(n for n in os.listdir(src) if n.lower().endswith(".big") and n.lower() not in exclude)
    copied = sum(copy_file(os.path.join(src, n), os.path.join(dst, n), log) for n in bigs)
    if os.path.isdir(dst):
        for n in sorted(os.listdir(dst)):
            if n.lower() in exclude:
                remove_excluded(os.path.join(dst, n), log)
    log(f"Archive in {dst}: {len(bigs)} geprueft, {copied} kopiert")


# --- Datenkorrekturen ----------------------------------------------------------------------------
# Each correction: (archive, entry in the archive, function bytes->bytes, description for FIXES.md).
# The functions check strictly that exactly the expected places are hit, so that
# another data version is not silently half-corrected.

def fix_rocket_buggy_debris(ini: bytes) -> bytes:
    """A-01: GLARocketBuggyFullDebris names sub-objects Turret/TurretUp01 that the
    debris model UVRockBug_d1.W3D does not have (only chassis and tyres; copied from GLARocketBuggy).
    The ineffective lines and the upgrade state are removed."""
    m = re.search(rb"(?ms)^Object GLARocketBuggyFullDebris\r?\n.*?^End\r?\n", ini)
    if not m:
        raise RuntimeError("Object GLARocketBuggyFullDebris not found")
    block = m.group(0)
    new = block
    # lines in the DefaultConditionState
    new, n1 = re.subn(rb"(?m)^[ \t]*ShowSubObject[ \t]*=[ \t]*Turret[ \t]*\r?\n", b"", new)
    new, n2 = re.subn(rb"(?m)^[ \t]*HideSubObject[ \t]*=[ \t]*TurretUp01[ \t]*\r?\n", b"", new)
    # complete upgrade state
    new, n3 = re.subn(
        rb"(?ms)^[ \t]*ConditionState[ \t]*=[ \t]*WEAPONSET_PLAYER_UPGRADE[ \t]*\r?\n"
        rb"[ \t]*ShowSubObject[ \t]*=[ \t]*TurretUp01[ \t]*\r?\n"
        rb"[ \t]*HideSubObject[ \t]*=[ \t]*Turret[ \t]*\r?\n"
        rb"[ \t]*End[ \t]*\r?\n(?:[ \t]*\r?\n)?", b"", new)
    if (n1, n2, n3) != (1, 1, 1):
        raise RuntimeError(f"unexpected data version: hits {n1}/{n2}/{n3} instead of 1/1/1")
    return ini[:m.start()] + new + ini[m.end():]


GENERALS_FIXES = [
    ("INI.big", r"Data\INI\Object\FactionUnit.ini", fix_rocket_buggy_debris,
     "A-01: `GLARocketBuggyFullDebris` without the ineffective `Show/HideSubObject Turret/TurretUp01` lines "
     "and without the `WEAPONSET_PLAYER_UPGRADE` state (model `UVRockBug_d1.W3D` has no turret)."),
]


# --- Profile -------------------------------------------------------------------------------------
# big_exclude: PatchData.big, PatchWindow.big and PatchINI.big exist only in the digital versions
# (EA App, Steam). They belong to the menu item "ButtonCustomMission", which the GPL source state knows in neither
# Generals nor Zero Hour (see BUILD.md): PatchWindow.big replaces MainMenu.wnd and
# MapSelectMenu.wnd, PatchData.big brings the texts, PatchINI.big a WindowTransitions.ini with the
# transitions. PatchWindow.big would be loaded alphabetically before Window.big or WindowZH.big and
# cover the menus; PatchINI.big loses against INI.big or INIZH.big and stays out for the sake of
# consistency. If they are in the target from an earlier copy, they are removed.
# data_exclude: files under Data\, which are not copied (relative, lower case, separated by "/").
PROFILES = {
    "generals": dict(
        marker="INI.big",
        big_exclude={"patchdata.big", "patchwindow.big", "patchini.big"},
        data_exclude=frozenset(),
        # small files next to the archives that the game expects in the exe folder.
        extra_files=["Generals.dat", "Install_Final.bmp", "00000000.016", "00000000.256"],
        base_subdir=None,
        fixes=GENERALS_FIXES,
    ),
    "zh": dict(
        marker="INIZH.big",
        big_exclude={"patchdata.big", "patchwindow.big", "patchini.big"},
        # An outdated second INIZH.big that the game deletes at start (GameEngine::init, EA's
        # patch 1.01). Through the Data junction it would otherwise be deleted from the asset folder.
        data_exclude=frozenset({"ini/inizh.big"}),
        # langdata.dat: Wortfilter (LanguageFilter.h)
        extra_files=["Generals.dat", "Install_Final.bmp", "00000000.016", "00000000.256",
                     "00000001.016", "00000001.256", "langdata.dat"],
        # Generals base archives; Win32BIGFileSystem::init loads them recursively from the exe folder
        # (after all ZH archives, first hit wins) and then ignores the registry path.
        # Only the .big: loose files are read by the game exclusively from its own Data folder.
        base_subdir="ZH_Generals",
        # The A-01 error is only in INI.big (Generals); INIZH.big replaces FactionUnit.ini
        # completely and does not have it.
        fixes=[],
    ),
}


def apply_fixes(dest, fixes, log):
    lines = ["# Data corrections in this asset folder", "",
             "Generated by `tools/assets/setup_assets.py`. Loose files under `Data\\` take precedence in the game",
             "over the `.big` archives; the archives themselves are unchanged copies of the EA installation.", ""]
    for big, entry, func, desc in fixes:
        original = big_read(os.path.join(dest, big), entry)
        fixed = func(original)
        out = os.path.join(dest, *entry.split("\\"))
        if os.path.exists(out) and open(out, "rb").read() == fixed:
            log(f"correction up to date: {entry}")
        else:
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, "wb") as f:
                f.write(fixed)
            log(f"correction written: {entry} ({len(original)} -> {len(fixed)} bytes)")
        lines.append(f"- `{entry}` (aus `{big}`): {desc}")
    if not fixes:
        lines.append("No corrections.")
    return lines


def write_fixes_md(dest, lines):
    with open(os.path.join(dest, "FIXES.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


# --- Key mapping of Zero Hour ----------------------------------------------------------------
# The game loads Data\<language>\CommandMap.ini and then Data\INI\CommandMap.ini, both
# overriding (GameEngine::init, SubsystemInterfaceList::initSubsystem); there is one entry per command
# (MetaMap::getMetaMapRec). So that Generals gets exactly the Zero Hour mapping, every
# path that either game has gets a loose file with the Zero Hour content. If Zero Hour does not have a
# path, a Zero Hour file that would be loaded anyway goes there; loading twice changes
# nothing. So no Generals file from the archive can cover the Zero Hour mapping.
COMMANDMAP_RE = re.compile(r"^data\\([^\\]+)\\commandmap\.ini$")
COMMANDMAP_INI = "ini"


def commandmap_files(data_dir, big_dirs, exclude):
    """{folder name lower case: content} of the effective CommandMap.ini per path. Order as in the game:
    loose files under Data, then the archives of the folders in big_dirs alphabetically, first hit wins."""
    found = {}
    data_root = os.path.join(data_dir, DATA_DIR)
    if os.path.isdir(data_root):
        for sub in os.listdir(data_root):
            f = os.path.join(data_root, sub, "CommandMap.ini")
            if os.path.isfile(f):
                with open(f, "rb") as h:
                    found[sub.lower()] = h.read()
    for d in big_dirs:
        if not os.path.isdir(d):
            continue
        for n in sorted(n for n in os.listdir(d) if n.lower().endswith(".big") and n.lower() not in exclude):
            data, entries = big_entries(os.path.join(d, n))
            for name, (off, size) in entries.items():
                m = COMMANDMAP_RE.match(name)
                if m and m.group(1) not in found:
                    found[m.group(1)] = data[off:off + size]
    return found


def zh_commandmap_plan(generals, zh):
    """{folder: content}: the loose files for the Generals folder."""
    if not zh:
        raise RuntimeError("no CommandMap.ini found in the Zero Hour data")
    zh_langs = sorted(k for k in zh if k != COMMANDMAP_INI)
    gen_langs = sorted(k for k in generals if k != COMMANDMAP_INI)
    plan = {}
    for target in sorted(set(generals) | set(zh)):
        if target in zh:
            plan[target] = zh[target]
        elif target != COMMANDMAP_INI:
            # language that Zero Hour does not have: there ZH loads only its Data\INI file.
            if COMMANDMAP_INI in zh:
                plan[target] = zh[COMMANDMAP_INI]
            elif len(zh_langs) == 1:
                plan[target] = zh[zh_langs[0]]
            else:
                raise RuntimeError(f"language {target}: no unambiguous Zero Hour mapping")
        else:
            # Generals has Data\INI\CommandMap.ini, Zero Hour does not: load the language file twice.
            lang = gen_langs[0] if len(gen_langs) == 1 and gen_langs[0] in zh else (
                zh_langs[0] if len(zh_langs) == 1 else None)
            if lang is None:
                raise RuntimeError("Data\\INI\\CommandMap.ini: no unambiguous Zero Hour language file")
            plan[target] = zh[lang]
    return plan


def commandmap_path(dest, folder):
    # spelling of the EA folders (Data\INI, Data\English ...), the archive names are stored in lower case.
    name = "INI" if folder == COMMANDMAP_INI else folder.capitalize()
    return os.path.join(dest, DATA_DIR, name, "CommandMap.ini")


def apply_zh_commandmap(dest, zh_src, exclude, log):
    """Writes the Zero Hour mapping; returns the lines for FIXES.md."""
    # Only the paths count (also loose copies of an earlier run); the content comes from Zero Hour.
    generals = commandmap_files(dest, [dest], exclude)
    zh = commandmap_files(zh_src, [zh_src, os.path.join(zh_src, PROFILES["zh"]["base_subdir"])],
                          PROFILES["zh"]["big_exclude"])
    plan = zh_commandmap_plan(generals, zh)
    for folder, content in plan.items():
        out = commandmap_path(dest, folder)
        rel = os.path.relpath(out, dest)
        if os.path.isfile(out) and open(out, "rb").read() == content:
            log(f"key mapping up to date: {rel}")
            continue
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as f:
            f.write(content)
        log(f"key mapping of Zero Hour written: {rel}")
    names = ", ".join(f"`{os.path.relpath(commandmap_path(dest, k), dest)}`" for k in sorted(plan))
    return ["", f"- Key mapping of Zero Hour (from `{zh_src}`): {names}. "
            "Switch off: `setup_assets.py --generals-tastenbelegung`."]


def remove_zh_commandmap(dest, zh_src, log):
    """Removes only loose CommandMap.ini files that are byte-identical to a Zero Hour file (from this script)."""
    zh = commandmap_files(zh_src, [zh_src, os.path.join(zh_src, PROFILES["zh"]["base_subdir"])],
                          PROFILES["zh"]["big_exclude"]) if os.path.isdir(zh_src) else {}
    zh_contents = set(zh.values())
    data_root = os.path.join(dest, DATA_DIR)
    if not os.path.isdir(data_root):
        return
    for sub in os.listdir(data_root):
        f = os.path.join(data_root, sub, "CommandMap.ini")
        if not os.path.isfile(f):
            continue
        if open(f, "rb").read() in zh_contents:
            os.remove(f)
            log(f"key mapping of Zero Hour removed: Data\\{sub}\\CommandMap.ini")
        else:
            log(f"WARNING: {f} is not a Zero Hour copy and stays")


# User interface of Zero Hour for Generals: layouts that Generals is to show like Zero Hour. They come from
# the window archive of Zero Hour and are stored as loose files (loose files take precedence over the
# archives). The texts of the Zero Hour layouts that Generals does not have are in Data/Text (project texts).
ZH_FENSTER_ARCHIV = "WindowZH.big"
ZH_FENSTER_DATEIEN = (
    "Window" + chr(92) + "Menus" + chr(92) + "OptionsMenu.wnd",
)


def zh_fenster_pfad(dest, eintrag):
    return os.path.join(dest, *eintrag.split(chr(92)))


def apply_zh_fenster(dest, zh_src, log):
    """Writes the Zero Hour layouts as loose files; returns the lines for FIXES.md."""
    archiv = os.path.join(zh_src, ZH_FENSTER_ARCHIV)
    if not os.path.isfile(archiv):
        raise RuntimeError(f"{ZH_FENSTER_ARCHIV} missing in {zh_src}")
    namen = []
    for eintrag in ZH_FENSTER_DATEIEN:
        inhalt = big_read(archiv, eintrag)
        out = zh_fenster_pfad(dest, eintrag)
        rel = os.path.relpath(out, dest)
        namen.append(f"`{rel}`")
        if os.path.isfile(out) and open(out, "rb").read() == inhalt:
            log(f"Zero Hour layout up to date: {rel}")
            continue
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as f:
            f.write(inhalt)
        log(f"Zero Hour layout written: {rel}")
    return ["", f"- Oberflaeche von Zero Hour (aus `{archiv}`): {', '.join(namen)}. "
            "Switch off: delete the files."]


def remove_zh_fenster(dest, zh_src, log):
    """Removes only loose layouts that are byte-identical to the Zero Hour file (from this script)."""
    archiv = os.path.join(zh_src, ZH_FENSTER_ARCHIV)
    if not os.path.isfile(archiv):
        return
    for eintrag in ZH_FENSTER_DATEIEN:
        out = zh_fenster_pfad(dest, eintrag)
        if os.path.isfile(out) and open(out, "rb").read() == big_read(archiv, eintrag):
            os.remove(out)
            log(f"Zero Hour layout removed: {os.path.relpath(out, dest)}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", choices=sorted(PROFILES), default="generals", help="Asset-Profil")
    ap.add_argument("--source", help="EA installation (read only), default GZH_EA_GENERALS or GZH_EA_ZH")
    ap.add_argument("--dest", help="target asset folder, default GZH_ASSETS_GENERALS or GZH_ASSETS_ZH")
    ap.add_argument("--zh-source", help="Zero Hour installation for the key mapping (read only), "
                    "default GZH_EA_ZH")
    ap.add_argument("--generals-tastenbelegung", action="store_true",
                    help="profile generals: keep the own Generals key mapping (no ZH copy)")
    args = ap.parse_args()
    prof = PROFILES[args.game]
    # realpath: links and junctions must not hide that both are the same place
    src = os.path.realpath(args.source or pfade.ea_installation(args.game, hinweis="or --source"))
    dst = os.path.realpath(args.dest or pfade.assets(args.game, hinweis="or --dest"))
    if not os.path.isfile(os.path.join(src, prof["marker"])):
        sys.exit(f"source without {prof['marker']}: {src}")
    inside = [os.path.normcase(p).rstrip(os.sep) + os.sep for p in (src, dst)]
    if inside[0].startswith(inside[1]) or inside[1].startswith(inside[0]):
        sys.exit("source and target are identical or one lies in the other; the EA installation is never written to")
    os.makedirs(dst, exist_ok=True)
    log = print

    copy_bigs(src, dst, prof["big_exclude"], log)
    copied = 0
    for name in prof["extra_files"]:
        s = os.path.join(src, name)
        if not os.path.isfile(s):
            log(f"WARNING: missing in the source: {name}")
            continue
        copied += copy_file(s, os.path.join(dst, name), log)
    log(f"Zusatzdateien: {len(prof['extra_files'])} geprueft, {copied} kopiert")
    copy_tree(os.path.join(src, DATA_DIR), os.path.join(dst, DATA_DIR), log, prof["data_exclude"])
    if prof["base_subdir"]:
        base_src = os.path.join(src, prof["base_subdir"])
        if not os.path.isdir(base_src):
            sys.exit(f"source without base archives: {base_src}")
        copy_bigs(base_src, os.path.join(dst, prof["base_subdir"]), prof["big_exclude"], log)
    lines = apply_fixes(dst, prof["fixes"], log)
    if args.game == "generals":
        zh_src = args.zh_source or pfade.ea_installation("zh", pflicht=False)
        zh_src = os.path.abspath(zh_src) if zh_src else None
        if zh_src and os.path.normcase(zh_src) == os.path.normcase(dst):
            sys.exit("Zero Hour source and target are identical")
        if args.generals_tastenbelegung:
            if zh_src:
                remove_zh_commandmap(dst, zh_src, log)
                remove_zh_fenster(dst, zh_src, log)
        elif zh_src and os.path.isfile(os.path.join(zh_src, PROFILES["zh"]["marker"])):
            try:
                lines += apply_zh_commandmap(dst, zh_src, prof["big_exclude"], log)
            except RuntimeError as e:
                log(f"WARNING: key mapping not aligned: {e}")
            try:
                lines += apply_zh_fenster(dst, zh_src, log)
            except RuntimeError as e:
                log(f"WARNING: Zero Hour interface not taken over: {e}")
        else:
            log(f"WARNING: no Zero Hour installation under {zh_src or '(GZH_EA_ZH not set)'} (--zh-source); "
                "Generals keeps its key mapping")
    write_fixes_md(dst, lines)
    log(f"fertig: {dst}")


if __name__ == "__main__":
    main()
