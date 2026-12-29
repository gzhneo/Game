#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Checks the project's own game texts (Data/Text/<language>.str, CP1252).

- Every language file has the same IDs as english.str, with the same format placeholders.
- Every ID "GZH:..." in the code is in english.str; every ID in english.str is used (in the code or,
  according to IN_FENSTERN or IN_TASTENBELEGUNG, in a window file or in the key mapping of EA).

Exit code 0 means passed."""
import os, re, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TEXTE = os.path.join(ROOT, 'Data', 'Text')
# Texts that EA's window files (.wnd) name instead of the code: added for Generals because it takes Zero Hour's windows
# over (OptionsMenu.wnd from WindowZH.big, tools/assets/setup_assets.py).
IN_FENSTERN = {'GUI:DoubleClickAttackMove', 'GUI:RetaliationTitle', 'GUI:HeatEffects', 'TOOLTIP:HeatEffects',
               'TOOLTIP:DoubleClickAttackMove', 'GUI:Retaliation'}
# Texts that EA's key mapping (CommandMap.ini) names: Generals takes the mapping over from Zero Hour
# (tools/assets/setup_assets.py); the English one has SELECT_ALL_AIRCRAFT, whose text exists only in Zero Hour.
IN_TASTENBELEGUNG = {'GUI:SelectAllAircraft', 'GUI:SelectAllAircraftDescription'}
PLATZHALTER = re.compile(r'%[-+ #0-9.]*(?:l|h|ll)?[a-zA-Z]')


def lesen(pfad):
    eintraege = {}
    zeilen = open(pfad, encoding='cp1252').read().splitlines()
    i = 0
    while i < len(zeilen):
        z = zeilen[i].strip()
        i += 1
        if not z or z.startswith('//'):
            continue
        kennung, text = z, None
        while i < len(zeilen):
            t = zeilen[i].strip()
            i += 1
            if t.lower() == 'end':
                break
            if t.startswith('"') and text is None:
                text = t[1:t.rfind('"')] if t.count('"') >= 2 else t[1:]
        if kennung in eintraege:
            raise SystemExit('%s: %s duplicate' % (pfad, kennung))
        eintraege[kennung] = text or ''
    return eintraege


def main():
    fehler = []
    en = lesen(os.path.join(TEXTE, 'english.str'))
    for datei in sorted(os.listdir(TEXTE)):
        if not datei.endswith('.str') or datei == 'english.str':
            continue
        andere = lesen(os.path.join(TEXTE, datei))
        for k in sorted(set(en) - set(andere)):
            fehler.append('%s: %s missing' % (datei, k))
        for k in sorted(set(andere) - set(en)):
            fehler.append('%s: %s is not in english.str' % (datei, k))
        for k in sorted(set(en) & set(andere)):
            if PLATZHALTER.findall(en[k]) != PLATZHALTER.findall(andere[k]):
                fehler.append('%s: %s has different placeholders' % (datei, k))
    benutzt = set()
    for wurzel, _, dateien in os.walk(os.path.join(ROOT, 'Code')):
        for d in dateien:
            if d.endswith(('.cpp', '.h')):
                benutzt |= set(re.findall(r'"(GZH:[A-Za-z0-9_]+)"', open(os.path.join(wurzel, d), encoding='latin-1').read()))
    for k in sorted(benutzt - set(en)):
        fehler.append('Code uses %s, english.str does not know it' % k)
    for k in sorted(set(en) - benutzt - IN_FENSTERN - IN_TASTENBELEGUNG):
        fehler.append('english.str: %s is not used in the code' % k)
    for f in fehler:
        print(f)
    print('%d texts, %d language files, %d errors' % (len(en), len([d for d in os.listdir(TEXTE) if d.endswith('.str')]), len(fehler)))
    return 1 if fehler else 0


if __name__ == '__main__':
    sys.exit(main())
