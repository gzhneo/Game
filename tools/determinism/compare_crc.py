#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Desync diagnosis.

Compares two files and names the first deviation:

  * **state reports** (`DesyncReport-<frame>.txt`, written at a desync or by
    `-crcReport <file> <frame>`): head, subsystems and every object individually. Output is
    the first deviating subsystem or object with template, checksum and position.
  * **CRC logs** (`-crcLog`): the first frame in which the total checksum
    differs -- so one knows with which `-crcReport <frame>` to
    record the reports.

Usage:
    python tools/determinism/compare_crc.py A.txt B.txt
    python tools/determinism/compare_crc.py lauf1.crc lauf2.crc

Exit code 0 = equal, 1 = deviation found, 2 = usage error.
"""
import re
import sys

CRC_LINE = re.compile(r"^(\d+) ([0-9A-Fa-f]{8})$")


def read_report(path):
    """Reads a state report: (head lines, subsystems, objects in order)."""
    header, subs, objects = {}, [], []
    with open(path, "r", encoding="latin-1", errors="replace") as f:
        for raw in f:
            line = raw.strip()
            if not line:
                continue
            parts = line.split()
            tag = parts[0]
            if tag == "SUB" and len(parts) >= 3:
                subs.append((parts[1], parts[2]))
            elif tag == "OBJ" and len(parts) >= 4:
                # OBJ <id> <template> <crc> pos x y z
                objects.append({
                    "id": parts[1],
                    "template": parts[2],
                    "crc": parts[3],
                    "rest": " ".join(parts[4:]),
                    "line": line,
                })
            elif len(parts) >= 2:
                # head lines may contain spaces (map name)
                header.setdefault(tag, " ".join(parts[1:]))
    return header, subs, objects


def read_crc_log(path):
    """Reads a CRC log: list (frame, CRC) plus other lines."""
    crcs, other = [], []
    with open(path, "r", encoding="latin-1", errors="replace") as f:
        for raw in f:
            line = raw.strip()
            if not line:
                continue
            m = CRC_LINE.match(line)
            if m:
                crcs.append((int(m.group(1)), m.group(2).upper()))
            else:
                other.append(line)
    return crcs, other


def looks_like_report(path):
    with open(path, "r", encoding="latin-1", errors="replace") as f:
        return f.readline().startswith("DESYNC-REPORT")


def compare_reports(a_path, b_path):
    head_a, subs_a, objs_a = read_report(a_path)
    head_b, subs_b, objs_b = read_report(b_path)

    print(f"A: Frame {head_a.get('FRAME','?')}, CRC {head_a.get('CRC','?')}, "
          f"Karte {head_a.get('MAP','?')}, Seed {head_a.get('SEED','?')}")
    print(f"B: Frame {head_b.get('FRAME','?')}, CRC {head_b.get('CRC','?')}, "
          f"Karte {head_b.get('MAP','?')}, Seed {head_b.get('SEED','?')}")

    if head_a.get("FRAME") != head_b.get("FRAME"):
        print("ERROR: different frames -- reports must come from the same logic frame")
        return 2
    if head_a.get("CRC") == head_b.get("CRC"):
        print("Total checksum identical -- no desync in this frame")
        return 0

    found = False
    if head_a.get("SEED") != head_b.get("SEED"):
        print(f"ABWEICHUNG Zufalls-Seed: A {head_a.get('SEED')} != B {head_b.get('SEED')}")
        found = True

    # compare by name, not pairwise by position: if a report lacks a
    # SUB line (other build, aborted report), all following pairs would shift
    # and not a single deviation would stand out.
    map_a = dict(subs_a)
    map_b = dict(subs_b)
    for name in [n for n, _ in subs_a] + [n for n, _ in subs_b if n not in map_a]:
        crc_a, crc_b = map_a.get(name), map_b.get(name)
        if crc_a is None or crc_b is None:
            print(f"DEVIATION subsystem {name}: only present in {'A' if crc_b is None else 'B'}")
            found = True
        elif crc_a != crc_b:
            print(f"ABWEICHUNG Subsystem {name}: A {crc_a} != B {crc_b}")
            found = True

    by_id_b = {o["id"]: o for o in objs_b}
    only_in_a = [o for o in objs_a if o["id"] not in by_id_b]
    ids_a = {o["id"] for o in objs_a}
    only_in_b = [o for o in objs_b if o["id"] not in ids_a]

    if only_in_a or only_in_b:
        found = True
        print(f"Object stock differs: only in A {len(only_in_a)}, only in B {len(only_in_b)}")
        for o in only_in_a[:5]:
            print(f"  only A: object {o['id']} ({o['template']})")
        for o in only_in_b[:5]:
            print(f"  only B: object {o['id']} ({o['template']})")

    differing = [(a, by_id_b[a["id"]]) for a in objs_a
                 if a["id"] in by_id_b and a["crc"] != by_id_b[a["id"]]["crc"]]
    if differing:
        found = True
        print(f"{len(differing)} objects with a differing checksum, first 10 "
              f"(the list order is the order in the game CRC):")
        for a, b in differing[:10]:
            print(f"  object {a['id']} ({a['template']}): A {a['crc']} {a['rest']}")
            print(f"  {'':>{len(a['id']) + 8}} B {b['crc']} {b['rest']}")
        print(f"FIRST DEVIATION: object {differing[0][0]['id']} ({differing[0][0]['template']})")

    if not found:
        print("Total checksums differ, but no single part -- "
              "suspect a state outside objects and subsystems")
    return 1


def compare_crc_logs(a_path, b_path):
    crcs_a, _ = read_crc_log(a_path)
    crcs_b, _ = read_crc_log(b_path)
    print(f"A: {len(crcs_a)} CRC values, B: {len(crcs_b)}")
    for (frame_a, crc_a), (frame_b, crc_b) in zip(crcs_a, crcs_b):
        if frame_a != frame_b:
            print(f"ERROR: frames diverge ({frame_a} against {frame_b})")
            return 2
        if crc_a != crc_b:
            print(f"ERSTE ABWEICHUNG bei Frame {frame_a}: A {crc_a} != B {crc_b}")
            print(f"Next step: repeat both runs with  -crcReport report.txt {frame_a}  "
                  f"and compare the reports here.")
            return 1
    if len(crcs_a) != len(crcs_b):
        print(f"Common section identical, but of different length "
              f"({len(crcs_a)} against {len(crcs_b)} values)")
        return 1
    print("CRC history identical")
    return 0


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    a_path, b_path = argv[1], argv[2]
    try:
        if looks_like_report(a_path) and looks_like_report(b_path):
            return compare_reports(a_path, b_path)
        return compare_crc_logs(a_path, b_path)
    except OSError as e:
        print(f"ERROR: {e}")
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
