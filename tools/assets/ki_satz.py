#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Assembles an AI work folder (ki\\) for build_texture_tiers.py from existing results, so that a
new run computes only what is missing.

The AI outputs are named after the SHA-1 of the source texture and always have the factor of the model (4x); HD and UHD
read the same images. Per key from the species files:

  * if a refined image lies in a --fertig folder (first hit wins), it goes to <target>\\aus;
  * otherwise an unrefined one (for example x4plus from a run without refinement) from a --roh folder to <target>\\gan --
    the run with --ai-refine-python then refines it without starting ncnn again;
  * otherwise nothing: the run computes it from scratch.

Taken over by hard link (same drive), otherwise as a copy; sources are only read. The species file
<target>\\arten.json always arises as a file of its own -- a hard link to the arten.json of another set would
also change its file on the next run. An existing <target>\\aus or gan image stays.

    python tools/assets/ki_satz.py --ziel <asset>\\Texturstufen\\Arbeit\\UHD-KI3\\ki ^
        --arten <asset>\\Texturstufen\\Arbeit\\UHD-KI2\\ki\\arten.json ^
        --fertig <asset>\\Texturstufen\\Arbeit\\HD-KI2\\ki\\aus --roh <asset>\\Texturstufen\\Arbeit\\UHD-KI2\\ki\\aus
    python tools/assets/ki_satz.py --selftest

Writes <target>\\satz.json (figures per kind and origin) and reports what the run still has to compute.
"""
import argparse
import json
import os
import shutil
import sys
import tempfile
from collections import Counter


def load_kinds(paths):
    kinds = {}
    for p in paths:
        with open(p, "r", encoding="ascii") as f:
            for key, kind in json.load(f).items():
                kinds.setdefault(key, kind)
    return kinds


def take(src, dst):
    """Hard link, else copy. Returns how the file came over."""
    try:
        os.link(src, dst)
        return "link"
    except OSError:
        shutil.copy2(src, dst)
        return "kopie"


def assemble(target, kind_files, done_dirs, raw_dirs, dry_run=False):
    kinds = load_kinds(kind_files)
    shared = [p for p in kind_files if os.stat(p).st_nlink > 1]
    aus, gan = os.path.join(target, "aus"), os.path.join(target, "gan")
    if not dry_run:
        os.makedirs(aus, exist_ok=True)
        os.makedirs(gan, exist_ok=True)
    counts = Counter()
    how = Counter()
    for key in sorted(kinds):
        name = key + ".png"
        kind = kinds[key]
        if os.path.exists(os.path.join(aus, name)):
            counts[(kind, "already done")] += 1
            continue
        src = next((os.path.join(d, name) for d in done_dirs if os.path.exists(os.path.join(d, name))), None)
        if src:
            counts[(kind, "refined taken over")] += 1
            if not dry_run:
                how[take(src, os.path.join(aus, name))] += 1
            continue
        if os.path.exists(os.path.join(gan, name)):
            counts[(kind, "to refine")] += 1
            continue
        src = next((os.path.join(d, name) for d in raw_dirs if os.path.exists(os.path.join(d, name))), None)
        if src:
            counts[(kind, "to refine")] += 1
            if not dry_run:
                how[take(src, os.path.join(gan, name))] += 1
            continue
        counts[(kind, "to recompute")] += 1
    report = {
        "keys": len(kinds),
        "by_kind": {f"{k}|{s}": n for (k, s), n in sorted(counts.items())},
        "totals": dict(Counter(s for (_, s) in counts.elements())),
        "transfer": dict(how),
        "kind_files": kind_files, "done_dirs": done_dirs, "raw_dirs": raw_dirs,
        "shared_kind_files": shared,
    }
    if not dry_run:
        os.makedirs(target, exist_ok=True)
        tmp = os.path.join(target, "arten.json.tmp")
        with open(tmp, "w", encoding="ascii") as f:
            json.dump(kinds, f)
        os.replace(tmp, os.path.join(target, "arten.json"))	# never a link to another set's file
        with open(os.path.join(target, "satz.json"), "w", encoding="ascii") as f:
            json.dump(report, f, indent=1, sort_keys=True)
    return report


def print_report(r):
    print(f"Schluessel: {r['keys']}")
    for k, n in sorted(r["totals"].items()):
        print(f"  {k:24s} {n}")
    for k, n in sorted(r["by_kind"].items()):
        kind, state = k.split("|")
        print(f"    {kind:10s} {state:24s} {n}")
    if r["transfer"]:
        print(f"  uebernommen: {r['transfer']}")
    for p in r["shared_kind_files"]:
        print(f"  Note: {p} is a hard link (linked several times); only read here, the target gets a file of its own")


def selftest():
    fails = []

    def check(cond, what):
        if not cond:
            fails.append(what)
            print("  FAILED:", what)

    with tempfile.TemporaryDirectory() as tmp:
        def put(path, data=b"png"):
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)

        hd, uhd, target = (os.path.join(tmp, n) for n in ("HD-KI2", "UHD-KI2", "UHD-KI3"))
        arten = os.path.join(uhd, "ki", "arten.json")
        put(arten, json.dumps({"a": "Modell", "b": "Gelaende", "c": "Baum", "d": "Modell"}).encode())
        hd_arten = os.path.join(hd, "ki", "arten.json")
        os.makedirs(os.path.dirname(hd_arten), exist_ok=True)
        try:
            os.link(arten, hd_arten)	# the trap: one file shared by two work folders
        except OSError:
            shutil.copy(arten, hd_arten)
        put(os.path.join(hd, "ki", "aus", "a.png"), b"fein-a")
        put(os.path.join(uhd, "ki", "aus", "a.png"), b"roh-a")
        put(os.path.join(uhd, "ki", "aus", "b.png"), b"roh-b")
        put(os.path.join(uhd, "ki", "aus", "c.png"), b"roh-c")
        put(os.path.join(target, "ki", "aus", "c.png"), b"schon")
        before = open(arten, "rb").read()
        r = assemble(os.path.join(target, "ki"), [arten], [os.path.join(hd, "ki", "aus")], [os.path.join(uhd, "ki", "aus")])
        t = r["totals"]
        check(t == {"refined taken over": 1, "to refine": 1, "already done": 1, "to recompute": 1},
              f"Set: mapping {t}")
        check(open(os.path.join(target, "ki", "aus", "a.png"), "rb").read() == b"fein-a", "Set: refined before raw")
        check(open(os.path.join(target, "ki", "gan", "b.png"), "rb").read() == b"roh-b", "Set: raw to gan")
        check(open(os.path.join(target, "ki", "aus", "c.png"), "rb").read() == b"schon", "Set: existing stays")
        check(not os.path.exists(os.path.join(target, "ki", "gan", "d.png")), "Set: missing is recomputed")
        own = os.path.join(target, "ki", "arten.json")
        check(json.load(open(own)) == json.loads(before) and os.stat(own).st_nlink == 1, "Set: own arten.json")
        with open(own, "w") as f:
            f.write("{}")
        check(open(arten, "rb").read() == before and open(hd_arten, "rb").read() == before,
              "Set: changing the new arten.json leaves the old sets untouched")
        r2 = assemble(os.path.join(target, "ki"), [arten], [os.path.join(hd, "ki", "aus")], [os.path.join(uhd, "ki", "aus")])
        check(r2["totals"].get("already done") == 2 and r2["totals"].get("to refine") == 1, "Set: second run idempotent")
        dry = assemble(os.path.join(tmp, "leer", "ki"), [arten], [], [], dry_run=True)
        check(dry["totals"] == {"to recompute": 4} and not os.path.exists(os.path.join(tmp, "leer")), "Set: dry run writes nothing")
    print(f"Self-test: {'passed' if not fails else str(len(fails)) + ' errors'}")
    return 0 if not fails else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ziel", help="new ki folder (below it aus, gan, arten.json)")
    ap.add_argument("--arten", action="append", default=[], help="arten.json of a set (repeatable; first wins)")
    ap.add_argument("--fertig", action="append", default=[], help="folder with refined images (repeatable)")
    ap.add_argument("--roh", action="append", default=[], help="folder with unrefined 4x images (repeatable)")
    ap.add_argument("--probe", action="store_true", help="only count, write nothing")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.ziel or not a.arten:
        ap.error("--ziel and --arten are required")
    for d in a.fertig + a.roh:
        if not os.path.isdir(d):
            raise SystemExit(f"Folder missing: {d}")
    ziel = os.path.abspath(a.ziel)
    for d in a.fertig + a.roh:
        if os.path.abspath(d).startswith(ziel + os.sep):
            raise SystemExit(f"{d} is inside the target; sources are only read")
    print_report(assemble(ziel, a.arten, a.fertig, a.roh, a.probe))
    return 0


if __name__ == "__main__":
    sys.exit(main())
