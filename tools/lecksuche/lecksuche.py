#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Leak search: runs scenes of both games and counts the memory leaks per scene.

Each scene is a separate program run up to a clean exit; afterwards DebugLogFileD.txt holds
the leak report of the memory pools (lines "Leaked a block ...") and, through the environment variable
GENERALS_CRT_LEAKFILE, the CRT leak report (malloc outside the pools) in a separate file.
Scenes with growth measurement (test script commands checkpoint/growth) additionally write what was allocated between
two points in time and not freed again -- for example per game or per mission.
Under Direct3D 11 (debug build with debug layer) the game reports on exit the D3D11 objects that are still alive
(lines "D3D11-LIVE") and the findings of the debug layer ("D3D11-Debug-Layer").

The scenes drive the game without input: -testScript <file> (commands: head of
Code/GameEngine/GameClient/TestScript.cpp), replays with -replay. Scenes with -runner do not draw
in games and have no sound, but run fast and alongside other games (--parallel);
scenes without -runner run in a window and first wait for a free machine (--warteschlange).
Every run starts with -multiInstance: no single-instance lock, log m<PID>_DebugLogFileD.txt.

Examples:
  python tools/lecksuche/lecksuche.py --build build-leak --parallel 4
  python tools/lecksuche/lecksuche.py --build build-leak --spiel zh --szenen menues,skirmish_usa
  python tools/lecksuche/lecksuche.py --build build-leak --auswahl abnahme --parallel 4
  python tools/lecksuche/lecksuche.py --liste
  python tools/lecksuche/lecksuche.py --auswerten lecksuche-out/generals-menues.log

Linux (native game): --build names a CMake Debug build folder (preset linux-debug). There are no configuration
subfolders; each run gets its own data folder with the free test data set under <out>/data and starts through
tools/wine/run_game.sh with GZH_NATIVE (Xvfb, Vulkan). Scenes that need maps, campaigns or replays of the EA data
report that as their error. There is no CRT leak report and no D3D11 report.

Output in --out (default lecksuche-out): per scene <game>-<scene>.log (copy of the log),
.crt.txt (CRT report) and .runner.txt (runner/test sequence log), plus bericht.txt and
bericht.json with all groups. Exit code 0 = no leaks, no growth, all scenes ran;
1 = finding; 2 = usage error.

Create the build with call stacks like this (own folder, roughly double run time):
  cmake --preset x64-debug -B build-leak -DENABLE_MEMORYPOOL_STACKTRACE=ON
  cmake --build build-leak --config Debug --target GZHNeo GZHNeoZH
Without call stacks (build-x64) the tool still counts, but then groups only by pool and tag.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

NATIV = os.name != "nt"
HIER = os.path.dirname(os.path.abspath(__file__))
WURZEL = os.path.dirname(os.path.dirname(HIER))
SZENEN_DIR = os.path.join(HIER, "szenen")

SPIELE = {
    "generals": ("Generals", "GZHNeo.exe"),
    "zh": ("GeneralsMD", "GZHNeoZH.exe"),
}
# user data per game under "Documents" (settings, saved games)
BENUTZERORDNER = {
    "generals": os.path.join("GZH Neo", "Generals"),
    "zh": os.path.join("GZH Neo", "Zero Hour"),
}
# log name per configuration (Debug.cpp DEBUG_FILE_NAME)
LOGNAME = {"Debug": "DebugLogFileD.txt", "Internal": "DebugLogFileI.txt"}

# -fixedTimeStep: no waiting, fixed client seed; shows the main menu without mouse movement (MainMenu.cpp).
# -noVSync: the menus are drawn in the runner too; without vertical sync they run faster.
# -multiInstance: no single-instance lock, logs per instance (m<PID>_...), so that runs can go side by side.
FENSTER = ["-win", "-xres", "800", "-yres", "600", "-fixedTimeStep", "-noVSync", "-multiInstance",
           "-settingsReadOnly"]	# the scenes go through the menus: the settings of the user stay unchanged


class Szene:
    def __init__(self, name, beschreibung, skript=None, replay=None, runner=True, spiele=("generals", "zh"),
                 extra=(), extra_je_spiel=None, frist=1800, allein=False, lan=False):
        self.name = name
        self.beschreibung = beschreibung
        self.skript = skript            # file name under szenen/ (per game "<name>.<game>.txt" preferred)
        self.replay = replay            # dict game -> replay folder or file relative to tests/replays
        self.runner = runner
        self.spiele = spiele
        self.extra = list(extra)
        self.extra_je_spiel = extra_je_spiel or {}
        self.frist = frist
        # `allein`: not alongside other own runs (loading through the load menu takes the newest saved game,
        # parallel campaigns create automatic saved games there)
        self.allein = allein
        # lan: opens the LAN lobby. Both games bind the same LAN port (UDP 8086); if an
        # instance does not get it, it stays in the main menu. Such runs therefore go one after another.
        self.lan = lan


# Order = run order within each group (runner parallel, window one after another, "allein" last).
SZENEN = [
    Szene("start", "Start to the main menu and quit (like the acceptance run)", "start.txt"),
    Szene("menues", "Click through the menus: options, LAN lobby, direct connection, own LAN game, skirmish menu, "
          "replays, saved games, credits, (ZH) Generals Challenge", "menues.txt", lan=True),
    Szene("menue_wachstum", "Click through the menus five times, growth over rounds two to five", "menue_wachstum.txt",
          frist=2400, lan=True),
    Szene("skirmish_usa", "Skirmish USA against 1 AI through the menu, victory (Ctrl+W), score screen, main menu",
          "skirmish_usa.txt"),
    Szene("skirmish_china", "Skirmish China, defeat (all own objects destroyed)", "skirmish_china.txt"),
    Szene("skirmish_gla", "Skirmish GLA, all opponents destroyed (victory through the victory conditions)",
          "skirmish_gla.txt"),
    Szene("skirmish_generaele", "(ZH) Skirmish per general (9 games, victory), growth over the last eight",
          "skirmish_generaele.txt", spiele=("zh",), frist=5400),
    Szene("skirmish_wachstum", "four skirmish games with fixed factions, net growth per game (third and fourth)",
          "skirmish_wachstum.txt", frist=3600),
    Szene("skirmish_neueki", "Skirmish against the new AI (Brutal, new AI), save/load, three games with "
          "growth per game", "skirmish_neueki.txt", frist=5400),
    Szene("skirmish_beobachter", "Skirmish as observer (slot 0), classic against new AI, save/load as "
          "observer, two games up to the score screen", "skirmish_beobachter.txt", frist=3600),
    Szene("ki_dauer", "AI against AI without a menu (-skirmish, new and classic AI mixed, N1,N1,K2,K2), 20000 "
          "logic frames, growth over the second half", "ki_dauer.txt",
          extra_je_spiel={"generals": ["-skirmish", "Tournament Lake", "-skirmishAI", "N1,N1,K2,K2",
                                       "-skirmishSeed", "2"],
                          "zh": ["-skirmish", "Tournament Lake", "-skirmishAI", "N1,N1,K2,K2", "-skirmishSeed", "2"]},
          frist=5400),
    Szene("partie_verlassen", "Skirmish, game menu, leave the game, main menu", "partie_verlassen.txt"),
    Szene("lan_partie", "Open a LAN game, slot 2 with AI, start a network game, leave through the game menu, "
          "score screen, LAN lobby, main menu", "lan_partie.txt", frist=2400, lan=True),
    Szene("spielmenue", "Skirmish: game menu with options, save/load window, restart of the game, "
          "surrender", "spielmenue.txt", frist=2400),
    Szene("testhilfen_mission", "-mission USA 1 with -testAids: quick save, quick load, victory, "
          "second mission", "testhilfen_mission.txt", extra=["-testAids", "-mission", "USA", "1"], frist=3600),
    Szene("kampagne_usa", "Campaign USA: three missions in a row (two mission changes)",
          "kampagne_usa.txt", frist=5400),
    Szene("kampagne_china", "Campaign China: three missions in a row (two mission changes)",
          "kampagne_china.txt", frist=5400),
    Szene("kampagne_gla", "Campaign GLA: three missions in a row (two mission changes)",
          "kampagne_gla.txt", frist=5400),
    Szene("kampagne_wachstum", "Campaign USA 1 left four times through the game menu, growth per mission (third and fourth)",
          "kampagne_wachstum.txt", frist=3600),
    Szene("challenge", "(ZH) Generals Challenge: first general, two opponents in a row",
          "challenge.txt", spiele=("zh",), frist=3600),
    Szene("schliessen_partie", "Close the window (WM_CLOSE like Alt+F4) in the middle of a game",
          "schliessen_partie.txt"),
    Szene("schliessen_menue", "Close the window (WM_CLOSE like Alt+F4) in the main menu", "schliessen_menue.txt"),
    Szene("schliessen_optionen", "Close the window (WM_CLOSE like Alt+F4) with the options menu open",
          "schliessen_optionen.txt"),
    Szene("schliessen_laden", "Close the window (WM_CLOSE) during the loading screen of a game",
          "schliessen_laden.txt"),
    Szene("schliessen_lan", "Close the window (WM_CLOSE) in the middle of a LAN game", "schliessen_lan.txt", lan=True),
    Szene("schliessen_punkte", "Close the window (WM_CLOSE) in the score screen after a campaign mission",
          "schliessen_punkte.txt", frist=2400),
    Szene("replays", "all reference replays to the end (-runner)", replay={"generals": "x64", "zh": "zh/x64"},
          frist=7200),
    # not alongside other own runs: loads the newest saved game through the load menu
    Szene("speichern_laden", "Save a skirmish, load in the game, main menu, load from the main menu",
          "speichern_laden.txt", frist=2400, allein=True),
    # in a window, with drawing and sound
    Szene("shellmap_lang", "Shell map with sound and drawing, 6000 frames, Exit button", "shellmap_lang.txt",
          runner=False, frist=1800),
    Szene("skirmish_fenster", "Skirmish with drawing and sound, victory, main menu, close the window",
          "skirmish_fenster.txt", runner=False, frist=1800),
    Szene("optionen_detail", "Options menu: detail levels Low/Ultra/High, resolution change there and back, "
          "a skirmish with drawing in between (D3D11 post-processing on/off)", "optionen_detail.txt", runner=False,
          frist=2400),
    Szene("replay_fenster", "one reference replay with drawing and sound to the end",
          "replay_fenster.txt", replay={"generals": "x64/e0-alpine-assault-2ai-seed1.rep",
                                        "zh": "zh/x64/e0zh-green-pastures-2ai-seed1.rep"},
          runner=False, frist=3600),
    Szene("testhilfen", "Skirmish with -testAids in a window: side bar, display, all logic test aids, "
          "time lapse, EA diagnostic shortcuts and time of day; three games, growth over the third", "testhilfen.txt",
          extra=["-testAids"], runner=False, frist=3600),
    Szene("kampagne_fenster", "Campaign USA with drawing, sound and videos: two missions, victory, quit",
          "kampagne_fenster.txt", runner=False, frist=3600),
]

# Short selection for the acceptance run: start, menus with growth, skirmish with growth
# per game, campaign mission with growth per load, LAN game, quitting in the middle of a game and on the
# loading screen, save/load and the window scene with drawing and sound. With --parallel 4 under 10 minutes
# for both games (call-stack build build-leak; without call stacks growth is only counted).
AUSWAHL = {
    "abnahme": ["start", "menue_wachstum", "skirmish_wachstum", "kampagne_wachstum", "lan_partie",
                "schliessen_partie", "schliessen_laden", "speichern_laden", "skirmish_fenster"],
}

LEAK_RE = re.compile(r"^Leaked a block of size (-?\d+), tagstring (.*), from pool/dma (.*)$")
TOTAL_RE = re.compile(r"There were (\d+) memory leaks")
RAW_RE = re.compile(r"Leaked a total of (\d+) raw bytes")
UNFREED_RE = re.compile(r"^\*\*Unfreed")
CRT_BLOCK_RE = re.compile(r"^(?:(.*)\(\d+\) : )?\{(\d+)\} (\w+) block at 0x[0-9A-Fa-f]+, (\d+) bytes long\.")
D3D_MELDUNG_RE = re.compile(r"D3D11-Debug-Layer \[(\w+), ID (-?\d+)\]: (.*)$")
D3D_LEBEND_RE = re.compile(r"D3D11-LIVE (.*)$")
STACK_SUFFIX = ",    STACKTRACE"


def stapelzeile(zeile):
    """'...,    STACKTRACE' -> text without the suffix, otherwise None."""
    z = zeile.rstrip("\r\n")
    if z.endswith("STACKTRACE"):
        z = z[: z.rfind(",")] if "," in z else z
        return z.strip()
    return None


def pfad_kurz(text):
    """Tag names often contain __FILE__: drop the path up to Code\\ (also from other worktrees)."""
    return re.sub(r"[A-Za-z]:[\\/][^,]*?[\\/](Code[\\/])", r"\1", text)


def rahmen_kurz(rahmen):
    """Shorten the call chain to the meaningful frames (without memory management and new)."""
    aus = []
    for r in rahmen:
        if r.startswith("Allocation Stack Trace"):
            continue
        low = r.lower()
        if any(x in low for x in ("gamememory.cpp", "operator new", "allocateblock", "allocatebytes",
                                  "newinstance", "xmemory", "\\vc\\tools\\msvc", "memorypool")):
            continue
        # drop the address, paths relative to the root of the source tree (also from other worktrees)
        r = re.sub(r"; 0x[0-9A-Fa-f]+$", "", r)
        r = re.sub(r"^.*?[\\/](Code[\\/])", r"\1", r)
        aus.append(r)
    return aus


def leeres_ergebnis(fehler):
    return {"lecks": [], "wachstum": {}, "fehler": list(fehler), "gemeldet": None, "raw": 0, "unfreed": [],
            "leckbericht": False, "d3d_meldungen": [], "d3d_lebend": []}


def lies_log(pfad):
    """Evaluates a DebugLogFileD.txt: leaks, growth, test sequence errors, D3D11 findings."""
    with open(pfad, "r", encoding="latin-1", errors="replace") as f:
        zeilen = f.readlines()
    lecks = []          # (size, tag, pool, [frames])
    wachstum = {}       # label -> {"gesamt": (n, bytes, groups), "gruppen": [(n, bytes, owner, tag, [frames])]}
    fehler = []
    gemeldet = None
    raw = 0
    unfreed = []
    d3d_meldungen = []  # (severity, id, text)
    d3d_lebend = []
    i = 0
    n = len(zeilen)
    while i < n:
        z = zeilen[i].rstrip("\r\n")
        m = LEAK_RE.match(z)
        if m:
            rahmen = []
            i += 1
            while i < n:
                s = stapelzeile(zeilen[i])
                if s is None:
                    break
                rahmen.append(s)
                i += 1
            lecks.append((int(m.group(1)), pfad_kurz(m.group(2)), m.group(3), rahmen))
            continue
        if z.startswith("GROWTH,"):
            teile = z.split(",", 6)
            label = teile[1]
            w = wachstum.setdefault(label, {"gesamt": None, "gruppen": []})
            if teile[2] == "total":
                w["gesamt"] = tuple(int(x) for x in teile[3:6] if x)
            elif teile[2] == "group":
                rahmen = []
                i += 1
                while i < n:
                    s = stapelzeile(zeilen[i])
                    if s is None:
                        break
                    rahmen.append(s)
                    i += 1
                w["gruppen"].append((int(teile[3]), int(teile[4]), teile[5], pfad_kurz(teile[6]) if len(teile) > 6 else "",
                                     rahmen))
                continue
            i += 1
            continue
        if "TESTSCRIPT ERROR" in z:
            fehler.append(z[z.find("TESTSCRIPT"):])
        if "EXCEPTION DUMP" in z and "END EXCEPTION" not in z:
            fehler.append("Crash (EXCEPTION DUMP in the log, Crashes folder next to the exe)")
        if z.startswith(("ABORT:",)):
            fehler.append("Abort (abort(), stack in the log)")
        m = D3D_MELDUNG_RE.search(z)
        if m:
            d3d_meldungen.append((m.group(1), int(m.group(2)), m.group(3)))
        m = D3D_LEBEND_RE.search(z)
        if m:
            d3d_lebend.append(m.group(1))
        m = TOTAL_RE.search(z)
        if m:
            gemeldet = int(m.group(1))
        m = RAW_RE.search(z)
        if m:
            raw = int(m.group(1))
        if UNFREED_RE.match(z):
            unfreed.append(z)
        i += 1
    return {"lecks": lecks, "wachstum": wachstum, "fehler": fehler, "gemeldet": gemeldet, "raw": raw,
            "unfreed": unfreed, "leckbericht": any("Begin Simple Leak Report" in z for z in zeilen),
            "d3d_meldungen": d3d_meldungen, "d3d_lebend": d3d_lebend}


def lies_crt(pfad):
    """CRT leak report (_CrtDumpMemoryLeaks): blocks with number and size."""
    if not os.path.isfile(pfad):
        return None
    bloecke = []
    with open(pfad, "r", encoding="latin-1", errors="replace") as f:
        for z in f:
            m = CRT_BLOCK_RE.match(z.strip())
            if m:
                bloecke.append((m.group(1) or "", int(m.group(2)), m.group(3), int(m.group(4))))
    return bloecke


def gruppiere(lecks, tiefe=6):
    gruppen = {}
    for groesse, tag, pool, rahmen in lecks:
        kurz = tuple(rahmen_kurz(rahmen)[:tiefe])
        key = (pool, tag, kurz)
        g = gruppen.setdefault(key, [0, 0])
        g[0] += 1
        g[1] += max(groesse, 0)
    return sorted(((v[0], v[1], k[0], k[1], list(k[2])) for k, v in gruppen.items()), key=lambda x: (-x[0], -x[1]))


def eigene_dateien():
    """The 'Documents' folder (CSIDL_PERSONAL); the game puts its user data there."""
    try:
        import ctypes
        puffer = ctypes.create_unicode_buffer(260)
        if ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, puffer) == 0:
            return puffer.value
    except (AttributeError, OSError):
        pass
    return os.path.join(os.path.expanduser("~"), "Documents")


def spielstaende(spiel):
    """Files in the game's saved-game folder."""
    ordner = os.path.join(eigene_dateien(), BENUTZERORDNER[spiel], "Save")
    try:
        return set(os.listdir(ordner))
    except OSError:
        return set()


def spielstaende_aufraeumen(spiel, vorher):
    """Remove new saved games of the runs: test saved games, quick save and the automatic
    saved games at the mission change of the campaign (00000nnn.sav). Files that were already there stay."""
    ordner = os.path.join(eigene_dateien(), BENUTZERORDNER[spiel], "Save")
    for name in spielstaende(spiel) - vorher:
        if name.lower().endswith(".sav"):
            try:
                os.remove(os.path.join(ordner, name))
            except OSError:
                pass


def exe_pfad(build, spiel, konfig):
    baum, exe = SPIELE[spiel]
    if NATIV:
        return os.path.join(os.path.abspath(build), baum, "Code", "Main", os.path.splitext(exe)[0])
    return os.path.join(os.path.abspath(build), baum, "Code", "Main", konfig, exe)


def laeuft_spiel():
    try:
        out = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True,
                             errors="replace", timeout=120).stdout.lower()
    except (OSError, subprocess.SubprocessError):
        return False
    return any(n in out for n in ('"gzhneo.exe"', '"gzhneozh.exe"', '"worldbuilder'))


def warte_frei(slot):
    """Before window runs: fair queue (slot.py with wait_free()) or simple waiting. The runs have
    -multiInstance, so one may run next to a game of the user or of another agent (parallel=2)."""
    if slot:
        import importlib.util
        spec = importlib.util.spec_from_file_location("lecksuche_slot", os.path.abspath(slot))
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        try:
            mod.wait_free(parallel=2)
        except TypeError:
            mod.wait_free()
        return
    while laeuft_spiel():
        print("  waiting for a free machine ...", flush=True)
        time.sleep(30)


class Lauf:
    def __init__(self, szene, spiel, name, args):
        self.szene = szene
        self.spiel = spiel
        self.name = name
        self.args = args


def plane(szene, spiel, a):
    """Runs of a scene for a game: (run name, args)."""
    laeufe = []
    skript = None
    if szene.skript:
        skript = os.path.join(SZENEN_DIR, szene.skript.replace(".txt", f".{spiel}.txt"))
        if not os.path.isfile(skript):
            skript = os.path.join(SZENEN_DIR, szene.skript)
    modus = ["-runner"] if szene.runner else ["-nologo"]
    extra = szene.extra + szene.extra_je_spiel.get(spiel, [])
    if szene.replay:
        pfad = os.path.join(WURZEL, "tests", "replays", szene.replay[spiel])
        reps = [pfad] if os.path.isfile(pfad) else [os.path.join(pfad, r) for r in sorted(os.listdir(pfad))
                                                      if r.lower().endswith(".rep")]
        for rep in reps:
            name = f"{spiel}-{szene.name}" + ("" if os.path.isfile(pfad) else f"-{os.path.splitext(os.path.basename(rep))[0]}")
            args = modus + ["-replay", rep] + (["-testScript", skript] if skript else []) + extra
            laeufe.append(Lauf(szene, spiel, name, args))
    else:
        laeufe.append(Lauf(szene, spiel, f"{spiel}-{szene.name}", modus + ["-testScript", skript] + extra))
    return laeufe


class Werkstatt:
    """Shared state of all runs: saved games per game (before all runs), lock for output."""

    def __init__(self, a, spiele):
        self.a = a
        self.sperre = threading.Lock()
        # natively every run has its own user folder, so there is nothing to clean up
        self.saves = {} if NATIV else {s: spielstaende(s) for s in spiele}
        # both games bind the same LAN port (UDP 8086): only one LAN run at a time
        self.lan_sperre = threading.Lock()

    def protokoll(self, t):
        with self.sperre:
            print(t, flush=True)

    def aufraeumen(self):
        for s, vorher in self.saves.items():
            spielstaende_aufraeumen(s, vorher)


def starte_nativ(lauf, w, args, env):
    """Linux: a fresh data folder per run, the game started through the common start script of the game tests.
    Returns (exit code or None on timeout, data folder)."""
    a = w.a
    daten = os.path.join(os.path.abspath(a.out), "data", lauf.name)
    shutil.rmtree(daten, ignore_errors=True)
    erzeuger = os.path.join(WURZEL, "tools", "wine", "testdaten", "generate.py")
    subprocess.run([sys.executable, erzeuger, daten], check=True, stdout=subprocess.DEVNULL)
    start = [os.path.join(WURZEL, "tools", "wine", "run_game.sh"), "--menue", "--zeit", str(lauf.szene.frist),
             "--log", os.path.join(daten, "game.out")]
    if lauf.spiel == "generals":
        start.append("--generals")
    env = dict(env, GZH_NATIVE=os.path.abspath(a.build))
    code = subprocess.run(start + [daten] + args, env=env, stdout=subprocess.DEVNULL).returncode
    return (None if code == 124 else code), daten


def fuehre_aus(lauf, w):
    """Execute one run; returns (run name, result dict)."""
    a = w.a
    exe = exe_pfad(a.build, lauf.spiel, a.konfig)
    if not os.path.isfile(exe):
        return (lauf.name, leeres_ergebnis([f"Exe missing: {exe}"]))
    exe_dir = os.path.dirname(exe)
    out = os.path.abspath(a.out)
    runner_log = os.path.join(out, lauf.name + ".runner.txt")
    crt_log = os.path.join(out, lauf.name + ".crt.txt")
    for p in (runner_log, crt_log):
        if os.path.exists(p):
            os.remove(p)
    if not lauf.szene.runner:
        warte_frei(a.warteschlange)
    env = dict(os.environ, GENERALS_CRT_LEAKFILE=crt_log)
    ton = [] if a.mit_ton else ["-noaudio"]
    cmd = [exe] + FENSTER + ton + lauf.args + ["-ignoreAsserts", "-crcLog", runner_log] + a.extra
    if a.userData:
        # one subfolder per game, so that saved games and replays of the two games stay separate
        cmd += ["-userData", os.path.join(a.userData, "ZeroHour" if lauf.spiel == "zh" else "Generals")]
    w.protokoll(f"  {lauf.name}: {' '.join(os.path.basename(c) if c == exe else c for c in cmd[1:])}")
    start = time.time()
    if NATIV:
        code, exe_dir = starte_nativ(lauf, w, cmd[1:], env)
        logs = [f for f in os.listdir(exe_dir) if f.startswith("m") and f.endswith("_" + LOGNAME.get(a.konfig, ""))]
        vorsatz = logs[0].split("_")[0] + "_" if logs else "m0_"
    else:
        proc = subprocess.Popen(cmd, cwd=exe_dir, env=env)
        try:
            code = proc.wait(timeout=lauf.szene.frist)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
            code = None
        # -multiInstance: logs with the prefix m<PID>_
        vorsatz = f"m{proc.pid}_"
    dauer = time.time() - start
    quelle = os.path.join(exe_dir, vorsatz + LOGNAME.get(a.konfig, "DebugLogFile.txt"))
    log_ziel = os.path.join(out, lauf.name + ".log")
    if os.path.isfile(quelle):
        shutil.copyfile(quelle, log_ziel)
        erg = lies_log(log_ziel)
    else:
        erg = leeres_ergebnis([f"no log {os.path.basename(quelle)}"])
    for f in os.listdir(exe_dir):
        if f.startswith(vorsatz):
            try:
                os.remove(os.path.join(exe_dir, f))
            except OSError:
                pass
    erg["exit"] = code
    erg["dauer"] = dauer
    erg["crt"] = lies_crt(crt_log)
    if code is None:
        erg["fehler"].append(f"Zeitlimit {lauf.szene.frist} s")
    elif code not in (0, 1):
        erg["fehler"].append(f"Exit-Code {code}")
    if not erg["leckbericht"]:
        erg["fehler"].append("no leak report in the log (not exited cleanly?)")
    return (lauf.name, erg)


# Caches that live until the program ends and grow only with new content (a game with other
# factions, units or maps loads new things). Growth here is no leak; it does not grow per game,
# but per content not yet seen. Pattern: part of the text of a call-chain frame or of the tag.
ZWISCHENSPEICHER = [
    ("W3D models, animations, textures (asset manager)",
     ("WW3DAssetManager::Load_3D_Assets", "WW3DAssetManager::Load_Prototype", "HAnimManagerClass::",
      "HTreeManagerClass::", "WW3DAssetManager::Get_Texture", "TextureLoadTaskClass::", "TextureLoader::")),
    ("name keys (NameKeyGenerator)", ("NameKeyGenerator::nameToKey", "NameKeyGenerator::nameToLowercaseKey",
                                              ": NAMEKEY()", "NameKeyBucketPool")),
    ("file existence (FileSystem::doesFileExist)", ("FileSystem::doesFileExist",)),
    ("model states per template (ModelConditionInfo)", ("ModelConditionInfo::",)),
    ("font glyphs (FontCharsClass)", ("FontCharsClass",)),
    ("best matches per state (SparseMatchFinder)", ("SparseMatchFinder<",)),
    ("free list of ghost objects (W3DGhostObjectManager)", ("W3DGhostObjectManager::addGhostObject",)),
    ("audio files (AudioFileCache, bounded)", ("AudioFileCache::openFile",)),
    # freed again by regainFocus(); a window without focus during the measurement keeps the block
    ("audio volumes saved while the window has no focus", ("AudioManager::loseFocus",)),
    ("upgrade masks per module (UpgradeMuxData)", ("UpgradeMuxData::getUpgradeActivationMasks",)),
    # std::deque does not free blocks when emptied but reuses them; grows only with the maximum length
    ("queue of shroud reveal undo (std::deque blocks)", ("PartitionManager::queueUndoShroudReveal",)),
    ("queue of the job system (grows only with the maximum length)", ("JobSystem::Impl::push",)),
    ("resources of the terrain tessellation (created on first use)", ("RenderCore::Tt_Ensure_Resources",
                                                                           "RenderCore::Tt_Query_Begin")),
    ("settings document in memory (Settings::Document)", ("Settings::Document::set",)),
    ("lookup table of the drawables (grows with the highest ID)", ("GameClient::addDrawableToLookupTable",)),
    ("run-time statistics per module kind (only with -crcLog)", ("PhaseStatistics::moduleTime",)),
    ("cliff table in map size (created anew per map)", ("BaseHeightMapRenderObjClass::updateViewImpassableAreas",)),
    ("general abilities per player (cleared per game, capacity up to the largest count)", ("Player::addScience",)),
]


def einfaerbe_vorlage(rahmen):
    """W3DAssetManager::Create_Render_Obj creates a separate template for every new combination of model, colour and scale
    (W3DPrototypeClass with a recoloured instance, Add_Prototype) and clones from it in future
    -- a cache. Recognisable at the outermost place in W3DAssetManager::Create_Render_Obj:
    if W3DPrototypeClass::Create or WW3DAssetManager::Create_Render_Obj is directly below it, it is an
    ordinary instance (clone); anything else there (creating the base instance, Make_Unique, recolouring,
    name) builds the template."""
    kurz = rahmen_kurz(rahmen)
    idx = [i for i, r in enumerate(kurz) if "W3DAssetManager::Create_Render_Obj" in r
           and "WW3DAssetManager::Create_Render_Obj" not in r]
    if not idx:
        return False
    i = idx[-1]
    if i == 0:
        return True
    darunter = kurz[i - 1]
    return "W3DPrototypeClass::Create" not in darunter and "WW3DAssetManager::Create_Render_Obj" not in darunter


def einordnen(gruppe):
    """Growth group (n, bytes, pool, tag, frames) -> name of the cache or None (rest)."""
    text = [gruppe[3]] + list(gruppe[4])
    for name, muster in ZWISCHENSPEICHER:
        if any(m in t for t in text for m in muster):
            return name
    if einfaerbe_vorlage(gruppe[4]) or gruppe[2] == "W3DPrototypeClass":
        return "recoloured model templates (W3DAssetManager, Add_Prototype)"
    if any(("TestScript.cpp" in t or "Testablauf.cpp" in t) for t in rahmen_kurz(gruppe[4])[:2]):
        return "the test sequence itself (running command)"
    return None


def mit_stapel(v):
    """Does the measurement have call stacks (build with ENABLE_MEMORYPOOL_STACKTRACE)? Without them growth
    cannot be separated by cache."""
    return any(g[4] for g in v["gruppen"])


def wachstum_rest(v):
    """Blocks and groups of a growth measurement outside the caches."""
    rest = [g for g in v["gruppen"] if einordnen(g) is None]
    return sum(g[0] for g in rest), rest


def zusammenfassung(laufname, erg):
    lecks = erg.get("lecks", [])
    crt = erg.get("crt") or []
    wachs = erg.get("wachstum", {})
    w = ", ".join(f"{k}: {v['gesamt'][0] if v['gesamt'] else '?'} "
                  + (f"(rest {wachstum_rest(v)[0]})" if mit_stapel(v) else "(without call stacks)")
                  for k, v in wachs.items())
    d3d = len(erg.get("d3d_lebend", [])), len(erg.get("d3d_meldungen", []))
    return (f"{laufname:45s} Leaks {len(lecks):5d}  CRT {len(crt):4d}  raw bytes {erg.get('raw', 0):8d}"
            + (f"  D3D11 alive {d3d[0]} messages {d3d[1]}" if any(d3d) else "")
            + (f"  growth [{w}]" if w else "")
            + (f"  Exit {erg.get('exit')}" if erg.get("exit") not in (0, 1) else "")
            + (f"  {erg.get('dauer', 0):.0f} s" if erg.get("dauer") else "")
            + (f"  ERROR: {'; '.join(erg['fehler'])}" if erg.get("fehler") else ""))


def bericht(alle, pfad_txt, pfad_json):
    zeilen = ["Leak search -- report", ""]
    for laufname, erg in alle:
        zeilen.append(zusammenfassung(laufname, erg))
    zeilen.append("")
    daten = {}
    for laufname, erg in alle:
        gruppen = gruppiere(erg.get("lecks", []))
        daten[laufname] = {
            "exit": erg.get("exit"), "dauer": round(erg.get("dauer", 0), 1), "fehler": erg.get("fehler", []),
            "lecks": len(erg.get("lecks", [])), "gemeldet": erg.get("gemeldet"), "rohbytes": erg.get("raw", 0),
            "unfreed": erg.get("unfreed", []),
            "gruppen": [{"anzahl": g[0], "bytes": g[1], "pool": g[2], "tag": g[3], "stapel": g[4]} for g in gruppen],
            "crt": [{"datei": c[0], "nr": c[1], "art": c[2], "bytes": c[3]} for c in (erg.get("crt") or [])],
            "d3d11_lebend": erg.get("d3d_lebend", []),
            "d3d11_meldungen": [{"schwere": m[0], "id": m[1], "text": m[2]} for m in erg.get("d3d_meldungen", [])],
            "wachstum": {k: {"gesamt": v["gesamt"], "ausserhalb_zwischenspeicher": wachstum_rest(v)[0], "gruppen": [
                {"anzahl": g[0], "bytes": g[1], "pool": g[2], "tag": g[3], "zwischenspeicher": einordnen(g),
                 "stapel": rahmen_kurz(g[4])[:8]}
                for g in v["gruppen"]]} for k, v in erg.get("wachstum", {}).items()},
        }
        if (gruppen or erg.get("crt") or erg.get("wachstum") or erg.get("unfreed") or erg.get("d3d_lebend")
                or erg.get("d3d_meldungen")):
            zeilen.append(f"== {laufname}")
            for g in gruppen:
                zeilen.append(f"  {g[0]:5d} x, {g[1]:8d} Byte  {g[2]} / {g[3]}")
                for r in g[4]:
                    zeilen.append(f"        {r}")
            for u in erg.get("unfreed", []):
                zeilen.append(f"  {u}")
            if erg.get("crt"):
                crt = erg["crt"]
                zeilen.append(f"  CRT: {len(crt)} blocks, {sum(c[3] for c in crt)} bytes; sizes: "
                              + ", ".join(str(c[3]) for c in crt[:30]))
            for m in erg.get("d3d_meldungen", []):
                zeilen.append(f"  D3D11-Debug-Layer [{m[0]}, ID {m[1]}]: {m[2][:300]}")
            for l in erg.get("d3d_lebend", [])[:60]:
                zeilen.append(f"  D3D11 alive: {l[:300]}")
            for k, v in erg.get("wachstum", {}).items():
                n_rest, rest = wachstum_rest(v)
                zeilen.append(f"  Growth {k}: {v['gesamt']}, of which outside the caches {n_rest}")
                speicher = {}
                for g in v["gruppen"]:
                    name = einordnen(g)
                    if name:
                        s = speicher.setdefault(name, [0, 0])
                        s[0] += g[0]
                        s[1] += g[1]
                for name, s in sorted(speicher.items(), key=lambda x: -x[1][0]):
                    zeilen.append(f"    Cache {name}: {s[0]} blocks, {s[1]} bytes")
                for g in rest[:40]:
                    zeilen.append(f"    {g[0]:5d} x, {g[1]:8d} Byte  {g[2]} / {g[3]}")
                    for r in rahmen_kurz(g[4])[:8]:
                        zeilen.append(f"          {r}")
            zeilen.append("")
    with open(pfad_txt, "w", encoding="utf-8") as f:
        f.write("\n".join(zeilen) + "\n")
    with open(pfad_json, "w", encoding="utf-8") as f:
        json.dump(daten, f, indent=1, ensure_ascii=False)


def befund(erg, wachstum_schwelle):
    if (erg.get("fehler") or erg.get("lecks") or erg.get("crt") or erg.get("raw") or erg.get("unfreed")
            or erg.get("d3d_lebend")):
        return True
    if any(m[0] in ("ERROR", "CORRUPTION") for m in erg.get("d3d_meldungen", [])):
        return True
    for v in erg.get("wachstum", {}).values():
        # without call stacks only counted, no finding (caches not recognisable; use build-leak)
        if mit_stapel(v) and wachstum_rest(v)[0] > wachstum_schwelle:
            return True
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", default="build-leak", help="build folder (default build-leak)")
    ap.add_argument("--konfig", default="Debug", help="configuration (only Debug has the leak report)")
    ap.add_argument("--spiel", default="beide", choices=["beide", "generals", "zh"])
    ap.add_argument("--szenen", help="comma list; default all (see --liste)")
    ap.add_argument("--auswahl", choices=sorted(AUSWAHL), help="predefined scene selection (abnahme)")
    ap.add_argument("--ohne-fenster", action="store_true", help="only -runner scenes (no queue)")
    ap.add_argument("--mit-ton", action="store_true",
                    help="start with sound (also checks the sound paths for leaks); default without sound (-noaudio)")
    ap.add_argument("--nur-fenster", action="store_true", help="only window scenes")
    ap.add_argument("--parallel", type=int, default=1,
                    help="this many runner runs at the same time (window runs go one after another alongside)")
    ap.add_argument("--out", default="lecksuche-out")
    ap.add_argument("--warteschlange", help="Python file with wait_free() for window runs (fair queue)")
    ap.add_argument("--wachstum-schwelle", type=int, default=0,
                    help="this many grown blocks per measurement do not yet count as a finding")
    ap.add_argument("--liste", action="store_true", help="list the scenes")
    ap.add_argument("--skript", help="own test sequence file as a one-off scene (name = file name)")
    ap.add_argument("--skript-fenster", action="store_true", help="--skript in a window instead of the runner")
    ap.add_argument("--skript-extra", default="", help="further parameters for --skript (separated by spaces)")
    ap.add_argument("--auswerten", nargs="+", help="only evaluate existing logs")
    ap.add_argument("--userData", help="own user folder (subfolders Generals and ZeroHour), for example for another language")
    ap.add_argument("--extra", nargs=argparse.REMAINDER, default=[], help="further game parameters (at the end)")
    a = ap.parse_args()

    if a.liste:
        for s in SZENEN:
            art = ("runner" if s.runner else "window") + (", alone" if s.allein else "")
            print(f"{s.name:20s} {art:16s} {'/'.join(s.spiele):12s} {s.beschreibung}")
        for k, v in AUSWAHL.items():
            print(f"\nSelection {k}: {', '.join(v)}")
        return 0
    if a.auswerten:
        alle = []
        for p in a.auswerten:
            erg = lies_log(p)
            crt = os.path.splitext(p)[0] + ".crt.txt"
            erg["crt"] = lies_crt(crt)
            erg["exit"] = 0
            alle.append((os.path.splitext(os.path.basename(p))[0], erg))
        os.makedirs(a.out, exist_ok=True)
        bericht(alle, os.path.join(a.out, "bericht.txt"), os.path.join(a.out, "bericht.json"))
        for laufname, erg in alle:
            print(zusammenfassung(laufname, erg))
        return 0

    if a.skript:
        name = os.path.splitext(os.path.basename(a.skript))[0]
        SZENEN.append(Szene(name, f"own sequence {a.skript}", os.path.abspath(a.skript), runner=not a.skript_fenster,
                            extra=a.skript_extra.split(), frist=5400))
        namen = [name]
    elif a.szenen:
        namen = a.szenen.split(",")
    elif a.auswahl:
        namen = AUSWAHL[a.auswahl]
    else:
        namen = [s.name for s in SZENEN]
    unbekannt = [n for n in namen if n not in {s.name for s in SZENEN}]
    if unbekannt:
        print(f"unknown scenes: {unbekannt}")
        return 2
    spiele = ["generals", "zh"] if a.spiel == "beide" else [a.spiel]
    os.makedirs(a.out, exist_ok=True)

    laeufe = []
    for s in SZENEN:
        if s.name not in namen or (a.ohne_fenster and not s.runner) or (a.nur_fenster and s.runner):
            continue
        for spiel in spiele:
            if spiel in s.spiele:
                laeufe.extend(plane(s, spiel, a))
    parallel_laeufe = [l for l in laeufe if l.szene.runner and not l.szene.allein]
    fenster_laeufe = [l for l in laeufe if not l.szene.runner]
    allein_laeufe = [l for l in laeufe if l.szene.runner and l.szene.allein]

    w = Werkstatt(a, spiele)
    alle = []
    ergebnis_sperre = threading.Lock()

    def erledigt(laufname, erg):
        with ergebnis_sperre:
            alle.append((laufname, erg))
            reihenfolge = {l.name: i for i, l in enumerate(laeufe)}
            alle.sort(key=lambda x: reihenfolge.get(x[0], 0))
            bericht(alle, os.path.join(a.out, "bericht.txt"), os.path.join(a.out, "bericht.json"))
        w.protokoll("  " + zusammenfassung(laufname, erg))

    def einzeln(lauf):
        if lauf.szene.lan:
            with w.lan_sperre:
                w.protokoll(f"== {lauf.name}: {lauf.szene.beschreibung}")
                erledigt(*fuehre_aus(lauf, w))
            return
        w.protokoll(f"== {lauf.name}: {lauf.szene.beschreibung}")
        erledigt(*fuehre_aus(lauf, w))

    def fenster_reihe():
        for lauf in fenster_laeufe:
            einzeln(lauf)

    try:
        fenster_faden = threading.Thread(target=fenster_reihe)
        fenster_faden.start()
        with ThreadPoolExecutor(max_workers=max(1, a.parallel)) as pool:
            list(pool.map(einzeln, parallel_laeufe))
        fenster_faden.join()
        for lauf in allein_laeufe:
            einzeln(lauf)
    finally:
        w.aufraeumen()
    print()
    for laufname, erg in alle:
        print(zusammenfassung(laufname, erg))
    return 1 if any(befund(erg, a.wachstum_schwelle) for _, erg in alle) else 0


if __name__ == "__main__":
    sys.exit(main())
