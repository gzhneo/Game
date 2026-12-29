#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Compare several runs of the same scene exactly.

compare_shots.py checks against a reference with a threshold and PSNR; for the question "is the path
reproducible to the pixel?" every deviation by one level counts, though. This tool compares
any number of run folders image by image without a threshold, groups the runs per image by identical
content (so one sees whether there are exactly two states -- typical for a yes/no decision somewhere
in the program -- or many different ones) and names for every differing group the bounding
rectangle of the deviation.

  python tools/render/compare_runs.py render-out/fahrt-a render-out/fahrt-b render-out/fahrt-c
  python tools/render/compare_runs.py --min 3 ...     # ignore deviations up to 2 levels per channel

Exit code 0: all runs equal in all images; 1: deviations; 2: read error.
Needs Pillow and NumPy (like inspect_shots.py --crops).
"""
import argparse
import glob
import os
import sys

try:
    import numpy as np
    from PIL import Image
except ImportError:
    print("compare_runs.py needs Pillow and NumPy (pip install pillow numpy)")
    sys.exit(2)


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int16)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("runs", nargs="+", help="run folders with shot_*.bmp")
    ap.add_argument("--min", type=int, default=1,
                    help="smallest channel deviation that counts (default 1 = every deviation)")
    a = ap.parse_args()
    if len(a.runs) < 2:
        print("give at least two run folders")
        return 2

    names = sorted(os.path.basename(p) for p in glob.glob(os.path.join(a.runs[0], "shot_*.bmp")))
    if not names:
        print(f"no shot_*.bmp in {a.runs[0]}")
        return 2
    differing = 0
    for name in names:
        images = []
        for run in a.runs:
            path = os.path.join(run, name)
            if not os.path.isfile(path):
                print(f"{name}: missing in {run}")
                return 2
            images.append(load(path))
        # groups of equal images (representative = first run of the group)
        groups = []
        for i, img in enumerate(images):
            for g in groups:
                if np.abs(images[g[0]] - img).max() < a.min:
                    g.append(i)
                    break
            else:
                groups.append([i])
        if len(groups) == 1:
            continue
        differing += 1
        parts = []
        for g in groups[1:]:
            d = np.abs(images[groups[0][0]] - images[g[0]]).max(axis=2) >= a.min
            ys, xs = np.nonzero(d)
            parts.append(f"{int(d.sum())} Pixel x {xs.min()}-{xs.max()} y {ys.min()}-{ys.max()}")
        label = " | ".join("+".join(os.path.basename(a.runs[i].rstrip("/\\")) for i in g) for g in groups)
        print(f"{name}: {len(groups)} states [{label}]; against the first: " + "; ".join(parts))
    print(f"{differing} of {len(names)} images not equal in all runs ({len(a.runs)} runs)")
    return 1 if differing else 0


if __name__ == "__main__":
    sys.exit(main())
