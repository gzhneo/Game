#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Replay CRC of a LAN game, also through the relay (Windows only).

Plays a game of two instances with tools/netz/lan_lokal.py --auto (optionally --relais: every path through the
relay of a local rendezvous server), writes the CRC history of every logic frame per instance
(-crcLog, -crcLogInterval 1), then plays back the replay of the first instance with the runner (-runner, the same
switch) and compares the histories frame by frame: instance 1 against instance 2 (lockstep) and instance 1 against the
playback (determinism). Exit code 0 if all common frames are equal.

The comparison of the playback with the CRCs recorded in the replay (line "DESYNC frame N" and exit code 2 of the
game) is no good for multiplayer replays: its queue is off by two frames.
This comparison is therefore the authoritative one.

  python tools/netz/lan_replay.py --exe build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe
  python tools/netz/lan_replay.py --exe ... --relais
"""
import argparse
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import pfade  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "determinism"))
sys.path.insert(0, os.path.join(HERE, "..", "abnahme"))


def crc_verlauf(pfad):
    werte = {}
    with open(pfad, encoding="latin-1") as f:
        for zeile in f:
            teile = zeile.split()
            if len(teile) == 2 and teile[0].isdigit() and len(teile[1]) == 8:
                werte[int(teile[0])] = teile[1]
    return werte


def vergleiche(name_a, a, name_b, b):
    gemeinsam = sorted(set(a) & set(b))
    falsch = [f for f in gemeinsam if a[f] != b[f]]
    print(f"{name_a} against {name_b}: {len(gemeinsam)} common frames, {len(falsch)} differences"
          + (f", first at frame {falsch[0]}" if falsch else ""))
    return not falsch and len(gemeinsam) > 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True, help="GZHNeo.exe or GZHNeoZH.exe, debug build (the network protocols exist only there)")
    p.add_argument("--relais", action="store_true", help="every path through the relay of a local rendezvous server")
    p.add_argument("--out", default="render-out/lan_replay", help="target folder for logs and histories")
    a = p.parse_args()
    import runner  # noqa: E402  (tools/determinism)

    exe = os.path.abspath(a.exe)
    out = os.path.abspath(a.out)
    pfade.leeren(out)
    live = os.path.join(out, "live{i}.crc")
    befehl = [sys.executable, os.path.join(HERE, "lan_lokal.py"), "--exe", exe, "--anzahl", "2", "--auto"]
    if a.relais:
        befehl.append("--relais")
    befehl += ["--", "-crcLog", live, "-crcLogInterval", "1"]
    with open(os.path.join(out, "lan.log"), "w", encoding="utf-8") as log:
        rc = subprocess.call(befehl, stdout=log, stderr=subprocess.STDOUT)
    print(f"LAN game: lan_lokal.py exit code {rc} (log {out}\\lan.log)")

    ordner = os.path.join("GZH Neo", "Generals" if os.path.basename(exe).lower() == "gzhneo.exe" else "Zero Hour")
    quelle = os.path.expanduser(os.path.join("~", "Documents", ordner, "Replays", "00000000_local1.rep"))
    rep = os.path.join(out, "instanz1.rep")
    shutil.copy(quelle, rep)
    wieder = os.path.join(out, "wiedergabe.crc")
    code, sekunden, abstuerze = runner.run_game(
        exe, ["-runner", "-replay", rep, "-crcLog", wieder, "-crcLogInterval", "1"], 900, ["-ignoreAsserts"])
    print(f"Playback: exit code {code} (2 = queue comparison, see above), {sekunden:.0f} s, crash reports {len(abstuerze or [])}")

    v1 = crc_verlauf(os.path.join(out, "live1.crc"))
    v2 = crc_verlauf(os.path.join(out, "live2.crc"))
    vw = crc_verlauf(wieder)
    ok = vergleiche("Instance 1", v1, "Instance 2", v2)
    ok = vergleiche("Instance 1", v1, "Playback", vw) and ok
    print("EQUAL" if ok else "DIFFERENT")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
