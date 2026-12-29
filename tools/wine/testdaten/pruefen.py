#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Checks the generated data with the engine's real parsers, without GZHNeoZH.exe.

    python3 tools/wine/testdaten/pruefen.py [data folder]

Without a data folder a fresh one is generated (work folder next to the fuzz work folder). The INI files of the
game logic are concatenated into one file in the engine's load order and loaded with the
fuzz harness (tools/fuzz/engine, IniFuzz --run); every map goes through MapFuzz --run.
The harness creates the data stores of the game logic; it does not check user interface, sound and window
(it skips block types it does not know). It has no image list either, so the image names of objects, buttons and
upgrades are compared here with the MappedImage entries.

    ENGINEFUZZ_DIR=<folder>   work folder of the harness (default ${TMPDIR:-/tmp}/cnc-enginefuzz)
    HARNESS_VERBOSE=1         print the debug log and every assertion (set here)

Exit code 0: everything loaded, otherwise the first error.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, HERE)

# Load order of the engine (GameEngine::init); block types without a store in the harness are missing here.
ORDER = [
    'Data/INI/Default/GameData.ini',
    'Data/INI/Science.ini',
    'Data/INI/PlayerTemplate.ini',
    'Data/INI/FXList.ini',
    'Data/INI/Weapon.ini',
    'Data/INI/ObjectCreationList.ini',
    'Data/INI/Locomotor.ini',
    'Data/INI/SpecialPower.ini',
    'Data/INI/DamageFX.ini',
    'Data/INI/Armor.ini',
    'Data/INI/Default/Object.ini',
    'Data/INI/Object/TestObjects.ini',
    'Data/INI/Upgrade.ini',
    'Data/INI/AIData.ini',
    'Data/INI/Crate.ini',
]


# Asked for by the code but absent on purpose: the debug button is created by the code itself; the local
# general's portrait, name and traits exist only in the campaign layout (the load screen then takes the
# faction image, LoadScreen.cpp).
ABSENT_ON_PURPOSE = {'mainmenu.wnd:DebugButtonLoadMap', 'multiplayerloadscreen.wnd:LocalGeneralFeatures',
                     'multiplayerloadscreen.wnd:LocalGeneralName', 'multiplayerloadscreen.wnd:LocalGeneralPortrait',
                     # combo boxes the setup menus create themselves when the layout has none
                     'langameoptionsmenu.wnd:ComboBoxGracePeriod', 'langameoptionsmenu.wnd:ComboBoxMaxZoom',
                     'skirmishgameoptionsmenu.wnd:ComboBoxGracePeriod'}
# These build the tabs of the options menu at run time; the names in them belong to windows they create.
CREATES_WINDOWS = {'OptionsMenuTabs.cpp', 'OptionsMenuMods.cpp'}
# OptionsMenuTabs.cpp places every window of this layout again.
PLACED_BY_CODE = {'Menus/OptionsMenu.wnd'}
IMAGE_ASSERTION = re.compile(r'ASSERTION: .* is looking for (?:Portrait|ButtonImage|button image) ')


def strip_labels(text):
    """The harness has no game text (TheGameText is null); fields that translate a label at parse time
    (DisplayName, RankName, Description) would crash it and are dropped before loading."""
    return re.sub(r'(?m)^\s*(DisplayName|RankName|Description)\s*=.*$', '', text)


def check_rects():
    """SCREENRECT is absolute, also for children: a child outside its parent is usually written relative to the
    parent by mistake. Returns "file: child outside parent" lines."""
    import gen_wnd
    out = []
    for fn, text in sorted(gen_wnd.window_files().items()):
        if fn in PLACED_BY_CODE:
            continue
        stack, last, upper = [], None, None
        for line in text.splitlines():
            line = line.strip()
            m = re.match(r'SCREENRECT = UPPERLEFT: (-?\d+) (-?\d+),', line)
            if m:
                upper = (int(m.group(1)), int(m.group(2)))
                continue
            m = re.match(r'BOTTOMRIGHT: (-?\d+) (-?\d+),', line)
            if m and upper:
                r = upper + (int(m.group(1)), int(m.group(2)))
                upper = None
                p = stack[-1] if stack else None
                if p and (r[0] < p[0] or r[1] < p[1] or r[2] > p[2] or r[3] > p[3]):
                    out.append('%s: %s outside %s' % (fn, r, p))
                last = r
            elif line == 'CHILD':
                stack.append(last)
            elif line == 'ENDALLCHILDREN':
                stack.pop()
    return out


def check_windows(data):
    """Every "File.wnd:Name" the engine code asks for must exist in the generated file of that name
    (files the data set does not generate are skipped). Format names (%d, %02d) must match at least
    one window. Returns the list of missing names."""
    have = {}
    wnd_dir = os.path.join(data, 'Window')
    for base, _dirs, files in os.walk(wnd_dir):
        for name in files:
            with open(os.path.join(base, name), 'rb') as f:
                text = f.read().decode('latin-1')
            have[name.lower()] = set(re.findall(r'NAME = "[^:"]+:([^"]+)"', text))
    asked = {}
    for top in ('GameEngine', 'Platform'):
        for base, _dirs, files in os.walk(os.path.join(ROOT, 'Code', top)):
            for name in files:
                if not name.endswith('.cpp') or name in CREATES_WINDOWS:
                    continue
                with open(os.path.join(base, name), 'rb') as f:
                    text = re.sub(r'//[^\n]*', '', f.read().decode('latin-1'))
                for m in re.finditer(r'"([A-Za-z0-9_]+\.wnd):([A-Za-z0-9_%]+)"', text):
                    asked.setdefault(m.group(1).lower(), set()).add(m.group(2))
    missing = []
    for wnd, names in sorted(asked.items()):
        if wnd not in have:
            continue
        for n in sorted(names):
            if '%' in n:
                pattern = re.compile('^' + re.sub(r'%0?\d*d', r'\\d+', re.escape(n).replace('\\%', '%')) + '$')
                ok = any(pattern.match(h) for h in have[wnd])
            else:
                ok = n in have[wnd]
            if not ok and '%s:%s' % (wnd, n) not in ABSENT_ON_PURPOSE:
                missing.append('%s:%s' % (wnd, n))
    return missing


def check_images(data):
    """Image names the INI files and layouts use without a MappedImage entry."""
    have, used = set(), {}
    for top in ('Data', 'Window'):
        for base, _dirs, files in os.walk(os.path.join(data, top)):
            for name in files:
                if not name.endswith(('.ini', '.wnd')):
                    continue
                with open(os.path.join(base, name), 'rb') as f:
                    text = f.read().decode('latin-1')
                have.update(re.findall(r'(?m)^MappedImage (\S+)', text))
                for m in re.finditer(r'(?m)^\s*(?:SelectPortrait|ButtonImage|SideIconImage|LoadScreenImage|FlagWaterMark)\s*=\s*(\S+)|\bIMAGE: ([^\s,;]+)', text):
                    used.setdefault(m.group(1) or m.group(2), name)
    return ['%s (%s)' % (n, f) for n, f in sorted(used.items()) if n not in have and n != 'NoImage']


def main():
    env = dict(os.environ)
    env.setdefault('ENGINEFUZZ_DIR', os.path.join(os.environ.get('TMPDIR', '/tmp'), 'cnc-enginefuzz'))
    env['HARNESS_VERBOSE'] = '1'
    if len(sys.argv) > 1:
        data = sys.argv[1]
    else:
        import generate
        data = tempfile.mkdtemp(prefix='cnc-testdaten-')
        generate.build(data)
    text = []
    for rel in ORDER:
        with open(os.path.join(data, *rel.split('/')), 'rb') as f:
            text.append(strip_labels(f.read().decode('latin-1')))
    work = tempfile.mkdtemp(prefix='cnc-harness-')
    os.makedirs(os.path.join(work, 'seeds', 'base'))
    os.makedirs(os.path.join(work, 'Data', 'INI'))
    os.makedirs(os.path.join(work, 'Data', 'English'))
    for name in ('ParticleSystem.ini', 'Animation2D.ini'):
        shutil.copy(os.path.join(data, 'Data', 'INI', name), os.path.join(work, 'Data', 'INI', name))
    with open(os.path.join(ROOT, 'tools', 'fuzz', 'seeds', 'text', 'small.csf'), 'rb') as f:
        csf = f.read()
    with open(os.path.join(work, 'Data', 'English', 'Generals.csf'), 'wb') as f:
        f.write(csf)
    # The logic INIs go in as base data: override mode (a map.ini) rejects modules without AddModule.
    with open(os.path.join(work, 'seeds', 'base', 'logik.ini'), 'wb') as f:
        f.write('\r\n'.join(text).encode('latin-1'))
    with open(os.path.join(work, 'empty.ini'), 'wb') as f:
        f.write(b'; empty\r\n')
    fuzz = env['ENGINEFUZZ_DIR']
    env.setdefault('WINEPREFIX', os.path.expanduser('~/.wine-cnc'))
    env.setdefault('WINEDEBUG', '-all')
    # Wine 9.0 aborts when TMPDIR is set, whatever its value.
    env.pop('TMPDIR', None)
    wine = env.get('WINE') or shutil.which('wine64') or '/usr/lib/wine/wine64'

    def harness(exe, name):
        p = subprocess.run([wine, os.path.join(fuzz, exe), '--run', 'seeds', name], cwd=work, env=env,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return p.returncode, p.stdout

    failed = 0
    missing = check_windows(data)
    print('=== Windows: %d names from the code are missing in the generated layouts' % len(missing))
    for m in missing:
        print('  missing: ' + m)
    failed |= bool(missing)
    outside = check_rects()
    print('=== Windows: %d child windows outside their parent window' % len(outside))
    for m in outside:
        print('  ' + m)
    failed |= bool(outside)
    images = check_images(data)
    print('=== Images: %d names without a MappedImage entry' % len(images))
    for m in images:
        print('  ' + m)
    failed |= bool(images)

    def report(title, rc, out):
        lines = [l for l in out.splitlines() if not IMAGE_ASSERTION.search(l)]
        count = sum('ASSERTION' in l for l in lines)
        print('=== %s: exit code %d, %d assertions' % (title, rc, count))
        print('\n'.join(lines))
        return rc != 0 or count > 0 or ': loaded, ' not in out
    failed |= report('INI files of the game logic', *harness('IniFuzz.exe', 'empty.ini'))
    for root, _dirs, files in os.walk(os.path.join(data, 'Maps')):
        for name in sorted(files):
            if name.lower().endswith('.map'):
                failed |= report('Map ' + name, *harness('MapFuzz.exe', os.path.join(root, name)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
