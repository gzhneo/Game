#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Image series of the options menu for inspection (Windows only).

Per exe and resolution two runs in a window with an own user folder (the user's settings stay
untouched), screenshots through the test sequence command foto:
  menue   main menu; options from the main menu (the main menu behind must be hidden) with all pages;
          change the detail level and accept (dialog); main menu afterwards (the buttons must be back)
  partie  combat on --karte; game menu; options from the game menu; back into the game menu
  skirmish  skirmish menu, every column opened once; map selection
  lan     LAN lobby; opened game, every column, grace period and zoom opened once; map selection

The images come as PNG to <out>/<exe>_<language>_<width>x<height>/NN_<what>.png, plus per run an overview
uebersicht.png and ergebnis.txt (exit code, test sequence OK/ERROR, number of images).

Usage (from the root of the repo):
  python tools/abnahme/optionen_bilder.py --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe \\
      --exe build-x64/Generals/Code/Main/Release/GZHNeo.exe --aufloesung 800x600 --aufloesung 1920x1080
  --sprache english needs game data with English archives next to the exe.
  Without sound (-noaudio). --vollbild starts with -fullscreen instead of -win (occupies the screen; only after asking), the
  folders then get the suffix _vollbild.
Exit code 0 if all runs ended the test sequence without errors and delivered all images.
"""
import argparse
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

SEITEN = ['Display', 'Details', 'Effects', 'Sound', 'Controls', 'Game']


def ablauf_menue():
    z, namen = [], []

    def foto(name):
        z.extend(['wait 40', 'screenshot', 'wait 10'])
        namen.append(name)
    z += ['mainMenu']
    foto('mainMenu')
    z += ['click MainMenu.wnd:ButtonOptions', 'window OptionsMenu.wnd:ButtonAccept']
    foto('optionen_start')
    for s in SEITEN:
        z += [f'click OptionsMenu.wnd:ButtonTab{s}']
        foto(f'optionen_{s.lower()}')
        if s == 'Effects':
            z += ['click OptionsMenu.wnd:ButtonWeaponEffects']
            foto('optionen_weapons')
    # detail level Low (entry 3) and accept: dialog "detail level changed" or restart
    z += ['click OptionsMenu.wnd:ButtonTabDisplay', 'select OptionsMenu.wnd:ComboBoxDetail 3', 'wait 10',
          'click OptionsMenu.wnd:ButtonAccept', 'wait 60']
    foto('dialog')
    z += ['clickIf MessageBox.wnd:ButtonOk 200', 'clickIf MessageBox.wnd:ButtonYes 60', 'mainMenu']
    foto('hauptmenue_danach')
    z += ['quit']
    return z, namen


def ablauf_partie():
    z, namen = [], []

    def foto(name):
        z.extend(['wait 40', 'screenshot', 'wait 10'])
        namen.append(name)
    z += ['game', 'wait 150']
    foto('game')
    z += ['gameMenu', 'window QuitMenu.wnd:ButtonOptions']
    foto('gameMenu')
    z += ['click QuitMenu.wnd:ButtonOptions', 'window OptionsMenu.wnd:ButtonAccept']
    foto('optionen_aus_spielmenue')
    z += ['click OptionsMenu.wnd:ButtonBack', 'window QuitMenu.wnd:ButtonReturn']
    foto('spielmenue_danach')
    z += ['quit']
    return z, namen


def ablauf_skirmish():
    z, namen = [], []

    def foto(name):
        z.extend(['wait 40', 'screenshot', 'wait 10'])
        namen.append(name)
    w = 'SkirmishGameOptionsMenu.wnd:'
    z += ['mainMenu', 'clickIf MainMenu.wnd:ButtonSinglePlayer 60', 'click MainMenu.wnd:ButtonSkirmish 900',
          f'window {w}ButtonStart 900', f'select {w}ComboBoxPlayer1 2']
    foto('skirmish')
    # every column opened once: the lists show all entries, also the long ones
    for combo in ['ComboBoxPlayer1', 'ComboBoxColor0', 'ComboBoxPlayerTemplate0', 'ComboBoxTeam0', 'ComboBoxGracePeriod']:
        z += [f'clickIf {w}{combo} 60']
        foto(f'skirmish_{combo[8:].lower()}')
        z += [f'clickIf {w}{combo} 60']
    z += [f'click {w}ButtonSelectMap', 'window SkirmishMapSelectMenu.wnd:ButtonOK 900']
    foto('kartenauswahl')
    z += ['click SkirmishMapSelectMenu.wnd:ButtonBack', f'window {w}ButtonStart 900', f'click {w}ButtonBack', 'mainMenu',
          'quit']
    return z, namen


def ablauf_lan():
    z, namen = [], []

    def foto(name):
        z.extend(['wait 40', 'screenshot', 'wait 10'])
        namen.append(name)
    w = 'LanGameOptionsMenu.wnd:'
    z += ['mainMenu', 'clickIf MainMenu.wnd:ButtonMultiplayer 60', 'click MainMenu.wnd:ButtonNetwork 900',
          'window LanLobbyMenu.wnd:ButtonHost 900']
    foto('lan_lobby')
    z += ['click LanLobbyMenu.wnd:ButtonHost', f'window {w}ButtonStart 900']
    foto('lan_spiel')
    # every column and both own selection fields (grace period, zoom) opened once
    for combo in ['ComboBoxPlayer1', 'ComboBoxColor0', 'ComboBoxPlayerTemplate0', 'ComboBoxTeam0', 'ComboBoxGracePeriod',
                  'ComboBoxMaxZoom']:
        z += [f'clickIf {w}{combo} 60']
        foto(f'lan_{combo[8:].lower()}')
        z += [f'clickIf {w}{combo} 60']
    z += [f'click {w}ButtonSelectMap', 'window LanMapSelectMenu.wnd:ButtonOK 900']
    foto('lan_kartenauswahl')
    z += ['click LanMapSelectMenu.wnd:ButtonBack', f'window {w}ButtonStart 900', f'click {w}ButtonBack',
          'clickIf MessageBox.wnd:ButtonYes 60', 'window LanLobbyMenu.wnd:ButtonBack 900', 'click LanLobbyMenu.wnd:ButtonBack',
          'mainMenu', 'quit']
    return z, namen


ABLAEUFE = {'menue': ablauf_menue, 'game': ablauf_partie, 'skirmish': ablauf_skirmish, 'lan': ablauf_lan}


def sprache_der_daten(exe, sprache):
    """Language name as the archives next to the exe carry it: german may be german2 for Generals ("Generaele").
    A language without an archive aborts the start instead of falling back."""
    namen = {n.lower()[:-4] for n in os.listdir(os.path.dirname(exe)) if n.lower().endswith('.big')}
    for kandidat in (sprache, sprache + '2'):
        if kandidat in namen or kandidat + 'zh' in namen:
            return kandidat
    sys.exit(f'no language files for {sprache} next to {exe}')


def lauf(exe, sprache, breite, hoehe, art, karte, ziel, warte_slot, vollbild=False):
    exe = os.path.abspath(exe)
    sprache = sprache_der_daten(exe, sprache)
    benutzer = os.path.join(ziel, '_benutzer_' + art)
    if os.path.isdir(benutzer):
        shutil.rmtree(benutzer)
    os.makedirs(benutzer)
    with open(os.path.join(benutzer, 'Settings.ini'), 'w', encoding='utf-8', newline='\r\n') as f:
        f.write(f'[General]\nLanguage = {sprache}\n')
    zeilen, namen = ABLAEUFE[art]()
    skript = os.path.join(ziel, f'ablauf_{art}.txt')
    with open(skript, 'w', encoding='latin-1', newline='\r\n') as f:
        f.write('\n'.join(zeilen) + '\n')
    log = os.path.join(ziel, f'runner_{art}.txt')
    # -fixedTimeStep: otherwise the main menu fades in only after a mouse movement, the images showed only the
    # menu map without interface
    args = [exe, '-fullscreen' if vollbild else '-win', '-xres', str(breite), '-yres', str(hoehe), '-nologo', '-noaudio', '-fixedTimeStep', '-multiInstance', '-ignoreAsserts',
            '-userData', benutzer, '-testScript', skript, '-crcLog', log]
    if art == 'game':
        args += ['-skirmish', karte]
    warte_slot()
    t0 = time.time()
    p = subprocess.run(args, cwd=os.path.dirname(exe), timeout=900)
    dauer = time.time() - t0
    bilder = sorted(f for f in os.listdir(benutzer) if f.lower().startswith('sshot') and f.lower().endswith('.bmp'))
    ok_zeilen, fehler = 0, []
    if os.path.isfile(log):
        with open(log, encoding='latin-1') as f:
            for z in f:
                if 'TESTSCRIPT OK' in z:
                    ok_zeilen += 1
                if 'TESTSCRIPT ERROR' in z:
                    fehler.append(z.strip())
    pngs = []
    try:
        from PIL import Image
        for i, (b, name) in enumerate(zip(bilder, namen)):
            png = os.path.join(ziel, f'{i + 1:02d}_{art}_{name}.png')
            Image.open(os.path.join(benutzer, b)).save(png)
            pngs.append(png)
    except ImportError:
        for i, (b, name) in enumerate(zip(bilder, namen)):
            ziel_bmp = os.path.join(ziel, f'{i + 1:02d}_{art}_{name}.bmp')
            shutil.copy2(os.path.join(benutzer, b), ziel_bmp)
            pngs.append(ziel_bmp)
    gut = p.returncode == 0 and not fehler and len(bilder) == len(namen)
    return gut, (f'{art}: exit {p.returncode}, {dauer:.0f} s, images {len(bilder)}/{len(namen)}, '
                 f'test sequence OK lines {ok_zeilen}' + (f', ERROR: {fehler[0]}' if fehler else '')), pngs


def uebersicht(pngs, datei):
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return
    bilder = [Image.open(p).convert('RGB') for p in pngs]
    if not bilder:
        return
    b = 640
    klein = [im.resize((b, int(im.height * b / im.width))) for im in bilder]
    spalten = 3
    h = max(k.height for k in klein) + 22
    blatt = Image.new('RGB', (spalten * b, ((len(klein) + spalten - 1) // spalten) * h), (32, 32, 32))
    zeichnen = ImageDraw.Draw(blatt)
    for i, (k, p) in enumerate(zip(klein, pngs)):
        x, y = (i % spalten) * b, (i // spalten) * h
        blatt.paste(k, (x, y + 22))
        zeichnen.text((x + 4, y + 4), os.path.splitext(os.path.basename(p))[0], fill=(255, 255, 255))
    blatt.save(datei)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', action='append', required=True)
    ap.add_argument('--aufloesung', action='append', default=None, help='WIDTHxHEIGHT, repeatable (default 800x600)')
    ap.add_argument('--sprache', default='german')
    ap.add_argument('--karte', default='Alpine Assault', help='map for the game (-skirmish)')
    ap.add_argument('--out', default=os.path.join('render-out', 'optionen_bilder'))
    ap.add_argument('--nur', action='append', choices=list(ABLAEUFE), help='only these runs (repeatable)')
    ap.add_argument('--vollbild', action='store_true', help='-fullscreen instead of -win')
    a = ap.parse_args()
    from slot import wait_free
    gesamt = True
    zeilen = []
    for exe in a.exe:
        for auf in a.aufloesung or ['800x600']:
            breite, hoehe = (int(x) for x in auf.lower().split('x'))
            ziel = os.path.abspath(os.path.join(a.out, f'{os.path.splitext(os.path.basename(exe))[0]}_{a.sprache}_{auf}' + ('_vollbild' if a.vollbild else '')))
            os.makedirs(ziel, exist_ok=True)
            alle = []
            for art in (a.nur or list(ABLAEUFE)):
                gut, text, pngs = lauf(exe, a.sprache, breite, hoehe, art, a.karte, ziel, wait_free, a.vollbild)
                alle += pngs
                gesamt &= gut
                zeile = f'{"OK    " if gut else "ERROR "} {os.path.basename(exe)} {a.sprache} {auf} {text}'
                print(zeile, flush=True)
                zeilen.append(zeile)
            uebersicht(alle, os.path.join(ziel, 'uebersicht.png'))
            with open(os.path.join(ziel, 'ergebnis.txt'), 'w', encoding='utf-8') as f:
                f.write('\n'.join(z for z in zeilen if os.path.basename(exe) in z and auf in z) + '\n')
    return 0 if gesamt else 1


if __name__ == '__main__':
    sys.exit(main())
