#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""LAN game of several instances on one machine (Windows only).

Starts N instances (2 to 8) in a window with -multiInstance and -netLocal <i>: instance i binds the
loopback address 127.0.0.i (lobby 8086, game 8088), broadcasts of the lobby go as single sends to
127.0.0.1 to 127.0.0.8, the player name gets the instance number appended, and the settings
(Options.ini, Network.ini) are not written. Optionally with a network emulator (latency, jitter,
loss, duplication, reordering) on all or single instances.

Operation afterwards by hand: in instance 1 Multiplayer -> Network -> create game, in the others
join. The script waits until all instances have ended (it ends none itself) and then evaluates
the debug logs (m<PID>_DebugLogFileD.txt in the exe folder, debug build only): emulator figures,
discarded commands of foreign senders, assertions.

With --relais the tool starts a local rendezvous server (gzh-rendezvous on 127.0.0.1:18090) and the instances with
-rendezvous and -netRelayOnly: the host registers its room, and every path between the game sockets goes through the relay
of the server, no direct path. The evaluation names the paths per instance (GameLinks lines) and the statistics of the server.

Examples:
  python tools/netz/lan_lokal.py --exe ... --anzahl 3 --auto --karte "(4)" --relais
  python tools/netz/lan_lokal.py --exe build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe --anzahl 2
  python tools/netz/lan_lokal.py --exe ... --anzahl 3 --latenz 120 --schwankung 40 --verlust 5
  python tools/netz/lan_lokal.py --exe ... --anzahl 2 --latenz 300 --nur 2      (only instance 2 suffers)
"""
import argparse, ctypes, glob, os, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "abnahme"))

SERVER_PORT = 18090
MERKMALE = ("GameLinks - the way", "relay", "network emulator", "dropped a command", "ASSERTION", "CRC mismatch", "disconnect", "TESTSCRIPT ERROR", "sealed traffic", "no keys for", "no usable key")


def skript(a, i):
    """Test sequence for instance i (--auto): 1 hosts, the others join one after another."""
    name = "lan_host.txt" if i == 1 else "lan_beitritt.txt"
    text = open(os.path.join(HERE, "szenen", name), encoding="utf-8").read()
    # joiners wait until the host has announced; the host until all have joined
    warte = 2400 + 300 * (a.anzahl - 1) if i == 1 else 600 + 300 * (i - 2)
    pfad = os.path.join(a.skriptdir, f"lan_{i}.txt")
    with open(pfad, "w", encoding="utf-8") as f:
        karte = ""
        if i == 1 and a.karte:
            karte = ("click LanGameOptionsMenu.wnd:ButtonSelectMap\n"
                     "window LanMapSelectMenu.wnd:ListboxMap\n"
                     f"selectText LanMapSelectMenu.wnd:ListboxMap {a.karte}\n"
                     "click LanMapSelectMenu.wnd:ButtonOK\n"
                     "window LanGameOptionsMenu.wnd:ButtonStart\n")
        f.write(text.replace("{WARTE}", str(warte)).replace("{KARTE}", karte))
    return pfad


def maus_anstossen(pid, sekunden=45):
    """The main menu appears only after the first mouse movement; without input (test sequence) it would stay invisible.
    Sends mouse movements to the window as messages, the real mouse pointer stays untouched."""
    from tastatur_test import fenster_von
    try:
        hwnd = fenster_von(pid)
    except Exception:
        return
    ende = time.time() + sekunden
    k = 0
    while time.time() < ende:
        ctypes.windll.user32.PostMessageW(hwnd, 0x0200, 0, (300 + k % 40) | ((300 + k % 30) << 16))	# WM_MOUSEMOVE
        k += 1
        time.sleep(0.5)


def finde_server(a):
    if a.server:
        return os.path.abspath(a.server)
    wurzel = os.path.abspath(os.path.join(HERE, "..", ".."))
    for ordner in ("build-x64", "build-x64-tools"):
        for kfg in ("Release", "Debug"):
            pfad = os.path.join(wurzel, ordner, "Code", "Tools", "Rendezvous", kfg, "gzh-rendezvous.exe")
            if os.path.isfile(pfad):
                return pfad
    return None


def befehl(a, i):
    # -ignoreAsserts: an assertion dialog would hold an instance forever, this tool waits for all of them;
    # the log check below still counts every ASSERTION line
    cmd = [a.exe, "-win", "-multiInstance", "-netLocal", str(i), "-xres", str(a.xres), "-yres", str(a.yres), "-nologo",
           "-ignoreAsserts"]
    if a.nur is None or i in a.nur:
        for schalter, wert in (("-netLatency", a.latenz), ("-netJitter", a.schwankung),
                               ("-netLoss", a.verlust), ("-netDuplicate", a.doppelt),
                               ("-netReorder", a.umordnung)):
            if wert:
                cmd += [schalter, str(wert)]
        if a.saat:
            cmd += ["-netSeed", str(a.saat + i)]
    for mod in a.mod_alle or []:
        cmd += ["-mod", mod]
    if i == 1:
        for mod in a.mod_host or []:
            cmd += ["-mod", mod]
    if a.relais:
        cmd += ["-rendezvous", a.rendezvous or f"127.0.0.1:{SERVER_PORT}", "-netRelayOnly"]
    if a.auto:
        cmd += ["-testScript", skript(a, i)]
    return cmd + [x.replace("{i}", str(i)) for x in (a.extra or [])]  # {i} = instance number, e.g. for a log file per instance


def auswerten(exe_dir, pids, start):
    fehler = 0
    for pid in pids:
        for log in sorted(glob.glob(os.path.join(exe_dir, f"m{pid}_DebugLogFile*.txt"))):
            if os.path.getmtime(log) < start - 1:
                continue
            print(f"== {os.path.basename(log)}")
            with open(log, encoding="latin-1", errors="replace") as f:
                for zeile in f:
                    if any(m in zeile for m in MERKMALE):
                        print("  " + zeile.rstrip())
                        if "ASSERTION" in zeile or "dropped a command" in zeile or "CRC mismatch" in zeile or "TESTSCRIPT ERROR" in zeile:
                            fehler += 1
    return fehler


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True, help="GZHNeo.exe or GZHNeoZH.exe (with linked assets in the same folder)")
    p.add_argument("--anzahl", type=int, default=2, help="instances, 2 to 8")
    p.add_argument("--xres", type=int, default=1024)
    p.add_argument("--yres", type=int, default=768)
    p.add_argument("--latenz", type=int, default=0, help="ms delay of received packets")
    p.add_argument("--schwankung", type=int, default=0, help="ms additional random delay")
    p.add_argument("--verlust", type=int, default=0, help="percent of lost packets")
    p.add_argument("--doppelt", type=int, default=0, help="percent of packets delivered twice")
    p.add_argument("--umordnung", type=int, default=0, help="percent of packets held back")
    p.add_argument("--saat", type=int, default=0, help="seed of the emulator (per instance + number); 0 = from the PID")
    p.add_argument("--nur", type=int, nargs="+", help="emulator only on these instances")
    p.add_argument("--karte", help="--auto: text in the map name, for example \"(4)\" for the first map with four slots (default: the preset map, two slots)")
    p.add_argument("--auto", action="store_true", help="operate the menus by test sequence: instance 1 hosts, the others join, all play 900 logic frames and quit")
    p.add_argument("--relais", action="store_true", help="start a local rendezvous server, every path between the players goes through its relay (-netRelayOnly)")
    p.add_argument("--server", help="--relais: gzh-rendezvous.exe (default: from build-x64 or build-x64-tools)")
    p.add_argument("--mod-alle", nargs="+", help="-mod <folder or archive> for all instances")
    p.add_argument("--mod-host", nargs="+", help="-mod <folder or archive> only for instance 1 (the host)")
    p.add_argument("--rendezvous", help="--relais: a running rendezvous server host[:port] instead of the local one (none is started)")
    p.add_argument("extra", nargs="*", help="further start switches (after --)")
    a = p.parse_args()
    if not 2 <= a.anzahl <= 8:
        p.error("--anzahl must be between 2 and 8")
    exe = os.path.abspath(a.exe)
    if not os.path.isfile(exe):
        p.error(f"{exe} missing")
    a.exe = exe
    a.skriptdir = tempfile.mkdtemp(prefix="lan_lokal_")

    from slot import wait_free
    wait_free(parallel=a.anzahl)

    server = None
    server_log = os.path.join(a.skriptdir, "server.txt")
    if a.relais and a.rendezvous:
        print(f"Rendezvous server {a.rendezvous} (external, not started)")
    elif a.relais:
        exe_server = finde_server(a)
        if exe_server is None:
            p.error("--relais: gzh-rendezvous.exe not found (give --server)")
        server = subprocess.Popen([exe_server, "--port", str(SERVER_PORT), "--bind", "127.0.0.1", "--stats", "5"],
                                  stdout=open(server_log, "w"), stderr=subprocess.STDOUT)
        print(f"Treffpunkt-Server {exe_server} (PID {server.pid}) auf 127.0.0.1:{SERVER_PORT}")
        time.sleep(1)

    start = time.time()
    procs = []
    for i in range(1, a.anzahl + 1):
        cmd = befehl(a, i)
        print(f"Instance {i}:", " ".join(cmd))
        procs.append(subprocess.Popen(cmd, cwd=os.path.dirname(exe)))
        if a.auto:
            threading.Thread(target=maus_anstossen, args=(procs[-1].pid,), daemon=True).start()
        time.sleep(2)	# windows one after another, logs with their own PID
    print("Waiting for the end of all instances." if a.auto else "Waiting for the end of all instances (end them by hand).")
    codes = [pr.wait() for pr in procs]
    if server is not None:
        time.sleep(6)	# one more statistics line
        server.terminate()
        server.wait()
        print("== Statistics of the rendezvous server (last lines)")
        with open(server_log, encoding="latin-1", errors="replace") as f:
            for zeile in f.read().splitlines()[-4:]:
                print("  " + zeile)
    for i, (pr, code) in enumerate(zip(procs, codes), 1):
        print(f"Instance {i} (PID {pr.pid}): exit code {code}")
    fehler = auswerten(os.path.dirname(exe), [pr.pid for pr in procs], start)
    schlecht = sum(1 for c in codes if c != 0)
    print(f"{schlecht} instances with exit code other than 0, {fehler} error lines in the logs")
    return 1 if schlecht or fehler else 0


if __name__ == "__main__":
    sys.exit(main())
