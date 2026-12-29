#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Does this build compute the game like the native Linux build? Usage and output: README.md beside this file.

Generates the free test data, plays a fixed set of AI matches of both games with a CRC in every logic frame and
compares them, and the results of MathProbe, with the references in tests/platformcheck.

    python tools/determinism/platformcheck.py --build build-x64                Windows (MSVC, Release)
    python3 tools/determinism/platformcheck.py --build <linux build folder>    native Linux
    python3 tools/determinism/platformcheck.py --mingw <build_game.sh folder>  MinGW build under Wine
    python3 tools/determinism/platformcheck.py --build <folder> --record       write the references (Linux)

Exit code 0: every match and every function equal. 1: something differs. 2: nothing was measured (other test
data, other logic revision, missing program, a run that did not finish).
"""
import argparse
import builtins
import datetime
import gzip
import hashlib
import json
import math
import os
import platform
import re
import runpy
import shutil
import struct
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
GENERATOR_DIR = os.path.join(ROOT, "tools", "wine", "testdaten")
REFERENCE_DIR = os.path.join(ROOT, "tests", "platformcheck")

GAMES = {"generals": ("Generals", "GZHNeo", "game-generals"), "zh": ("GeneralsMD", "GZHNeoZH", "game")}

# Test data per game. Generals does not load the airfield of --flugfeld, so it gets the rest of --all.
DATA_SWITCHES = {
    "zh": ["--all"],
    "generals": ["--schlag", "--gegnerarten", "--generalspunkte", "--schlachtplan", "--leuchtfeuer",
                 "--wiederaufbau-loch", "--partikel"],
}

# name, game, map, -skirmishAI, -skirmishSeed, -maxFrames
BATTLES = [
    ("zh-skirmish", "zh", "TestSkirmish", "2", 4, 6000),
    ("zh-town", "zh", "TestTown", "2", 4, 6000),
    ("zh-eight", "zh", "TestWeit", "N1,K2,N3,K4,E1,K2m,M3,K4e", 3, 9000),
    ("generals-skirmish", "generals", "TestSkirmish", "N1,K2", 5, 6000),
    ("generals-town", "generals", "TestTown", "2", 9, 6000),
    ("generals-four", "generals", "TestWeit", "K1,N2,K3,N4", 11, 7500),
]

CRC_LINE = re.compile(r"^(\d+) ([0-9A-F]{8})$")
# functions of the C runtime the game logic calls; IEEE 754 defines their results exactly
EXACT_FUNCTIONS = ("sqrtf", "sqrt", "floorf", "ceilf", "fmodf", "fmod", "scanf")
# parts of the data folder the game logic reads
LOGIC_DATA = ("data/", "maps/", "art/w3d/")


class NotMeasured(Exception):
    """The measurement would not say anything."""


# --------------------------------------------------------------------------------------------- test data

def generate_portable(folder, switches):
    """Runs the generator so that every platform and Python version writes the same bytes: the C library's
    functions are rounded to 12 digits and sums of floats are exact."""
    def rounded(function):
        def wrapper(*args):
            result = function(*args)
            return float("%.12g" % result) if isinstance(result, float) else result
        return wrapper

    for name in ("sin", "cos", "tan", "atan2", "exp", "hypot", "dist"):
        setattr(math, name, rounded(getattr(math, name)))
    plain_sum = builtins.sum

    def stable_sum(values, start=0):
        items = list(values)
        if start == 0 and items and all(type(v) is float for v in items):
            return math.fsum(items)
        return plain_sum(items, start)

    builtins.sum = stable_sum
    sys.path.insert(0, GENERATOR_DIR)
    sys.dont_write_bytecode = True
    sys.argv = ["generate.py", folder] + switches
    os.environ.pop("GZH_TEST_SOUND", None)
    runpy.run_path(os.path.join(GENERATOR_DIR, "generate.py"), run_name="__main__")


def generate(folder, game):
    result = subprocess.run([sys.executable, os.path.abspath(__file__), "--generate", folder, game],
                            capture_output=True, text=True, errors="replace")
    if result.returncode != 0:
        raise NotMeasured("the test data generator failed:\n" + result.stdout[-2000:] + result.stderr[-2000:])


def data_files(folder):
    """Relative path -> checksum of every data file the logic reads."""
    files = {}
    for base, _dirs, names in os.walk(folder):
        for name in names:
            path = os.path.join(base, name)
            rel = os.path.relpath(path, folder).replace(os.sep, "/")
            if rel.lower().startswith(LOGIC_DATA):
                with open(path, "rb") as f:
                    files[rel] = hashlib.sha256(f.read()).hexdigest()[:16]
    return dict(sorted(files.items()))


def digest(files):
    return hashlib.sha256("".join("%s %s\n" % item for item in sorted(files.items())).encode("utf-8")).hexdigest()[:16]


# --------------------------------------------------------------------------------------------- programs

class Native:
    """CMake build of the Linux game; tools/linuxnativ/run_game.sh starts it in a window under Xvfb."""

    def __init__(self, build):
        self.build = os.path.abspath(build)
        self.programs = {g: os.path.join(self.build, sub, "Code", "Main", exe) for g, (sub, exe, _) in GAMES.items()}
        self.probe = os.path.join(self.build, "Code", "Tools", "MathProbe", "MathProbe")

    def prepare(self, run_folder, game):
        pass

    def start(self, run_folder, game, switches, timeout):
        command = [os.path.join(ROOT, "tools", "linuxnativ", "run_game.sh"), "--build", self.build,
                   "--time", str(timeout)]
        if game == "generals":
            command.append("--generals")
        command += [run_folder] + switches
        return subprocess.run(command, capture_output=True, text=True, errors="replace").returncode


class Wine:
    """MinGW build (tools/wine/build_game.sh) under Wine."""

    def __init__(self, build, probe):
        self.build = os.path.abspath(build)
        self.programs = {g: os.path.join(self.build, sub, exe + ".exe") for g, (_, exe, sub) in GAMES.items()}
        self.probe = probe

    def prepare(self, run_folder, game):
        pass

    def start(self, run_folder, game, switches, timeout):
        command = [os.path.join(ROOT, "tools", "wine", "run_game.sh"), "--zeit", str(timeout)]
        if game == "generals":
            command.append("--generals")
        command += [run_folder, "-userData", "user"] + switches
        environment = dict(os.environ, CNC_WINE_DIR=self.build)
        environment.pop("GZH_NATIVE", None)
        return subprocess.run(command, capture_output=True, text=True, errors="replace", env=environment).returncode


def is_link(path):
    """Symbolic link or Windows junction."""
    info = os.lstat(path)
    return os.path.islink(path) or bool(getattr(info, "st_file_attributes", 0) & 0x400)


def copy_without_links(source, target):
    os.makedirs(target, exist_ok=True)
    for name in os.listdir(source):
        path = os.path.join(source, name)
        if is_link(path):
            continue
        if os.path.isdir(path):
            copy_without_links(path, os.path.join(target, name))
        else:
            shutil.copy2(path, os.path.join(target, name))


class Windows:
    """MSVC build. The game reads its data from the folder of its program, so program, DLLs, Shaders and
    ProjectData are copied into the run folder; the build folder, with its links to game data, is only read."""

    def __init__(self, build, config):
        build = os.path.abspath(build)
        self.programs = {g: os.path.join(build, sub, "Code", "Main", config, exe + ".exe")
                         for g, (sub, exe, _) in GAMES.items()}
        self.probe = os.path.join(build, "Code", "Tools", "MathProbe", config, "MathProbe.exe")

    def prepare(self, run_folder, game):
        source = os.path.dirname(self.programs[game])
        for name in os.listdir(source):
            if name.lower().endswith(".dll") or name.lower() == os.path.basename(self.programs[game]).lower():
                shutil.copy2(os.path.join(source, name), os.path.join(run_folder, name))
        for folder in ("Shaders", "ProjectData"):
            if not os.path.isdir(os.path.join(source, folder)):
                raise NotMeasured("%s is missing beside the program: build the game first" % folder)
            copy_without_links(os.path.join(source, folder), os.path.join(run_folder, folder))

    def start(self, run_folder, game, switches, timeout):
        sys.path.insert(0, os.path.join(ROOT, "tools", "abnahme"))
        from slot import wait_free
        wait_free()
        command = [os.path.join(run_folder, os.path.basename(self.programs[game])), "-win", "-xres", "800",
                   "-yres", "600", "-noaudio", "-novideo", "-nologo", "-noshellmap", "-ignoreAsserts",
                   "-userData", os.path.join(run_folder, "user")] + switches
        try:
            return subprocess.run(command, cwd=run_folder, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            return 124


# --------------------------------------------------------------------------------------------- runs

def read_log(path):
    """(CRC per frame, last AI statistics) of a runner log."""
    crcs, statistics = [], {}
    try:
        with open(path, "r", encoding="latin-1") as f:
            for raw in f:
                line = raw.strip()
                match = CRC_LINE.match(line)
                if match:
                    if int(match.group(1)) != len(crcs):
                        raise NotMeasured("the CRC log %s skips a frame" % os.path.basename(path))
                    crcs.append(int(match.group(2), 16))
                elif line.startswith("AISTAT "):
                    words = line.split()
                    statistics[words[3]] = dict(zip(words[4::2], words[5::2]))
    except OSError:
        pass
    return crcs, statistics


def activity(statistics):
    total = {"built_u": 0, "built_b": 0, "destroyed_u": 0, "destroyed_b": 0}
    for values in statistics.values():
        for key in total:
            total[key] += int(values.get(key, 0))
    return "built %d units and %d buildings, destroyed %d and %d" % tuple(total.values())


def replay_checksums(path):
    """(program checksum, INI checksum) from the header of a replay."""
    with open(path, "rb") as f:
        data = f.read(4096)
    if data[:6] != b"GENREP":
        raise NotMeasured("%s is not a replay" % os.path.basename(path))
    at = 6 + 8 + 8 + 4 + 2 + 8          # start, end, frames, two flags, eight disconnect flags

    def skip_text(position):
        while data[position:position + 2] != b"\0\0":
            position += 2
            if position >= len(data):
                raise NotMeasured("unexpected replay header")
        return position + 2

    at = skip_text(at) + 16             # replay name, date
    at = skip_text(skip_text(at)) + 4   # version, build time, version number
    return struct.unpack_from("<II", data, at)


def crash_text(run_folder):
    path = os.path.join(run_folder, "user", "ReleaseCrashInfo.txt")
    if not os.path.isfile(path):
        return ""
    with open(path, "r", encoding="latin-1") as f:
        return "; ".join(f.read().splitlines()[:2])


def crash_folders(run_folder):
    found = set()
    for folder in (os.path.join(run_folder, "Crashes"), os.path.join(run_folder, "user", "Crashes")):
        if os.path.isdir(folder):
            found.update(os.path.join(folder, n) for n in os.listdir(folder))
    return found


def run_battle(program, run_folder, battle, timeout, extra=(), name=None):
    bname, game, map_name, ai, seed, frames = battle
    name = name or bname
    for leftover in (name + ".crc", name + ".rep"):
        if os.path.exists(os.path.join(run_folder, leftover)):
            os.remove(os.path.join(run_folder, leftover))
    before = crash_folders(run_folder)
    crash_file = os.path.join(run_folder, "user", "ReleaseCrashInfo.txt")
    if os.path.exists(crash_file):
        os.remove(crash_file)
    switches = ["-runner", "-settingsReadOnly", "-skirmish", map_name, "-skirmishAI", ai, "-skirmishSeed", str(seed),
                "-maxFrames", str(frames), "-crcLog", name + ".crc", "-crcLogInterval", "1", "-aiStats", "500",
                "-recordReplay", name + ".rep"] + list(extra)
    code = program.start(run_folder, game, switches, timeout)
    crcs, statistics = read_log(os.path.join(run_folder, name + ".crc"))
    problem = crash_text(run_folder)
    if not problem and crash_folders(run_folder) - before:
        problem = "crash report written"
    if not problem and code != 0:
        problem = "exit code %d%s" % (code, " (time limit)" if code == 124 else "")
    if not problem and not crcs:
        problem = "no CRC log"
    return {"crcs": crcs, "activity": activity(statistics), "problem": problem,
            "replay": os.path.join(run_folder, name + ".rep")}


def run_probe(path):
    if not path or not os.path.isfile(path):
        raise NotMeasured("MathProbe is missing (%s): build the target MathProbe" % (path or "--probe <program>"))
    command = [path]
    if path.endswith(".exe") and os.name != "nt":
        command = [shutil.which("wine64") or "/usr/lib/wine/wine64", path]
    environment = dict(os.environ, WINEDEBUG="-all")
    if command[0] != path:
        environment.pop("TMPDIR", None)     # Wine 9 aborts when it is set
    result = subprocess.run(command, capture_output=True, text=True, timeout=900, env=environment)
    lines = result.stdout.replace("\r", "").splitlines()
    if result.returncode != 0 or not lines or lines[0] != "mathprobe 1" or not lines[-1].startswith("total "):
        raise NotMeasured("MathProbe failed (exit code %d)" % result.returncode)
    functions = {}
    for line in lines[2:-1]:
        name, count, arguments, results = line.split()
        functions[name] = (count, arguments, results)
    return lines, functions


def compiler_of(program, probe_lines):
    text = probe_lines[1].partition(" ")[2]
    if isinstance(program, Native) and hasattr(os, "confstr"):
        text += ", " + os.confstr("CS_GNU_LIBC_VERSION")
    return text


def tree_logic():
    with open(os.path.join(ROOT, "Code", "GameEngine", "Common", "LogicVersion.h"), "r", encoding="latin-1") as f:
        logic_id = re.search(r"GZH_LOGIC_VERSION = (0x[0-9A-Fa-f]{8})u", f.read()).group(1)
    with open(os.path.join(HERE, "logikkennung.py"), "r", encoding="utf-8") as f:
        revision = int(re.search(r"^REVISION = (\d+)", f.read(), re.M).group(1))
    return logic_id, revision


def write_crcs(path, crcs):
    with open(path, "wb") as f, gzip.GzipFile(filename="", mode="wb", fileobj=f, mtime=0) as packed:
        packed.write(struct.pack("<%dI" % len(crcs), *crcs))


def read_crcs(path):
    with gzip.open(path, "rb") as f:
        data = f.read()
    return list(struct.unpack("<%dI" % (len(data) // 4), data))


def first_difference(reference, here):
    """First differing frame, or None if both runs have the same frames."""
    for frame, (a, b) in enumerate(zip(reference, here)):
        if a != b:
            return frame
    return None if len(reference) == len(here) else min(len(reference), len(here))


# --------------------------------------------------------------------------------------------- main

def make_output(folder):
    """An output folder of this tool: new, empty or marked as one; only that is ever emptied."""
    folder = os.path.abspath(folder)
    marker = os.path.join(folder, "platformcheck.folder")
    if os.path.isdir(folder) and os.listdir(folder):
        if not os.path.isfile(marker):
            raise NotMeasured("the output folder %s holds other files; name a new one with --out" % folder)
        run = os.path.join(folder, "run")
        if os.path.isdir(run):
            if is_link(run):
                raise NotMeasured("%s is a link" % run)
            shutil.rmtree(run)     # holds copies only, never links
    os.makedirs(folder, exist_ok=True)
    open(marker, "w").close()
    return folder


def prepare_run(program, out, game, data_argument):
    source = os.path.join(data_argument, game) if data_argument else os.path.join(out, "data", game)
    if not data_argument:
        if os.path.isdir(source):
            shutil.rmtree(source)
        print("Generating the test data of %s ..." % GAMES[game][0], flush=True)
        generate(source, game)
    if not os.path.isdir(os.path.join(source, "Data", "INI")):
        raise NotMeasured("no test data in %s" % source)
    files = data_files(source)
    run_folder = os.path.join(out, "run", game)
    shutil.copytree(source, run_folder)
    program.prepare(run_folder, game)
    os.makedirs(os.path.join(run_folder, "user"), exist_ok=True)
    with open(os.path.join(run_folder, "user", "Options.ini"), "wb") as f:
        f.write(b"HardwareHint = no\r\n")     # the processor hint would wait for a click
    return run_folder, files


def pack_report(out, lines, probe_lines, runs, dumps):
    """A zip with everything needed to look at a difference; no machine paths or user names."""
    path = os.path.join(out, "platformcheck-report.zip")
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("summary.txt", "\n".join(lines) + "\n")
        z.writestr("mathprobe.txt", "\n".join(probe_lines) + "\n")
        for name, run in runs.items():
            z.writestr(name + ".crc", "".join("%d %08X\n" % item for item in enumerate(run["crcs"])))
        for file in dumps:
            z.write(file, "deep/" + os.path.basename(file))
    return path


def deep_dump(program, run_folder, battle, frame, timeout):
    """Deep CRC dumps of the frame before and at a frame; returns the files."""
    name = "%s-deep%d" % (battle[0], frame)
    first = max(frame - 1, 0)
    short = battle[:5] + (frame + 2,)
    run_battle(program, run_folder, short, timeout,
               ["-deepCRCFrames", str(first), str(frame), "-deepCRCFull"], name)
    files = []
    for f in (first, frame):
        for suffix in (".deep", ".deep.idx"):
            path = os.path.join(run_folder, "%s.crc.f%d%s" % (name, f, suffix))
            if os.path.isfile(path):
                files.append(path)
    return sorted(set(files))


def check(args, program):
    reference_file = os.path.join(args.reference, "reference.json")
    reference = None
    if not args.record:
        if not os.path.isfile(reference_file):
            raise NotMeasured("no references in %s" % args.reference)
        with open(reference_file, "r", encoding="utf-8") as f:
            reference = json.load(f)
    logic_id, revision = tree_logic()
    if reference and (reference["logic_id"].lower() != logic_id.lower() or reference["revision"] != revision):
        raise NotMeasured("the references are of logic %s (revision %d), this source tree is %s (revision %d). "
                          "Record them again on Linux (--record)." %
                          (reference["logic_id"], reference["revision"], logic_id, revision))

    battles = [b for b in BATTLES if not args.battle or b[0] in args.battle]
    if not battles:
        raise NotMeasured("no battle of that name; there are: " + ", ".join(b[0] for b in BATTLES))
    if args.record and len(battles) != len(BATTLES):
        raise NotMeasured("--record records all battles")
    games = sorted({b[1] for b in battles})
    for game in games:
        if not os.path.isfile(program.programs[game]):
            raise NotMeasured("program missing: %s" % program.programs[game])

    print("Math functions ...", flush=True)
    probe_lines, functions = run_probe(args.probe or program.probe)
    out = make_output(args.out)

    folders, data = {}, {}
    for game in games:
        folders[game], files = prepare_run(program, out, game, args.data)
        data[game] = {"digest": digest(files), "files": files}
        if reference and data[game]["digest"] != reference["data"][game]["digest"]:
            old = reference["data"][game]["files"]
            differing = sorted(k for k in set(old) | set(files) if old.get(k) != files.get(k))
            raise NotMeasured(
                "the test data of %s are not those of the references (%d files differ, e.g. %s). The generator "
                "wrote something else here, so the runs would not be comparable." %
                (GAMES[game][0], len(differing), ", ".join(differing[:5])))

    runs = {}
    for battle in battles:
        name, game = battle[0], battle[1]
        print("Playing %s ..." % name, flush=True)
        run = run_battle(program, folders[game], battle, args.timeout)
        if run["problem"]:
            raise NotMeasured("%s did not finish: %s (%d frames; logs in %s)" %
                              (name, run["problem"], len(run["crcs"]), folders[game]))
        run["exe_crc"], run["ini_crc"] = ("%08X" % v for v in replay_checksums(run["replay"]))
        if reference and run["exe_crc"] != reference["battles"][name]["exe_crc"]:
            raise NotMeasured("the program of %s has checksum %s, the references were recorded with %s: it was built "
                              "from another logic version. Build it from this source tree." %
                              (GAMES[game][0], run["exe_crc"], reference["battles"][name]["exe_crc"]))
        runs[name] = run

    if args.record:
        os.makedirs(args.reference, exist_ok=True)
        record = {"logic_id": logic_id, "revision": revision, "recorded_with": compiler_of(program, probe_lines),
                  "data": data, "mathprobe": probe_lines[2:], "battles": {}}
        for name, run in runs.items():
            write_crcs(os.path.join(args.reference, name + ".crc.gz"), run["crcs"])
            record["battles"][name] = {"frames": len(run["crcs"]), "exe_crc": run["exe_crc"],
                                       "ini_crc": run["ini_crc"], "activity": run["activity"]}
            print("  %-18s %d frames, %s" % (name, len(run["crcs"]), run["activity"]))
        with open(reference_file, "w", encoding="utf-8", newline="\n") as f:
            json.dump(record, f, indent=1)
            f.write("\n")
        print("References written to %s (logic %s, %s)" % (args.reference, logic_id, record["recorded_with"]))
        return 0

    lines = ["platformcheck, logic %s revision %d" % (logic_id, revision),
             "references: %s" % reference["recorded_with"],
             "this build: %s, %s %s" % (compiler_of(program, probe_lines), platform.system(), platform.release()),
             ""]
    wanted = {line.split()[0]: tuple(line.split()[1:]) for line in reference["mathprobe"]
              if not line.startswith("total ")}
    other_arguments = sorted(n for n, v in wanted.items() if functions.get(n, v)[1] != v[1])
    if other_arguments:
        raise NotMeasured("MathProbe got other arguments here: " + " ".join(other_arguments))
    logic = [n for n in wanted if n.startswith("logic_") or n in EXACT_FUNCTIONS]
    math_differs = [n for n in logic if functions.get(n) != wanted[n]]
    lines.append("Math functions of the game logic: %d checked, %d differ%s" %
                 (len(logic), len(math_differs), ": " + " ".join(math_differs) if math_differs else ""))
    system = [n for n in wanted if n not in logic]
    system_differs = [n for n in system if functions.get(n) != wanted[n]]
    lines.append("Math library of the system (not used by the game logic): %d of %d differ%s" %
                 (len(system_differs), len(system), ": " + " ".join(system_differs) if system_differs else ""))
    lines.append("")

    differing = []
    for battle in battles:
        name = battle[0]
        run = runs[name]
        stored = reference["battles"][name]
        recorded = read_crcs(os.path.join(args.reference, name + ".crc.gz"))
        frame = first_difference(recorded, run["crcs"])
        if frame is None:
            lines.append("  %-18s equal      %d frames (%s)" % (name, len(recorded), run["activity"]))
        else:
            differing.append((battle, frame))
            a = "%08X" % recorded[frame] if frame < len(recorded) else "ended"
            b = "%08X" % run["crcs"][frame] if frame < len(run["crcs"]) else "ended"
            lines.append("  %-18s DIFFERENT  from frame %d of %d (reference %s, here %s)" %
                         (name, frame, len(recorded), a, b))
        if run["ini_crc"] != stored["ini_crc"]:
            lines.append("  %-18s the INI checksum differs too (reference %s, here %s)" %
                         ("", stored["ini_crc"], run["ini_crc"]))
    lines.append("")
    if differing:
        result = "RESULT: DIFFERENT -- %d of %d matches differ; the two builds cannot play together." % (
            len(differing), len(battles))
    elif math_differs:
        result = ("RESULT: MATCHES EQUAL, MATH FUNCTIONS DIFFER (%s) -- these matches do not show it, others can."
                  % " ".join(math_differs))
    else:
        result = "RESULT: EQUAL -- all %d matches and all %d math functions of the game logic." % (
            len(battles), len(logic))
    lines.append(result)
    print("\n" + "\n".join(lines))

    if differing or math_differs:
        dumps = []
        if args.deep:
            for battle, frame in differing[:args.deep_battles]:
                print("Deep CRC dumps of %s around frame %d ..." % (battle[0], frame), flush=True)
                dumps += deep_dump(program, folders[battle[1]], battle, frame, args.timeout)
        report = pack_report(out, lines, probe_lines, runs, dumps)
        print("Report to send back: %s" % report)
        return 1
    return 0


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "--generate":
        generate_portable(sys.argv[2], DATA_SWITCHES[sys.argv[3]])
        return 0
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    which = parser.add_mutually_exclusive_group(required=True)
    which.add_argument("--build", help="CMake build folder of the game (Windows: build-x64)")
    which.add_argument("--mingw", help="output folder of tools/wine/build_game.sh (run under Wine)")
    parser.add_argument("--config", default="Release", help="configuration of a Windows build (default Release)")
    parser.add_argument("--probe", help="MathProbe program (needed with --mingw)")
    parser.add_argument("--out", default="platformcheck-out", help="work folder (default platformcheck-out)")
    parser.add_argument("--data", help="folder with the test data folders zh and generals instead of generating them")
    parser.add_argument("--reference", default=REFERENCE_DIR, help="folder of the references")
    parser.add_argument("--record", action="store_true", help="write the references (native Linux build)")
    parser.add_argument("--battle", action="append", help="only this match (may be given several times)")
    parser.add_argument("--deep", action="store_true", help="on a difference, write deep CRC dumps into the report")
    parser.add_argument("--deep-battles", type=int, default=2, help="for at most this many matches (default 2)")
    parser.add_argument("--dump", nargs=2, metavar=("MATCH", "FRAME"),
                        help="only write the deep CRC dumps of a match around a frame")
    parser.add_argument("--timeout", type=int, default=1800, help="seconds per match (default 1800)")
    args = parser.parse_args()
    args.reference = os.path.abspath(args.reference)

    if args.mingw:
        program = Wine(args.mingw, args.probe)
    elif os.name == "nt":
        program = Windows(args.build, args.config)
    else:
        program = Native(args.build)
    started = datetime.datetime.now()
    try:
        if args.record and not isinstance(program, Native):
            raise NotMeasured("references are recorded with the native Linux build")
        if args.dump:
            battle = next((b for b in BATTLES if b[0] == args.dump[0]), None)
            if battle is None:
                raise NotMeasured("no battle of that name; there are: " + ", ".join(b[0] for b in BATTLES))
            out = make_output(args.out)
            folder, _ = prepare_run(program, out, battle[1], args.data)
            for path in deep_dump(program, folder, battle, int(args.dump[1]), args.timeout):
                print(path)
            code = 0
        else:
            code = check(args, program)
    except NotMeasured as error:
        print("\nRESULT: NOT MEASURED -- %s" % error)
        code = 2
    print("(%d s)" % (datetime.datetime.now() - started).total_seconds())
    return code


if __name__ == "__main__":
    sys.exit(main())
