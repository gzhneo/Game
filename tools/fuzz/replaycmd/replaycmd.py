#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Execute commands from a foreign hand: replays with altered command arguments.

The commands of a replay are the same ones that come from other players in a network game; the game executes
them when playing back (GameLogic::logicMessageDispatcher). The reference replays (AI against AI, local
player observer) contain only camera and CRC commands; the tool therefore inserts, in the name of the
AI players, commands of all network command types (from MessageStream.h, mostly after a selection
of object numbers), with random argument lists from usual and borderline values, and
also alters existing commands. The structure of the file stays intact so that playback reaches the
commands.

  replaycmd.py selftest <rep>...                      reading and writing unchanged gives the same file
  replaycmd.py dump <rep>                             list the commands
  replaycmd.py types                                  numbers and names of the network commands
  replaycmd.py mutate <rep> <folder> [--count N] [--seed S] [--from-frame F]
                                                      N variants and manifest.txt (what is changed)
  replaycmd.py fremdversion <rep> <target>            copy with an altered ini CRC in the head: the playback menu
                                                      asks on loading (dialog "other version")
  replaycmd.py play --exe <GZHNeo.exe|GZHNeoZH.exe> <folder> [--timeout S] [--parallel N] [--extra ...]
                                                      (Windows) play every variant with -runner;
                                                      crash, hang, exit code in bericht.txt

Deviating CRCs are expected with altered commands and do not count; what is searched for are crashes,
assertions (a debug build without -ignoreAsserts shows the dialog: run with --extra -ignoreAsserts
and read the debug log) and hangs."""
import argparse
import concurrent.futures
import os
import random
import re
import threading
import time
import struct
import sys

# argument types (GameMessageArgumentDataType) and their size in the file (RecorderClass::readArgument)
INTEGER, REAL, BOOLEAN, OBJECTID, DRAWABLEID, TEAMID, LOCATION, PIXEL, PIXELREGION, TIMESTAMP, WIDECHAR = range(11)
ARG_SIZE = {INTEGER: 4, REAL: 4, BOOLEAN: 1, OBJECTID: 4, DRAWABLEID: 4, TEAMID: 4, LOCATION: 12,
            PIXEL: 8, PIXELREGION: 16, TIMESTAMP: 4, WIDECHAR: 2}
ARG_NAME = ["int", "real", "bool", "objectID", "drawableID", "teamID", "location", "pixel", "pixelRegion",
            "timestamp", "wchar"]
MAX_SLOTS = 8
HERE = os.path.dirname(os.path.abspath(__file__))
MESSAGE_HEADER = os.path.join(HERE, "..", "..", "..", "Code", "GameEngine", "Common", "MessageStream.h")


def network_messages():
    """{number: name} of the commands that go over the network (GameMessage::Type from MessageStream.h)."""
    text = open(MESSAGE_HEADER, encoding="latin-1").read()
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)   # in one pass: "//***" is not a block start
    body = text[text.index("MSG_BEGIN_NETWORK_MESSAGES"):text.index("MSG_BEGIN_DEBUG_NETWORK_MESSAGES")]
    names = re.findall(r"\b(MSG_\w+)\s*(?:=\s*(\d+))?\s*,", body)
    result, value = {}, None
    for name, explicit in names:
        value = int(explicit) if explicit else value + 1
        if name != "MSG_BEGIN_NETWORK_MESSAGES":
            result[value] = name
    return result


class Command:
    def __init__(self, frame, type_, player, groups, args):
        self.frame, self.type, self.player = frame, type_, player
        self.groups = groups        # [(argument type, count)]
        self.args = args            # [(argument type, bytes)]

    def encode(self):
        out = struct.pack("<IiiB", self.frame, self.type, self.player, len(self.groups))
        for t, n in self.groups:
            out += struct.pack("<BB", t, n)
        for _, raw in self.args:
            out += raw
        return out


def skip_cstring(d, pos, width):
    while pos + width <= len(d):
        if d[pos:pos + width] == b"\0" * width:
            return pos + width
        pos += width
    raise ValueError("string without end")


def parse(data):
    """Head (bytes), commands, rest (what cannot be read as a command)."""
    if data[:6] != b"GENREP":
        raise ValueError("no replay (GENREP missing)")
    pos = 6 + 8 + 8 + 4 + 1 + 1 + MAX_SLOTS          # times (time_t, 64 bit), frame duration, flags
    pos = skip_cstring(data, pos, 2)                 # Name
    pos += 16                                        # SYSTEMTIME
    pos = skip_cstring(data, pos, 2)                 # Version
    pos = skip_cstring(data, pos, 2)                 # Versionszeit
    pos += 12                                        # version number, exe CRC, ini CRC
    pos = skip_cstring(data, pos, 1)                 # Spieloptionen
    pos = skip_cstring(data, pos, 1)                 # local slot
    pos += 16                                        # difficulty, game type, rank points, max. FPS
    header = data[:pos]
    commands = []
    while pos + 13 <= len(data):
        start = pos
        frame, type_, player, ngroups = struct.unpack_from("<IiiB", data, pos)
        pos += 13
        groups, args = [], []
        ok = pos + 2 * ngroups <= len(data)
        if ok:
            for _ in range(ngroups):
                groups.append(struct.unpack_from("<BB", data, pos))
                pos += 2
            for t, n in groups:
                if t not in ARG_SIZE:
                    ok = False
                    break
                for _ in range(n):
                    if pos + ARG_SIZE[t] > len(data):
                        ok = False
                        break
                    args.append((t, data[pos:pos + ARG_SIZE[t]]))
                    pos += ARG_SIZE[t]
        if not ok:
            pos = start
            break
        commands.append(Command(frame, type_, player, groups, args))
    return header, commands, data[pos:]


def build(header, commands, rest):
    return header + b"".join(c.encode() for c in commands) + rest


def interesting(t, rng):
    """A value that tests limits, as bytes of the argument type."""
    if t in (INTEGER, TIMESTAMP):
        v = rng.choice([0, 1, -1, 2, 7, 8, 16, 255, 256, 1000, 65535, 0x7FFFFFFF, -0x80000000, rng.randrange(-5000, 5000)])
        return struct.pack("<i", v)
    if t == REAL:
        return struct.pack("<f", rng.choice([0.0, -1.0, 1e30, -1e30, float("inf"), float("-inf"), float("nan"), 1e-30]))
    if t == BOOLEAN:
        return bytes([rng.choice([0, 1, 2, 255])])
    if t in (OBJECTID, DRAWABLEID, TEAMID):
        return struct.pack("<I", rng.choice([0, 1, 2, 0xFFFFFFFF, 0x7FFFFFFF, rng.randrange(1, 4000), rng.randrange(1, 100)]))
    if t == LOCATION:
        c = [0.0, -1.0, 1e9, -1e9, float("nan"), float("inf"), rng.uniform(-100, 5000)]
        return struct.pack("<fff", rng.choice(c), rng.choice(c), rng.choice(c))
    if t == PIXEL:
        c = [0, -1, 100000, -100000, 0x7FFFFFFF, -0x80000000]
        return struct.pack("<ii", rng.choice(c), rng.choice(c))
    if t == PIXELREGION:
        c = [0, -1, 100000, -100000, 0x7FFFFFFF, -0x80000000]
        return struct.pack("<iiii", *(rng.choice(c) for _ in range(4)))
    if t == WIDECHAR:
        return struct.pack("<H", rng.choice([0, 0xFFFF, 0xD800, 0x41]))
    raise ValueError(t)


def regroup(args):
    groups = []
    for t, _ in args:
        if groups and groups[-1][0] == t and groups[-1][1] < 255:
            groups[-1] = (t, groups[-1][1] + 1)
        else:
            groups.append((t, 1))
    return groups


def mutate_command(c, rng):
    """Alters a command; returns the description."""
    kind = rng.random()
    if c.args and kind < 0.6:
        i = rng.randrange(len(c.args))
        t = c.args[i][0]
        c.args[i] = (t, interesting(t, rng))
        return f"Argument {i} ({ARG_NAME[t]}) = {c.args[i][1].hex()}"
    if kind < 0.7:
        old = c.player
        c.player = rng.choice([-1, 0, 1, 2, 7, 8, 15, 16, 0x7FFFFFFF])
        return f"Spieler {old} -> {c.player}"
    if kind < 0.8 and c.args:
        n = rng.randrange(len(c.args))
        c.args = c.args[:n]
        c.groups = regroup(c.args)
        return f"arguments shortened to {n}"
    if kind < 0.9:
        t = rng.choice(list(ARG_SIZE))
        c.args.append((t, interesting(t, rng)))
        c.groups = regroup(c.args)
        return f"Argument angehaengt ({ARG_NAME[t]})"
    # argument of another type at the same place (handlers read arguments by position)
    if c.args:
        i = rng.randrange(len(c.args))
        t = rng.choice(list(ARG_SIZE))
        c.args[i] = (t, interesting(t, rng))
        c.groups = regroup(c.args)
        return f"Argument {i} als {ARG_NAME[t]}"
    return "unveraendert"


def plausible(t, rng):
    """A value in the usual range: small numbers, object numbers of a running game, places on the map."""
    if t in (INTEGER, TIMESTAMP):
        return struct.pack("<i", rng.randrange(0, 64))
    if t == REAL:
        return struct.pack("<f", rng.uniform(0, 1000))
    if t == BOOLEAN:
        return bytes([rng.randrange(2)])
    if t in (OBJECTID, DRAWABLEID, TEAMID):
        return struct.pack("<I", rng.randrange(1, 3000))
    if t == LOCATION:
        return struct.pack("<fff", rng.uniform(0, 3000), rng.uniform(0, 3000), rng.uniform(0, 50))
    if t == PIXEL:
        return struct.pack("<ii", rng.randrange(0, 800), rng.randrange(0, 600))
    if t == PIXELREGION:
        return struct.pack("<iiii", 0, 0, rng.randrange(0, 800), rng.randrange(0, 600))
    return struct.pack("<H", rng.randrange(0x20, 0x7F))


def synthetic(frame, type_, player, rng):
    """A command with a random argument list; the handlers read the arguments by position."""
    args = []
    for _ in range(rng.choice([0, 1, 1, 2, 2, 3, 4, 6])):
        t = rng.choice([INTEGER, INTEGER, OBJECTID, OBJECTID, LOCATION, BOOLEAN, REAL, TEAMID, PIXEL,
                        PIXELREGION, TIMESTAMP, DRAWABLEID, WIDECHAR])
        args.append((t, interesting(t, rng) if rng.random() < 0.3 else plausible(t, rng)))
    return Command(frame, type_, player, regroup(args), args)


def inject(cmds, messages, rng, from_frame):
    """Inserts before an existing command usually a selection and then a command of an AI player."""
    i = rng.choice([k for k, c in enumerate(cmds) if c.frame >= from_frame])
    frame = cmds[i].frame
    player = rng.choice([1, 2, 3, 4, 5, 2, 3]) if rng.random() < 0.9 else rng.choice([-1, 0, 15, 16, 100])
    type_ = rng.choice(list(messages))
    new = []
    if rng.random() < 0.7:
        ids = [(OBJECTID, plausible(OBJECTID, rng)) for _ in range(rng.randrange(1, 12))]
        select = [(BOOLEAN, bytes([1]))] + ids
        select_type = next(v for v, n in messages.items() if n == "MSG_CREATE_SELECTED_GROUP")
        new.append(Command(frame, select_type, player, regroup(select), select))
    new.append(synthetic(frame, type_, player, rng))
    cmds[i:i] = new
    return f"frame {frame}, player {player}: {messages[type_]} with {len(new[-1].args)} arguments" + \
        (" (after selection)" if len(new) == 2 else "")


def cmd_selftest(a):
    bad = 0
    for p in a.reps:
        data = open(p, "rb").read()
        header, commands, rest = parse(data)
        same = build(header, commands, rest) == data
        print(f"{'OK  ' if same and not rest else 'FAIL'} {p}: {len(commands)} commands, head {len(header)} bytes, "
              f"rest {len(rest)} bytes")
        bad += not same or bool(rest)
    return 1 if bad else 0


def cmd_dump(a):
    header, commands, rest = parse(open(a.rep, "rb").read())
    for c in commands:
        args = " ".join(f"{ARG_NAME[t]}:{raw.hex()}" for t, raw in c.args)
        print(f"{c.frame:6d} typ {c.type:5d} spieler {c.player:2d}  {args}")
    print(f"{len(commands)} commands, rest {len(rest)} bytes")
    return 0


def cmd_types(a):
    for v, n in sorted(network_messages().items()):
        print(v, n)
    return 0


def cmd_mutate(a):
    rng = random.Random(a.seed)
    data = open(a.rep, "rb").read()
    header, commands, rest = parse(data)
    # CRC commands (type MSG_LOGIC_CRC) count too; what comes after --from-frame is altered
    candidates = [i for i, c in enumerate(commands) if c.frame >= a.from_frame]
    if not candidates:
        print("no commands from this frame")
        return 1
    messages = {v: n for v, n in network_messages().items()
                if n not in ("MSG_SET_REPLAY_CAMERA", "MSG_LOGIC_CRC")}
    os.makedirs(a.out, exist_ok=True)
    base = os.path.splitext(os.path.basename(a.rep))[0]
    with open(os.path.join(a.out, "manifest.txt"), "w", encoding="utf-8") as manifest:
        for n in range(a.count):
            cmds = [Command(c.frame, c.type, c.player, list(c.groups), list(c.args)) for c in commands]
            notes = []
            # first alter the existing commands (the indices still apply), then insert
            for _ in range(rng.randint(0, 2)):
                i = rng.choice(candidates)
                notes.append(f"command {i} (frame {cmds[i].frame}, type {cmds[i].type}): {mutate_command(cmds[i], rng)}")
            for _ in range(rng.randint(1, 8)):
                notes.append(inject(cmds, messages, rng, a.from_frame))
            name = f"{base}-m{n:04d}.rep"
            with open(os.path.join(a.out, name), "wb") as f:
                f.write(build(header, cmds, rest))
            manifest.write(f"{name}\t" + "; ".join(notes) + "\n")
    print(f"{a.count} variants in {a.out} (manifest.txt)")
    return 0


def cmd_play(a):
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "determinism"))
    import runner  # run_game: window, time limit
    notes = {}
    manifest = os.path.join(a.dir, "manifest.txt")
    if os.path.isfile(manifest):
        for line in open(manifest, encoding="utf-8"):
            name, _, text = line.rstrip("\n").partition("\t")
            notes[name] = text
    reps = sorted(n for n in os.listdir(a.dir) if n.lower().endswith(".rep"))
    lock = threading.Lock()
    started = time.time()
    # Exit code 2 is a replay desync: expected, the commands changed the game. Every other non-zero code is a
    # crash or an abort. The runner's crash-folder check cannot tell parallel games apart (a crash would mark
    # every game running at that moment), so with --parallel only the exit code counts.
    expected = (0, 2)

    def one(name, report):
        rep = os.path.abspath(os.path.join(a.dir, name))
        code, secs, crashes = runner.run_game(a.exe, ["-runner", "-replay", rep, "-multiInstance"], a.timeout, a.extra)
        if code is None:
            result = f"HANG (time limit {a.timeout} s)"
        elif code not in expected:
            result = f"CRASH (exit code {code})" + (" " + ", ".join(crashes) if a.parallel <= 1 and crashes else "")
        elif a.parallel <= 1 and crashes:
            result = "CRASH " + ", ".join(crashes)
        else:
            result = "OK" if code == 0 else "deviation (expected)"
        line = f"{name}\t{result}\t{secs:.0f} s\t{notes.get(name, '')}"
        with lock:
            print(line, flush=True)
            report.write(line + "\n")
            report.flush()
        return result.startswith(("CRASH", "HANG"))

    # --parallel N: N games at once, the report lines come in finishing order
    with open(os.path.join(a.dir, "bericht.txt"), "w", encoding="utf-8") as report:
        with concurrent.futures.ThreadPoolExecutor(max(1, a.parallel)) as pool:
            failed = sum(pool.map(lambda n: one(n, report), reps))

    # Assertions of the Debug build (with -ignoreAsserts the game goes on): one log per game, m<pid>_DebugLogFileD.txt,
    # matched to the variant by the replay path in its command line.
    asserts = {}
    game_dir = os.path.dirname(os.path.abspath(a.exe))
    for log in os.listdir(game_dir):
        if not (log.startswith("m") and log.endswith("_DebugLogFileD.txt")):
            continue
        path = os.path.join(game_dir, log)
        if os.path.getmtime(path) < started:
            continue
        with open(path, encoding="latin-1") as f:
            text = f.read()
        m = re.search(r"-replay\s+\S*[\\/]" + re.escape(os.path.basename(os.path.normpath(a.dir))) + r"[\\/]([^\s\\/]+\.rep)", text) or \
            re.search(r"-replay\s+(\S+)", text)
        if not m:
            continue
        variant = os.path.basename(m.group(1))
        lines = [l.strip() for l in text.splitlines() if "ASSERTION FAILURE" in l]
        if lines:
            asserts[variant] = lines
    with open(os.path.join(a.dir, "assertions.txt"), "w", encoding="utf-8") as f:
        for variant, lines in sorted(asserts.items()):
            for l in lines:
                f.write(f"{variant}\t{l}\n")
    kinds = {}
    for lines in asserts.values():
        for l in lines:
            kinds[l] = kinds.get(l, 0) + 1
    for text, n in sorted(kinds.items(), key=lambda kv: -kv[1])[:15]:
        print(f"{n:5d} x {text[:200]}")
    print(f"{len(reps)} variants, {failed} with crash or hang, {len(asserts)} with assertion (bericht.txt, assertions.txt)")
    return 1 if failed else 0


def crc_offset(data):
    """Position of version number, exe CRC and ini CRC in the head."""
    if data[:6] != b"GENREP":
        raise ValueError("no replay (GENREP missing)")
    pos = 6 + 8 + 8 + 4 + 1 + 1 + MAX_SLOTS
    pos = skip_cstring(data, pos, 2)
    pos += 16
    pos = skip_cstring(data, pos, 2)
    pos = skip_cstring(data, pos, 2)
    return pos


def cmd_fremdversion(a):
    data = bytearray(open(a.rep, "rb").read())
    pos = crc_offset(data) + 8
    old = struct.unpack_from("<I", data, pos)[0]
    struct.pack_into("<I", data, pos, old ^ 0x1)
    open(a.ziel, "wb").write(data)
    print(f"{a.ziel}: ini-CRC {old:08X} -> {old ^ 0x1:08X}")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("selftest")
    s.add_argument("reps", nargs="+")
    d = sub.add_parser("dump")
    d.add_argument("rep")
    sub.add_parser("types")
    m = sub.add_parser("mutate")
    m.add_argument("rep")
    m.add_argument("out")
    m.add_argument("--count", type=int, default=200)
    m.add_argument("--seed", type=int, default=1)
    m.add_argument("--from-frame", type=int, default=0)
    f = sub.add_parser("fremdversion")
    f.add_argument("rep")
    f.add_argument("ziel")
    p = sub.add_parser("play")
    p.add_argument("--exe", required=True)
    p.add_argument("dir")
    p.add_argument("--timeout", type=int, default=600)
    p.add_argument("--parallel", type=int, default=1, help="games at once")
    p.add_argument("--extra", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    return {"selftest": cmd_selftest, "dump": cmd_dump, "types": cmd_types, "mutate": cmd_mutate,
            "fremdversion": cmd_fremdversion, "play": cmd_play}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
