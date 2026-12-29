#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Compares two deep CRC dumps.

The dumps are created with  -crcLog <file> -deepCRCFrames <from> <to>  as <file>.f<frame>.deep,
next to it lies an index <...>.deep.idx with lines "offset ID name" (object or section).

With additionally  -deepCRCFull  every object entry writes the full saved-game state (xfer()
as when saving: physics, locomotor, destination, AI state) instead of only the short crc() excerpt
(status, matrix, health, weapons). The file format (index "offset ID name", sections as byte
ranges) is the same, this script needs no change for it. So the first hidden state deviation between two runs is found, without
new log code in the chassis. Limit: object IDs in xfer() must come from the same
creation order in both runs (same replay), otherwise deviations there are no finding.

Because sections can have different lengths in the two dumps, the whole file is not compared
in one piece, but entry by entry via the common key (ID, name):

  python tools/determinism/deepcrc_diff.py a.f0.deep b.f0.deep [--max 20] [--bytes 64]

Output: entries that occur in only one dump, and for every differing entry the length,
first differing position relative to the start of the entry and a hex excerpt of both sides.
"""
import argparse
import sys


def read_index(path):
    entries = []
    with open(path, "r", encoding="ascii", errors="replace") as f:
        for raw in f:
            parts = raw.rstrip("\n").split(" ", 2)
            if len(parts) < 3:
                continue
            entries.append((int(parts[0]), int(parts[1]), parts[2]))
    return entries


def sections(deep_path):
    data = open(deep_path, "rb").read()
    idx = read_index(deep_path + ".idx")
    result = []
    seen = {}
    for i, (off, oid, name) in enumerate(idx):
        end = idx[i + 1][0] if i + 1 < len(idx) else len(data)
        key = (oid, name)
        # number equal keys (e.g. several -1/RandomSeed)
        n = seen.get(key, 0)
        seen[key] = n + 1
        result.append(((oid, name, n), data[off:end]))
    return result


def hexcut(buf, pos, count):
    start = max(0, pos - 8)
    return f"@{start}: " + buf[start:start + count].hex(" ")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--max", type=int, default=20, help="show at most this many differing entries")
    ap.add_argument("--bytes", type=int, default=48, help="length of the hex excerpt")
    args = ap.parse_args()

    sa, sb = sections(args.a), sections(args.b)
    da, db = dict(sa), dict(sb)
    only_a = [k for k, _ in sa if k not in db]
    only_b = [k for k, _ in sb if k not in da]
    for k in only_a[:args.max]:
        print(f"only in A: id {k[0]} {k[1]}")
    for k in only_b[:args.max]:
        print(f"only in B: id {k[0]} {k[1]}")

    diffs = 0
    for key, bufa in sa:
        bufb = db.get(key)
        if bufb is None or bufa == bufb:
            continue
        diffs += 1
        if diffs <= args.max:
            pos = next((i for i in range(min(len(bufa), len(bufb))) if bufa[i] != bufb[i]), min(len(bufa), len(bufb)))
            print(f"DEVIATION id {key[0]} {key[1]}: length A {len(bufa)}, B {len(bufb)}, first deviation at +{pos}")
            print(f"  A {hexcut(bufa, pos, args.bytes)}")
            print(f"  B {hexcut(bufb, pos, args.bytes)}")
    print(f"{len(sa)} entries in A, {len(sb)} in B; {diffs} differing, {len(only_a)} only in A, {len(only_b)} only in B")
    return 1 if diffs or only_a or only_b else 0


if __name__ == "__main__":
    sys.exit(main())
