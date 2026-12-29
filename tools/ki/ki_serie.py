#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Measure AI-against-AI series.

Starts skirmish games without a menu and without drawing (-runner) in which the new AI
(AICommanderPlayer) plays against the classic AI (AISkirmishPlayer), and evaluates the lines
KISTAT, KISIEG and KIHILFE from the runner log (-crcLog, -aiStats).

Every seed is played mirrored: once "N1,N1,K2,K2" and once "K1,K1,N2,N2". Start positions,
factions and colors depend on the seed only, so the two games differ only in
which team the new AI leads. That cancels out the advantage of a start position or faction.

Commands:
    serie       several maps and seeds, mirrored; writes one JSON line per game to
                            <out>/ergebnisse.jsonl and the summary at the end
    vergleich   the new AI with against the new AI without some of its parts (-aiOff per slot) in the same game,
                            mirrored; writes <out>/vergleich.jsonl. Calling it again continues or evaluates
    lauf        one game with a freely chosen assignment (--ki "K1,K1,K2,K2")
    auswertung  summary from an existing ergebnisse.jsonl
    elo         Bradley-Terry rating (Elo scale) from one or more ergebnisse.jsonl; the classic
                            AI is the zero point (its code stays the same across all versions), versions of the new AI
                            are told apart by the series' --label
    planvergleich  compare KIPLAN lines of two logs (same game, e.g. -workers 0 and 8):
                            the planner must see and compute the same in every run

Examples:
  python tools/ki/ki_serie.py serie --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe ^
      --karten "Tournament Desert" "Golden Oasis" --seeds 1 2 3 --out ki-runs/serie1
  python tools/ki/ki_serie.py vergleich --exe ... --karten "Tournament Desert" --seeds 1 2 3 --aus squadsize,fundrelease ^
      --out ki-runs/vergleich1
  python tools/ki/ki_serie.py lauf --exe ... --karte "Tournament Desert" --ki "K1,K1,K2,K2" --seed 1 --out ki-runs/beob
  python tools/ki/ki_serie.py auswertung ki-runs/serie1/ergebnisse.jsonl
  python tools/ki/ki_serie.py elo ki-runs/serie1/ergebnisse.jsonl ki-runs/serie2/ergebnisse.jsonl
  python tools/ki/ki_serie.py planvergleich ki-runs/w0/partie.log ki-runs/w8/partie.log

Assignment (--ki, like -skirmishAI): one letter per slot (K = classic AI, N = new AI) and the
team number 1 to 4; without a digit the slot plays without a team. Slot 0 is the observer.

Parallel operation: before each game the script waits until no GZHNeo.exe, GZHNeoZH.exe or
WorldBuilder is running (two free checks 20 s apart, like the queue module of the
main session). The game runs in a window (-win) and with -runner stops drawing after the first frame.
"""
import argparse
import concurrent.futures
import json
import math
import os
import re
import subprocess
import sys
import threading
import time

WINDOW_ARGS = ["-win", "-xres", "800", "-yres", "600"]
BUSY_NAMES = ("gzhneo.exe", "gzhneozh.exe")

# The runner log uses English names (AISTAT, player, units, ...). The evaluation below still works with the older names
# of the lines and fields, so every line is translated back on reading (the rest of the tool keeps its names).
LOG_KEYS = {
    "AIATTACK": "KIANGRIFF", "AIBUDGET": "KIHAUSHALT", "AIBUILD": "KIBAU", "AICOUNTER": "KIKONTER",
    "AIDEFENCE": "KIVERTEIDIGUNG", "AIECONOMY": "KIWIRTSCHAFT", "AIENEMYMODEL": "KIGEGNERMODELL",
    "AIFOCUS": "KIFOKUS", "AIFORECAST": "KIPROGNOSE", "AIHELP": "KIHILFE", "AILOSS": "KIVERLUST",
    "AIMARK": "KIMARKIERUNG", "AIMICRO": "KIGEFECHT", "AIOFF": "KIOHNE", "AIOPENING": "KIEROEFFNUNG",
    "AIORDER": "KIAUFTRAG", "AIPERSONALITY": "KIPERSOENLICHKEIT", "AIPLAN": "KIPLAN", "AIPOWER": "KISTROM",
    "AIRAID": "KIUEBERFALL", "AIRETREAT": "KIRUECKZUG", "AISCOUT": "KIAUFKLAERUNG", "AISTAT": "KISTAT",
    "AISUPERGUARD": "KISUPERWACHE", "AISUPERWEAPON": "KISUPERWAFFE", "AITARGET": "KIZIEL", "AITIMING": "KIZEIT",
    "AIVICTORY": "KISIEG",
}
LOG_WORDS = {
    "accepted": "angenommen", "aggressive": "aggressiv", "air": "luft", "air_value": "luftwert",
    "alliance": "buendnis", "ally": "verbuendeter", "ally_gone": "verbuendeter_weg", "ally_value": "verbuendet_wert",
    "alone": "allein", "anti_air": "luftabwehr", "army": "armee", "army_value": "armeewert", "attack": "angriff",
    "attack_end": "angriff_ende", "balance": "bilanz", "base": "basis", "base_left": "basis_rest",
    "base_ratio": "basis_verhaeltnis", "base_winner": "basis_sieger", "before": "vorher", "blocked": "sperre",
    "build": "bau", "building": "gebaeude", "buildings": "gebaeude", "built_b": "gebaut_g", "built_u": "gebaut_e",
    "candidates": "kandidaten", "captured": "eingenommen", "centres": "zentren", "checksum": "pruefsumme",
    "choice": "wahl", "class": "klasse", "coming": "komme", "compute_max": "rechnen_max", "compute_us": "rechnen_us",
    "consumption": "verbrauch", "cost": "kosten", "count": "anzahl", "counter": "konter", "damaged": "beschaedigt",
    "declined": "abgelehnt", "defeated": "besiegt", "defence": "abwehr", "defence_lost": "abwehr_verloren",
    "destroyed_b": "zerstoert_g", "destroyed_u": "zerstoert_e", "detector": "detektor", "dissolved": "aufgeloest",
    "done": "fertig", "duration": "dauer", "empty": "leer", "end": "ende", "enemies": "feinde", "enemy": "gegner",
    "enemy_base": "feindbasis", "enemy_buildings": "feind_gebaeude", "enemy_defeated": "gegner_besiegt",
    "enemy_health": "feind_leben", "enemy_remembered": "feind_erinnert", "enemy_seen": "feind_gesehen",
    "enemy_value": "feind_wert", "expansion": "ausbau", "expired": "abgelaufen", "field": "feld",
    "field_left": "feld_rest", "field_ratio": "feld_verhaeltnis", "field_winner": "feld_sieger", "focus": "fokus",
    "forecast": "prognose", "free": "frei", "from": "von", "from_building": "von_gebaeude",
    "from_player": "von_spieler", "from_template": "von_vorlage", "gather": "sammeln", "gather_rate": "sammelrate",
    "gather_timeout": "sammeln_zeit", "growth": "wachstum", "guards": "wachen", "hackers": "hacker",
    "harvester": "sammler", "harvesters": "sammler", "have": "bestand", "hedgehog": "igel", "help": "hilfe",
    "help_end": "hilfe_ende", "home": "heim", "hopeless": "aussichtslos", "idle": "leerlauf", "income": "einnahmen",
    "income_buildings": "einnahmebauten", "input": "eingabe", "invest": "investieren", "kind": "art",
    "launch": "los", "lead": "vorlauf", "lost": "verloren", "lost_b": "verloren_g", "lost_u": "verloren_e",
    "mark": "markierung", "minutes_left": "restzeit_min", "money": "geld", "money_factor": "geldfaktor",
    "moved": "verlegt", "need": "bedarf", "no_enemy": "kein_gegner", "no_partner": "kein_partner",
    "no_target": "kein_ziel", "none": "keiner", "objects": "objekte", "order_cancelled": "auftrag_abgebrochen",
    "own": "eigene", "own_base": "eigene_basis", "partner_target": "partnerziel", "parts": "teile",
    "path_threat": "weg_bedrohung", "pincer": "zange", "place": "platz", "plans": "plaene", "player": "spieler",
    "points": "punkte", "pos": "ort", "power": "strom", "power_plants": "kraftwerke", "pressure": "druck",
    "priority_open": "vorrang_offen", "production": "erzeugung", "rank": "rang", "rated": "bewertet",
    "ratio": "verhaeltnis", "reached": "erreicht", "reason": "grund", "regrow_from": "erst_ab",
    "reinforcement": "verstaerkung", "rejected": "verworfen", "remaining": "verbleibend", "removed": "entfernt",
    "repelled": "abgewehrt", "replaced": "ersetzt", "reserve": "vorrat", "resupply": "nachschub",
    "retreat": "rueckzug", "rich": "reich", "riders": "fahrer", "rush": "ansturm", "scarce": "knapp",
    "scout": "spaeher", "sent": "geschickt", "set_failed": "setzen_fehlgeschlagen", "sets": "setzt", "side": "seite",
    "site_ratio": "ort_verhaeltnis", "site_winner": "ort_sieger", "situation": "lage",
    "snapshot_max": "schnappschuss_max", "snapshot_us": "schnappschuss_us", "spacing": "abstand",
    "special_power": "macht", "spending": "ausgaben", "spread": "verteilt", "spread_out": "verteilen",
    "squad": "trupp", "start_money": "startkapital", "stealth": "tarnung", "stealthed": "getarnt", "stuck": "steckt",
    "superweapon": "superwaffe", "supplies": "lager", "switch": "wechsel", "target": "ziel",
    "target_end": "ziel_ende", "target_gone": "ziel_weg", "target_id": "ziel_id", "target_ratio": "ziel_verhaeltnis",
    "target_winner": "ziel_sieger", "tech": "technik", "tech_end": "technik_ende", "tech_upgrade": "technik_upgrade",
    "technician": "techniker", "template": "vorlage", "threads": "worker", "threat": "bedrohung",
    "threat_max": "bedrohung_max", "time": "zeit", "too_weak": "zu_schwach", "turtle": "einigeln",
    "underpowered_s": "unterversorgt_s", "unit": "einheit", "unit_gone": "einheit_weg",
    "unit_production": "produktion", "units": "einheiten", "until": "bis", "usable": "einsetzbar", "value": "wert",
    "wait": "warten", "wait_max": "warten_max", "wait_us": "warten_us", "winner": "sieger",
    "with_ally": "mit_verbuendetem", "workers": "arbeiter", "yield_elite": "ertrag_elite",
}
LOG_WORD = re.compile(r"(?<![A-Za-z0-9_])[a-z][a-z_]*(?![A-Za-z0-9_])")


def legacy(line):
    """An AI line of the runner log with the older names of the line key and of the fields and values."""
    head, _, rest = line.partition(" ")
    if head not in LOG_KEYS:
        return line
    return LOG_KEYS[head] + " " + LOG_WORD.sub(lambda m: LOG_WORDS.get(m.group(0), m.group(0)), rest)


AIGATE = re.compile(r"^AIGATE (\d+) player (\d+) .* idle_s (\d+) gather_s (\d+) attack_s (\d+)")
KISTAT = re.compile(r"^KISTAT (\d+) (.*)$")
KISIEG = re.compile(r"^KISIEG (\d+) ende (\d+) team (-?\d+) sieger\(spieler/platz/art\)(.*)$")
KIHILFE = re.compile(r"^KIHILFE (\d+) spieler (\d+) (\S+)(.*)$")
KIANGRIFF = re.compile(r"^KIANGRIFF (\d+) spieler (\d+) (\S+)(.*)$")
KIBAU = re.compile(r"^KIBAU (\d+) spieler (\d+) (einheit|upgrade) (\S+) kosten (\d+)(?:.* wahl (\S+))?")
KIVERLUST = re.compile(r"^KIVERLUST (\d+) spieler (\d+) vorlage (\S+) wert (\d+) gebaeude (\d) von_spieler (\d+) "
                       r"von_vorlage (\S+) von_gebaeude (\d) ort (\S+)")
KIVERTEIDIGUNG = re.compile(r"^KIVERTEIDIGUNG (\d+) spieler (\d+) bedrohung (\d+) einheiten (\d+) wert (\d+)")
KIOHNE = re.compile(r"^KIOHNE (\d+) spieler (\d+) teile (-?\d+)(?: \S+ (\d+))?")
KIFABRIK = re.compile(r"^KIBAU (\d+) spieler (\d+) fabrik (\S+) bestand (\d+) geld (\d+)")
KIRUECKZUG = re.compile(r"^KIRUECKZUG (\d+) spieler (\d+) einheiten (\d+) wert (\d+) werkstatt (\d+) heilung (\d+) heim (\d+)")
KIWIRTSCHAFT = re.compile(r"^KIWIRTSCHAFT (\d+) spieler (\d+) (\S+)(.*)$")
KIPLAN = re.compile(r"^KIPLAN (\d+) spieler (\d+) (.*)$")
KIZEIT = re.compile(r"^KIZEIT (\d+) spieler (\d+) (.*)$")
KIZIEL = re.compile(r"^KIZIEL (\d+) spieler (\d+) ")
KIUEBERFALL = re.compile(r"^KIUEBERFALL (\d+) spieler (\d+) (\S+)(.*)$")
KIGEFECHT = re.compile(r"^KIGEFECHT (\d+) spieler (\d+) (\S+)(.*)$")
KISUPERWAFFE = re.compile(r"^KISUPERWAFFE (\d+) spieler (\d+) ")
KIFOKUS = re.compile(r"^KIFOKUS (\d+) spieler (\d+) gegner (-?\d+) vorher (-?\d+) grund (\S+)")
AIMONEY = re.compile(r"^AIMONEY (\d+) player (\d+) (.*)$")
AIMARCH_CONTACT = re.compile(r"^AIMARCH (\d+) player (\d+) contact (.*)$")
AIMARCH_AFTER = re.compile(r"^AIMARCH (\d+) player (\d+) after_s (\d+) value (\d+) lost_value (\d+)")
AIAIR = re.compile(r"^AIAIR (\d+) player (\d+) (.*)$")
AIR_LOSS = re.compile(r"^AILOSS \d+ player \d+ template \S+ value (\d+) .* aircraft (\d) by_aircraft (\d)")
AIPOWERS = re.compile(r"^AIPOWERS (\d+) player (\d+) special_power (\S+) ready_s (\d+) waiting_s (\d+) ended (\d+)")
AISTRIKE = re.compile(r"^AISTRIKE (\d+) player (\d+) special_power (\S+) use (\S+) value (-?\d+) wanted (\d+) held_s (\d+)")
AICOMBINED = re.compile(r"^AICOMBINED (\d+) player (\d+) (.*)$")
AIINTEL = re.compile(r"^AIINTEL (\d+) player (\d+) target_age_s (-?\d+)")
AISKILLS = re.compile(r"^AISKILLS (\d+) player (\d+) list (\d+) before (\d+)")
AIBATTLEPLAN = re.compile(r"^AIBATTLEPLAN (\d+) player (\d+) plan (\d+) before (\d+)")
AIAIRMISSION = re.compile(r"^AIAIRMISSION (\d+) player (\d+) (start|home|end) (.*)$")
SLOT = re.compile(r"^SLOT (\d+) state (\d+) ai (\d+) template (-?\d+) start (-?\d+) color (-?\d+) team (-?\d+)(?: kind (-?\d+))?")


# ------------------------------------------------------------------------------------------------
# Parallelbetrieb
def busy():
    try:
        out = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True,
                             errors="replace", timeout=120).stdout
    except (OSError, subprocess.SubprocessError):
        return ["tasklist?"]
    if "System" not in out:
        return ["tasklist leer?"]
    found = []
    for line in out.splitlines():
        parts = [p.strip('"') for p in line.split('","')]
        if parts and (parts[0].lower() in BUSY_NAMES or parts[0].lower().startswith("worldbuilder")):
            found.append(parts[0])
    return found


def wait_free(log=print):
    n = 0
    while True:
        b = busy()
        if not b:
            time.sleep(20)
            if not busy():
                return
            continue
        if n % 10 == 0:
            log(f"waiting for {b}")
        n += 1
        time.sleep(60)


# ------------------------------------------------------------------------------------------------
# One game
def run_match(a, karte, ki, seed, out_dir, name):
    os.makedirs(out_dir, exist_ok=True)
    log = os.path.abspath(os.path.join(out_dir, name + ".log"))
    if os.path.exists(log):
        os.remove(log)
    exe = os.path.abspath(a.exe)
    cmd = [exe] + WINDOW_ARGS + ["-runner", "-skirmish", karte, "-skirmishAI", ki, "-skirmishSeed", str(seed),
                                 "-maxFrames", str(a.frames), "-crcLog", log, "-crcLogInterval", "100000",
                                 "-aiStats", str(a.intervall)] + list(a.extra or [])
    if "-userData" not in cmd:
        # Own user folder per match: parallel games would otherwise share the last-replay file, and a
        # crash report would carry the replay of another game.
        user_dir = os.path.abspath(os.path.join(out_dir, name + "-user"))
        os.makedirs(user_dir, exist_ok=True)
        cmd += ["-userData", user_dir]
    if not a.nicht_warten:
        warte = wait_free
        if a.slot:
            # Foreign wait module with a start lock (parallel operation of several sessions): reload it on
            # every start so that changes to the module take effect during a long series.
            import importlib.util
            spec = importlib.util.spec_from_file_location("ki_slot", a.slot)
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            warte = mod.wait_free
        warte()
    start = time.time()
    try:
        code = subprocess.run(cmd, cwd=os.path.dirname(exe), timeout=a.timeout).returncode
    except subprocess.TimeoutExpired:
        code = None
    secs = time.time() - start
    res = parse_log(log)
    res.update({"karte": karte, "ki": ki, "seed": seed, "exit": code, "sekunden": round(secs, 1), "log": log})
    return res


def parse_kv(text):
    toks = text.split()
    d = {}
    for i in range(0, len(toks) - 1, 2):
        v = toks[i + 1]
        try:
            d[toks[i]] = int(v)
        except ValueError:
            d[toks[i]] = v
    return d


def parse_log(path):
    res = {"sieg": None, "endframe": None, "letzter_frame": 0, "spieler": {}, "hilfe": [], "slots": {},
           "angriff": [], "fokus": [], "gleich": {}}
    if not os.path.isfile(path):
        res["fehler"] = "no log"
        return res
    by_frame = {}	# frame -> lines (for "same opponent in the alliance")
    with open(path, "r", encoding="ascii", errors="replace") as f:
        for raw in f:
            line = legacy(raw.strip())
            if line.startswith("AIGATE "):
                g = AIGATE.match(line)
                if g and int(g.group(1)) >= 20 * 1800:	# time per phase of the command layer after minute 20
                    acc = res.setdefault("zeit_phasen_spaet", {"idle": 0, "gather": 0, "attack": 0})
                    acc["idle"] += int(g.group(3))
                    acc["gather"] += int(g.group(4))
                    acc["attack"] += int(g.group(5))
                continue
            if line.startswith("AITAKEOVER "):
                res["uebernahmen"] = res.get("uebernahmen", 0) + 1
                continue
            m = KISTAT.match(line)
            if m:
                frame = int(m.group(1))
                d = parse_kv(m.group(2))
                d["frame"] = frame
                res["spieler"][str(d["spieler"])] = d	# last state per player
                res["letzter_frame"] = max(res["letzter_frame"], frame)
                by_frame.setdefault(frame, []).append(d)
                continue
            m = KIANGRIFF.match(line)
            if m:
                res["angriff"].append({"frame": int(m.group(1)), "spieler": int(m.group(2)), "was": m.group(3),
                                       "rest": m.group(4).strip()})
                continue
            m = KIBAU.match(line)
            if m:
                res.setdefault("bau", []).append({"frame": int(m.group(1)), "spieler": int(m.group(2)), "was": m.group(3),
                                                  "name": m.group(4), "kosten": int(m.group(5)), "wahl": m.group(6)})
                continue
            m = KIVERTEIDIGUNG.match(line)
            if m:
                res["verteidigung"] = res.get("verteidigung", 0) + 1
                continue
            m = KIOHNE.match(line)
            if m:
                res["ohne"] = int(m.group(3))  # -aiOff: switched-off parts (bit mask, negative = unknown name)
                res.setdefault("ohne_je", {})[m.group(2)] = [int(m.group(3)), int(m.group(4) or 0)]
                continue
            m = KIFABRIK.match(line)
            if m:
                res.setdefault("fabrik", []).append({"frame": int(m.group(1)), "spieler": int(m.group(2)), "name": m.group(3),
                                                     "geld": int(m.group(5))})
                continue
            m = KIWIRTSCHAFT.match(line)
            if m:
                if m.group(3) != "lage":
                    res.setdefault("wirtschaft", []).append({"frame": int(m.group(1)), "spieler": int(m.group(2)),
                                                             "was": m.group(3), "rest": m.group(4).strip()})
                continue
            m = AIMONEY.match(line)
            if m:
                d = parse_kv(m.group(3))
                d["frame"] = int(m.group(1))
                d["player"] = int(m.group(2))
                res.setdefault("geldzeilen", []).append(d)
                continue
            m = KIRUECKZUG.match(line)
            if m:
                res.setdefault("rueckzug", []).append({"frame": int(m.group(1)), "spieler": int(m.group(2)),
                                                       "einheiten": int(m.group(3)), "wert": int(m.group(4)),
                                                       "werkstatt": int(m.group(5)), "heilung": int(m.group(6)),
                                                       "heim": int(m.group(7))})
                continue
            m = KIZEIT.match(line)
            if m:
                d = parse_kv(m.group(3))
                d["frame"] = int(m.group(1))
                res.setdefault("zeit", {}).setdefault(m.group(2), []).append(d)
                continue
            m = KIPLAN.match(line)
            if m:
                res["plaene"] = res.get("plaene", 0) + 1
                continue
            if KIZIEL.match(line):
                res["ziele"] = res.get("ziele", 0) + 1
                continue
            if KISUPERWAFFE.match(line):
                res["superwaffe"] = res.get("superwaffe", 0) + 1
                continue
            m = KIUEBERFALL.match(line)
            if m:
                was = m.group(3)
                rest = m.group(4).split()
                key = was + ("_" + rest[0] if was in ("rueckzug", "ende") and rest else "")
                u = res.setdefault("ueberfall", {})
                u[key] = u.get(key, 0) + 1
                continue
            m = KIGEFECHT.match(line)
            if m:
                g = res.setdefault("gefecht", {"fokus": 0, "abstand": 0, "verteilt": 0, "verteilen": 0})
                if m.group(3) == "lage":
                    d = parse_kv(m.group(4))
                    for k in ("fokus", "abstand", "verteilt"):
                        g[k] += d.get(k, 0)
                elif m.group(3) == "verteilen":
                    g["verteilen"] += 1
                continue
            m = KIFOKUS.match(line)
            if m:
                res["fokus"].append({"frame": int(m.group(1)), "spieler": int(m.group(2)), "gegner": int(m.group(3)),
                                     "vorher": int(m.group(4)), "grund": m.group(5)})
                continue
            m = KISIEG.match(line)
            if m:
                winners = []
                for w in m.group(4).split():
                    if w == "keiner":
                        continue
                    p, s, k = w.split("/")
                    winners.append({"spieler": int(p), "platz": int(s), "art": int(k)})
                res["sieg"] = {"frame": int(m.group(1)), "team": int(m.group(3)), "sieger": winners}
                res["endframe"] = int(m.group(2))
                continue
            m = KIHILFE.match(line)
            if m:
                res["hilfe"].append({"frame": int(m.group(1)), "spieler": int(m.group(2)), "was": m.group(3),
                                     "rest": m.group(4).strip()})
                continue
            m = SLOT.match(line)
            if m:
                res["slots"][m.group(1)] = {"template": int(m.group(4)), "start": int(m.group(5)),
                                            "team": int(m.group(7)), "art": int(m.group(8) or 0)}
    # Income per AI kind between minute 25 and 30 (economy in the late game), only if both
    # measuring points are there; defeated players count too (their income stays fixed).
    e25 = {str(d["spieler"]): d for d in by_frame.get(45000, [])}
    e30 = {str(d["spieler"]): d for d in by_frame.get(54000, [])}
    if e25 and e30:
        spaet = {}
        for p, d in e30.items():
            if p in e25:
                k = str(d.get("art"))
                spaet[k] = spaet.get(k, 0) + d["einnahmen"] - e25[p]["einnahmen"]
        res["einnahmen_25_30"] = spaet
    # Income per minute from minute 30 to the last measuring point (stress test)
    if e30 and res["letzter_frame"] > 54000 + 1800:
        last = {str(d["spieler"]): d for d in by_frame.get(res["letzter_frame"], [])}
        minutes = (res["letzter_frame"] - 54000) / 1800.0
        ab30 = {}
        for p, d in last.items():
            if p in e30:
                k = str(d.get("art"))
                ab30[k] = ab30.get(k, 0) + (d["einnahmen"] - e30[p]["einnahmen"]) / minutes
        res["einnahmen_ab_30"] = ab30
    # Share of the measuring points at which all living AIs of an alliance pursue the same opponent,
    # per AI kind of the alliance (only alliances with at least two living ones of the same kind).
    for rows in by_frame.values():
        teams = {}
        for d in rows:
            if d.get("besiegt") or d.get("team", -1) < 0:
                continue
            teams.setdefault((d.get("team"), d.get("art")), []).append(d.get("gegner"))
        for (team, art), enemies in teams.items():
            if len(enemies) < 2:
                continue
            e = res["gleich"].setdefault(str(art), [0, 0])
            e[1] += 1
            if len(set(enemies)) == 1:
                e[0] += 1
    return res


def team_of_kind(res, art):
    """Team (slot team number) that the AI kind art plays; None if mixed or unknown."""
    teams = {d.get("team") for d in res["spieler"].values() if d.get("art") == art}
    return teams.pop() if len(teams) == 1 else None


def planner_times(res):
    """Mean times of the planner per game (microseconds per plan and AI; real time, measurement only)."""
    rows = [d for lst in res.get("zeit", {}).values() for d in lst]
    if not rows:
        return None
    n = sum(d.get("plaene", 0) for d in rows) or 1

    def mean(k):
        return sum(d.get(k, 0) * d.get("plaene", 0) for d in rows) / n
    return {"plaene": res.get("plaene", 0), "objekte": round(mean("objekte"), 1),
            "schnappschuss_us": round(mean("schnappschuss_us"), 1), "rechnen_us": round(mean("rechnen_us"), 1),
            "warten_us": round(mean("warten_us"), 1),
            "warten_max_us": max(d.get("warten_max", 0) for d in rows),
            "worker": rows[-1].get("worker")}


def attack_durations(angriffe):
    """Per end reason: count, duration (s) and value at the end on average, from the lines 'KIANGRIFF ... ende'.
    Aborts while gathering (phase 1) are counted separately as '<reason>@sammeln'."""
    out = {}
    for h in angriffe:
        if h["was"] != "ende" or not h["rest"]:
            continue
        toks = h["rest"].split()
        d = parse_kv(" ".join(toks[1:]))
        # Phase 1 = still gathering at the own base; the duration then counts from the gather start.
        key = toks[0] + ("@sammeln" if d.get("phase") == 1 else "")
        e = out.setdefault(key, [0, 0, 0])
        e[0] += 1
        e[1] += d.get("dauer", 0)
        e[2] += d.get("wert", 0) if isinstance(d.get("wert", 0), int) else 0
    return out


def late_money(res, from_minute=20):
    """Mean per AIMONEY line (one per minute and new-AI player) from the given minute on: balance, free money, money kept back for
    a factory, orders per purpose, income (balance change plus orders; the classic layer's own purchases are not counted), harvesters."""
    rows = [d for d in res.get("geldzeilen", []) if d["frame"] >= from_minute * 1800]
    if not rows:
        return None
    kinds = ("unit", "upgrade", "defence", "factory", "economy", "worker")
    out = {"lines": len(rows)}
    for k in ("money", "free", "reserve", "gather_rate", "harvesters", "spent", "other") + kinds:
        out[k] = sum(d.get(k, 0) for d in rows) / len(rows)
    # exact deposits of the minute; older logs without the field: balance change plus the command layer's orders
    out["income"] = sum(d["income"] if "income" in d else d.get("delta", 0) + sum(d.get(k, 0) for k in kinds) for d in rows) / len(rows)
    return out


def summarize_match(res):
    """Metrics per AI kind (0 classic, 1 new) for one game."""
    out = {}
    for art in (0, 1):
        rows = [d for d in res["spieler"].values() if d.get("art") == art]
        if not rows:
            continue
        agg = {k: sum(r.get(k, 0) for r in rows) for k in
               ("einnahmen", "ausgaben", "verloren_e", "verloren_g", "zerstoert_e", "zerstoert_g", "gebaut_e",
                "einheiten", "armeewert", "geld", "gebaeude")}
        agg["spieler"] = len(rows)
        agg["besiegt"] = sum(r.get("besiegt", 0) for r in rows)
        out[str(art)] = agg
    winner_art = None
    if res.get("sieg") and res["sieg"]["sieger"]:
        arts = {w["art"] for w in res["sieg"]["sieger"]}
        winner_art = arts.pop() if len(arts) == 1 else "gemischt"
    starts = [h for h in res["hilfe"] if h["was"] == "start"]
    enden = {}
    for h in res["hilfe"]:
        if h["was"] == "ende" and h["rest"]:
            grund = h["rest"].split()[0]
            enden[grund] = enden.get(grund, 0) + 1
    angriffe = res.get("angriff", [])
    los = {}
    a_enden = {}
    for h in angriffe:
        if h["was"] == "los" and h["rest"]:
            g = h["rest"].split()[0]
            los[g] = los.get(g, 0) + 1
        if h["was"] == "ende" and h["rest"]:
            g = h["rest"].split()[0]
            a_enden[g] = a_enden.get(g, 0) + 1
    fokus = {}
    for h in res.get("fokus", []):
        fokus[h["grund"]] = fokus.get(h["grund"], 0) + 1
    return {"je_art": out, "sieger_art": winner_art, "hilfe_einsaetze": len(starts), "hilfe_enden": enden,
            "hilfe_verworfen": sum(1 for h in res["hilfe"] if h["was"] == "verworfen"),
            "hilfe_verstaerkung": sum(1 for h in res["hilfe"] if h["was"] == "verstaerkung"),
            "angriffe": sum(1 for h in angriffe if h["was"] == "sammeln"), "angriff_los": los, "angriff_enden": a_enden,
            "angriff_nachschub": sum(1 for h in angriffe if h["was"] == "nachschub"),
            "angriff_erst_ab": sum(1 for h in angriffe if h["was"] == "erst_ab"), "fokus": fokus,
            "bau_einheiten": sum(1 for b in res.get("bau", []) if b["was"] == "einheit"),
            "bau_upgrades": sum(1 for b in res.get("bau", []) if b["was"] == "upgrade"),
            "bau_fabriken": len(res.get("fabrik", [])) + sum(
                1 for x in res.get("wirtschaft", [])
                if x["was"] == "bau" and x["rest"].split()[-2:] == ["grund", "produktion"]
            ),
            "verteidigung": res.get("verteidigung", 0),
            "bau_kosten": sum(b["kosten"] for b in res.get("bau", [])),
            "bau_konter": sum(1 for b in res.get("bau", []) if b.get("wahl") == "konter"),
            "rueckzug": [sum(r[k] for r in res.get("rueckzug", [])) for k in ("einheiten", "wert", "werkstatt", "heilung", "heim")],
            "wirtschaft": dict({w: sum(1 for x in res.get("wirtschaft", []) if x["was"] == w)
                                for w in ("ausbau", "bau", "hacker", "vorlauf", "technik", "technik_upgrade")},
                               eingenommen=sum(1 for x in res.get("wirtschaft", [])
                                               if x["was"] == "technik_ende" and x["rest"].startswith("eingenommen"))),
            "geld_spaet": late_money(res),
            "planer": planner_times(res),
            "zeit_phasen_spaet": res.get("zeit_phasen_spaet"), "uebernahmen": res.get("uebernahmen", 0),
            "einnahmen_25_30": res.get("einnahmen_25_30"),
            "einnahmen_ab_30": res.get("einnahmen_ab_30"),
            "gleich": res.get("gleich", {}),
            "angriff_dauer": attack_durations(angriffe),
            "ziele": res.get("ziele", 0), "superwaffe": res.get("superwaffe", 0),
            "ueberfall": res.get("ueberfall", {}), "gefecht": res.get("gefecht", {})}


# ------------------------------------------------------------------------------------------------
# Summary
def summary(rows):
    lines = []
    n = len(rows)
    decided = [r for r in rows if r["kennzahlen"]["sieger_art"] in (0, 1)]
    neu = sum(1 for r in decided if r["kennzahlen"]["sieger_art"] == 1)
    alt = sum(1 for r in decided if r["kennzahlen"]["sieger_art"] == 0)
    offen = n - len(decided)
    lines.append(f"Games: {n}, decided {len(decided)} (new AI {neu}, classic AI {alt}), open/time limit {offen}")
    if decided:
        lines.append(f"Win rate new AI: {100.0 * neu / len(decided):.1f} % of the decided games")
        dur = [r["endframe"] / 30.0 / 60.0 for r in decided if r.get("endframe")]
        if dur:
            dur.sort()
            lines.append(f"Game length (decided): mean {sum(dur) / len(dur):.1f} min, median {dur[len(dur) // 2]:.1f} min, "
                         f"min {dur[0]:.1f}, max {dur[-1]:.1f}")
    for art, label in (("1", "new AI"), ("0", "classic AI")):
        vals = [r["kennzahlen"]["je_art"][art] for r in rows if art in r["kennzahlen"]["je_art"]]
        if not vals:
            continue
        def avg(k):
            return sum(v[k] for v in vals) / len(vals)
        lines.append(f"{label} (mean per game and team): income {avg('einnahmen'):.0f}, spending {avg('ausgaben'):.0f}, "
                     f"built {avg('gebaut_e'):.0f} units, lost {avg('verloren_e'):.0f} units/"
                     f"{avg('verloren_g'):.0f} buildings, destroyed {avg('zerstoert_e'):.0f}/{avg('zerstoert_g'):.0f}, "
                     f"money at the end {avg('geld'):.0f}")
    hilfe = [r["kennzahlen"]["hilfe_einsaetze"] for r in rows]
    if hilfe:
        lines.append(f"Help deployments of the new AI: {sum(hilfe)} ({sum(hilfe) / len(hilfe):.1f} per game), discarded "
                     f"{sum(r['kennzahlen']['hilfe_verworfen'] for r in rows)}, reinforcements "
                     f"{sum(r['kennzahlen']['hilfe_verstaerkung'] for r in rows)}")
        enden = {}
        for r in rows:
            for g, c in r["kennzahlen"].get("hilfe_enden", {}).items():
                enden[g] = enden.get(g, 0) + c
        if enden:
            lines.append("End of help deployments: " + ", ".join(f"{g} {c}" for g, c in sorted(enden.items(), key=lambda x: -x[1])))

    def merge(key):
        acc = {}
        for r in rows:
            for g, c in r["kennzahlen"].get(key, {}).items():
                acc[g] = acc.get(g, 0) + c
        return ", ".join(f"{g} {c}" for g, c in sorted(acc.items(), key=lambda x: -x[1])) or "-"
    angriffe = [r["kennzahlen"].get("angriffe", 0) for r in rows]
    if any(angriffe):
        lines.append(f"Attacks of the new AI: {sum(angriffe)} ({sum(angriffe) / len(angriffe):.1f} per game), resupply "
                     f"{sum(r['kennzahlen'].get('angriff_nachschub', 0) for r in rows)}, wait to get stronger "
                     f"{sum(r['kennzahlen'].get('angriff_erst_ab', 0) for r in rows)}")
        lines.append("  launched: " + merge("angriff_los"))
        lines.append("  end: " + merge("angriff_enden"))
    vt = [r["kennzahlen"].get("verteidigung", 0) for r in rows]
    if any(vt):
        lines.append(f"Base defense of the new AI: {sum(vt) / len(vt):.1f} commands per game")
    bau = [r["kennzahlen"].get("bau_einheiten", 0) for r in rows]
    if any(bau) or any(r["kennzahlen"].get("bau_upgrades", 0) for r in rows):
        lines.append(f"Late game (new AI, per game): {sum(bau) / len(bau):.1f} units and "
                     f"{sum(r['kennzahlen'].get('bau_upgrades', 0) for r in rows) / len(rows):.1f} upgrades bought on its own, "
                     f"{sum(r['kennzahlen'].get('bau_kosten', 0) for r in rows) / len(rows):.0f} money, of which by counter rating "
                     f"{sum(r['kennzahlen'].get('bau_konter', 0) for r in rows)} of {sum(bau)} units; "
                     f"{sum(r['kennzahlen'].get('bau_fabriken', 0) for r in rows) / len(rows):.1f} additional factories")
    gm = [r["kennzahlen"]["geld_spaet"] for r in rows if r["kennzahlen"].get("geld_spaet")]
    if gm:
        n_lines = sum(g["lines"] for g in gm)

        def wavg(k):
            return sum(g[k] * g["lines"] for g in gm) / n_lines
        lines.append(f"Money of the new AI from minute 20 ({n_lines} player-minutes, mean per minute): balance {wavg('money'):.0f}, "
                     f"free {wavg('free'):.0f}, kept for a factory {wavg('reserve'):.0f}, income {wavg('income'):.0f}, spent {wavg('spent'):.0f}, harvesters "
                     f"{wavg('harvesters'):.1f}, gather rate {wavg('gather_rate'):.0f}")
        lines.append("  orders per minute: " + ", ".join(
            f"{k} {wavg(k):.0f}" for k in ("unit", "upgrade", "defence", "factory", "economy", "worker", "other")))
    wi = [r["kennzahlen"].get("wirtschaft", {}) for r in rows]
    if any(sum(w.values()) for w in wi):
        lines.append("Economy of the new AI (total): " + ", ".join(
            f"{k} {sum(w.get(k, 0) for w in wi)}" for k in ("ausbau", "bau", "hacker", "vorlauf", "technik", "eingenommen", "technik_upgrade")))
    sp = [r["kennzahlen"].get("einnahmen_25_30") for r in rows if r["kennzahlen"].get("einnahmen_25_30")]
    if sp:
        for art, label in (("1", "new AI"), ("0", "classic AI")):
            vals = [s[art] for s in sp if art in s]
            if vals:
                lines.append(f"Income minute 25 to 30 ({label}, per alliance, {len(vals)} games over 30 min): "
                             f"mean {sum(vals) / len(vals):.0f}")
    ab = [r["kennzahlen"].get("einnahmen_ab_30") for r in rows if r["kennzahlen"].get("einnahmen_ab_30")]
    if ab:
        for art, label in (("1", "new AI"), ("0", "classic AI")):
            vals = [s[art] for s in ab if art in s]
            if vals:
                lines.append(f"Income per minute from minute 30 ({label}, per alliance, {len(vals)} games): "
                             f"mean {sum(vals) / len(vals):.0f}")
    rz = [r["kennzahlen"].get("rueckzug", [0, 0, 0, 0, 0]) for r in rows]
    if any(x[0] for x in rz):
        s = [sum(x[i] for x in rz) for i in range(5)]
        lines.append(f"Retreat of damaged units (new AI, per game): {s[0] / len(rows):.1f} units, value "
                     f"{s[1] / len(rows):.0f}; to the workshop {s[2]}, to healing {s[3]}, home {s[4]} (total)")
    pt = [r["kennzahlen"].get("planer") for r in rows if r["kennzahlen"].get("planer")]
    if pt:
        def pm(k):
            return sum(p[k] for p in pt) / len(pt)
        lines.append(f"Planner of the new AI (per plan and AI, mean over {len(pt)} games): {pm('objekte'):.0f} objects, "
                     f"snapshot {pm('schnappschuss_us'):.0f} us, computing {pm('rechnen_us'):.0f} us, "
                     f"waiting at the handover {pm('warten_us'):.0f} us")
    ad = {}
    for r in rows:
        for g, (n, dauer, wert) in (r["kennzahlen"].get("angriff_dauer") or {}).items():
            e = ad.setdefault(g, [0, 0, 0])
            e[0] += n
            e[1] += dauer
            e[2] += wert
    if ad:
        lines.append("Attacks by end (count, mean duration s, mean value at the end): " + ", ".join(
            f"{g} {e[0]} ({e[1] / e[0]:.0f} s, {e[2] / e[0]:.0f})" for g, e in sorted(ad.items(), key=lambda x: -x[1][0])))
    zi = sum(r["kennzahlen"].get("ziele", 0) for r in rows)
    sw = sum(r["kennzahlen"].get("superwaffe", 0) for r in rows)
    if zi or sw:
        lines.append(f"Target changes by planner (KIZIEL): {zi} ({zi / len(rows):.1f} per game); superweapon targets (KISUPERWAFFE): {sw}")
    uf = {}
    for r in rows:
        for k, v in (r["kennzahlen"].get("ueberfall") or {}).items():
            uf[k] = uf.get(k, 0) + v
    if uf:
        lines.append("Raids (KIUEBERFALL, total): " + ", ".join(f"{k} {v}" for k, v in sorted(uf.items(), key=lambda x: -x[1])))
    gf = {}
    for r in rows:
        for k, v in (r["kennzahlen"].get("gefecht") or {}).items():
            gf[k] = gf.get(k, 0) + v
    if any(gf.values()):
        lines.append(f"Combat control (KIGEFECHT, per game): focus commands {gf.get('fokus', 0) / len(rows):.0f}, "
                     f"distance {gf.get('abstand', 0) / len(rows):.0f}, spread units {gf.get('verteilt', 0) / len(rows):.0f} "
                     f"({gf.get('verteilen', 0)} times spread)")
    if any(r["kennzahlen"].get("fokus") for r in rows):
        lines.append("Opponent choice of the new AI (changes by reason): " + merge("fokus"))
    for art, label in (("1", "new AI"), ("0", "classic AI")):
        same = [0, 0]
        for r in rows:
            g = r["kennzahlen"].get("gleich", {}).get(art)
            if g:
                same[0] += g[0]
                same[1] += g[1]
        if same[1]:
            lines.append(f"Same opponent in the alliance ({label}): {100.0 * same[0] / same[1]:.0f} % of the measuring points ({same[0]}/{same[1]})")
    # mirrored pairs: same map and same seed
    pairs = {}
    for r in rows:
        pairs.setdefault((r["karte"], r["seed"]), []).append(r)
    both = sum(1 for p in pairs.values() if len(p) == 2 and all(x["kennzahlen"]["sieger_art"] == 1 for x in p))
    none = sum(1 for p in pairs.values() if len(p) == 2 and all(x["kennzahlen"]["sieger_art"] == 0 for x in p))
    split = sum(1 for p in pairs.values() if len(p) == 2) - both - none
    lines.append(f"Mirrored pairs: new AI wins both {both}, classic both {none}, split/open {split}")
    lines.append("")
    lines.append("Map                    Seed  Assignment    Winner  Length  Help   Atk   Exit")
    for r in sorted(rows, key=lambda x: (x["karte"], x["seed"], x["ki"])):
        k = r["kennzahlen"]
        sieger = {1: "neu", 0: "klass.", None: "-"}.get(k["sieger_art"], str(k["sieger_art"]))
        dauer = f"{r['endframe'] / 1800.0:5.1f}m" if r.get("endframe") else f">{r['letzter_frame'] / 1800.0:4.1f}m"
        lines.append(f"{r['karte'][:22]:22} {r['seed']:4}  {r['ki']:13} {sieger:7} {dauer:7} {k['hilfe_einsaetze']:5} "
                     f"{k.get('angriffe', 0):5}  {r['exit']}")
    return "\n".join(lines)


# ------------------------------------------------------------------------------------------------
def cmd_lauf(a):
    res = run_match(a, a.karte, a.ki, a.seed, a.out, f"{safe(a.karte)}-s{a.seed}-{safe(a.ki)}")
    res["kennzahlen"] = summarize_match(res)
    with open(os.path.join(a.out, "ergebnisse.jsonl"), "a", encoding="utf-8") as f:
        f.write(json.dumps(res) + "\n")
    print(summary([res]))
    return 0 if res["exit"] == 0 else 1


def cmd_serie(a):
    os.makedirs(a.out, exist_ok=True)
    jsonl = os.path.join(a.out, "ergebnisse.jsonl")
    done = set()
    rows = []
    if os.path.isfile(jsonl):
        for line in open(jsonl, encoding="utf-8"):
            r = json.loads(line)
            rows.append(r)
            done.add((r["karte"], r["seed"], r["ki"]))
    todo = [(karte, seed, ki) for karte in a.karten for seed in a.seeds for ki in a.belegungen
            if (karte, seed, ki) not in done]
    lock = threading.Lock()

    def one(job):
        karte, seed, ki = job
        with lock:
            print(f"[{time.strftime('%H:%M:%S')}] {karte} Seed {seed} {ki} ...", flush=True)
        res = run_match(a, karte, ki, seed, a.out, f"{safe(karte)}-s{seed}-{safe(ki)}")
        res["kennzahlen"] = summarize_match(res)
        res["label"] = a.label
        k = res["kennzahlen"]
        with lock:
            print(f"    {karte} seed {seed} {ki}: winner {k['sieger_art']}, end {res['endframe']}, last frame "
                  f"{res['letzter_frame']}, help {k['hilfe_einsaetze']}, attacks {k['angriffe']}, exit {res['exit']}, "
                  f"{res['sekunden']} s", flush=True)
            with open(jsonl, "a", encoding="utf-8") as f:
                f.write(json.dumps(res) + "\n")
            rows.append(res)

    if a.parallel > 1:
        # In parallel without waiting for a free machine: -runner runs do not lock each other out.
        a.nicht_warten = True
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.parallel) as pool:
            list(pool.map(one, todo))
    else:
        for job in todo:
            one(job)
    text = summary(rows)
    with open(os.path.join(a.out, "zusammenfassung.txt"), "w", encoding="utf-8") as f:
        f.write(text + "\n")
    print(text)
    return 0


# ------------------------------------------------------------------------------------------------
# New AI with against new AI without some parts, in the same game
def parties_of(ki):
    """Slots (1 = first entry) per party of an assignment; a party is a team or a slot without one."""
    parties = {}
    for i, tok in enumerate(t.strip() for t in ki.split(",")):
        m = re.match(r"[A-Za-z](\d*)", tok)
        parties.setdefault(m.group(1) if m and m.group(1) not in ("", "0") else f"slot{i + 1}", []).append(i + 1)
    return list(parties.values())


def switch_error(res, slots):
    """Why the switches of a game cannot be trusted, otherwise None: one mask for the changed slots, another for the rest."""
    masks = {d.get("platz"): res.get("ohne_je", {}).get(p) for p, d in res["spieler"].items()}
    if not masks or None in masks.values():
        return "no AIOFF line for every player (is every player the new AI?)"
    if any(m[0] < 0 for m in masks.values()):
        return "unknown part name, or the program does not know switches per slot"
    changed = {tuple(m) for s, m in masks.items() if s in slots}
    rest = {tuple(m) for s, m in masks.items() if s not in slots}
    if len(changed) != 1 or len(rest) != 1 or changed == rest:
        return "the parts do not differ between the sides (already off by default?)"
    return None


def compare_match(res, slots):
    """Winner and figures of the changed side (slots) and of the unchanged one."""
    winner = None
    if res.get("sieg") and res["sieg"]["sieger"]:
        sides = {w["platz"] in slots for w in res["sieg"]["sieger"]}
        winner = None if len(sides) != 1 else ("changed" if sides.pop() else "standard")
    out = {"winner": winner}
    for side in ("changed", "standard"):
        players = {int(p): d for p, d in res["spieler"].items() if (d.get("platz") in slots) == (side == "changed")}
        attacks = [h for h in res.get("angriff", []) if h["spieler"] in players]
        out[side] = {"army": sum(d.get("armeewert", 0) for d in players.values()),
                     "destroyed": sum(d.get("zerstoert_e", 0) + d.get("zerstoert_g", 0) for d in players.values()),
                     "lost": sum(d.get("verloren_e", 0) + d.get("verloren_g", 0) for d in players.values()),
                     "launched": sum(1 for h in attacks if h["was"] == "los"),
                     "ended": sum(1 for h in attacks if h["was"] == "ende"),
                     "forecast": sum(1 for h in attacks if h["was"] == "ende" and h["rest"].split()[:1] in (["forecast"], ["prognose"]))}
    return out


def sign_test(a, b):
    """Two-sided probability of a split at least this uneven between equal sides."""
    n = a + b
    return min(1.0, 2.0 * sum(math.comb(n, k) for k in range(min(a, b) + 1)) / 2.0 ** n) if n else 1.0


def compare_summary(rows, what):
    good = [r for r in rows if not r.get("schalterfehler") and r["exit"] == 0]
    c = {k: sum(1 for r in good if r["vergleich"]["winner"] == k) for k in ("changed", "standard", None)}
    lines = [f"Changed side: {what}. Games: {len(rows)}, usable {len(good)}",
             f"Wins: changed {c['changed']}, standard {c['standard']}, open {c[None]}"
             f" (chance of such a split between equal sides: {100.0 * sign_test(c['changed'], c['standard']):.0f} %)"]
    # A start position decides many games: the pairs in which the same side wins from both positions tell more.
    pairs = {}
    for r in good:
        pairs.setdefault((r["karte"], r["seed"], r["ki"]), []).append(r["vergleich"]["winner"])
    full = [sorted(map(str, w)) for w in pairs.values() if len(w) == 2]
    both = {k: sum(1 for w in full if w == [k, k]) for k in ("changed", "standard")}
    lines.append(f"Mirrored pairs: {len(full)}, won twice by changed {both['changed']}, by standard {both['standard']}")
    if good:
        lines.append(f"{'mean per game':14}{'army':>9}{'destroyed':>11}{'lost':>9}{'launched':>10}{'ended':>8}{'forecast':>10}")
        for side in ("changed", "standard"):
            m = {k: sum(r["vergleich"][side][k] for r in good) / len(good) for k in ("army", "destroyed", "lost", "launched", "ended", "forecast")}
            lines.append(f"{side:14}{m['army']:9.0f}{m['destroyed']:11.1f}{m['lost']:9.1f}{m['launched']:10.1f}{m['ended']:8.1f}{m['forecast']:10.1f}")
    for r in rows:
        if r.get("schalterfehler") or r["exit"] != 0:
            lines.append(f"NOT USED {r['karte']} seed {r['seed']} slots {r['plaetze']}: exit {r['exit']}, {r.get('schalterfehler') or 'game failed'}")
    return "\n".join(lines)


def cmd_vergleich(a):
    parties = parties_of(a.ki)
    if len(parties) != 2 or len(a.ki.split(",")) > 7 or any(t.strip()[:1].upper() not in ("N", "M", "E") for t in a.ki.split(",")):
        print("--ki needs two parties of the new AI (N, M, E) with at most 7 players")
        return 2
    if ":" in a.aus + a.an or not a.aus + a.an:
        print("--aus or --an needs a list of parts without slot numbers")
        return 2
    what = " ".join(x for x in (f"-aiOff {a.aus}" if a.aus else "", f"-aiOn {a.an}" if a.an else "") if x)
    os.makedirs(a.out, exist_ok=True)
    jsonl = os.path.join(a.out, "vergleich.jsonl")
    rows = [json.loads(l) for l in open(jsonl, encoding="utf-8") if l.strip()] if os.path.isfile(jsonl) else []
    if any(r["teile"] != what for r in rows):
        print(f"{jsonl} holds games with other parts; use another --out")
        return 2
    done = {(r["karte"], r["seed"], r["ki"], tuple(r["plaetze"])) for r in rows}
    todo = [(k, s, p) for k in a.karten for s in a.seeds for p in parties if (k, s, a.ki, tuple(p)) not in done]
    lock = threading.Lock()

    def one(job):
        karte, seed, slots = job
        extra = [x for s in slots for x in ((["-aiOff", f"{s}:{a.aus}"] if a.aus else []) + (["-aiOn", f"{s}:{a.an}"] if a.an else []))]
        run = argparse.Namespace(**{**vars(a), "extra": extra + list(a.extra or [])})
        res = run_match(run, karte, a.ki, seed, a.out, f"{safe(karte)}-s{seed}-{safe(a.ki)}-p{''.join(map(str, slots))}")
        res.update({"teile": what, "plaetze": slots, "schalterfehler": switch_error(res, slots), "vergleich": compare_match(res, slots)})
        with lock:
            print(f"    {karte} seed {seed} changed slots {slots}: winner {res['vergleich']['winner']}, end {res['endframe']}, "
                  f"exit {res['exit']}, {res['sekunden']} s {res['schalterfehler'] or ''}", flush=True)
            with open(jsonl, "a", encoding="utf-8") as f:
                f.write(json.dumps(res) + "\n")
            rows.append(res)

    if a.parallel > 1:
        a.nicht_warten = True
        with concurrent.futures.ThreadPoolExecutor(max_workers=a.parallel) as pool:
            list(pool.map(one, todo))
    else:
        for job in todo:
            one(job)
    text = compare_summary(rows, what)
    with open(os.path.join(a.out, "vergleich.txt"), "w", encoding="utf-8") as f:
        f.write(text + "\n")
    print(text)
    return 1 if any(r.get("schalterfehler") or r["exit"] != 0 for r in rows) else 0


def cmd_auswertung(a):
    rows = [json.loads(l) for l in open(a.datei, encoding="utf-8") if l.strip()]
    for r in rows:
        if a.neu_einlesen and os.path.isfile(r.get("log", "")):
            keep = {k: r[k] for k in ("karte", "ki", "seed", "exit", "sekunden", "log") if k in r}
            r.clear()
            r.update(parse_log(keep["log"]))
            r.update(keep)
            r.pop("kennzahlen", None)
        if "kennzahlen" not in r:
            r["kennzahlen"] = summarize_match(r)
    print(summary(rows))
    return 0


def cmd_verlauf(a):
    """Time course per player from one or more logs (observation of the late game)."""
    step = a.minuten * 1800
    agg = {}	# minute -> Listen
    for path in a.logs:
        rows = []
        with open(path, "r", encoding="ascii", errors="replace") as f:
            for raw in f:
                m = KISTAT.match(legacy(raw.strip()))
                if m:
                    d = parse_kv(m.group(2))
                    d["frame"] = int(m.group(1))
                    rows.append(d)
        frames = sorted({r["frame"] for r in rows})
        if not a.nur_summe:
            print(f"== {os.path.basename(path)}")
            print("  min player side                kind team money army value units idle buildings opponent")
        for fr in frames:
            if fr % step:
                continue
            cur = [r for r in rows if r["frame"] == fr and not r.get("besiegt")]
            # same opponent in the team?
            by_team = {}
            for r in cur:
                by_team.setdefault(r.get("team"), []).append(r.get("gegner"))
            same = sum(1 for t, g in by_team.items() if t is not None and t >= 0 and len(g) >= 2 and len(set(g)) == 1)
            teams2 = sum(1 for t, g in by_team.items() if t is not None and t >= 0 and len(g) >= 2)
            e = agg.setdefault(fr // 1800, {"geld": [], "armeewert": [], "einheiten": [], "leer": [], "same": 0, "teams": 0})
            e["same"] += same
            e["teams"] += teams2
            for r in cur:
                e["geld"].append(r["geld"])
                e["armeewert"].append(r["armeewert"])
                e["einheiten"].append(r["einheiten"])
                e["leer"].append(r["leerlauf"] / r["einheiten"] if r["einheiten"] else 0.0)
                if not a.nur_summe:
                    print(f"  {fr // 1800:3} {r['spieler']:7} {str(r['seite'])[:20]:20} {r['art']:3} {r['team']:4} {r['geld']:6} "
                          f"{r['armeewert']:9} {r['einheiten']:9} {r['leerlauf']:8} {r['gebaeude']:8} {r.get('gegner', '?')}")
    print("Mean over all living players per point in time:")
    print("  min  n  geld   armeewert einheiten leerlauf% teams_mit_gleichem_gegner")
    for minute in sorted(agg):
        e = agg[minute]
        n = len(e["geld"])
        if not n:
            continue
        print(f"  {minute:3} {n:3} {sum(e['geld']) / n:6.0f} {sum(e['armeewert']) / n:9.0f} {sum(e['einheiten']) / n:9.1f} "
              f"{100.0 * sum(e['leer']) / n:8.0f} {e['same']}/{e['teams']}")
    return 0


BLOCK_GAP = 25 * 30		# lines of a waiting building come every 10 s; a longer gap ends the wait


def read_situation(path):
    """Waits for power, marches, aircraft and special powers from one log. Waits work with older logs too."""
    out = {"waits": [], "contact": [], "after": [], "air": {}, "powers": {}, "strikes": {}, "targets": {}, "missions": {}, "combined": [], "after_strike": [], "ages": [], "lists": {}, "plans": {}, "air_lost": 0, "air_destroyed": 0}
    struck = {}		# player -> the assault under way came after a strike
    open_waits = {}		# (player, building) -> [first frame, last frame, first balance, last balance]
    with open(path, "r", encoding="ascii", errors="replace") as f:
        for raw in f:
            raw = raw.strip()
            line = legacy(raw)
            m = KIWIRTSCHAFT.match(line)
            if m:
                words = m.group(4).split()
                if m.group(3) == "sperre" and words:
                    frame, key = int(m.group(1)), (int(m.group(2)), words[0])
                    balance = parse_kv(" ".join(words[1:])).get("bilanz", 0)
                    w = open_waits.get(key)
                    if w and frame - w[1] <= BLOCK_GAP:
                        w[1], w[3] = frame, balance
                    else:
                        if w:
                            out["waits"].append((key, w))
                        open_waits[key] = [frame, frame, balance, balance]
                continue
            m = KISUPERWAFFE.match(line)
            if m:
                name = re.search(r"special_power (\S+)", raw)
                if name and " wait " not in raw:
                    out["targets"][name.group(1)] = out["targets"].get(name.group(1), 0) + 1
                continue
            m = AIMARCH_CONTACT.match(raw)
            if m:
                out["contact"].append(parse_kv(m.group(3)))
                continue
            m = AIMARCH_AFTER.match(raw)
            if m:
                out["after"].append((int(m.group(4)), int(m.group(5))))
                if m.group(2) in struck:
                    out["after_strike"].append((struck.pop(m.group(2)), int(m.group(4)), int(m.group(5))))
                continue
            m = AICOMBINED.match(raw)
            if m:
                kv = parse_kv(m.group(3))
                out["combined"].append(kv)
                struck[m.group(2)] = kv.get("powers", 0) + kv.get("flights", 0) > 0
                continue
            m = AIINTEL.match(raw)
            if m:
                out["ages"].append(int(m.group(3)))
                continue
            m = AIBATTLEPLAN.match(raw)
            if m:
                key = ("first" if m.group(4) == "0" else "change", int(m.group(3)))
                out["plans"][key] = out["plans"].get(key, 0) + 1
                continue
            m = AISKILLS.match(raw)
            if m:
                if m.group(3) != m.group(4):
                    out["lists"][int(m.group(3))] = out["lists"].get(int(m.group(3)), 0) + 1
                continue
            m = AIAIR.match(raw)
            if m:
                out["air"].setdefault(int(m.group(2)), []).append(parse_kv(m.group(3)))
                continue
            m = AIAIRMISSION.match(raw)
            if m:
                words = m.group(4).split()
                word = words[0] if m.group(3) == "start" else words[1]
                if m.group(3) != "end" or word == "lost":
                    key = m.group(3) + " " + word if m.group(3) == "start" else word
                    out["missions"][key] = out["missions"].get(key, 0) + 1
                continue
            m = AIPOWERS.match(raw)
            if m:
                p = out["powers"].setdefault((int(m.group(2)), m.group(3)), [0, 0, 0])
                p[0] += int(m.group(4))
                p[1] = max(p[1], int(m.group(5)))
                p[2] += int(m.group(6))
                continue
            m = AISTRIKE.match(raw)
            if m:
                out["strikes"].setdefault((m.group(3), m.group(4)), []).append((int(m.group(5)), int(m.group(7))))
                continue
            m = AIR_LOSS.match(raw)
            if m:
                out["air_lost"] += int(m.group(1)) * int(m.group(2))
                out["air_destroyed"] += int(m.group(1)) * int(m.group(3))
    out["waits"] += list(open_waits.items())
    return out


def cmd_lage(a):
    """What holds the new AI back: waits for power, strung out marches, idle aircraft and unused special powers."""
    waits, contact, after, targets, powers, strikes, missions = {}, [], [], {}, {}, {}, {}
    combined, after_strike, ages, lists, plans = [], [], [], {}, {}
    minutes = sorties = aircraft = waiting = lost = destroyed = 0
    for path in a.logs:
        s = read_situation(path)
        for (player, building), (first, last, b0, b1) in s["waits"]:
            waits.setdefault(building, []).append((last - first) / 30.0)
            if a.einzeln:
                print(f"{os.path.basename(path)}: player {player} {building} waits for power from {first / 1800.0:.1f} to "
                      f"{last / 1800.0:.1f} min, balance {b0} -> {b1}")
        contact += s["contact"]
        after += s["after"]
        for name, n in s["targets"].items():
            targets[name] = targets.get(name, 0) + n
        for (_, name), (ready, longest, ended) in s["powers"].items():
            p = powers.setdefault(name, [0, 0, 0])
            p[0] += ready
            p[1] = max(p[1], longest)
            p[2] += ended
        combined += s["combined"]
        after_strike += s["after_strike"]
        ages += s["ages"]
        for key, n in s["plans"].items():
            plans[key] = plans.get(key, 0) + n
        for key, n in s["lists"].items():
            lists[key] = lists.get(key, 0) + n
        for key, n in s["missions"].items():
            missions[key] = missions.get(key, 0) + n
        for key, rows in s["strikes"].items():
            strikes.setdefault(key, []).extend(rows)
        for rows in s["air"].values():
            minutes += len(rows)
            sorties += sum(r.get("sorties", 0) for r in rows)
            aircraft += sum(r.get("aircraft", 0) for r in rows)
            waiting += sum(r.get("waiting", 0) for r in rows)
        lost += s["air_lost"]
        destroyed += s["air_destroyed"]
    print(f"Logs: {len(a.logs)}")
    print("Waits for power per building (count, median s, longest s):" + ("" if waits else " none"))
    for building, secs in sorted(waits.items(), key=lambda x: -max(x[1])):
        secs.sort()
        print(f"  {building}: {len(secs)}, {secs[len(secs) // 2]:.0f}, {secs[-1]:.0f}")
    if contact:
        near = sorted(c.get("near_front", 0) for c in contact)
        spread = sorted(c.get("spread", 0) for c in contact)
        print(f"Marches: {len(contact)}, value close to the front unit at the first contact: median {near[len(near) // 2]} %, "
              f"lowest quarter {near[len(near) // 4]} %; spread median {spread[len(spread) // 2]}")
    if after and sum(v for v, _ in after):
        print(f"Lost in the first 30 s after contact: {100.0 * sum(l for _, l in after) / sum(v for v, _ in after):.0f} % of the value")
    if ages:
        old = sorted(ages)
        print(f"Attacks: {len(ages)}, target last seen before the start: median {old[len(old) // 2]} s, never {sum(1 for a in ages if a < 0)}")
    if combined:
        with_strike = sum(1 for c in combined if c.get("powers", 0) + c.get("flights", 0) > 0)
        print(f"Combined assaults: {len(combined)}, after a strike {with_strike}, waited {sum(c.get('waited', 0) for c in combined) / len(combined):.0f} s on average")
    for kind, name in ((True, "after a strike"), (False, "without a strike")):
        rows = [(v, l) for k, v, l in after_strike if k == kind]
        if rows and sum(v for v, _ in rows):
            print(f"  lost in the first 30 s {name}: {100.0 * sum(l for _, l in rows) / sum(v for v, _ in rows):.0f} % of the value ({len(rows)} assaults)")
    if plans:
        names = {1: "bombardment", 2: "hold the line", 3: "search and destroy"}
        print("Battle plans: " + ", ".join(f"{k} {names.get(p, p)} {v}" for (k, p), v in sorted(plans.items())))
    if lists:
        print("Science lists chosen: " + ", ".join(f"{k}: {v}" for k, v in sorted(lists.items())))
    if minutes:
        print(f"Aircraft of the new AI: {aircraft / minutes:.1f} on average, {100.0 * waiting / max(1, aircraft):.0f} % waiting on the "
              f"ground, {10.0 * sorties / minutes:.1f} sorties per 10 min")
    if missions:
        print("Air missions of the command layer: " + ", ".join(f"{k} {v}" for k, v in sorted(missions.items(), key=lambda x: (not x[0].startswith("start"), -x[1]))))
    if lost or destroyed:
        print(f"Aircraft of all computer players: value lost {lost}, value destroyed {destroyed}")
    for name, (ready, longest, ended) in sorted(powers.items(), key=lambda x: -x[1][0]):
        print(f"  {name}: ready and unused {ready} s in total, longest {longest} s, ended {ended}")
    for (name, use), rows in sorted(strikes.items(), key=lambda x: -len(x[1])):
        print(f"  {name} ({use}): fired {len(rows)} times by the command layer, target value {sum(v for v, _ in rows) / len(rows):.0f}, "
              f"held {sum(h for _, h in rows) / len(rows):.0f} s on average")
    if targets:
        print("Targets given to the scripts: " + ", ".join(f"{k} {v}" for k, v in sorted(targets.items(), key=lambda x: -x[1])))
    return 0


URSACHEN_MINUTEN = (3, 5, 8, 10, 15, 20, 25, 30)


def match_series(path, kills=None):
    """KISTAT per frame: {frame: [lines]} from a log; KIVERLUST lines by kills, if given."""
    series = {}
    with open(path, "r", encoding="ascii", errors="replace") as f:
        for raw in f:
            line = legacy(raw.strip())
            m = KISTAT.match(line)
            if m:
                d = parse_kv(m.group(2))
                d["frame"] = int(m.group(1))
                series.setdefault(d["frame"], []).append(d)
                continue
            if kills is not None:
                m = KIVERLUST.match(line)
                if m:
                    kills.append({"frame": int(m.group(1)), "opfer": int(m.group(2)), "wert": int(m.group(4)),
                                  "gebaeude": m.group(5) == "1", "taeter": int(m.group(6)),
                                  "taeter_gebaeude": m.group(8) == "1", "ort": m.group(9)})
    return series


def alliance_sums(rows, art):
    """Sums of an alliance (all players of the AI kind art) at a measuring point."""
    keys = ("armeewert", "einheiten", "gebaeude", "einnahmen", "verloren_e", "verloren_g", "zerstoert_e", "zerstoert_g")
    out = {k: 0 for k in keys}
    for d in rows:
        if d.get("art") == art:
            for k in keys:
                out[k] += d.get(k, 0) if isinstance(d.get(k, 0), int) else 0
    return out


def analyse_match(row, neu=1, alt=0):
    """Course of a game new against classic AI: ratios per minute, tipping point, who falls first."""
    kills = []
    series = match_series(row["log"], kills)
    if not series:
        return None
    sieg = row.get("sieg")
    arts = {w["art"] for w in sieg["sieger"]} if sieg and sieg.get("sieger") else set()
    ausgang = "sieg" if arts == {neu} else ("niederlage" if arts == {alt} else "offen")
    frames = sorted(series)
    res = {"ausgang": ausgang, "karte": row.get("karte"), "seed": row.get("seed"), "ki": row.get("ki"),
           "ende_min": round(frames[-1] / 1800.0, 1), "minuten": {}}
    ratio_by_frame = []
    first_fall = None
    first_building_lost = {neu: None, alt: None}
    for fr in frames:
        rows = series[fr]
        n, k = alliance_sums(rows, neu), alliance_sums(rows, alt)
        ratio = (n["armeewert"] + 1.0) / (k["armeewert"] + 1.0)
        ratio_by_frame.append((fr, ratio))
        for a, sums in ((neu, n), (alt, k)):
            if first_building_lost[a] is None and sums["verloren_g"] > 0:
                first_building_lost[a] = round(fr / 1800.0, 1)
        if first_fall is None:
            fallen = [d for d in rows if d.get("besiegt")]
            if fallen:
                first_fall = {"min": round(fr / 1800.0, 1), "art": fallen[0].get("art")}
        if fr % 1800 == 0 and fr // 1800 in URSACHEN_MINUTEN:
            res["minuten"][fr // 1800] = {
                "armee": round(ratio, 2),
                "einnahmen": round((n["einnahmen"] + 1.0) / (k["einnahmen"] + 1.0), 2),
                "gebaeude": round((n["gebaeude"] + 1.0) / (k["gebaeude"] + 1.0), 2),
                "einheiten_tausch": round((n["zerstoert_e"] + 1.0) / (n["verloren_e"] + 1.0), 2)}
    # Tipping point: from when on the army ratio stays on the side of the later loser for good
    kipp = None
    if ausgang != "offen":
        good = (lambda r: r < 1.0) if ausgang == "niederlage" else (lambda r: r > 1.0)
        for fr, r in reversed(ratio_by_frame):
            if not good(r):
                break
            kipp = round(fr / 1800.0, 1)
    res["kipppunkt_min"] = kipp
    # Losses and kills of the new AI by place and perpetrator (units, by build cost), from KIVERLUST
    art_of = {}
    for rows in series.values():
        for d in rows:
            art_of[d["spieler"]] = d.get("art")
    # Separately before and after the tipping point: losses afterwards are often a consequence of the lost game (the winner
    # stands in the loser's base), losses before rather the cause. Without a tipping point, minute 12 counts.
    grenze = (kipp if kipp is not None else 12.0) * 1800
    verluste = {}
    for k in kills:
        if k["gebaeude"]:
            continue
        if art_of.get(k["opfer"]) == neu:
            key = ("verloren", k["ort"], "gebaeude" if k["taeter_gebaeude"] else "einheit")
        elif art_of.get(k["taeter"]) == neu and art_of.get(k["opfer"]) == alt:
            key = ("zerstoert", k["ort"], "gebaeude" if k["taeter_gebaeude"] else "einheit")
        else:
            continue
        zeit = "vorher" if k["frame"] < grenze else "nachher"
        verluste[key] = verluste.get(key, 0) + k["wert"]
        verluste[key + (zeit,)] = verluste.get(key + (zeit,), 0) + k["wert"]
    res["verluste"] = verluste
    res["zuerst_besiegt"] = first_fall
    res["erstes_gebaeude_verloren"] = {"neu": first_building_lost[neu], "klassisch": first_building_lost[alt]}
    return res


def cmd_ursachen(a):
    """Why does the new AI win or lose? Courses from the logs of existing series (no new games)."""
    import statistics
    games = []
    for datei in a.dateien:
        for line in open(datei, encoding="utf-8"):
            if not line.strip():
                continue
            r = json.loads(line)
            if not os.path.isfile(r.get("log", "")):
                continue
            g = analyse_match(r)
            if g:
                games.append(g)
    if not games:
        print("no logs found")
        return 1
    by = {}
    for g in games:
        by.setdefault(g["ausgang"], []).append(g)
    print(f"Games: {len(games)} -- " + ", ".join(f"{k} {len(v)}" for k, v in sorted(by.items())))

    def med(vals):
        vals = [v for v in vals if v is not None]
        return f"{statistics.median(vals):5.2f}" if vals else "    -"

    for key, title in (("armee", "Army value new/classic AI"), ("einnahmen", "Income (sum) new/classic AI"),
                       ("gebaeude", "buildings new/classic AI"), ("einheiten_tausch", "exchange of the new AI (destroyed/lost)")):
        print(f"\n{title}, Median je Minute:")
        print("  outcome     " + " ".join(f"{m:>5}" for m in URSACHEN_MINUTEN))
        for ausgang in ("sieg", "niederlage", "offen"):
            gs = by.get(ausgang, [])
            if gs:
                print(f"  {ausgang:11} " + " ".join(med([g["minuten"].get(m, {}).get(key) for g in gs]) for m in URSACHEN_MINUTEN))
    for ausgang in ("sieg", "niederlage"):
        gs = by.get(ausgang, [])
        if not gs:
            continue
        print(f"\n{ausgang}: duration median {med([g['ende_min'] for g in gs])} min, tipping point median "
              f"{med([g['kipppunkt_min'] for g in gs])} min")
        falls = [g["zuerst_besiegt"] for g in gs if g["zuerst_besiegt"]]
        neu_zuerst = sum(1 for f in falls if f["art"] == 1)
        print(f"  defeated first: new AI {neu_zuerst}, classic AI {len(falls) - neu_zuerst} (median minute "
              f"{med([f['min'] for f in falls])})")
        print(f"  first own building lost (median minute): new AI "
              f"{med([g['erstes_gebaeude_verloren']['neu'] for g in gs])}, classic AI "
              f"{med([g['erstes_gebaeude_verloren']['klassisch'] for g in gs])}")
    if any(g.get("verluste") for g in games):
        for zeit, titel in ((None, "total"), ("vorher", "before the tipping point (without a tipping point: before minute 12)"),
                            ("nachher", "from the tipping point")):
            print(f"\nUnits of the new AI by place, {titel} (build cost per game, mean; place from the victim's view):")
            print("  outcome     place         lost(by unit/building)  destroyed(the opponent)  exchange")
            suffix = (zeit,) if zeit else ()
            for ausgang in ("sieg", "niederlage"):
                gs = by.get(ausgang, [])
                if not gs:
                    continue
                for ort in ("eigene_basis", "feld", "feindbasis"):
                    lu = sum(g["verluste"].get(("verloren", ort, "einheit") + suffix, 0) for g in gs) / len(gs)
                    lb = sum(g["verluste"].get(("verloren", ort, "gebaeude") + suffix, 0) for g in gs) / len(gs)
                    # For the kills of the new AI the place is mirrored to the opponent's view.
                    opposite = {"eigene_basis": "feindbasis", "feindbasis": "eigene_basis", "feld": "feld"}[ort]
                    z = sum(g["verluste"].get(("zerstoert", opposite, t) + suffix, 0) for g in gs for t in ("einheit", "gebaeude")) / len(gs)
                    q = f"{z / (lu + lb):5.2f}" if lu + lb else "    -"
                    print(f"  {ausgang:11} {ort:13} {lu:8.0f} / {lb:8.0f}             {z:9.0f}            {q}")

    print("\nBy map and assignment (wins/defeats/open of the new AI):")
    cells = {}
    for g in games:
        c = cells.setdefault((g["karte"], g["ki"]), [0, 0, 0])
        c[("sieg", "niederlage", "offen").index(g["ausgang"])] += 1
    for (karte, ki), c in sorted(cells.items()):
        print(f"  {karte:30} {ki:14} {c[0]:3} / {c[1]:3} / {c[2]:3}")
    if a.einzeln:
        print("\nPer game (outcome, map, seed, end, tipping point, defeated first, army ratio at minute 5/10/15):")
        for g in games:
            arm = "/".join(str(g["minuten"].get(m, {}).get("armee", "-")) for m in (5, 10, 15))
            f = g["zuerst_besiegt"]
            print(f"  {g['ausgang']:10} {g['karte']} s{g['seed']} {g['ki']} ende {g['ende_min']} kipp {g['kipppunkt_min']} "
                  f"first {('new' if f and f['art'] == 1 else 'classic') + ' ' + str(f['min']) if f else '-'} army {arm}")
    return 0


# ------------------------------------------------------------------------------------------------
# Rating (Bradley-Terry, Elo scale)
def agent_of(letter, label):
    """Players of an assignment: the classic AI is the same across all versions, the new AI has its own per version."""
    if letter == "K":
        return "K"
    return f"{label}:{letter}" if label else letter


def match_teams(row):
    """(teams as {team number: [players]}, winning team or None) from assignment and KISIEG."""
    teams = {}
    for i, tok in enumerate(row["ki"].split(",")):
        tok = tok.strip()
        if not tok:
            continue
        team = tok[1:].rstrip("emb") or f"frei{i}"
        # Difficulty suffix (e/m/b, e.g. "K2e") belongs to the player: classic easy is not the anchor K.
        stufe = tok[-1] if len(tok) > 1 and tok[-1] in "em" else ""
        teams.setdefault(team, []).append(agent_of(tok[0], row.get("label", "")) + stufe)
    sieg = row.get("sieg")
    if not sieg or not sieg.get("sieger"):
        return teams, None
    # Winning team through the slot of the first winner (slot 1 is the first entry of the assignment)
    platz = sieg["sieger"][0]["platz"]
    toks = [t.strip() for t in row["ki"].split(",")]
    if not 1 <= platz <= len(toks):
        return teams, None
    tok = toks[platz - 1]
    return teams, (tok[1:].rstrip("emb") or f"frei{platz - 1}")


def bt_fit(games, agents, anchor, iters=2000, rate=2.0, prior=0.01):
    """games: list (winner players, loser players) as lists; team strength = mean of the ratings.

    The gradient is divided by the number of games: without that the step size at a few
    hundred games is larger than the curvature allows and the estimate oscillates (negative values
    despite predominant wins)."""
    import math
    r = {g: 0.0 for g in agents}
    scale = rate / max(1, len(games))
    for _ in range(iters):
        grad = {g: -2.0 * prior * r[g] for g in agents}
        for win, lose in games:
            d = sum(r[x] for x in win) / len(win) - sum(r[x] for x in lose) / len(lose)
            p = 1.0 / (1.0 + math.exp(-d))
            for x in win:
                grad[x] += (1.0 - p) / len(win)
            for x in lose:
                grad[x] -= (1.0 - p) / len(lose)
        for g in agents:
            r[g] += scale * grad[g]
        shift = r[anchor] if anchor in r else sum(r.values()) / len(r)
        for g in agents:
            r[g] -= shift
    return {g: v * 400.0 / math.log(10.0) for g, v in r.items()}


def cmd_elo(a):
    import random
    rows = []
    for path in a.dateien:
        rows += [json.loads(l) for l in open(path, encoding="utf-8") if l.strip()]
    games = []
    offen = 0
    for row in rows:
        teams, winner = match_teams(row)
        if winner is None or winner not in teams:
            offen += 1
            continue
        for team, members in teams.items():
            if team != winner:
                games.append((teams[winner], members))
    agents = sorted({x for g in games for side in g for x in side})
    if not games:
        print(f"no decided games ({offen} open)")
        return 1
    anchor = "K" if "K" in agents else agents[0]
    rating = bt_fit(games, agents, anchor)
    rng = random.Random(a.seed)
    boots = {g: [] for g in agents}
    for _ in range(a.bootstrap):
        sample = [games[rng.randrange(len(games))] for _ in games]
        present = sorted({x for g in sample for side in g for x in side})
        rb = bt_fit(sample, present, anchor if anchor in present else present[0], iters=600)
        for g in present:
            boots[g].append(rb[g])
    print(f"Games: {len(rows)}, decided {len(rows) - offen}, comparisons {len(games)}, zero point {anchor}")
    print("Spieler                         Elo     95 %-Intervall   Siege/Vergleiche")
    for g in sorted(agents, key=lambda x: -rating[x]):
        b = sorted(boots[g])
        lo = b[int(0.025 * len(b))] if b else float("nan")
        hi = b[min(len(b) - 1, int(0.975 * len(b)))] if b else float("nan")
        won = sum(1 for w, l in games if g in w)
        total = sum(1 for w, l in games if g in w or g in l)
        print(f"{g:30} {rating[g]:6.0f}   [{lo:6.0f}, {hi:6.0f}]   {won}/{total}")
    return 0


def cmd_planvergleich(a):
    """The KIPLAN lines of two runs of the same game must be equal (planner deterministic)."""
    def plans(path):
        with open(path, "r", encoding="ascii", errors="replace") as f:
            return [legacy(l.strip()) for l in f if l.startswith("AIPLAN ")]
    x, y = plans(a.a), plans(a.b)
    n = min(len(x), len(y))
    for i in range(n):
        if x[i] != y[i]:
            print(f"Difference in line {i + 1}:\n  {x[i]}\n  {y[i]}")
            return 1
    print(f"KIPLAN: {len(x)} and {len(y)} lines, the first {n} equal")
    if n == 0:
        return 1
    return 0 if len(x) == len(y) else 1


def safe(s):
    # "+" marks an AI tier ("N1+", "N1++"); keep it apart from plain Brutal in the file names.
    return re.sub(r"[^A-Za-z0-9]+", "_", s.replace("+", "p")).strip("_")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--exe", required=True, help="GZHNeoZH.exe or GZHNeo.exe (assets linked in the exe folder)")
    common.add_argument("--out", default="ki-runs", help="folder for logs and results")
    common.add_argument("--frames", type=int, default=108000, help="time limit in logic frames (30 = 1 s; default 60 min)")
    common.add_argument("--intervall", type=int, default=900, help="KISTAT every N logic frames (default 30 s)")
    common.add_argument("--timeout", type=int, default=3600, help="seconds per game")
    common.add_argument("--nicht-warten", action="store_true", help="do not wait for a free machine")
    common.add_argument("--slot", help="Python file with wait_free() (e.g. with a start lock), instead of the built-in wait function")
    common.add_argument("--extra", nargs=argparse.REMAINDER, help="further game parameters (give them last)")

    s = sub.add_parser("serie", parents=[common], help="mirrored series")
    s.add_argument("--karten", nargs="+", default=["Tournament Desert"])
    s.add_argument("--seeds", nargs="+", type=int, default=[1, 2, 3])
    s.add_argument("--belegungen", nargs="+", default=["N1,N1,K2,K2", "K1,K1,N2,N2"])
    s.add_argument("--label", default="", help="name of the version of the new AI for the rating (elo)")
    s.add_argument("--parallel", type=int, default=1,
                   help="so many games at the same time (-runner, without waiting for a free machine); do not load the machine fully")

    c = sub.add_parser("vergleich", parents=[common], help="new AI with against new AI without some parts, mirrored")
    c.add_argument("--karten", nargs="+", default=["Tournament Desert"])
    c.add_argument("--seeds", nargs="+", type=int, default=[1, 2, 3])
    c.add_argument("--ki", default="N1,N1,N2,N2", help="two parties of the new AI; each plays once with the changed parts")
    c.add_argument("--aus", default="", help="parts the changed side plays without (names of -aiOff)")
    c.add_argument("--an", default="", help="parts only the changed side plays with (names of -aiOn, for parts off by default)")
    c.add_argument("--parallel", type=int, default=1, help="as for serie")

    l = sub.add_parser("lauf", parents=[common], help="one game")
    l.add_argument("--karte", required=True)
    l.add_argument("--ki", default="K1,K1,K2,K2")
    l.add_argument("--seed", type=int, default=1)

    w = sub.add_parser("auswertung", help="summary from ergebnisse.jsonl")
    w.add_argument("datei")
    w.add_argument("--neu-einlesen", action="store_true", help="evaluate the logs again (after changes to the script)")

    v = sub.add_parser("verlauf", help="time course per player from logs (KISTAT)")
    v.add_argument("logs", nargs="+")
    v.add_argument("--minuten", type=int, default=5, help="step in game minutes")
    v.add_argument("--nur-summe", action="store_true", help="only the means over all logs")

    g = sub.add_parser("lage", help="waits for power, marches, aircraft and special powers from logs")
    g.add_argument("logs", nargs="+")
    g.add_argument("--einzeln", action="store_true", help="additionally one line per wait for power")

    u = sub.add_parser("ursachen", help="courses of won and lost games (new against classic AI)")
    u.add_argument("dateien", nargs="+", help="ergebnisse.jsonl of one or more series")
    u.add_argument("--einzeln", action="store_true", help="additionally one line per game")
    e = sub.add_parser("elo", help="Bradley-Terry rating from ergebnisse.jsonl (classic AI = 0)")
    e.add_argument("dateien", nargs="+")
    e.add_argument("--bootstrap", type=int, default=200, help="samples for the 95 %% interval")
    e.add_argument("--seed", type=int, default=1)

    pv = sub.add_parser("planvergleich", help="compare KIPLAN lines of two logs")
    pv.add_argument("a")
    pv.add_argument("b")

    a = ap.parse_args([x for x in sys.argv[1:] if x != ""])
    return {"serie": cmd_serie, "vergleich": cmd_vergleich, "lauf": cmd_lauf, "auswertung": cmd_auswertung, "verlauf": cmd_verlauf,
            "elo": cmd_elo, "planvergleich": cmd_planvergleich, "ursachen": cmd_ursachen, "lage": cmd_lage}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
