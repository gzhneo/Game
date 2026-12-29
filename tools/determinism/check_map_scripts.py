#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Statically check map scripts against the script templates (alignment phase 5, slice B1, 2026-09-19).

Background: Generals gets the Zero Hour version of
ScriptEngine/ScriptActions/ScriptConditions/Scripts. A map script line then breaks silently if
  (a) its action/condition number means something else in Zero Hour, its parameter count after
      healing old files (Scripts.cpp) does not match the ZH template (-> NO_OP or CONDITION_FALSE) or
      its stored parameter types do not match the ZH template, or
  (b) the implementation of the action/condition differs between the trees (body in the
      executeAction/evaluateCondition branch together with called functions from ScriptActions.cpp,
      ScriptConditions.cpp and ScriptEngine.cpp, normalised: without comments and whitespace,
      NULL/nullptr, TRUE/true).

Only data is read (nothing is written):
  - all maps from maps.big (RefPack unpacker from tools/render/map_props.py),
  - Data/Scripts/SkirmishScripts.scb and MultiplayerScripts.scb of the Generals data,
  - Scripts.h, ScriptEngine.cpp, ScriptActions.cpp, ScriptConditions.cpp of both trees (working copy or
    from a git state via --gen-ref/--zh-ref, e.g. --gen-ref 4a606ff25 for Generals before B1).

Usage:
  python tools/determinism/check_map_scripts.py                      report (a) and (b) for the Generals data
  python tools/determinism/check_map_scripts.py --gen-ref 4a606ff25  Generals sources from git (state before B1)
  python tools/determinism/check_map_scripts.py --usage              additionally every used action/condition
  python tools/determinism/check_map_scripts.py --map usa01 --dump   print all script lines of a map
  python tools/determinism/check_map_scripts.py --find TEAM_PARTIAL_USE_COMMANDBUTTON   places of use with parameters
  python tools/determinism/check_map_scripts.py --zh-data            the same check with the ZH data (MapsZH.big)

Return value 0; 1 only if there are cases (a).
"""
import argparse
import collections
import fnmatch
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "render"))
import map_props  # noqa: E402  (RefPack, BIG-Archiv)

sys.path.insert(0, os.path.join(ROOT, "tools"))
import pfade  # noqa: E402
# Pattern: ScriptEngine.cpp and ScriptActions.cpp are split up, their parts are named ScriptEngine*.cpp etc.
SRC = {
    "scripts_h": "GameEngine/GameLogic/Scripts.h",
    "engine": "GameEngine/GameLogic/ScriptEngine/ScriptEngine*.cpp",
    "actions": "GameEngine/GameLogic/ScriptEngine/ScriptActions*.cpp",
    "conditions": "GameEngine/GameLogic/ScriptEngine/ScriptConditions*.cpp",
}
# Kampagnenmissionen wie in tools/determinism/missions.py (Generals 25, Zero Hour 24)
MISSIONS = (["training01"] + ["usa%02d" % i for i in range(1, 9)] + ["gla01", "gla02"]
            + ["gla%02d" % i for i in range(4, 9)] + ["chi%02d" % i for i in range(1, 9)] + ["chifinal"]
            + ["md_%s%02d" % (s, i) for s in ("usa", "gla", "chi") for i in range(1, 6)]
            + ["gc_airgeneral", "gc_chemgeneral", "gc_chinaboss", "gc_demolitiongeneral", "gc_lasergeneral",
               "gc_nukegeneral", "gc_stealth", "gc_superweaponsgeneral", "gc_tankgeneral"])


# --- Sources -------------------------------------------------------------------------------------

def read_source(tree, rel, ref):
    """File(s) as Latin-1 text (CP1252 byte-exact), from the working copy or from git. A pattern with '*'
    reads all matching files of the folder, sorted and one after another."""
    if "*" in rel:
        ordner, muster = rel.rsplit("/", 1)
        path = f"{tree}/Code/{ordner}"
        if not ref and not os.path.isdir(os.path.join(ROOT, path)):
            path = f"Code/{ordner}"
        if ref:
            namen = subprocess.run(["git", "-C", ROOT, "ls-tree", "--name-only", f"{ref}:{path}"],
                                   capture_output=True, check=True, text=True).stdout.split()
        else:
            namen = os.listdir(os.path.join(ROOT, path))
        treffer = sorted(n for n in namen if fnmatch.fnmatch(n, muster))
        return "\n".join(read_source(tree, f"{ordner}/{n}", ref) for n in treffer)
    path = f"{tree}/Code/{rel}"
    if not ref and not os.path.exists(os.path.join(ROOT, path)):
        path = f"Code/{rel}"                               # merged tree: one Code/ for both games
    if ref:
        data = subprocess.run(["git", "-C", ROOT, "show", f"{ref}:{path}"], capture_output=True, check=True).stdout
    else:
        with open(os.path.join(ROOT, path), "rb") as fh:
            data = fh.read()
    return data.decode("latin-1").replace("\r\n", "\n")


def strip_comments(text):
    """Remove comments, leave strings untouched."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1]); i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            out.append(" ")
            i = n if j < 0 else j + 2
        else:
            out.append(c); i += 1
    return "".join(out)


def parse_enum(text, name):
    m = re.search(r"enum\s+" + name + r"\s*\{(.*?)\}", strip_comments(text), re.S)
    names = []
    for part in m.group(1).split(","):
        part = part.strip()
        if not part:
            continue
        ident = re.match(r"(\w+)\s*(?:=\s*(-?\d+))?", part)
        if ident.group(2) is not None:
            assert int(ident.group(2)) == len(names), (name, part)
        names.append(ident.group(1))
    return names


def parse_templates(text):
    """Templates from ScriptEngine::init: {('A'|'C', NAME): (parameter count, [types])}. Later assignments
    override earlier ones as at run time (CAMERA_FADE_MULTIPLY appears twice in Zero Hour)."""
    t = strip_comments(text)
    tmpl, cur = {}, None
    ui = {}
    for m in re.finditer(r"&m_actionTemplates\[\s*ScriptAction::(\w+)\s*\][^;]*;\s*"
                         r"(?:curTemplate->m_internalName\s*=\s*\"[^\"]*\"\s*;\s*)?"
                         r"curTemplate->m_(?:uiName|name)\s*=\s*\"([^\"]*)\"", t):
        ui[m.group(1)] = m.group(2)
    parse_templates.ui = ui
    for m in re.finditer(r"&m_(action|condition)Templates\[\s*(?:ScriptAction|Condition)::(\w+)\s*\]"
                         r"|curTemplate->m_numParameters\s*=\s*(\d+)"
                         r"|curTemplate->m_parameters\[(\d+)\]\s*=\s*Parameter::(\w+)", t):
        if m.group(1):
            cur = ("A" if m.group(1) == "action" else "C", m.group(2))
            tmpl.setdefault(cur, [0, {}])
        elif m.group(3):
            tmpl[cur][0] = int(m.group(3))
        else:
            tmpl[cur][1][int(m.group(4))] = m.group(5)
    return {k: (n, [p.get(i, "?") for i in range(n)]) for k, (n, p) in tmpl.items()}


def split_functions(text):
    """Function definitions at the top level: {short name: [normalised body, ...]}."""
    t = strip_comments(text)
    t = "\n".join(l for l in t.split("\n") if not l.lstrip().startswith("#"))
    funcs = collections.defaultdict(list)
    depth, start, sig_start, i, n = 0, 0, 0, 0, len(t)
    while i < n:
        c = t[i]
        if c in "\"'":
            j = i + 1
            while j < n and t[j] != c:
                j += 2 if t[j] == "\\" else 1
            i = j + 1
            continue
        if c == "{":
            if depth == 0:
                start = i
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                sig = t[sig_start:start]
                m = re.search(r"(\w+)\s*\([^;{}]*\)[^;{}()]*$", sig)
                if m and "=" not in sig.split("(")[0]:
                    funcs[m.group(1)].append((sig.strip(), t[start:i + 1]))
                sig_start = i + 1
        elif c == ";" and depth == 0:
            sig_start = i + 1
        i += 1
    return funcs


def norm(code):
    code = re.sub(r"\bNULL\b", "nullptr", code)
    code = re.sub(r"\bTRUE\b", "true", code)
    code = re.sub(r"\bFALSE\b", "false", code)
    return re.sub(r"\s+", "", code)


def switch_cases(funcs, fnames, prefix):
    """Branches of the switch statements in the named functions: {name: code}. Consecutive labels share
    the code. Actions: ScriptEngine::executeActions (flags, counters, timers ...) before
    ScriptActions::executeAction; conditions: ScriptEngine::evaluateCondition before ScriptConditions::evaluateCondition."""
    cases = {}
    for fname in fnames:
        for _, body in funcs[fname]:
            parts = re.split(r"case\s+" + prefix + r"::(\w+)\s*:", body)
            pending = []
            for k in range(1, len(parts), 2):
                pending.append(parts[k])
                code = parts[k + 1]
                # do not compare the closing braces of the switch and the function behind the last branch
                while code.rstrip().endswith("}"):
                    code = code.rstrip()[:-1]
                code = code.rstrip() + "\n"
                if code.strip():
                    for nm in pending:
                        cases.setdefault(nm, code)
                    pending = []
    return cases


CALL = re.compile(r"(?:(TheScriptEngine)\s*->\s*|(?<![\w.>:])(?:\w+::)?)(\w+)\s*\(")


# Not followed: language words and the dispatchers themselves (CALL_SUBROUTINE calls every
# condition and action again through executeScript -- their differences are listed at the respective action/condition).
STOP = {"if", "for", "while", "switch", "return", "sizeof", "evaluateCondition", "evaluateConditions",
        "executeAction", "executeActions", "executeScript", "executeScripts", "update"}


def closure(code, funcs):
    """Transitively called functions of these three files (unqualified, Class:: or TheScriptEngine->)."""
    seen, todo = set(), [code]
    while todo:
        c = todo.pop()
        for m in CALL.finditer(c):
            nm = m.group(2)
            if nm in funcs and nm not in seen and nm not in STOP:
                seen.add(nm)
                todo.extend(b for _, b in funcs[nm])
    return seen


class Tree:
    def __init__(self, name, ref):
        self.name = name
        txt = {k: read_source(name, v, ref) for k, v in SRC.items()}
        self.actions = parse_enum(txt["scripts_h"], "ScriptActionType")
        self.conditions = parse_enum(txt["scripts_h"], "ConditionType")
        self.ptypes = parse_enum(txt["scripts_h"], "ParameterType")
        self.templates = parse_templates(txt["engine"])
        self.ui_names = parse_templates.ui
        self.funcs = collections.defaultdict(list)
        for k in ("engine", "actions", "conditions"):
            for nm, lst in split_functions(txt[k]).items():
                self.funcs[nm].extend(lst)
        self.action_cases = switch_cases(self.funcs, ("executeActions", "executeAction"), "ScriptAction")
        self.condition_cases = switch_cases(self.funcs, ("evaluateCondition",), "Condition")

    def impl(self, kind, name):
        """(branch, {function: body}) normalised; None if there is no branch."""
        cases = self.action_cases if kind == "A" else self.condition_cases
        if name not in cases:
            return None
        code = cases[name]
        return norm(code), {f: norm("".join(s + b for s, b in self.funcs[f])) for f in closure(code, self.funcs)}

    def raw(self, kind, name):
        """Branch and called functions as readable text (for --diff)."""
        cases = self.action_cases if kind == "A" else self.condition_cases
        code = cases.get(name, "")
        out = [f"// Zweig {name}", code.strip()]
        for f in sorted(closure(code, self.funcs)):
            for sig, body in self.funcs[f]:
                out += ["", sig, body]
        return "\n".join(l.rstrip() for l in "\n".join(out).split("\n") if l.strip())


# --- Kartendaten ----------------------------------------------------------------------------------

class Reader:
    def __init__(self, data, names):
        self.d, self.p, self.names = data, 0, names

    def i32(self):
        v, = struct.unpack_from("<i", self.d, self.p); self.p += 4; return v

    def f32(self):
        v, = struct.unpack_from("<f", self.d, self.p); self.p += 4; return v

    def u8(self):
        v = self.d[self.p]; self.p += 1; return v

    def astr(self):
        ln, = struct.unpack_from("<H", self.d, self.p); self.p += 2
        s = self.d[self.p:self.p + ln].decode("latin-1"); self.p += ln; return s

    def namekey(self):
        return self.names.get(self.i32() >> 8, "?")

    def dict(self):
        """DataChunkInput::readDict: count, then per pair key/type and value."""
        n, = struct.unpack_from("<H", self.d, self.p); self.p += 2
        for _ in range(n):
            typ = self.i32() & 0xFF
            if typ == 0:
                self.u8()
            elif typ in (1, 2):
                self.i32()
            elif typ == 3:
                self.astr()
            elif typ == 4:
                ln, = struct.unpack_from("<H", self.d, self.p); self.p += 2 + 2 * ln
            else:
                raise ValueError(f"unknown dictionary type {typ}")

    def chunks(self, end):
        while self.p + 10 <= end:
            cid, ver, ln = struct.unpack_from("<IHI", self.d, self.p)
            cend = self.p + 10 + ln
            self.p += 10
            yield self.names.get(cid, str(cid)), ver, cend
            self.p = cend


ScriptLine = collections.namedtuple("ScriptLine", "source script kind ftype ver fnamekey params")


def parse_script_file(data, source):
    """All actions/conditions of a map or .scb: list of ScriptLine (type number as stored)."""
    if data[:4] != b"CkMp":
        raise ValueError(f"{source}: no CkMp header")
    p = 4
    cnt, = struct.unpack_from("<I", data, p); p += 4
    names = {}
    for _ in range(cnt):
        ln = data[p]; p += 1
        nm = data[p:p + ln].decode("latin-1"); p += ln
        cid, = struct.unpack_from("<I", data, p); p += 4
        names[cid] = nm
    r = Reader(data, names)
    r.p = p
    out = []

    def params(end):
        n = r.i32()
        ps = []
        for _ in range(n):
            t = r.i32()
            if t == COORD3D:
                ps.append((t, (r.f32(), r.f32(), r.f32())))
            else:
                ps.append((t, (r.i32(), r.f32(), r.astr())))
        return ps

    def script(ver, end):
        name = r.astr(); r.astr(); r.astr(); r.astr()
        for _ in range(6):
            r.u8()
        if ver >= 2:
            r.i32()
        for nm, cver, cend in r.chunks(end):
            if nm == "OrCondition":
                for nm2, v2, e2 in r.chunks(cend):
                    if nm2 == "Condition":
                        t = r.i32()
                        key = r.namekey() if v2 >= 4 else None
                        out.append(ScriptLine(source, name, "C", t, v2, key, params(e2)))
                        if r.p != e2:
                            raise ValueError(f"{source}/{name}: condition not read to the end")
            elif nm in ("ScriptAction", "ScriptActionFalse"):
                t = r.i32()
                key = r.namekey() if cver >= 2 else None
                out.append(ScriptLine(source, name, "A" if nm == "ScriptAction" else "F", t, cver, key,
                                      params(cend)))
                if r.p != cend:
                    raise ValueError(f"{source}/{name}: action not read to the end")

    def container(end):
        for nm, ver, cend in r.chunks(end):
            if nm == "Script":
                script(ver, cend)
            elif nm == "ScriptGroup":
                r.astr(); r.u8()
                if ver >= 2:
                    r.u8()
                container(cend)
            elif nm in ("ScriptList", "PlayerScriptsList"):
                container(cend)

    # .scb: PlayerScriptsList at the top. Maps: in the SidesList chunk behind the sides (dictionary and build list per
    # side) and the teams (SidesList::ParseSidesDataChunk).
    for nm, ver, end in r.chunks(len(data)):
        if nm == "PlayerScriptsList":
            container(end)
        elif nm == "SidesList":
            for _ in range(r.i32()):
                r.dict()
                for _ in range(r.i32()):
                    r.astr(); r.astr()
                    r.f32(); r.f32(); r.f32(); r.f32()
                    r.u8(); r.i32()
                    if ver >= 3:
                        r.astr(); r.i32(); r.u8(); r.u8(); r.u8()
            if ver >= 2:
                for _ in range(r.i32()):
                    r.dict()
            container(end)
            if r.p != end:
                raise ValueError(f"{source}: SidesList not read to the end")
    return out


COORD3D = None  # set from Scripts.h

# Helper functions whose difference has no effect with Generals data (checked 2026-09-19):
# ZH resolves "ThePlayer"/"teamThePlayer" to the local player only in a Generals challenge (campaign with m_isChallengeCampaign);
# the Generals campaigns are none. Not reported as a difference without --all.
NEUTRAL = {"getTeamNamed", "getPlayerFromAsciiString", "getSkirmishEnemyPlayer"}


def unpack(raw):
    """RefPack ('EAR' + NUL) like map_props, plus zlib ('ZL1'..'ZL9', Woodcrest Circle)."""
    if raw[:2] == b"ZL" and raw[3:4] == b"\0":
        import zlib
        return zlib.decompress(raw[8:])
    return map_props.unpack_map(raw)


def load_sources(data_dir, zh):
    """(source, bytes) for all maps and .scb of a data set."""
    big = os.path.join(data_dir, "MapsZH.big" if zh else "maps.big")
    f, ents = map_props.big_entries(big)
    for nm, off, size in ents:
        if nm.endswith(".map"):
            f.seek(off)
            yield nm.split("/")[-2], unpack(f.read(size))
    for scb in ("SkirmishScripts.scb", "MultiplayerScripts.scb"):
        path = os.path.join(data_dir, "Data", "Scripts", scb)
        if os.path.exists(path):
            with open(path, "rb") as fh:
                yield scb, unpack(fh.read())


# --- Healing old files (Scripts.cpp, Zero Hour version) ---------------------------------------

VER2_CONDITIONS = {"TEAM_INSIDE_AREA_PARTIALLY", "TEAM_INSIDE_AREA_ENTIRELY", "TEAM_OUTSIDE_AREA_ENTIRELY",
                   "TEAM_ENTERED_AREA_PARTIALLY", "TEAM_ENTERED_AREA_ENTIRELY", "TEAM_EXITED_AREA_ENTIRELY",
                   "TEAM_EXITED_AREA_PARTIALLY"}


def heal(line, name, pt):
    """Parameter types after healing, like ScriptAction::ParseAction/Condition::ParseConditionDataChunk (ZH).
    Returns (name, [type name])."""
    types = [pt[t] if 0 <= t < len(pt) else f"?{t}" for t, _ in line.params]
    n = len(types)
    if line.kind == "C":
        if line.ver < 2 and name in VER2_CONDITIONS:
            types = types[:n] + ["SURFACES_ALLOWED"]
            types = types[:3]
        if name == "SKIRMISH_SPECIAL_POWER_READY" and n == 1:
            types = ["SIDE"] + types
        return name, types
    if name == "SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST" and n == 1:
        types = ["SIDE"] + types
    elif name == "TEAM_FOLLOW_WAYPOINTS" and n == 2:
        types = types + ["BOOLEAN"]
    elif name == "SKIRMISH_BUILD_BASE_DEFENSE_FRONT" and n == 1:
        name, types = "SKIRMISH_BUILD_BASE_DEFENSE_FRONT/FLANK", []
    elif name in ("NAMED_SET_ATTITUDE", "TEAM_SET_ATTITUDE") and n >= 2 and types[1] == "INT":
        types[1] = "AI_MOOD"
    elif name in ("MAP_REVEAL_AT_WAYPOINT", "MAP_SHROUD_AT_WAYPOINT") and n == 2:
        types = types + ["SIDE"]
    elif name in ("MAP_REVEAL_ALL", "MAP_REVEAL_ALL_PERM", "MAP_REVEAL_ALL_UNDO_PERM", "MAP_SHROUD_ALL") and n == 0:
        types = ["SIDE"]
    elif name == "SPEECH_PLAY" and n == 1:
        types = types + ["BOOLEAN"]
    elif name in ("CAMERA_MOD_SET_FINAL_ZOOM", "CAMERA_MOD_SET_FINAL_PITCH") and n == 1:
        types = types + ["PERCENT", "PERCENT"]
    elif name in ("MOVE_CAMERA_TO", "MOVE_CAMERA_ALONG_WAYPOINT_PATH", "CAMERA_LOOK_TOWARD_OBJECT") and n == 3:
        types = types + ["REAL", "REAL"]
    elif name in ("RESET_CAMERA", "ZOOM_CAMERA", "PITCH_CAMERA", "ROTATE_CAMERA") and n == 2:
        types = types + ["REAL", "REAL"]
    elif name == "CAMERA_LOOK_TOWARD_WAYPOINT" and n == 2:
        types = types + ["REAL", "REAL", "BOOLEAN"]
    elif name == "CAMERA_LOOK_TOWARD_WAYPOINT" and n == 4:
        types = types + ["BOOLEAN"]
    return name, types


def check(gen, zh, lines):
    """Cases (a): [(kind, source, script, name, text)]."""
    global COORD3D
    problems = []
    for ln in lines:
        kind = "C" if ln.kind == "C" else "A"
        genlist = gen.conditions if kind == "C" else gen.actions
        zhlist = zh.conditions if kind == "C" else zh.actions
        gname = genlist[ln.ftype] if 0 <= ln.ftype < len(genlist) else None
        zname = zhlist[ln.ftype] if 0 <= ln.ftype < len(zhlist) else None
        if ln.fnamekey is not None and ln.fnamekey != zname:
            # ZH reassigns by name; Generals maps write no name (version 1/3)
            zname = ln.fnamekey if ln.fnamekey in zhlist else None
        if gname != zname:
            problems.append(("Nummer", ln, gname, f"Generals {gname}, Zero Hour {zname}"))
            continue
        if zname is None:
            problems.append(("number", ln, gname, "unknown number"))
            continue
        hname, htypes = heal(ln, zname, zh.ptypes)
        if hname.endswith("/FLANK"):
            hname = zname
            if not htypes:
                continue
        tn = zh.templates.get((kind, hname))
        if tn is None:
            problems.append(("template", ln, zname, "no ZH template"))
            continue
        if kind == "A" and zh.ui_names.get(hname, "") in ("", "(placeholder)"):
            # ScriptAction::ParseAction reports "Invalid Script Action found" in the debug build
            problems.append(("template without name", ln, zname, "debug message on loading"))
        if len(htypes) != tn[0]:
            problems.append(("Parameterzahl", ln, zname,
                             f"{len(htypes)} instead of {tn[0]} -> {'CONDITION_FALSE' if kind == 'C' else 'NO_OP'}"))
            continue
        # "?": the template does not name the type (CAMERA_BW_MODE_END in both trees), then only the count matters
        bad = [(i, a, b) for i, (a, b) in enumerate(zip(htypes, tn[1])) if a != b and b != "?"]
        if bad:
            gt = gen.templates.get((kind, hname), (0, []))[1]
            new = [(i, a, b) for i, a, b in bad if i >= len(gt) or gt[i] != b]
            problems.append(("parameter type" if new else "parameter type (already Generals)", ln, zname,
                             ", ".join(f"#{i} {a} instead of {b}" for i, a, b in bad)))
    return problems


# --- Report --------------------------------------------------------------------------------------

def main():
    global COORD3D
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gen-ref", help="Generals sources from this git state instead of the working copy")
    ap.add_argument("--zh-ref", help="Zero Hour sources from this git state instead of the working copy")
    ap.add_argument("--zh-data", action="store_true", help="ZH data (MapsZH.big, ZH .scb) instead of Generals")
    ap.add_argument("--usage", action="store_true", help="every used action/condition with count")
    ap.add_argument("--map", help="only this source (map name or .scb)")
    ap.add_argument("--dump", action="store_true", help="print all script lines")
    ap.add_argument("--find", help="places of use of an action/condition (name) with parameters")
    ap.add_argument("--diff", help="difference of the implementation of an action/condition (name) as a unified diff")
    ap.add_argument("--all", action="store_true", help="also the helper functions known to be neutral (NEUTRAL)")
    a = ap.parse_args()

    gen, zh = Tree("Generals", a.gen_ref), Tree("GeneralsMD", a.zh_ref)
    COORD3D = zh.ptypes.index("COORD3D")
    assert gen.ptypes.index("COORD3D") == COORD3D

    # numbers of the enumerations: ZH may only append
    if a.diff:
        import difflib
        kind = "A" if a.diff in gen.actions or a.diff in zh.actions else "C"
        g, z = gen.raw(kind, a.diff).split("\n"), zh.raw(kind, a.diff).split("\n")
        sys.stdout.writelines(l + "\n" for l in difflib.unified_diff(g, z, "Generals", "Zero Hour", lineterm="", n=2))
        return 0

    print("== Aufzaehlungen")
    for label, g, z in (("ScriptActionType", gen.actions, zh.actions), ("ConditionType", gen.conditions, zh.conditions),
                        ("ParameterType", gen.ptypes, zh.ptypes)):
        common = min(len(g), len(z)) - 1  # without NUM_ITEMS
        diff = [(i, g[i], z[i]) for i in range(common) if g[i] != z[i]]
        print(f"  {label}: Generals {len(g) - 1}, Zero Hour {len(z) - 1}, differing numbers {len(diff)}"
              + ("" if not diff else ": " + ", ".join(f"{i} {x}/{y}" for i, x, y in diff[:10])))
        print(f"    only ZH: {', '.join(z[len(g) - 1:-1]) or '-'}")


    data_dir = pfade.assets("zh" if a.zh_data else "generals")
    lines = []
    for src, data in load_sources(data_dir, a.zh_data):
        if a.map and src.lower() != a.map.lower():
            continue
        lines.extend(parse_script_file(data, src))
    ref = zh if a.zh_data else gen
    sources = sorted({ln.source for ln in lines})
    nA = sum(1 for ln in lines if ln.kind == "A")
    nF = sum(1 for ln in lines if ln.kind == "F")
    nC = sum(1 for ln in lines if ln.kind == "C")
    print(f"\n== Data: {len(sources)} sources, {nA} actions, {nF} else actions, {nC} conditions")

    def lname(ln):
        lst = ref.conditions if ln.kind == "C" else ref.actions
        return lst[ln.ftype] if 0 <= ln.ftype < len(lst) else f"#{ln.ftype}"

    def fmt_params(ln):
        out = []
        for t, v in ln.params:
            tn = ref.ptypes[t] if 0 <= t < len(ref.ptypes) else f"?{t}"
            if tn == "COORD3D":
                out.append(f"{tn}({v[0]:.0f},{v[1]:.0f},{v[2]:.0f})")
            else:
                out.append(f"{tn}({v[2]!r})" if v[2] else f"{tn}({v[0]}|{v[1]:g})")
        return ", ".join(out)

    if a.dump or a.find:
        # --find shows every script that contains the action/condition, completely (C condition, A then, F else)
        hits = {(ln.source, ln.script) for ln in lines if a.find and lname(ln) == a.find}
        last = None
        for ln in lines:
            if a.find and (ln.source, ln.script) not in hits:
                continue
            if a.find and (ln.source, ln.script) != last:
                print(f"\n  {ln.source} [{ln.script}]")
                last = (ln.source, ln.script)
            mark = "*" if a.find and lname(ln) == a.find else " "
            print(f"  {mark}{ln.source:22} {ln.kind} {lname(ln):45} {fmt_params(ln)}")
        return 0

    # (a)
    problems = check(gen, zh, lines) if not a.zh_data else check(zh, zh, lines)
    print(f"\n== (a) number, parameter count or type does not match the ZH template: {len(problems)}")
    agg = collections.Counter((p[0], p[2], p[3]) for p in problems)
    for (art, nm, txt), cnt in sorted(agg.items()):
        where = sorted({p[1].source for p in problems if (p[0], p[2], p[3]) == (art, nm, txt)})
        print(f"  {art:28} {nm:40} {cnt:4}x  {txt}  [{', '.join(where)}]")

    # (b)
    usage = collections.defaultdict(collections.Counter)
    for ln in lines:
        usage[("C" if ln.kind == "C" else "A", lname(ln))][ln.source] += 1
    print("\n== (b) implementation differs (Generals against Zero Hour), used in the data")
    unused = []
    for (kind, nm) in sorted(set((k, n) for k, n in [(("A", x)) for x in gen.actions[:-1]]
                                 + [("C", x) for x in gen.conditions[:-1]])):
        gi, zi = gen.impl(kind, nm), zh.impl(kind, nm)
        if gi == zi:
            continue
        what = []
        if gi is None or zi is None:
            what.append("branch missing in " + ("Generals" if gi is None else "Zero Hour"))
        else:
            if gi[0] != zi[0]:
                what.append("Zweig")
            for f in sorted(set(gi[1]) | set(zi[1])):
                if gi[1].get(f) != zi[1].get(f) and (a.all or f not in NEUTRAL):
                    what.append(f)
        if not what:
            continue
        use = usage.get((kind, nm))
        if not use:
            unused.append(f"{kind} {nm}")
            continue
        total = sum(use.values())
        missions = sum(v for s, v in use.items() if s in MISSIONS)
        print(f"  {'action' if kind == 'A' else 'condition':9} {nm:45} {total:4}x (missions {missions:3})  "
              f"different: {', '.join(what)}")
        print("      " + ", ".join(f"{s} {v}" for s, v in sorted(use.items())))
    print(f"\n  unused, but different: {len(unused)}")
    for u in unused:
        print("    " + u)

    if a.usage:
        print("\n== Use per action/condition")
        for (kind, nm), use in sorted(usage.items(), key=lambda kv: -sum(kv[1].values())):
            print(f"  {kind} {nm:45} {sum(use.values()):5}  in {len(use)} sources")
    # return 1 only for new cases (a); "already Generals" means: the Generals template does not match either
    return 1 if any("already Generals" not in p[0] for p in problems) else 0


if __name__ == "__main__":
    sys.exit(main())
