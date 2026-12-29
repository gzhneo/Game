#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Check the continuity of the display time.

Reads the CSV from `-logRenderTime <file>` (GameEngine.cpp, logRenderTime) and checks whether the
displayed time runs continuously with real time across tick and intermediate frames.

Columns of the CSV: ms, kind, tick, frame, alpha, display, ticklen
  kind T = tick frame after the logic (interpolated), R = intermediate frame (interpolated),
      F = tick frame before the logic without interpolation (-fixedTimeStep, time lapse, frozen
          camera path). In F frames the camera already stands at display + 1.
  display = tick - 1 + alpha in Ticks

Consecutive frames that are both T or R and at most --gap ms
apart are evaluated (loading, Alt-Tab and catching up separate the sections). Reported:
  rueckwaerts  display has fallen -- the frame shows an earlier state than the previous one.
               This was exactly the double-image bug; should be 0.
  `schritt`      increase of display per frame in ticks (at 60 Hz and 30 ticks/s 0.5)
  `gleichlauf`   increase of display * ticklen minus increase of ms, i.e. how far the displayed time
               slips against real time from one frame to the next (ms). The ms column is taken
               after drawing, alpha already before; the spread therefore contains the
               fluctuating draw and present duration. With VSync a few ms are normal.

Usage:
    python tools/render/rendertime_check.py rendertime.csv
    python tools/render/rendertime_check.py rendertime.csv --skip 300 --gap 100

Return value 0 = no backward steps, 1 = backward steps found, 2 = file unusable.
"""

import argparse
import csv
import sys


def quantile(values, q):
    if not values:
        return float('nan')
    s = sorted(values)
    return s[min(len(s) - 1, int(q * (len(s) - 1) + 0.5))]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('csv', help='file from -logRenderTime')
    ap.add_argument('--skip', type=int, default=0, help='skip the first N frames (start, fade-in)')
    ap.add_argument('--gap', type=float, default=100.0, help='a larger distance in ms separates sections (default 100)')
    ap.add_argument('--eps', type=float, default=1e-3, help='tolerance for backward steps in ticks')
    ap.add_argument('--list', type=int, default=10, help='show this many backward steps individually')
    a = ap.parse_args()

    rows = []
    with open(a.csv, newline='') as f:
        for r in csv.DictReader(f):
            try:
                rows.append((float(r['ms']), r['kind'], int(r['tick']), int(r['frame']),
                             float(r['alpha']), float(r['display']), float(r['ticklen'])))
            except (KeyError, ValueError):
                print('unreadable line:', r)
                return 2
    rows = rows[a.skip:]
    if len(rows) < 2:
        print('too few frames')
        return 2

    arten = {}
    for r in rows:
        arten[r[1]] = arten.get(r[1], 0) + 1
    dauer = rows[-1][0] - rows[0][0]
    print('Frames: %d in %.1f s (%s), %.1f frames/s' % (
        len(rows), dauer / 1000.0, ', '.join('%s %d' % kv for kv in sorted(arten.items())),
        (len(rows) - 1) * 1000.0 / dauer if dauer > 0 else 0.0))

    schritte, gleichlauf, rueck = [], [], []
    paare = 0
    for prev, cur in zip(rows, rows[1:]):
        if prev[1] not in 'TR' or cur[1] not in 'TR':
            continue
        dms = cur[0] - prev[0]
        if dms > a.gap:
            continue
        paare += 1
        d = cur[5] - prev[5]
        schritte.append(d)
        gleichlauf.append(d * cur[6] - dms)
        if d < -a.eps:
            rueck.append((prev, cur))

    print('evaluated frame pairs (T/R, distance <= %.0f ms): %d' % (a.gap, paare))
    if paare == 0:
        print('no interpolated frames -- did the game run in decoupled mode (without -fixedTimeStep/time lapse)?')
        return 2
    print('rueckwaerts: %d' % len(rueck))
    for prev, cur in rueck[:a.list]:
        print('  %.3f ms %s tick %d alpha %.4f display %.4f  ->  %.3f ms %s tick %d alpha %.4f display %.4f' % (
            prev[0], prev[1], prev[2], prev[4], prev[5], cur[0], cur[1], cur[2], cur[4], cur[5]))
    print('step in ticks        p1 %.3f  p50 %.3f  p99 %.3f  min %.3f  max %.3f' % (
        quantile(schritte, 0.01), quantile(schritte, 0.5), quantile(schritte, 0.99), min(schritte), max(schritte)))
    abw = [abs(g) for g in gleichlauf]
    print('sync in ms           p50 %.2f  p95 %.2f  p99 %.2f  max %.2f  (absolute)' % (
        quantile(abw, 0.5), quantile(abw, 0.95), quantile(abw, 0.99), max(abw)))
    return 1 if rueck else 0


if __name__ == '__main__':
    sys.exit(main())
