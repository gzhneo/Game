#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Compares the upload logs of two runs of the same scene (game switch -logUploads).

With  -crcLog <file> -logUploads <from> <to>  the game writes per drawn frame of a game a line
"UPLOADS <frame> SUM uploads=.. bytes=.. upload=<hash> draws=.. draw=<hash>" and for the logic frames
<from> to <to> additionally per upload a line "UPLOADS <frame> U ..." (kind, bytes, offset, hash of the data,
content of the target afterwards), per GPU copy "C ..." and per draw "D ..." (kind, count, content of vertex/index buffer and
textures, hash of the sampler and render states, of the VS/PS constants, of the object and frame constants, of the
uploads since the previous draw and of everything together).

Output: the frames with a differing sum (first the upload, then the draw hashes) and for every frame with
single lines the first differing line of both runs with the fields that differ, and a few lines
before it. The first differing U line names the writer (kind and size); the first differing D line which
input of the draw is different.

  python tools/render/uploads_diff.py lauf-a/runner.log lauf-b/runner.log
  python tools/render/uploads_diff.py --kontext 5 --alle a.log b.log    # all differing frames in detail

Return value 0: equal; 1: deviations; 2: read error or no UPLOADS lines.
"""

import argparse
import signal
import sys


def lesen(pfad):
    summen, zeilen = {}, {}
    with open(pfad, encoding="latin-1", errors="replace") as f:
        for z in f:
            t = z.split()
            if len(t) < 3 or t[0] != "UPLOADS" or not t[1].isdigit():
                continue
            frame = int(t[1])
            if t[2] == "SUMME":
                # a frame can be drawn several times (pure render frames); all sums count
                summen.setdefault(frame, []).append(" ".join(t[3:]))
            else:
                zeilen.setdefault(frame, []).append(t[2:])
    return summen, zeilen


def felder(t):
    """Field name=value -> dict; positional fields (kind, number, child) under their index."""
    d = {}
    for i, w in enumerate(t):
        if "=" in w:
            k, v = w.split("=", 1)
            d[k] = v
        else:
            d["#%d" % i] = w
    return d


def ohne_nummer(t):
    # the running number (field 1 for U and D) shifts behind an additional line; compared is
    # der Inhalt.
    return [w for i, w in enumerate(t) if not (i == 1 and t[0] in ("U", "D"))]


def main():
    if hasattr(signal, "SIGPIPE"):
        signal.signal(signal.SIGPIPE, signal.SIG_DFL)  # output to head
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--kontext", type=int, default=3, help="lines before the first deviation (default 3)")
    ap.add_argument("--alle", action="store_true", help="show every differing frame with single lines, not just the first")
    a = ap.parse_args()
    try:
        sa, za = lesen(a.a)
        sb, zb = lesen(a.b)
    except OSError as e:
        print("Lesefehler: %s" % e)
        return 2
    if not sa or not sb:
        print("no UPLOADS lines (game switches -logUploads and -crcLog set?)")
        return 2

    gemeinsam = sorted(set(sa) & set(sb))
    abweichend = [f for f in gemeinsam if sa[f] != sb[f]]
    print("Frames with sum: %d / %d, common %d, differing %d" % (len(sa), len(sb), len(gemeinsam), len(abweichend)))
    for f in abweichend[:20]:
        print("  Frame %d" % f)
        for x, y in zip(sa[f], sb[f]):
            if x != y:
                print("    a: %s\n    b: %s" % (x, y))
    if len(abweichend) > 20:
        print("  ... %d more" % (len(abweichend) - 20))

    detail = sorted(set(za) & set(zb))
    gezeigt = 0
    for f in detail:
        la, lb = za[f], zb[f]
        n = next((i for i, (x, y) in enumerate(zip(la, lb)) if ohne_nummer(x) != ohne_nummer(y)), None)
        if n is None:
            if len(la) != len(lb):
                print("\nFrame %d: equal up to line %d, then one run ends (a %d, b %d lines)" % (f, min(len(la), len(lb)), len(la), len(lb)))
                gezeigt += 1
            continue
        print("\nFrame %d: first differing line %d of %d/%d" % (f, n + 1, len(la), len(lb)))
        for i in range(max(0, n - a.kontext), n):
            print("    = %s" % " ".join(la[i]))
        print("  a: %s" % " ".join(la[n]))
        print("  b: %s" % " ".join(lb[n]))
        fa, fb = felder(la[n]), felder(lb[n])
        anders = [k for k in fa if k in fb and fa[k] != fb[k] and not (k == "#1" and la[n][0] in ("U", "D"))]
        if anders:
            print("  different: %s" % ", ".join(k for k in anders))
        gezeigt += 1
        if not a.alle:
            break
    if not detail:
        print("\nno single lines (frame range of -logUploads outside the game?)")
    return 1 if abweichend or gezeigt else 0


if __name__ == "__main__":
    sys.exit(main())
