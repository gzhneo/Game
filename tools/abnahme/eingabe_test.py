#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Input check, fully automatic (Windows only).

Starts the game in a window with a skirmish (local player observer) and a test script. The commands
dragReal, wheelReal and keyReal send real window messages (WM_RBUTTONDOWN/WM_MOUSEMOVE/WM_RBUTTONUP,
WM_MOUSEWHEEL, WM_KEYDOWN/WM_KEYUP) through the input path of Win32Mouse and Win32Keyboard; scroll and wheel feed
test inputs behind this path. The lines "TESTSCRIPT ..." of the runner log (-crcLog) are evaluated.

Runs:
  A  normal: dragging with the right button to the right and left, wheel per notch and fine, Shift+arrow, plus the
     scroll measurement (key, edge, dragging 100 pixels)
  B  with -noRealInput: the same real inputs must do nothing, test inputs (scroll, wheel) still work
  C  only with --vergleich: the same scroll measurement with the build of main (exe) or from its log (.log)

Checks, table OK/ERROR/n/a in <out>/ergebnis.txt and on the console:
   1 Drag over the edge       the camera travels further while dragging than the visible ground width (window width) (n/a if the
                              focus was missing or lost)
   2 Pointer hidden           during dragging the pointer is hidden in every pass (n/a without focus)
   3 Pointer back             after releasing, the pointer is at the starting point, visible, no longer dragging
   4 Wheel per notch          coarse wheel (120): fine=0, two notches = two zoom steps
   5 Wheel continuous         fine wheel (30): fine=1, a part of a zoom step (0.1 to 0.5 steps)
   6 Wheel after fine         then one notch (120) is again about one zoom step (0.75 to 1.25)
   7 Real key                 Shift+arrow as a window message moves the camera
   8 realInputOff blocks      run B: dragging, wheel and key as a window message move nothing
   9 Test inputs work         run B: scroll and wheel keep working
  10 Scroll default           camera distance per tick for key, edge and dragging like main (at most 3 % off;
                              n/a without --vergleich)
  11 No crash                 exit code 0 of both runs, no line TESTSCRIPT ERROR

The real mouse inputs put the pointer in the middle of the window for about two seconds and back afterwards.
During the runs do not use the mouse and do not click another window: if the game window loses focus,
Windows aborts the dragging; checks 1 to 3 then report n/a instead of a result.

Call (from the root of the repo):
  python tools/abnahme/eingabe_test.py --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe
  python tools/abnahme/eingabe_test.py --exe ... --vergleich D:/main/build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe
Exit code 0 if no check reports ERROR.
"""
import argparse, ctypes, os, re, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

SCROLLRUN = ["scroll key right 30", "logic 10", "scroll key left 30", "logic 10",
            "scroll edge right 30", "logic 10", "scroll edge left 30", "logic 10",
            "scroll drag right 30 100", "logic 10", "scroll drag left 30 100", "logic 10"]
VORSPANN = ["game 30000", "logic 90", "scroll key right 1", "logic 10"]

LAUF_A = VORSPANN + SCROLLRUN + [
    "dragReal right 300 60", "logic 10", "dragReal left 300 60", "logic 10",
    "wheelReal 120 2", "wheelReal -120 2", "wheelReal 30 1", "wheelReal -30 1", "wheelReal 120 1", "wheelReal -120 1",
    "keyReal right 60", "logic 10", "keyReal left 60", "quit"]
LAUF_B = VORSPANN + [
    "dragReal right 150 40", "logic 10", "wheelReal 120 2", "keyReal right 60", "logic 10",
    "scroll key right 30", "logic 10", "wheel 2", "quit"]
LAUF_C = VORSPANN + SCROLLRUN + ["quit"]


def werte(zeile, kennung):
    i = zeile.find(kennung + " ")
    if i < 0:
        return None
    paare = (kv.split("=", 1) for kv in zeile[i + len(kennung) + 1:].split() if "=" in kv)
    return {k: v for k, v in paare}


def zeilen(log):
    if not os.path.isfile(log):
        return []
    with open(log, encoding="latin-1", errors="replace") as f:
        return [z.rstrip() for z in f if "TESTSCRIPT" in z]


def alle(log, kennung):
    return [w for w in (werte(z, kennung) for z in zeilen(log)) if w is not None]


def vordergrund(pid):
    """Asks Windows to bring the game window to the front. Nothing is forced (no focus stealing from the
    user); if Windows refuses, checks 2 and 3 stay n/a."""
    try:
        from tastatur_test import fenster_von
        hwnd = fenster_von(pid, frist=60)
        ctypes.windll.user32.SetForegroundWindow(hwnd)
    except Exception:
        pass


def starte(a, exe, name, befehle, extra, out):
    skript = os.path.join(out, f"{name}.txt")
    with open(skript, "w", encoding="ascii", newline="\r\n") as f:
        f.write("# Input check (tools/abnahme/eingabe_test.py)\n" + "\n".join(befehle) + "\n")
    log = os.path.join(out, f"{name}.log")
    if os.path.isfile(log):
        os.remove(log)
    exe = os.path.abspath(exe)
    xres, yres = a.res.split("x")
    cmd = [exe, "-win", "-xres", xres, "-yres", yres, "-quickstart", "-noaudio", "-settingsReadOnly",
           "-crcLog", log, "-testScript", skript, "-skirmish", a.map, "-skirmishAI", "2", "-skirmishSeed", "1"] + extra
    from slot import wait_free
    wait_free()
    print("Please do not use the mouse during the run (the game window needs the focus).", flush=True)
    print(f"Lauf {name}:", " ".join(f'"{c}"' if " " in c else c for c in cmd), flush=True)
    proc = subprocess.Popen(cmd, cwd=os.path.dirname(exe))
    threading.Thread(target=vordergrund, args=(proc.pid,), daemon=True).start()
    try:
        code = proc.wait(timeout=a.frist)
    except subprocess.TimeoutExpired:
        code = None
        print(f"Time limit {a.frist} s exceeded, PID {proc.pid} still running -- please check by hand")
    return code, log


def je_takt(log):
    """Camera distance per tick for every scroll kind (mean of both directions; the warm-up run does not count)."""
    summe = {}
    for w in alle(log, "SCROLLRUN"):
        if "kind" not in w or w.get("ticks") == "1":
            continue
        art = w["kind"] + (w["drag"] if w["kind"] == "drag" else "")
        summe.setdefault(art, []).append(float(w["world"]) / float(w["ticks"]))
    return {k: sum(v) / len(v) for k, v in summe.items()}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True, help="GZHNeo.exe or GZHNeoZH.exe of this branch")
    p.add_argument("--vergleich", help="exe of main (run C) or a runner log (.log) with its SCROLLRUN lines")
    p.add_argument("--map", default="Alpine Assault")
    p.add_argument("--res", default="1280x720")
    p.add_argument("--frist", type=int, default=600)
    p.add_argument("--out", default="render-out/eingabe_test")
    a = p.parse_args()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    ergebnis = []

    def pruefe(nummer, name, ok, text):
        ergebnis.append((nummer, name, "n/a" if ok is None else ("OK" if ok else "ERROR"), text))

    code_a, log_a = starte(a, a.exe, "A_normal", LAUF_A, [], out)
    code_b, log_b = starte(a, a.exe, "B_echteEingabeAus", LAUF_B, ["-noRealInput"], out)

    ziehen = alle(log_a, "DRAGREAL")
    if ziehen:
        weiter = all(int(w["dragged"]) and float(w["world"]) > float(w["across"]) for w in ziehen)
        fokus = all(int(w["focus"]) for w in ziehen)
        pruefe(1, "Drag over the edge", weiter if (weiter or fokus) else None,
               "; ".join(f"{w['dir']}: dragged {w['dragged']}, {float(w['world']):.0f} against visible {float(w['across']):.0f}" for w in ziehen)
               + ("" if fokus else " (window without focus or focus lost: restart without using the mouse)"))
        pruefe(2, "Pointer hidden", all(int(w["hidden"]) for w in ziehen) if fokus else None,
               "; ".join(f"{w['dir']}: hidden {w['hidden']}, focus {w['focus']}" for w in ziehen) + ("" if fokus else " (window without focus: check by hand)"))
        pruefe(3, "Pointer back", all(int(w["back"]) and int(w["visible"]) and not int(w["still_dragging"]) for w in ziehen) if fokus else None,
               "; ".join(f"{w['dir']}: back {w['back']} (distance {w['cursor']}), visible {w['visible']}, still dragging {w['still_dragging']}" for w in ziehen) + ("" if fokus else " (window without focus: check by hand)"))
    else:
        for n, name in ((1, "Drag over the edge"), (2, "Pointer hidden"), (3, "Pointer back")):
            pruefe(n, name, False, "no line DRAGREAL")

    rad = alle(log_a, "WHEELREAL")
    if len(rad) >= 6:
        d = [abs(float(w["zoom_after"]) - float(w["zoom_before"])) for w in rad]
        schritt = d[0] / 2 if d[0] > 0 else 0
        pruefe(4, "Wheel per notch", rad[0]["fine"] == "0" and schritt > 0,
               f"fine {rad[0]['fine']}, two notches {d[0]:.4f} (step {schritt:.4f})")
        anteil = d[2] / schritt if schritt else 0
        pruefe(5, "Wheel continuous", rad[2]["fine"] == "1" and 0.1 <= anteil <= 0.5,
               f"fine {rad[2]['fine']}, delta 30: {d[2]:.4f} = {anteil:.2f} steps")
        anteil = d[4] / schritt if schritt else 0
        pruefe(6, "Wheel after fine", 0.75 <= anteil <= 1.25, f"one notch afterwards: {d[4]:.4f} = {anteil:.2f} steps")
    else:
        for n, name in ((4, "Wheel per notch"), (5, "Wheel continuous"), (6, "Wheel after fine")):
            pruefe(n, name, False, f"{len(rad)} of 6 lines WHEELREAL")

    taste = alle(log_a, "KEYREAL")
    pruefe(7, "Real key", bool(taste) and all(float(w["world"]) > 1 for w in taste),
           "; ".join(f"{w['dir']}: {float(w['world']):.0f}" for w in taste) or "no line KEYREAL")

    zb, rb, tb = alle(log_b, "DRAGREAL"), alle(log_b, "WHEELREAL"), alle(log_b, "KEYREAL")
    gesperrt = bool(zb and rb and tb) and float(zb[0]["world"]) < 1 and not int(zb[0]["dragged"]) \
        and abs(float(rb[0]["zoom_after"]) - float(rb[0]["zoom_before"])) < 1e-4 and float(tb[0]["world"]) < 1
    pruefe(8, "realInputOff blocks", gesperrt,
           (f"drag {float(zb[0]['world']):.1f}, wheel {rb[0]['zoom_before']} -> {rb[0]['zoom_after']}, key {float(tb[0]['world']):.1f}")
           if zb and rb and tb else "lines missing")
    lauf_b = [w for w in alle(log_b, "SCROLLRUN") if "kind" in w and w.get("ticks") != "1"]
    rad_ok = [z for z in zeilen(log_b) if " wheel 2 zoom " in z]
    zoom_b = float(rad_ok[0].split(" zoom ")[1].split()[0]) if rad_ok else None
    wirkt = bool(lauf_b) and float(lauf_b[0]["world"]) > 1 and zoom_b is not None and rb and abs(zoom_b - float(rb[0]["zoom_after"])) > 1e-4
    pruefe(9, "Test inputs work", wirkt,
           (f"scroll {float(lauf_b[0]['world']):.0f}, wheel zoom {rb[0]['zoom_after'] if rb else '?'} -> {zoom_b}") if lauf_b else "no line SCROLLRUN")

    jetzt = je_takt(log_a)
    if a.vergleich:
        if a.vergleich.lower().endswith(".log"):
            log_c, code_c = a.vergleich, 0
        else:
            code_c, log_c = starte(a, a.vergleich, "C_main", LAUF_C, [], out)
        vorher = je_takt(log_c)
        teile, ok = [], bool(vorher) and code_c == 0
        for art in sorted(jetzt):
            if art not in vorher or vorher[art] == 0:
                ok = False
                teile.append(f"{art}: main missing")
                continue
            abw = jetzt[art] / vorher[art] - 1
            ok = ok and abs(abw) <= 0.03
            teile.append(f"{art}: {jetzt[art]:.2f} against {vorher[art]:.2f} ({abw * 100:+.1f} %)")
        pruefe(10, "Scroll default", ok, "; ".join(teile))
    else:
        pruefe(10, "Scroll default", None, "without --vergleich; per tick: " + ", ".join(f"{k} {v:.2f}" for k, v in sorted(jetzt.items())))

    fehler = [z for z in zeilen(log_a) + zeilen(log_b) if "TESTSCRIPT ERROR" in z]
    pruefe(11, "No crash", code_a == 0 and code_b == 0 and not fehler,
           f"Exit codes {code_a}, {code_b}; ERROR lines {len(fehler)}" + (f" ({fehler[0]})" if fehler else ""))

    text = [f"Input check {time.strftime('%Y-%m-%d %H:%M')}, {os.path.abspath(a.exe)}", "",
            f"{'No':>2}  {'Check':24}  Result    Details"]
    text += [f"{n:2}  {name:24}  {zustand:8}  {t}" for n, name, zustand, t in ergebnis]
    zahl = sum(1 for e in ergebnis if e[2] == "ERROR")
    text += ["", f"{zahl} ERROR, {sum(1 for e in ergebnis if e[2] == 'OK')} OK, {sum(1 for e in ergebnis if e[2] == 'n/a')} n/a",
             "By hand only: feel of the mouse (acceleration, stutter), touchpad and side wheel, several screens,",
             "fullscreen and borderless (pointer capture), DPI change, pointer size, IME."]
    with open(os.path.join(out, "ergebnis.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(text) + "\n")
    print("\n".join(text))
    print(f"Ergebnis: {os.path.join(out, 'ergebnis.txt')}")
    return 1 if zahl else 0


if __name__ == "__main__":
    sys.exit(main())
