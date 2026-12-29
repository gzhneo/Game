#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Determinism tool for replays.

Two commands:

  record  Starts a skirmish without a menu (local player observer, N AI opponents), lets it
          run unthrottled up to --frames and records the replay (.rep) and the CRC history
          (.crc) as a reference.

  check   Plays a replay with -runner and compares the CRC history with the reference .crc.
          Exit code 0 = identical, 1 = deviation/error.

Examples:
  python tools/determinism/runner.py record --exe build-x64-profile/Generals/Code/Main/Release/GZHNeo.exe ^
      --map "Alpine Assault" --ai 3 --seed 1 --frames 9000 --out tests/replays/alpine-4ai-seed1
  python tools/determinism/runner.py check --exe ... --replay tests/replays/alpine-4ai-seed1.rep
  python tools/determinism/runner.py check --exe ... --all tests/replays

Notes:
  - The game allows only one instance (mutex). Runs are therefore serial; a GZHNeo.exe
    running in parallel makes the start fail at once.
  - The window must not be minimised (minimising pauses the engine), focus does not matter.
  - Debug builds need --extra -ignoreAsserts, otherwise assert dialogs block.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import time

CRC_LINE = re.compile(r"^(\d+) ([0-9A-F]{8})$")
WINDOW_ARGS = ["-win", "-xres", "800", "-yres", "600"]


def read_crc(path):
    """Returns (crc lines as a list of (frame, crc), other lines)."""
    crcs, other = [], []
    with open(path, "r", encoding="ascii", errors="replace") as f:
        for raw in f:
            line = raw.strip()
            if not line:
                continue
            m = CRC_LINE.match(line)
            if m:
                crcs.append((int(m.group(1)), m.group(2)))
            else:
                other.append(line)
    return crcs, other


def crash_reports(game_dir):
    """Folder of the crash reports (CrashReport.cpp puts them under Crashes\\ in the working folder)."""
    root = os.path.join(game_dir, "Crashes")
    try:
        return {n for n in os.listdir(root) if os.path.isdir(os.path.join(root, n))}
    except OSError:
        return set()


def run_game(exe, args, timeout, extra):
    """Returns (exit code or None on timeout, seconds, new crash reports as paths).

    On a hang the watchdog writes a crash report without ending the game; the
    exit code then stays 0. New report folders therefore count as errors in their own right."""
    exe = os.path.abspath(exe)
    game_dir = os.path.dirname(exe)
    cmd = [exe] + WINDOW_ARGS + args + list(extra or [])
    before = crash_reports(game_dir)
    start = time.time()
    try:
        proc = subprocess.run(cmd, cwd=game_dir, timeout=timeout)
        code = proc.returncode
    except subprocess.TimeoutExpired:
        code = None
    crashes = [os.path.join(game_dir, "Crashes", n) for n in sorted(crash_reports(game_dir) - before)]
    return code, time.time() - start, crashes


def crash_message(crashes):
    return "crash report " + ", ".join(crashes)


def cmd_record(a):
    out = os.path.abspath(a.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    rep, crc = out + ".rep", out + ".crc"
    args = ["-runner", "-skirmish", a.map, "-skirmishAI", str(a.ai), "-skirmishSeed", str(a.seed),
            "-maxFrames", str(a.frames), "-recordReplay", rep, "-crcLog", crc,
            "-crcLogInterval", str(a.interval)]
    code, secs, crashes = run_game(a.exe, args, a.timeout, a.extra)
    if code is None:
        print(f"ERROR: time limit {a.timeout} s exceeded")
        return 1
    if crashes:
        print(f"ERROR: {crash_message(crashes)}")
        return 1
    if code != 0:
        print(f"ERROR: exit code {code}")
        return 1
    if not os.path.isfile(rep) or not os.path.isfile(crc):
        print("ERROR: replay or CRC file missing")
        return 1
    crcs, other = read_crc(crc)
    print(f"recorded: {rep} ({os.path.getsize(rep)} bytes), {len(crcs)} CRC values up to frame "
          f"{crcs[-1][0] if crcs else 0}, {secs:.1f} s; {'; '.join(other)}")
    return 0


def check_one(a, rep):
    rep = os.path.abspath(rep)
    ref = os.path.splitext(rep)[0] + ".crc"
    if not os.path.isfile(ref):
        print(f"{os.path.basename(rep)}: ERROR no reference {ref}")
        return False
    want_ref, _ = read_crc(ref)
    fd, log = tempfile.mkstemp(suffix=".crc")
    os.close(fd)
    try:
        if a.audio and want_ref:
            # --audio (2026-09-18): -runner turns the sound off (-noAudio), so no
            # logic audio event (TheLogicAudio, E-4b) runs through. Without -runner with sound, fixed
            # time step and end by -quitAfter shortly after the last reference frame.
            args = ["-fixedTimeStep", "-replay", rep, "-crcLog", log, "-crcLogInterval", str(a.interval),
                    "-quitAfter", str(want_ref[-1][0] + 5)]
        else:
            args = ["-runner", "-replay", rep, "-crcLog", log, "-crcLogInterval", str(a.interval)]
        code, secs, crashes = run_game(a.exe, args, a.timeout, a.extra)
        got, got_other = read_crc(log) if os.path.getsize(log) > 0 else ([], [])
    finally:
        keep = a.keep and os.path.isfile(log)
        if not keep:
            try:
                os.remove(log)
            except OSError:
                pass
    want, _ = read_crc(ref)
    name = os.path.basename(rep)
    if code is None:
        print(f"{name}: ERROR time limit {a.timeout} s")
        return False
    # The reference from 'record' ends with the last frame before the abort; the replay goes on until
    # its last command. The common section is compared, it must cover the whole
    # reference.
    n = min(len(got), len(want))
    for i in range(n):
        if got[i] != want[i]:
            print(f"{name}: DEVIATION at frame {want[i][0]}: reference {want[i][1]}, now {got[i][1]} "
                  f"(frame in the run {got[i][0]})")
            return False
    if len(got) < len(want):
        print(f"{name}: ERROR run ended after {len(got)} of {len(want)} CRC values; "
              f"exit code {code}; {'; '.join(got_other)}")
        return False
    if code != 0:
        print(f"{name}: ERROR exit code {code}; {'; '.join(got_other)}")
        return False
    if crashes:
        print(f"{name}: ERROR {crash_message(crashes)}")
        return False
    print(f"{name}: OK, {len(want)} CRC values identical, {secs:.1f} s")
    return True


def cmd_check(a):
    reps = []
    if a.replay:
        reps.append(a.replay)
    if a.all:
        reps += sorted(os.path.join(a.all, n) for n in os.listdir(a.all)
                       if n.lower().endswith(".rep") and os.path.isfile(os.path.join(a.all, os.path.splitext(n)[0] + ".crc")))
    if not reps:
        print("no replays with a reference found")
        return 1
    ok = all([check_one(a, r) for r in reps])
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--exe", required=True, help="GZHNeo.exe (with linked assets in the same folder)")
    common.add_argument("--interval", type=int, default=30, help="CRC every N logic frames (default 30)")
    common.add_argument("--timeout", type=int, default=1800, help="seconds per run")
    common.add_argument("--extra", nargs=argparse.REMAINDER, help="further game parameters (give at the end)")

    r = sub.add_parser("record", parents=[common], help="record a reference replay")
    r.add_argument("--map", required=True, help='e.g. "Alpine Assault"')
    r.add_argument("--ai", default="3",
                   help='number of AI opponents or assignment per slot like -skirmishAI, e.g. "N1,N1,K2,K2" (new AI)')
    r.add_argument("--seed", type=int, default=1)
    r.add_argument("--frames", type=int, default=9000, help="logic frames (30 = 1 s of game time)")
    r.add_argument("--out", required=True, help="path without extension; creates .rep and .crc")

    c = sub.add_parser("check", parents=[common], help="check a replay against the reference")
    c.add_argument("--replay")
    c.add_argument("--all", help="folder: all .rep with a .crc of the same name")
    c.add_argument("--keep", action="store_true", help="do not delete the CRC log of the run")
    c.add_argument("--audio", action="store_true",
                   help="with sound and fixed time step instead of -runner (checks logic audio, takes longer)")

    # for generator expressions that do not apply (e.g. a debug addition in the release build) ctest passes
    # empty arguments; they are discarded here.
    a = ap.parse_args([arg for arg in sys.argv[1:] if arg != ""])
    return cmd_record(a) if a.cmd == "record" else cmd_check(a)


if __name__ == "__main__":
    sys.exit(main())
