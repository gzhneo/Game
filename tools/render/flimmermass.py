#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Flicker measure of an image sequence.

Input: a folder with consecutive images of a slow camera path (shot_NNNNNN.bmp, for example with
-shotEvery 1). Measured is the second temporal difference per pixel, |I(t+1) - 2 I(t) + I(t-1)|, averaged over
all pixels and image triples, in grey levels 0..255. Uniform motion (scrolling) almost drops out; what
remains is edge crawling and flicker from image to image. Smaller is calmer.

Usage:  flimmermass.py <folder> [<folder> ...] [--zeilen TOP:BOTTOM]
  --zeilen  only these image rows (for example 0:470 without the command bar)
"""
import argparse
import glob
import os
import sys

from PIL import Image


def grau(pfad, zeilen):
    bild = Image.open(pfad).convert('L')
    if zeilen:
        bild = bild.crop((0, zeilen[0], bild.width, zeilen[1]))
    return bild.tobytes()


def flimmern(ordner, zeilen):
    bilder = sorted(glob.glob(os.path.join(ordner, '*.bmp')))
    if len(bilder) < 3:
        return None, len(bilder)
    summe = 0
    anzahl = 0
    a = grau(bilder[0], zeilen)
    b = grau(bilder[1], zeilen)
    for pfad in bilder[2:]:
        c = grau(pfad, zeilen)
        summe += sum(abs(x - 2 * y + z) for x, y, z in zip(a, b, c))
        anzahl += len(a)
        a, b = b, c
    return summe / anzahl, len(bilder)


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('ordner', nargs='+')
    p.add_argument('--zeilen', help='OBEN:UNTEN')
    args = p.parse_args()
    zeilen = tuple(int(v) for v in args.zeilen.split(':')) if args.zeilen else None
    for ordner in args.ordner:
        wert, n = flimmern(ordner, zeilen)
        if wert is None:
            print('%s: too few images (%d)' % (ordner, n))
            continue
        print('%-40s flicker measure %.3f (%d images)' % (os.path.basename(os.path.normpath(ordner)), wert, n))
    return 0


if __name__ == '__main__':
    sys.exit(main())
