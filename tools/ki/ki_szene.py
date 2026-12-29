#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Exercise scenes: small fixed scenes with one measured number each (seconds instead of whole games).

A scene is a skirmish on a fixed map with a fixed seed. The units come from a scene file (-sceneFile) that this tool
writes from the table below; the game stops after a fixed number of logic frames (-maxFrames) or when one side has
lost (AIVICTORY). The number of the scene is taken from the runner log lines (AISTAT, AIPOWER, AIBUILD, AIORDER,
AIMARCH, AIATTACK).

A scene file can also hand the placed units of a slot to the command layer as a running attack (squad lines), so that its fight
control (-aiOff micro) acts on them.

Every scene is played mirrored: once the new AI on slot 1 and the classic AI on slot 2, once the other way round
("N1,K2" and "K1,N2"; slot 0 is the observer). The number is the mean of both games, so a start position or side
cannot decide. `--ki` sets other assignments (one game each); `--aus teil1,teil2` passes -aiOff for the part of the
new AI that a scene measures, to compare with and without.

Commands:
    list                        list the scenes with what they measure
    run    <scene> ...          play a scene (mirrored or with --ki), print lines and the number
    all    ...                  every scene with a number, one line each (picture and load scenes only run with `run`)

Under Linux the game runs under Wine with the generated test data (the default; --daten names a folder that is
generated on first use). With --exe an executable is started directly (Windows with a copy of the EA data): then the
scene needs a map of that game (--karte NAME, with --start1 X,Y --start2 X,Y, the start positions of slots 1 and 2 on
that map; read from the waypoints Player_1_Start and Player_2_Start of the map when left out) and the units of that game
(--einheiten ea writes alias lines with the units of the three base factions). --fraktion names the player template that
both sides play in every scene (-skirmishSide; with --einheiten ea the default is FactionAmerica), so that the sides are
the same in every game instead of drawn from the seed.
The scenes are laid out for the 1000 x 1000 field of TestSzene; on another map the field is moved, turned and scaled so
that the two starts keep their place (the distance between them is 600 on TestSzene).

Examples:
  python3 tools/ki/ki_szene.py list
  python3 tools/ki/ki_szene.py run gefecht_frei --out /tmp/szenen
  python3 tools/ki/ki_szene.py run gefecht_frei --aus micro --out /tmp/szenen
  python3 tools/ki/ki_szene.py all --out /tmp/szenen
"""
import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
WINE = os.path.join(ROOT, "tools", "wine")
SCENES_DIR = os.path.join(WINE, "szenen")
GENERATE = os.path.join(WINE, "testdaten", "generate.py")
RUN_GAME = os.path.join(WINE, "run_game.sh")

MAP = "TestSzene"        # open field, starts at x = 200 and x = 800 (y = 500)
SEED = 1
FRAMES_PER_SECOND = 30
SHOT_EVERY = 300         # picture scenes: a screenshot every 300 logic frames (shot_000300.bmp, ...)


class Layout:
    """Maps the TestSzene field (starts at x = 800 for slot 1 and x = 200 for slot 2, y = 500) onto another map."""

    def __init__(self, start1=(800.0, 500.0), start2=(200.0, 500.0)):
        dx, dy = start1[0] - start2[0], start1[1] - start2[1]
        dist = math.hypot(dx, dy)
        if dist < 1.0:
            raise ValueError("the two start positions are the same")
        self.ux, self.uy = dx / dist, dy / dist
        self.scale = dist / 600.0
        self.cx, self.cy = (start1[0] + start2[0]) / 2.0, (start1[1] + start2[1]) / 2.0
        self.angle = math.degrees(math.atan2(self.uy, self.ux))

    def apply(self, x, y):
        a, b = (x - 500.0) * self.scale, (y - 500.0) * self.scale
        return self.cx + a * self.ux - b * self.uy, self.cy + a * self.uy + b * self.ux


LAYOUT = Layout()


def starts_from_map(name):
    """Start positions of slots 1 and 2 from the waypoints Player_1_Start and Player_2_Start of a map of the game data."""
    sys.path.insert(0, os.path.join(ROOT, "tools", "render"))
    from map_wegpunkte import karte_lesen, unterchunks
    from map_props import parse_chunks, read_dict
    import struct
    _, data = karte_lesen(name)
    names, top = parse_chunks(data)
    found = {}
    for nm, _, body in unterchunks(top["ObjectsList"][1], names):
        if nm != "Object":
            continue
        x, y = struct.unpack("<ff", body[:8])
        p = 16 + 4
        length, = struct.unpack("<H", body[p:p + 2])
        p += 2 + length
        waypoint = read_dict(body[p:], names).get("waypointName")
        if waypoint in ("Player_1_Start", "Player_2_Start"):
            found[waypoint] = (x, y)
    if len(found) != 2:
        raise ValueError("map %s has no waypoints Player_1_Start and Player_2_Start" % name)
    return found["Player_1_Start"], found["Player_2_Start"]

# Units of the three base factions of the EA games for "--einheiten ea". The game takes "@Name" as <Side><Name>; the
# scene file maps it per side instead (alias lines), and every side of a faction (generals included) uses the units
# of its base faction.
EA_FACTIONS = {
    "America": dict(Rifleman="AmericaInfantryRanger", Tank="AmericaTankCrusader", Tower="AmericaPatriotBattery",
                    PowerPlant="AmericaPowerPlant", Barracks="AmericaBarracks"),
    "China": dict(Rifleman="ChinaInfantryRedguard", Tank="ChinaTankBattleMaster", Tower="ChinaGattlingCannon",
                  PowerPlant="ChinaPowerPlant", Barracks="ChinaBarracks"),
    "GLA": dict(Rifleman="GLAInfantryRebel", Tank="GLATankScorpion", Tower="GLAStingerSite",
                PowerPlant="GLAPowerPlant", Barracks="GLABarracks"),
}
EA_SIDES = {"America": "America", "AmericaAirForceGeneral": "America", "AmericaLaserGeneral": "America",
            "AmericaSuperWeaponGeneral": "America", "China": "China", "ChinaTankGeneral": "China",
            "ChinaInfantryGeneral": "China", "ChinaNukeGeneral": "China", "GLA": "GLA", "GLAToxinGeneral": "GLA",
            "GLAStealthGeneral": "GLA", "GLADemolitionGeneral": "GLA"}


def alias_lines():
    out = []
    for side, faction in EA_SIDES.items():
        for name, template in sorted(EA_FACTIONS[faction].items()):
            out.append("alias %s %s %s" % (name, side, template))
    return out


# ------------------------------------------------------------------------------------------------
# Scene tables. Positions are world coordinates on TestSzene (1000 x 1000 playable units); slot 1 stands on the left,
# slot 2 on the right. A unit is (template, count); "@Name" is the unit of the player's own side.
def line(slot, unit, x, y, degrees=0):
    x, y = LAYOUT.apply(x, y)
    return "unit %d %s %.1f %.1f %.0f" % (slot, unit, x, y, (degrees + LAYOUT.angle) % 360.0)


def block(slot, units, cx, cy, face_east, spacing=14.0):
    """Units of a list [(template, count), ...] in rows around (cx, cy), facing east (0 degrees) or west."""
    flat = [t for t, n in units for _ in range(n)]
    cols = max(1, int(math.ceil(math.sqrt(len(flat)))))
    out = []
    for i, t in enumerate(flat):
        r, c = divmod(i, cols)
        out.append(line(slot, t, cx + (c - (cols - 1) / 2.0) * spacing, cy + (r - (len(flat) // cols) / 2.0) * spacing,
                        0 if face_east else 180))
    return out


# With the fixed seed the start positions are assigned by slot: slot 1 plays from the right (x = 800), slot 2 from the left
# (x = 200). pos() measures a distance from the own start towards the enemy.
HOME = {1: 800.0, 2: 200.0}


def toward(slot):
    return -1.0 if slot == 1 else 1.0


def pos(slot, d):
    return HOME[slot] + toward(slot) * d


def east(slot):
    return toward(slot) > 0


def scene_gefecht_frei(slots):
    mix = [("@Rifleman", 6), ("@Tank", 4)]
    out = []
    for s in (1, 2):
        out.append("clear %d" % s)
        out += block(s, mix, pos(s, 180), 500, east(s))
    return out


def scene_gefecht_reichweite(slots):
    """Slot 1 has the tanks (range 140), slot 2 the riflemen (range 100), 260 units apart at the start."""
    out = ["clear 1", "clear 2"]
    out += block(1, [("@Tank", 5)], pos(1, 200), 500, east(1))
    out += block(2, [("@Rifleman", 10)], pos(2, 140), 500, east(2))
    return out


def scene_ueberfall_basis(slots):
    """The new AI keeps its base; the other side has no base units and sends a group from the north and one from the south."""
    d, a = slots["neu"], slots["alt"]
    out = ["clear %d" % a]
    out += block(a, [("@Rifleman", 4), ("@Tank", 2)], pos(d, 100), 150, east(a))
    out += block(a, [("@Rifleman", 4), ("@Tank", 2)], pos(d, 100), 850, east(a))
    return out


def scene_strom(slots):
    """Both bases keep what the build list places; the power plant of the new AI is taken away at the start."""
    return ["clear %d @PowerPlant" % slots["neu"]]


def scene_mix(slots):
    """The enemy has a fixed army of tanks only, far from the new AI; it builds with money and shows what it chooses."""
    a = slots["alt"]
    return ["clear %d" % a] + block(a, [("@Tank", 8)], HOME[a], 940, east(a))


def scene_stellung(slots):
    """The group of the new AI against an enemy position with towers and riflemen (needs the data with --gegnerarten)."""
    att, dfn = slots["neu"], slots["alt"]
    out = ["clear %d" % att, "clear %d" % dfn]
    out += block(att, [("@Rifleman", 6), ("@Tank", 4)], pos(att, 100), 500, east(att))
    out += block(dfn, [("@Tower", 4)], pos(dfn, 220), 500, east(dfn), spacing=45.0)
    out += block(dfn, [("@Rifleman", 8)], pos(dfn, 180), 500, east(dfn))
    return out


def scene_strom_gross(slots):
    """Both sides keep their base; the superweapon building uses more than a power plant gives."""
    return []


def scene_marsch(slots):
    """The mixed group of the new AI starts at its base; towers and riflemen wait at the other end of the long field."""
    att, dfn = slots["neu"], slots["alt"]
    near = 1.0 / LAYOUT.scale       # distances inside a group stay the same on a longer field
    out = ["clear %d" % att, "clear %d" % dfn]
    out += block(att, [("@Rifleman", 8), ("@Tank", 6)], pos(att, 20), 500, east(att), spacing=14.0 * near)
    out += block(dfn, [("@Tower", 2)], pos(dfn, 120 * near), 500, east(dfn), spacing=90.0 * near)
    out += block(dfn, [("@Rifleman", 8)], pos(dfn, 80 * near), 500, east(dfn), spacing=14.0 * near)
    return out


def scene_marsch_stark(slots):
    """Like marsch against a defence about as strong as the group: what arrives piecemeal is lost."""
    att, dfn = slots["neu"], slots["alt"]
    near = 1.0 / LAYOUT.scale
    out = ["clear %d" % att, "clear %d" % dfn]
    out += block(att, [("@Rifleman", 12), ("@Tank", 8)], pos(att, 20), 500, east(att), spacing=14.0 * near)
    out += block(dfn, [("@Tower", 4)], pos(dfn, 120 * near), 500, east(dfn), spacing=90.0 * near)
    out += block(dfn, [("@Rifleman", 10), ("@Tank", 3)], pos(dfn, 60 * near), 500, east(dfn), spacing=14.0 * near)
    return out


def scene_geparkt(slots):
    """Attack force without anti-air units on a weakly held base with jets standing on the ground."""
    att, dfn = slots["neu"], slots["alt"]
    near = 1.0 / LAYOUT.scale
    out = ["clear %d" % att, "clear %d" % dfn]
    out += block(att, [("@Rifleman", 12), ("@Tank", 8)], pos(att, 20), 500, east(att), spacing=14.0 * near)
    out += [line(dfn, "@Airfield", pos(dfn, 60 * near), 440)]      # the jets park there
    out += block(dfn, [("@Jet", 4)], pos(dfn, 60 * near), 500, east(dfn), spacing=40.0 * near)
    out += block(dfn, [("@Tower", 1)], pos(dfn, 120 * near), 500, east(dfn), spacing=90.0 * near)
    out += block(dfn, [("@Rifleman", 4)], pos(dfn, 100 * near), 540, east(dfn), spacing=14.0 * near)
    return out


def scene_besetzung(slots):
    """Picture scene: two identical buildings, the second one is taken over by the soldiers."""
    return ["clear 1", "clear 2", line(1, "@Barracks", 700, 450), line(1, "@Barracks", 700, 550)] \
        + block(2, [("@Rifleman", 4)], 520, 450, False)


def scene_partikel(slots):
    """Picture scene: a battle of 60 against 60 units, many shots and impacts at the same time."""
    out = []
    for s in (1, 2):
        out.append("clear %d" % s)
        out += block(s, [("@Rifleman", 40), ("@Tank", 20)], pos(s, 300), 500, east(s), spacing=11.0)
    return out


def crowd(slot, n, x):
    """A block of n units around x, a third of them tanks, close enough to touch."""
    out = []
    cols = int(math.ceil(math.sqrt(n)))
    for i in range(n):
        r, c = divmod(i, cols)
        out.append(line(slot, "@Rifleman" if i % 3 else "@Tank", x + (c - (cols - 1) / 2.0) * 11.0,
                        500 + (r - (n // cols) / 2.0) * 11.0, 0 if east(slot) else 180))
    return out


def crowd_battle(n):
    """Two armies of n / 2 units each that hunt each other."""
    return lambda slots: ["clear 1", "clear 2"] + crowd(1, n // 2, 720) + crowd(2, n // 2, 280)


def crowd_march(n):
    """One army of n units against a base without units: a crowd without losses."""
    return lambda slots: ["clear 1", "clear 2"] + crowd(1, n, 700)


def group_move(slot, n, start, goal, tanks=3):
    """n units of slot in a block around start, sent to goal as one group (every tanks-th one is a tank)."""
    cols = int(math.ceil(math.sqrt(n)))
    angle = math.degrees(math.atan2(goal[1] - start[1], goal[0] - start[0]))
    out = [line(slot, "@Rifleman" if i % tanks else "@Tank", start[0] + (i % cols - (cols - 1) / 2.0) * 12.0,
                start[1] + (i // cols - (n // cols) / 2.0) * 12.0, angle) for i in range(n)]
    return out + ["move %d %.1f %.1f" % ((slot,) + LAYOUT.apply(*goal))]


def traffic(*moves):
    """Groups of slot 1 with an order each, nobody else on the field."""
    return lambda slots: ["clear 1", "clear 2"] + [row for m in moves for row in group_move(1, *m)]


def traffic_scenes():
    """Traffic without a fight: how long groups need for an order and how much of it they stand."""
    # in the middle between the bases, which are 1800 units apart
    north, south, west, east_ = (1200, 1550), (1200, 850), (850, 1200), (1550, 1200)
    gap = dict(daten=["--walls"], karte="TestPass")
    out = {
        "traffic_open": dict(text="traffic: 200 units in the open", build=traffic((200, north, south))),
        "traffic_counter": dict(text="traffic: two groups of 100 change places", build=traffic((100, north, south), (100, south, north))),
        "traffic_cross": dict(text="traffic: two groups of 100 cross", build=traffic((100, north, south), (100, west, east_))),
        "traffic_tanks": dict(text="traffic: two groups of 40 tanks change places",
                              build=traffic((40, north, south, 1), (40, south, north, 1))),
        "traffic_gap": dict(text="traffic: 200 units through a gap of 60 units", build=traffic((200, east_, west)), **gap),
        "traffic_gap_counter": dict(text="traffic: two groups of 60 through the same gap in opposite directions",
                                    build=traffic((60, east_, west), (60, west, east_)), **gap),
    }
    for d in out.values():
        d.setdefault("karte", "TestLang")
        d.update(frames=2400, hunt=set(), measure="traffic", load=True, unit="tick at which the last tenth comes to rest (lower is better)")
    return out


def crowd_scenes():
    """Load scenes: cost of the logic with many units (classic AI on both sides, one game each)."""
    out = {}
    for n in (250, 500, 1000):
        out["crowd_battle_%d" % n] = dict(text="load: %d units, two armies in the open" % n, build=crowd_battle(n))
        out["crowd_march_%d" % n] = dict(text="load: %d units march at once" % n, build=crowd_march(n))
    out["crowd_gap_250"] = dict(text="load: 250 units through a gap of 60 units", build=crowd_march(250),
                                daten=["--walls"], karte="TestGap")
    out["crowd_wall_250"] = dict(text="load: 250 units, the enemy behind a closed wall", build=crowd_march(250),
                                 daten=["--walls"], karte="TestWall")
    for d in out.values():
        d.update(frames=900, hunt={"K", "N"}, measure="load", load=True, unit="ms per logic tick (lower is better)")
    return out


SCENES = {
    "gefecht_frei": dict(
        text="10 against 10 mixed units in the open; fight management of the command layer",
        frames=2400, build=scene_gefecht_frei, hunt={"K"}, squad={"N"}, measure="rest",
        unit="per mille of the start value (rest value of the new AI minus the classic AI)"),
    "strom": dict(
        text="base with money and without a power plant; time without enough power",
        frames=5400, build=scene_strom, hunt=set(), measure="strom", money=3000,
        unit="seconds underpowered of the new AI (lower is better)"),
    "ueberfall_basis": dict(
        text="two directions of attack against the own base",
        frames=3600, build=scene_ueberfall_basis, hunt={"K"}, measure="verluste", asymmetric=True,
        unit="own buildings and units lost of the defender (lower is better)"),
    "gefecht_reichweite": dict(
        text="long-range tanks against riflemen; keeping the distance",
        frames=2400, build=scene_gefecht_reichweite, hunt={"K"}, squad={"N"}, measure="schaden", asymmetric=True,
        unit="value destroyed per range unit and second (slot 1 has the tanks)"),
    "mix": dict(
        text="enemy with tanks only; the AI builds with money",
        frames=9000, build=scene_mix, hunt=set(), measure="mix", money=4000, asymmetric=True,
        unit="share of tanks in the units built (per mille), else mean value per unit"),
    "stellung": dict(
        text="group against a defended position with towers",
        frames=3600, build=scene_stellung, hunt=set(), squad={"N"}, measure="stellung", asymmetric=True,
        daten=["--gegnerarten"],
        unit="own losses until the first tower falls (units) and value left at the end (per mille)"),
    "strom_gross": dict(
        text="a building that uses more energy than a power plant gives; the plants have to come first",
        frames=5400, build=scene_strom_gross, hunt=set(), measure="grossbau", money=20000, asymmetric=True,
        daten=["--superwaffe", "--grossverbraucher"],
        unit="second in which the new AI starts it, the length of the scene if never (lower is better)"),
    "marsch": dict(
        text="group of different speeds on a long way to the enemy",
        frames=3600, build=scene_marsch, hunt=set(), squad={"N"}, measure="marsch", asymmetric=True,
        daten=["--gegnerarten"], karte="TestLang", starts=((2100.0, 1200.0), (300.0, 1200.0)),
        unit="share of the value close to the foremost unit at the first contact (percent, higher is better)"),
    "marsch_stark": dict(
        text="long way against a defence about as strong as the group",
        frames=3600, build=scene_marsch_stark, hunt=set(), squad={"N"}, measure="rest", asymmetric=True,
        daten=["--gegnerarten"], karte="TestLang", starts=((2100.0, 1200.0), (300.0, 1200.0)),
        unit="value left at the end minus that of the defenders (per mille of the start value, higher is better)"),
    **crowd_scenes(),
    **traffic_scenes(),
    "geparkt": dict(
        text="group without anti-air against a weakly held base with parked jets",
        frames=3600, build=scene_geparkt, hunt=set(), squad={"N"}, measure="abbruch", asymmetric=True,
        daten=["--flugfeld"], karte="TestLang", starts=((2100.0, 1200.0), (300.0, 1200.0)),
        unit="attacks broken off because of the forecast (lower is better)"),
    "besetzung": dict(
        text="picture scene: building takeover (two equal buildings, one is taken)",
        frames=900, build=scene_besetzung, hunt={"K", "N"}, measure=None, bild=True),
    "partikel": dict(
        text="picture scene: battle with very many particles and beams",
        frames=900, build=scene_partikel, hunt={"K", "N"}, measure=None, bild=True),
}


# ------------------------------------------------------------------------------------------------
# Log
AISTAT = re.compile(r"^AISTAT (\d+) player (\d+) place (\d+) side (\S+) kind (-?\d+) team (-?\d+) defeated (\d+) .* "
                    r"units (\d+) army_value (\d+) idle (\d+) workers (\d+) buildings (\d+) built_u (\d+) built_b (\d+) "
                    r"lost_u (\d+) lost_b (\d+) destroyed_u (\d+) destroyed_b (\d+)")
AIPOWER = re.compile(r"^AIPOWER (\d+) player (\d+) production (-?\d+) consumption (-?\d+) underpowered_s (\d+)")
AIBUILD = re.compile(r"^AIBUILD (\d+) player (\d+) unit (\S+) cost (\d+)")
AIORDER = re.compile(r"^AIORDER (\d+) player (\d+) kind building template (\S+)")
AIMARCH = re.compile(r"^AIMARCH (\d+) player (\d+) contact units (\d+) value (\d+) near_front (\d+)")
LOAD_LINES = ("BENCH ", "LOGICPHASES ", "COLLISIONS ", "PATHFINDING ", "PATHFINDING_KINDS ", "TRAFFIC ", "TRAFFIC_STANDING ", "TRAFFIC_ORDER ")
TRAFFIC_P90 = re.compile(r"^TRAFFIC_ORDER .* p90 (\d+) ")
BENCH_MEAN = re.compile(r"^BENCH ticks \d+ mean ([\d.]+)")
AIVICTORY = re.compile(r"^AIVICTORY (\d+) ")
AIBREAKOFF = re.compile(r"^AIATTACK (\d+) player (\d+) end forecast ")
AIDEFEAT = re.compile(r"^AIDEFEAT (\d+) player (\d+) side (\S+) reason (\S+)")


def read_log(path):
    res = {"stats": {}, "first": {}, "power": {}, "built": {}, "victory": None, "frame": 0}
    if not os.path.isfile(path):
        res["error"] = "no log"
        return res
    with open(path, "r", encoding="latin-1", errors="replace") as f:
        for raw in f:
            raw = raw.strip()
            if raw.startswith(LOAD_LINES):
                res.setdefault("load", []).append(raw)
            m = AISTAT.match(raw)
            if m:
                frame, player, place = int(m.group(1)), int(m.group(2)), int(m.group(3))
                keys = ("frame", "player", "place", "side", "kind", "team", "defeated", "units", "army_value", "idle",
                        "workers", "buildings", "built_u", "built_b", "lost_u", "lost_b", "destroyed_u", "destroyed_b")
                row = dict(zip(keys, [int(g) if g.lstrip("-").isdigit() else g for g in m.groups()]))
                res["stats"][place] = row
                if row["units"] > 0 and frame > 0:
                    acc = res.setdefault("per_unit", {}).setdefault(place, [0, 0])
                    acc[0] += row["army_value"]
                    acc[1] += row["units"]
                res["first"].setdefault(place, row)
                res["frame"] = max(res["frame"], frame)
                continue
            m = AIPOWER.match(raw)
            if m:
                res["power"][int(m.group(2))] = max(res["power"].get(int(m.group(2)), 0), int(m.group(5)))
                continue
            m = AIBUILD.match(raw)
            if m:
                res["built"].setdefault(int(m.group(2)), []).append(m.group(3))
                continue
            m = AIORDER.match(raw)
            if m:
                res.setdefault("buildings", {}).setdefault((int(m.group(2)), m.group(3)), int(m.group(1)))
                continue
            m = AIMARCH.match(raw)
            if m:
                res.setdefault("march", {}).setdefault(int(m.group(2)), int(m.group(5)))
                continue
            m = AIBREAKOFF.match(raw)
            if m:
                breaks = res.setdefault("breaks", {})
                breaks[int(m.group(2))] = breaks.get(int(m.group(2)), 0) + 1
                continue
            m = AIVICTORY.match(raw)
            if m:
                res["victory"] = int(m.group(1))
                continue
            m = AIDEFEAT.match(raw)
            if m:
                res.setdefault("defeats", []).append("%s@%s(player %s)" % (m.group(4), m.group(1), m.group(2)))
    return res


def number(scene, res, ki):
    """The number of a scene from the log of one game; ki is the assignment of the game (list of letters per slot)."""
    kind = SCENES[scene]["measure"]
    if kind == "traffic":
        return next((int(m.group(1)) for m in map(TRAFFIC_P90.match, res.get("load", [])) if m), None)
    if kind == "load":
        return next((float(m.group(1)) for m in map(BENCH_MEAN.match, res.get("load", [])) if m), None)
    stats, first = res["stats"], res["first"]
    if kind is None or not stats:
        return None
    neu = [i + 1 for i, k in enumerate(ki) if k[0] in "NEMnem"]
    alt = [i + 1 for i, k in enumerate(ki) if k[0] in "Kk"]
    a = neu[0] if neu else 1                 # the new AI, or slot 1 if there is none
    b = alt[0] if alt else (2 if a == 1 else 1)
    sa, sb = stats.get(a), stats.get(b)
    if sa is None or sb is None:
        return None
    if kind == "rest":
        start = max(1, first[a]["army_value"] if a in first else 1)
        return round(1000.0 * (sa["army_value"] - sb["army_value"]) / start, 1)
    if kind == "strom":
        return res["power"].get(sa["player"], 0)
    if kind == "verluste":
        return sa["lost_b"] + sa["lost_u"]
    if kind == "schaden":
        # value of the near-combat side destroyed per unit of the range side and second (range side = slot 1)
        seconds = max(1.0, res["frame"] / float(FRAMES_PER_SECOND))
        near = stats.get(2)
        if near is None or 1 not in first or 2 not in first:
            return None
        return round((first[2]["army_value"] - near["army_value"]) / (5.0 * seconds), 2)
    if kind == "mix":
        built = res["built"].get(sa["player"], [])
        if built:
            return round(1000.0 * sum(1 for t in built if t.endswith("Tank")) / len(built))
        # without AIBUILD lines: mean value per unit over the snapshots (a tank is worth more than a rifleman)
        acc = res.get("per_unit", {}).get(a)
        return round(acc[0] / float(acc[1]), 1) if acc else 0
    if kind == "stellung":
        return sa["lost_u"]
    if kind == "grossbau":
        frames = [f for (p, t), f in res.get("buildings", {}).items() if p == sa["player"] and t.endswith("Superweapon")]
        return round(min(frames or [SCENES[scene]["frames"]]) / float(FRAMES_PER_SECOND), 1)
    if kind == "abbruch":
        return res.get("breaks", {}).get(sa["player"], 0)
    if kind == "marsch":
        return res.get("march", {}).get(sa["player"])
    return None


# ------------------------------------------------------------------------------------------------
# Run
def scene_file(scene, ki, path, units="test"):
    d = SCENES[scene]
    neu = next((i + 1 for i, k in enumerate(ki) if k[0] in "NEMnem"), 1)
    slots = {"fern": 1, "nah": 2, "neu": neu, "alt": 2 if neu == 1 else 1}
    lines = alias_lines() if units == "ea" else []
    lines += d["build"](slots)
    letters = [k[0].upper() for k in ki]
    if d.get("bild"):
        x, y = LAYOUT.apply(500.0, 500.0)
        lines.append("camera %.1f %.1f" % (x, y))
    for i, letter in enumerate(letters):
        if letter in d["hunt"]:
            lines.append("hunt %d" % (i + 1))
        if letter in d.get("squad", ()):
            lines.append("squad %d" % (i + 1))
    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("# scene %s, assignment %s\n" % (scene, ",".join(ki)))
        f.write("\n".join(lines) + "\n")


def prepare_data(args, scene):
    daten = args.daten
    flags = SCENES[scene].get("daten", [])
    key = "-".join(["daten"] + [f.strip("-") for f in flags])
    path = os.path.join(args.out, key) if not daten else daten
    if not os.path.isdir(os.path.join(path, "Data", "INI")):
        subprocess.run([sys.executable, GENERATE, path] + flags, check=True, stdout=subprocess.DEVNULL)
    return path


def play(args, scene, ki, name):
    """One game of a scene; returns (result of the log, exit code, seconds)."""
    d = SCENES[scene]
    os.makedirs(args.out, exist_ok=True)
    run = os.path.abspath(os.path.join(args.out, name))
    if os.path.isdir(run):
        shutil.rmtree(run)
    if args.exe and not args.daten:
        os.makedirs(run)       # the game reads its data next to the executable
    else:
        shutil.copytree(prepare_data(args, scene), run, symlinks=True)
    scene_file(scene, ki, os.path.join(run, "szene.txt"), args.einheiten)
    log = os.path.join(run, "szene.log")
    # a picture scene draws (-runner would switch the drawing off) and runs at the pace of the game
    game = ([] if d.get("bild") else ["-runner"]) + ["-skirmish", field(args, scene), "-skirmishAI", ",".join(ki), "-skirmishSeed", str(SEED),
            "-maxFrames", str(d["frames"]), "-crcLog", log, "-crcLogInterval", "100000", "-aiStats", "60",
            "-sceneFile", os.path.join(run, "szene.txt"), "-settingsReadOnly", "-d3d11Effects", "none"]
    if args.fraktion:
        game += ["-skirmishSide", args.fraktion]
    if d.get("bild"):
        game += ["-shotEvery", str(SHOT_EVERY), "-shotDir", "shots"]
    # -startMoney 0 means "default", so a scene without money gets 1
    game += ["-startMoney", str(d.get("money", 1))]
    if args.aus:
        game += ["-aiOff", args.aus]
    start = time.time()
    if args.exe:
        cmd = [os.path.abspath(args.exe), "-win"] + game
        code = subprocess.run(cmd, cwd=run, timeout=args.timeout).returncode
    else:
        cmd = [RUN_GAME, "--zeit", str(args.timeout), run] + game
        code = subprocess.run(cmd, stdout=open(os.path.join(run, "lauf.out"), "w"), stderr=subprocess.STDOUT).returncode
    res = read_log(log)
    shots = os.path.join(run, "shots")
    res["shots"] = sorted(n for n in (os.listdir(shots) if os.path.isdir(shots) else []) if n.endswith(".bmp"))
    return res, code, time.time() - start


def assignments(scene, args):
    if args.ki:
        return [args.ki.split(",")]
    d = SCENES[scene]
    if d.get("load"):
        return [["K1", "K2"]]
    if d.get("asymmetric"):
        return [["N1", "K2"], ["K1", "N2"]]
    return [["N1", "K2"], ["K1", "N2"]]


def field(args, scene):
    """The map of a scene: its own one with the test data, unless --karte names another."""
    return SCENES[scene].get("karte", MAP) if args.karte == MAP else args.karte


def run_scene(args, scene):
    global LAYOUT
    d = SCENES[scene]
    if args.karte == MAP and not args.start1:
        LAYOUT = Layout(*d.get("starts", ((800.0, 500.0), (200.0, 500.0))))
    values, lines = [], []
    for i, ki in enumerate(assignments(scene, args)):
        res, code, secs = play(args, scene, ki, "%s-%d" % (scene, i))
        n = number(scene, res, ki)
        stat = " ".join("slot%d:units=%d,value=%d,lost_u=%d,lost_b=%d" % (p, r["units"], r["army_value"], r["lost_u"], r["lost_b"])
                        for p, r in sorted(res["stats"].items()))
        lines.append("%s %s exit %s frames %d %.0fs %s value %s" % (scene, ",".join(ki), code, res["frame"], secs, stat, n))
        if res.get("defeats"):
            lines[-1] += " defeat " + ",".join(res["defeats"])
        if d.get("bild"):
            lines[-1] += " shots %s" % (",".join(res["shots"]) or "none")
            if not res["shots"]:
                lines[-1] += " ERROR"
        if res.get("error") or code not in (0, None) and code != 0:
            lines[-1] += " ERROR"
        elif not d.get("bild") and n is None:
            lines[-1] += " ERROR no value"
        if d.get("load"):
            lines += res.get("load", [])
        if n is not None:
            values.append(n)
    mean = round(sum(values) / len(values), 3) if values else None
    return lines, mean


def cmd_liste(args):
    for name, d in SCENES.items():
        kind = "picture" if d.get("bild") else d["unit"]
        print("%-20s %5d frames  %s [%s]" % (name, d["frames"], d["text"], kind))


def cmd_lauf(args):
    if args.scene not in SCENES:
        print("unknown scene: %s" % args.scene)
        return 2
    lines, mean = run_scene(args, args.scene)
    print("\n".join(lines))
    print("SCENE %s value %s" % (args.scene, mean))
    return 1 if any(l.endswith("ERROR") or " ERROR" in l for l in lines) else 0


def cmd_alle(args):
    status = 0
    for scene, d in SCENES.items():
        if d.get("bild") or d.get("load"):
            continue
        lines, mean = run_scene(args, scene)
        print("\n".join(lines))
        print("SCENE %s value %s" % (scene, mean))
        if mean is None or any(" ERROR" in l for l in lines):
            status = 1
    return status


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--out", default="szenen-out", help="folder for logs and generated data")
    common.add_argument("--exe", help="game executable (Windows); without it the game runs under Wine with test data")
    common.add_argument("--daten", help="data folder (default: test data generated below --out)")
    common.add_argument("--ki", help="one game with this assignment, e.g. N1,K2 (default: mirrored)")
    common.add_argument("--aus", help="-aiOff list of the new AI")
    common.add_argument("--timeout", type=int, default=300, help="seconds per game")
    common.add_argument("--karte", default=MAP, help="map name (default: TestSzene of the test data)")
    common.add_argument("--start1", help="start position X,Y of slot 1 on --karte (default: that of TestSzene)")
    common.add_argument("--start2", help="start position X,Y of slot 2 on --karte")
    common.add_argument("--einheiten", choices=("test", "ea"), default="test",
                        help="units of the scene: the test data (@Name = <Side>Name) or the EA data (alias lines)")
    common.add_argument("--fraktion", help="player template of both sides (default with --einheiten ea: FactionAmerica; "
                        "otherwise drawn from the seed)")
    sub.add_parser("list")
    l = sub.add_parser("run", parents=[common])
    l.add_argument("scene")
    sub.add_parser("all", parents=[common])
    a = ap.parse_args()
    if a.cmd != "list":
        global LAYOUT
        if bool(a.start1) != bool(a.start2):
            ap.error("--start1 and --start2 go together")
        if a.start1:
            LAYOUT = Layout(tuple(float(v) for v in a.start1.split(",")), tuple(float(v) for v in a.start2.split(",")))
        elif a.karte != MAP:
            try:
                s1, s2 = starts_from_map(a.karte)
            except (ValueError, SystemExit) as e:
                ap.error("start positions of %s not readable (%s); give --start1 and --start2" % (a.karte, e))
            print("start positions from the map: slot 1 %.1f,%.1f slot 2 %.1f,%.1f" % (s1 + s2))
            LAYOUT = Layout(s1, s2)
        if a.fraktion is None and a.einheiten == "ea":
            a.fraktion = "FactionAmerica"
        if a.exe and not a.daten and a.karte == MAP:
            ap.error("with --exe name a map of that game (--karte), TestSzene exists only in the test data")
    return {"list": cmd_liste, "run": cmd_lauf, "all": cmd_alle}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
