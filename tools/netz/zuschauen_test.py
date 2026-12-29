#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Spectating in running games, fully automatic (Windows only).

Per variant three instances on one machine (-multiInstance, -netLocal 1 to 3), all in a window and operated by a test
sequence (tools/netz/szenen/zuschauen_*.txt):
  Instance 1 opens a network game, instance 2 joins, both play --logik logic frames.
  Instance 3 starts only when the game has been running for --vorlauf seconds, picks the running game in the LAN list
  and becomes a spectator (not in the lobby, in the middle of the game). It watches, moves the camera and quits.
  Then instance 3 starts a second time and watches again.
Every instance writes the CRC history of every logic frame and the TESTSCRIPT lines (-crcLog, -crcLogInterval 1).

Variants (--variante, repeatable; default all four): direkt, relais (local rendezvous server, -netRelayOnly),
emulator (-netLatency 80 -netJitter 20 -netLoss 2 on all instances), relais+emulator.

Checks per variant, result as a table OK/ERROR in <out>/ergebnis.txt and on the console:
  1 Players equal          instances 1 and 2 have the same logic CRC in every common frame (no desync)
  2 Spectator 1 equal      first join: became a spectator, saw at least --logik/3 frames, all CRCs like instance 1
  3 Spectator 2 equal      second join likewise
  4 In mid-game            the spectator's first frame lies before the frame the players had when it started
                           (it caught up) -- it did not join in the lobby
  5 No command             the spectator does not reach the game: checks 1 to 3 equal, in the host log
                           no "dropped a command" and no command of a foreign slot (debug build only)
  6 No stalling            after the spectator has left, the host keeps computing at least 15 frames per second
                           within --stocken seconds, and its log shows no waiting screen (debug)
  7 No crash               all exit codes 0, no new crash reports, no TESTSCRIPT ERROR line
  8 No assertion           no ASSERTION and no "CRC mismatch" line in the debug logs (debug build only;
                           "n/a" in the release build)

Usage (from the root of the repo, debug build for all checks):
  python tools/netz/zuschauen_test.py --exe build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe
  python tools/netz/zuschauen_test.py --exe ... --variante direkt --logik 3600
Exit code 0 if all checks are OK.
"""
import argparse, glob, os, shutil, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "abnahme"))
sys.path.insert(0, HERE)

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import pfade  # noqa: E402
import lan_lokal  # noqa: E402  (maus_anstossen, finde_server, SERVER_PORT)

VARIANTEN = ("direkt", "relais", "emulator", "relais+emulator")
EMULATOR = ["-netLatency", "80", "-netJitter", "20", "-netLoss", "2"]


def crc_verlauf(pfad):
    werte = {}
    if not os.path.isfile(pfad):
        return werte
    with open(pfad, encoding="latin-1", errors="replace") as f:
        for zeile in f:
            teile = zeile.split()
            if len(teile) == 2 and teile[0].isdigit() and len(teile[1]) == 8:
                werte[int(teile[0])] = teile[1]
    return werte


def testablauf(pfad):
    if not os.path.isfile(pfad):
        return []
    with open(pfad, encoding="latin-1", errors="replace") as f:
        return [z.rstrip() for z in f if z.startswith("TESTSCRIPT")]


def gleich(a, b):
    gemeinsam = sorted(set(a) & set(b))
    falsch = [f for f in gemeinsam if a[f] != b[f]]
    return gemeinsam, falsch


def skript(ordner, name, ersetzen):
    text = open(os.path.join(HERE, "szenen", name), encoding="utf-8").read()
    for k, v in ersetzen.items():
        text = text.replace("{" + k + "}", str(v))
    pfad = os.path.join(ordner, name)
    with open(pfad, "w", encoding="utf-8") as f:
        f.write(text)
    return pfad


class Lauf:
    """One variant: three instances, logs in a folder of its own."""

    def __init__(self, a, variante, out):
        self.a = a
        self.variante = variante
        self.out = out
        self.exe_dir = os.path.dirname(a.exe)
        self.procs = []
        self.ergebnis = []

    def befehl(self, i, crc, szene):
        cmd = [self.a.exe, "-win", "-multiInstance", "-netLocal", str(i), "-xres", str(self.a.xres), "-yres", str(self.a.yres),
               "-nologo", "-ignoreAsserts", "-crcLog", crc, "-crcLogInterval", "1", "-testScript", szene]
        if "emulator" in self.variante:
            cmd += EMULATOR + ["-netSeed", str(100 + i)]
        if "relais" in self.variante:
            cmd += ["-rendezvous", f"127.0.0.1:{lan_lokal.SERVER_PORT}", "-netRelayOnly"]
        return cmd

    def starte(self, i, crc, szene):
        cmd = self.befehl(i, crc, szene)
        with open(os.path.join(self.out, "befehle.txt"), "a", encoding="utf-8") as f:
            f.write(" ".join(cmd) + "\n")
        pr = subprocess.Popen(cmd, cwd=self.exe_dir)
        threading.Thread(target=lan_lokal.maus_anstossen, args=(pr.pid,), daemon=True).start()
        self.procs.append((f"Instanz {i}", pr))
        return pr

    def warte_auf_zeile(self, pfad, text, frist):
        ende = time.time() + frist
        while time.time() < ende:
            if any(text in z for z in testablauf(pfad)):
                return True
            if any(pr.poll() not in (None, 0) for _, pr in self.procs):
                return False
            time.sleep(1)
        return False

    def pruefe(self, nummer, name, ok, text):
        zustand = "n/a" if ok is None else ("OK" if ok else "ERROR")
        self.ergebnis.append((self.variante, nummer, name, zustand, text))

    def zuschauer(self, nummer, crc_host):
        """Instance 3 watches; returns (start frame of the players at the start, path of the CRC history, exit time)."""
        crc = os.path.join(self.out, f"spectator{nummer}.crc")
        frame_bei_start = max(crc_verlauf(crc_host) or {0: None})
        pr = self.starte(3, crc, self.szene_zuschauer)
        try:
            pr.wait(timeout=self.a.frist)
        except subprocess.TimeoutExpired:
            pr.kill()
        return frame_bei_start, crc, time.time()

    def lauf(self):
        a = self.a
        ordner = os.path.join(self.out, "szenen")
        os.makedirs(ordner, exist_ok=True)
        werte = {"LOGIK": a.logik, "WARTE": 2400}
        szene_host = skript(ordner, "zuschauen_host.txt", werte)
        szene_spieler = skript(ordner, "zuschauen_spieler.txt", werte)
        self.szene_zuschauer = skript(ordner, "zuschauen_zuschauer.txt", {"LOGIK": a.logik // 4})

        server = None
        if "relais" in self.variante:
            exe_server = lan_lokal.finde_server(a)
            if exe_server is None:
                self.pruefe(0, "rendezvous server", False, "gzh-rendezvous.exe not found (--server)")
                return
            server = subprocess.Popen([exe_server, "--port", str(lan_lokal.SERVER_PORT), "--bind", "127.0.0.1", "--stats", "5"],
                                      stdout=open(os.path.join(self.out, "server.txt"), "w"), stderr=subprocess.STDOUT)
            time.sleep(1)

        start = time.time()
        crash_vorher = set(glob.glob(os.path.join(self.exe_dir, "Crashes", "*")))
        crc1 = os.path.join(self.out, "instanz1.crc")
        crc2 = os.path.join(self.out, "instanz2.crc")
        self.starte(1, crc1, szene_host)
        time.sleep(2)
        self.starte(2, crc2, szene_spieler)

        laeuft = self.warte_auf_zeile(crc1, "LOG SPIEL BEGINNT", a.frist)
        z1 = z2 = None
        stocken = None
        if laeuft:
            time.sleep(a.vorlauf)
            z1 = self.zuschauer(1, crc1)
            # the game goes on without the spectator
            vorher = max(crc_verlauf(crc1) or {0: None})
            time.sleep(a.stocken)
            nachher = max(crc_verlauf(crc1) or {0: None})
            stocken = (vorher, nachher)
            z2 = self.zuschauer(2, crc1)
        for _, pr in self.procs:
            try:
                pr.wait(timeout=a.frist)
            except subprocess.TimeoutExpired:
                pr.kill()
        if server is not None:
            server.terminate()
            server.wait()

        v1, v2 = crc_verlauf(crc1), crc_verlauf(crc2)
        gem, falsch = gleich(v1, v2)
        self.pruefe(1, "Players equal", laeuft and len(gem) >= a.logik // 2 and not falsch,
                    f"{len(gem)} common frames, {len(falsch)} differences"
                    + (f", first at {falsch[0]}" if falsch else "") + ("" if laeuft else ", game did not start"))
        zuschauer_ok = []
        for nummer, z in ((1, z1), (2, z2)):
            if z is None:
                self.pruefe(1 + nummer, f"Spectator {nummer} equal", False, "not started")
                zuschauer_ok.append(False)
                continue
            vz = crc_verlauf(z[1])
            zeilen = testablauf(z[1])
            sah = any("LOG ZUSCHAUER SIEHT ZU" in t for t in zeilen)
            gem, falsch = gleich(v1, vz)
            ok = sah and len(gem) >= a.logik // 12 and not falsch
            zuschauer_ok.append(ok)
            self.pruefe(1 + nummer, f"Spectator {nummer} equal", ok,
                        f"{'became spectator' if sah else 'no spectating'}, {len(gem)} common frames, {len(falsch)} differences"
                        + (f", first at {falsch[0]}" if falsch else ""))
        if z1 is not None and crc_verlauf(z1[1]):
            erster = min(crc_verlauf(z1[1]))
            self.pruefe(4, "In mid-game", erster < z1[0] and z1[0] > 0,
                        f"players at frame {z1[0]} at the start, first frame of the spectator {erster}")
        else:
            self.pruefe(4, "In mid-game", False, "no frames of the spectator")

        logs = self.debug_logs(start)
        fremd = sum(1 for z in self.zeilen(logs.get("Instanz 1", []), ("dropped a command",)))
        debug = bool(logs)
        self.pruefe(5, "No command", all(zuschauer_ok) and (fremd == 0),
                    f"player and spectator CRCs equal, {fremd if debug else 'n/a'} foreign commands in the host log")
        warten = self.zeilen(logs.get("Instanz 1", []), ("turnOnScreen",))
        if stocken is None:
            self.pruefe(6, "No stalling", False, "no spectator started")
        else:
            rate = (stocken[1] - stocken[0]) / max(a.stocken, 1)
            self.pruefe(6, "No stalling", rate >= 15 and not warten,
                        f"{rate:.1f} frames/s in {a.stocken} s after leaving, waiting screen {len(warten) if debug else 'n/a'}")
        codes = [(n, pr.returncode) for n, pr in self.procs]
        crashes = sorted(set(glob.glob(os.path.join(self.exe_dir, "Crashes", "*"))) - crash_vorher)
        fehlerzeilen = [t for p in (crc1, crc2) + tuple(z[1] for z in (z1, z2) if z) for t in testablauf(p) if "TESTSCRIPT ERROR" in t]
        self.pruefe(7, "No crash", all(c == 0 for _, c in codes) and not crashes and not fehlerzeilen,
                    ", ".join(f"{n}: {c}" for n, c in codes) + f"; crash reports {len(crashes)}; ERROR lines {len(fehlerzeilen)}"
                    + (f" ({fehlerzeilen[0]})" if fehlerzeilen else ""))
        asserts = [z for zeilen in logs.values() for z in self.zeilen(zeilen, ("ASSERTION", "CRC mismatch"))]
        self.pruefe(8, "No assertion", (not asserts) if debug else None,
                    (f"{len(asserts)} lines" + (f", first: {asserts[0][:120]}" if asserts else "")) if debug else "release build: no debug log")

    def debug_logs(self, start):
        """Debug logs (m<PID>_DebugLogFile*.txt in the exe folder, debug build only) per instance; copied to <out>."""
        logs = {}
        for name, pr in self.procs:
            for log in sorted(glob.glob(os.path.join(self.exe_dir, f"m{pr.pid}_DebugLogFile*.txt"))):
                if os.path.getmtime(log) < start - 1:
                    continue
                shutil.copy(log, os.path.join(self.out, f"{name.replace(' ', '')}_{pr.pid}_{os.path.basename(log)}"))
                with open(log, encoding="latin-1", errors="replace") as f:
                    logs.setdefault(name, []).extend(f.read().splitlines())
        return logs

    @staticmethod
    def zeilen(zeilen, merkmale):
        return [z for z in zeilen if any(m in z for m in merkmale)]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True, help="GZHNeo.exe or GZHNeoZH.exe (debug build for all checks)")
    p.add_argument("--variante", action="append", choices=VARIANTEN, help="default: all four")
    p.add_argument("--logik", type=int, default=3600, help="logic frames of the players (default 3600, two minutes)")
    p.add_argument("--vorlauf", type=int, default=20, help="seconds of game before the spectator starts")
    p.add_argument("--stocken", type=int, default=10, help="seconds in which the game must keep running after leaving")
    p.add_argument("--frist", type=int, default=900, help="seconds per instance until abort")
    p.add_argument("--xres", type=int, default=800)
    p.add_argument("--yres", type=int, default=600)
    p.add_argument("--server", help="gzh-rendezvous.exe for the relay variants (default: from build-x64 or build-x64-tools)")
    p.add_argument("--out", default="render-out/zuschauen_test", help="folder for result, CRC histories and logs")
    a = p.parse_args()
    a.exe = os.path.abspath(a.exe)
    if not os.path.isfile(a.exe):
        p.error(f"{a.exe} missing")
    out = os.path.abspath(a.out)
    pfade.leeren(out)

    from slot import wait_free
    ergebnis = []
    for variante in a.variante or VARIANTEN:
        ordner = os.path.join(out, variante.replace("+", "_"))
        os.makedirs(ordner)
        print(f"== variant {variante}: waiting for the free game start queue", flush=True)
        wait_free(parallel=3)
        lauf = Lauf(a, variante, ordner)
        lauf.lauf()
        ergebnis += lauf.ergebnis
        for v, n, name, zustand, text in lauf.ergebnis:
            print(f"   {zustand:6} {n} {name}: {text}", flush=True)

    breite = max(len(v) for v, *_ in ergebnis)
    zeilen = [f"Spectating test {time.strftime('%Y-%m-%d %H:%M')}, {a.exe}", ""]
    zeilen += [f"{'Variante':{breite}}  Nr  {'Check':22}  Result    Details"]
    for v, n, name, zustand, text in ergebnis:
        zeilen.append(f"{v:{breite}}  {n:2}  {name:22}  {zustand:8}  {text}")
    fehler = sum(1 for e in ergebnis if e[3] == "ERROR")
    zeilen += ["", f"{fehler} ERROR, {sum(1 for e in ergebnis if e[3] == 'OK')} OK, {sum(1 for e in ergebnis if e[3] == 'n/a')} n/a"]
    with open(os.path.join(out, "ergebnis.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(zeilen) + "\n")
    print("\n".join(zeilen))
    print(f"Ergebnis: {os.path.join(out, 'ergebnis.txt')}")
    return 1 if fehler else 0


if __name__ == "__main__":
    sys.exit(main())
