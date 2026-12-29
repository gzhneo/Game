#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Keyboard live test: key presses as window messages to the own game window.

The game reads the keyboard from WM_KEYDOWN/WM_KEYUP/WM_SYSKEY* (Win32Keyboard) instead of through
DirectInput. So keys can be sent here with PostMessage to exactly the window of the started game
-- no global SendInput, other windows (and the user at the machine) get nothing. Evidence is
window images (PrintWindow, also when the window is covered) and the game log.

Two runs per game, each with -testScript (Code/GameEngine/GameClient/TestScript.cpp), which drives the menus
and writes "log TASTE_..." at fixed places; this script waits for the line and then acts:

  `menue`  main menu (image), multiplayer submenu (image: no "Online" button any more), LAN lobby:
           into the chat field "Tast", umlauts through WM_CHAR (the path for text input and IME, unchanged),
           backspace (key code), Enter (key code) -- the chat line must appear in the image.
  `partie` skirmish as observer (-skirmish, -testAids): hold the right arrow key, the camera
           moves (images differ); loss of focus (WM_KILLFOCUS) -- the camera must stop,
           although no release came (no stuck key). Then press and release the left arrow.
           Alt+M (WM_SYSKEYDOWN, Alt modifier): the test aids side bar opens.
           The camera check runs only in Generals: Zero Hour binds the arrow keys to unit selection.

Usage (Git Bash, root of the repository):
  python tools/abnahme/tastatur_test.py --exe build-x64/Generals/Code/Main/Debug/GZHNeo.exe --out tastatur-out/generals
Exit code 0 = all checks passed. Before every start the script waits for the game start queue
(slot.py). Images and log end up in --out.
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import time

HIER = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HIER)
from slot import wait_free  # noqa: E402

try:
    from PIL import Image, ImageChops, ImageStat
except ImportError:  # pragma: no cover
    Image = None

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP = 0x0100, 0x0101, 0x0104, 0x0105
WM_CHAR, WM_KILLFOCUS, WM_SETFOCUS = 0x0102, 0x0008, 0x0007
PW_RENDERFULLCONTENT = 2

# virtual key, scan code (set 1), extended
TASTEN = {
    "RIGHT": (0x27, 0x4D, True), "LEFT": (0x25, 0x4B, True), "RETURN": (0x0D, 0x1C, False),
    "BACK": (0x08, 0x0E, False), "LMENU": (0x12, 0x38, False), "M": (0x4D, 0x32, False),
    "T": (0x54, 0x14, False), "A": (0x41, 0x1E, False), "S": (0x53, 0x1F, False),
    "X": (0x58, 0x2D, False),
}

# "camera stands": after release the camera coasts to a stop (measured a good 1 pixel of the minimap in
# 1.5 s); a stuck key, by contrast, keeps moving at about 100 pixels per second.
STEHT_PX = 5.0

FENSTER = ["-win", "-xres", "800", "-yres", "600", "-fixedTimeStep", "-multiInstance", "-ignoreAsserts", "-nologo"]

MENUE = """# tastatur_test.py: Menues, LAN-Lobby-Chat
mainMenu
wait 120
log TASTE_HAUPTMENUE
wait 400
clickIf MainMenu.wnd:ButtonMultiplayer
window MainMenu.wnd:ButtonNetwork
wait 60
log TASTE_MEHRSPIELER
wait 400
click MainMenu.wnd:ButtonNetwork
window LanLobbyMenu.wnd:ButtonHost
wait 120
click LanLobbyMenu.wnd:TextEntryChat
wait 30
log TASTE_LANLOBBY
wait 4000
log TASTE_LANLOBBY_ENDE
click LanLobbyMenu.wnd:ButtonBack
mainMenu
clickIf MainMenu.wnd:ButtonMultiBack
mainMenu
wait 60
quit
"""

PARTIE = """# tastatur_test.py: game as observer
game
logic 90
log TASTE_PARTIE
logic 1500
log TASTE_PARTIE_ENDE
quit
"""


class Fehler(Exception):
    pass


def fenster_von(pid, frist=120):
    gefunden = []

    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb(hwnd, _):
        p = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if p.value == pid and user32.IsWindowVisible(hwnd):
            name = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(hwnd, name, 64)
            if name.value == "Game Window":
                gefunden.append(hwnd)
        return True

    ende = time.time() + frist
    while time.time() < ende:
        gefunden.clear()
        user32.EnumWindows(cb, 0)
        if gefunden:
            return gefunden[0]
        time.sleep(0.5)
    raise Fehler("game window not found")


def bild(hwnd, pfad):
    """Window content via PrintWindow (works when covered too), as PNG."""
    r = wt.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    hdc = user32.GetDC(hwnd)
    mdc = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mdc, bmp)
    user32.PrintWindow(hwnd, mdc, PW_RENDERFULLCONTENT | 1)  # 1 = PW_CLIENTONLY

    class BMIH(ctypes.Structure):
        _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                    ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                    ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD),
                    ("biClrImportant", wt.DWORD)]
    bi = BMIH(ctypes.sizeof(BMIH), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bi), 0)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mdc)
    user32.ReleaseDC(hwnd, hdc)
    img = Image.frombuffer("RGBA", (w, h), buf, "raw", "BGRA", 0, 1).convert("RGB")
    img.save(pfad)
    return img


def unterschied(a, b, box=None):
    """mean deviation per channel (0..255) of two images, optionally only a section"""
    if box:
        a, b = a.crop(box), b.crop(box)
    d = ImageChops.difference(a, b)
    return sum(ImageStat.Stat(d).mean) / 3.0


def kamera(img):
    """x centre of the yellow view frame in the minimap (bottom left, 800x600), in pixels"""
    xs = []
    for y in range(440, 595):
        for x in range(5, 180):
            r, g, b = img.getpixel((x, y))
            if r > 190 and g > 170 and b < 90:
                xs.append(x)
    if len(xs) < 10:
        raise Fehler("view frame in the minimap not found")
    return sum(xs) / len(xs)


def taste(hwnd, name, runter, alt=False):
    vk, sc, ext = TASTEN[name]
    lp = 1 | (sc << 16) | ((1 << 24) if ext else 0) | ((1 << 29) if alt else 0)
    if not runter:
        lp |= (1 << 30) | (1 << 31)
    if alt:
        msg = WM_SYSKEYDOWN if runter else WM_SYSKEYUP
    else:
        msg = WM_KEYDOWN if runter else WM_KEYUP
    if not user32.PostMessageW(hwnd, msg, vk, lp):
        raise Fehler("PostMessage failed")


def tippe(hwnd, name, pause=0.08):
    taste(hwnd, name, True)
    time.sleep(pause)
    taste(hwnd, name, False)
    time.sleep(pause)


def zeichen(hwnd, text, pause=0.08):
    for ch in text:
        user32.PostMessageW(hwnd, WM_CHAR, ord(ch), 1)
        time.sleep(pause)


class Lauf:
    def __init__(self, exe, out, name, skript, extra):
        self.exe, self.out, self.name = os.path.abspath(exe), os.path.abspath(out), name
        self.skriptpfad = os.path.join(self.out, name + ".testablauf.txt")
        with open(self.skriptpfad, "w", encoding="utf-8") as f:
            f.write(skript)
        self.extra = extra
        self.proc = None
        self.log = None

    def start(self):
        wait_free()
        cmd = [self.exe] + FENSTER + ["-testScript", self.skriptpfad] + self.extra
        self.proc = subprocess.Popen(cmd, cwd=os.path.dirname(self.exe))
        self.log = os.path.join(os.path.dirname(self.exe), f"m{self.proc.pid}_DebugLogFileD.txt")
        self.hwnd = fenster_von(self.proc.pid)
        return self.hwnd

    def warte_auf(self, marke, frist=600):
        ende = time.time() + frist
        while time.time() < ende:
            if self.proc.poll() is not None:
                raise Fehler(f"game ended prematurely (exit {self.proc.returncode}) before {marke}")
            try:
                with open(self.log, "r", errors="replace") as f:
                    if "LOG " + marke in f.read():	# test sequence command "log": line "... LOG <text>"
                        return
            except OSError:
                pass
            time.sleep(0.25)
        raise Fehler(f"time limit while waiting for {marke}")

    def ende(self, frist=300):
        try:
            code = self.proc.wait(timeout=frist)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
            code = None
        ziel = os.path.join(self.out, self.name + ".log")
        if self.log and os.path.isfile(self.log):
            with open(self.log, "rb") as q, open(ziel, "wb") as z:
                z.write(q.read())
            vorsatz = f"m{self.proc.pid}_"
            exe_dir = os.path.dirname(self.exe)
            for f in os.listdir(exe_dir):
                if f.startswith(vorsatz):
                    try:
                        os.remove(os.path.join(exe_dir, f))
                    except OSError:
                        pass
        return code


def pruefe(ergebnisse, name, ok, text):
    ergebnisse.append((name, ok, text))
    print(("OK    " if ok else "ERROR ") + f" {name}: {text}", flush=True)


def lauf_menue(a, erg):
    lauf = Lauf(a.exe, a.out, "menue", MENUE, [])
    hwnd = lauf.start()
    try:
        lauf.warte_auf("TASTE_HAUPTMENUE")
        bild(hwnd, os.path.join(a.out, "menue_1_haupt.png"))
        lauf.warte_auf("TASTE_MEHRSPIELER")
        bild(hwnd, os.path.join(a.out, "menue_2_mehrspieler.png"))
        lauf.warte_auf("TASTE_LANLOBBY")
        time.sleep(1.0)
        vorher = bild(hwnd, os.path.join(a.out, "menue_3_lan_vorher.png"))
        # "Tast" as key presses (TranslateMessage makes WM_CHAR of them), umlauts directly as WM_CHAR
        for n in ("T", "A", "S", "T"):
            tippe(hwnd, n)
        zeichen(hwnd, " \u00e4\u00f6\u00fc\u00df\u00c4 x")
        tippe(hwnd, "BACK")       # backspace: remove the "x" again (key code KEY_BACKSPACE)
        zeichen(hwnd, "ok")
        time.sleep(0.5)
        getippt = bild(hwnd, os.path.join(a.out, "menue_4_lan_getippt.png"))
        tippe(hwnd, "RETURN")     # Enter: send the chat line (key code KEY_ENTER)
        time.sleep(1.5)
        nachher = bild(hwnd, os.path.join(a.out, "menue_5_lan_gesendet.png"))
        d1 = unterschied(vorher, getippt)
        d2 = unterschied(getippt, nachher)
        pruefe(erg, "Chat: input field shows text", d1 > 0.05, f"image deviation {d1:.3f}")
        pruefe(erg, "Chat: Enter sends (chat list/field changes)", d2 > 0.05, f"image deviation {d2:.3f}")
        lauf.warte_auf("TASTE_LANLOBBY_ENDE")
    finally:
        code = lauf.ende()
    pruefe(erg, "Menu run ends cleanly", code == 0, f"exit code {code}")
    with open(os.path.join(a.out, "menue.log"), "r", errors="replace") as f:
        log = f.read()
    pruefe(erg, "Log: keyboard without DirectInput", "Windows keyboard messages" in log,
           "line 'Keyboard initialized (Windows keyboard messages'")


def lauf_partie(a, erg):
    extra = ["-skirmish", a.map, "-skirmishAI", "2", "-skirmishSeed", "1", "-testAids"]
    lauf = Lauf(a.exe, a.out, "game", PARTIE, extra)
    hwnd = lauf.start()
    try:
        lauf.warte_auf("TASTE_PARTIE", frist=900)
        zh = "gzhneozh" in os.path.basename(a.exe).lower()
        if zh:
            # Zero Hour binds the arrow keys without a modifier to "select next/previous unit"
            # (CommandMap.ini of the language data), nothing scrolls there -- the camera check applies only
            # to Generals. Same as with DirectInput (data binding).
            pruefe(erg, "Camera by arrow key", True, "not applicable in Zero Hour (arrows = unit selection)")
            time.sleep(2.0)
        else:
            # camera position = centre of the yellow view frame in the minimap (independent of moving
            # units in the image). The observer camera starts at the right map edge in this game,
            # so first to the left.
            time.sleep(2.0)
            k0 = kamera(bild(hwnd, os.path.join(a.out, "partie_0_start.png")))
            taste(hwnd, "LEFT", True)
            time.sleep(0.3)
            k1 = kamera(bild(hwnd, os.path.join(a.out, "partie_1_links_gehalten.png")))
            time.sleep(0.3)
            k2 = kamera(bild(hwnd, os.path.join(a.out, "partie_2_links_gehalten.png")))
            pruefe(erg, "Left arrow held: camera moves", k1 < k0 - 2 and k2 < k1 - 2,
                   f"Minikarte x {k0:.1f} -> {k1:.1f} -> {k2:.1f}")
            # loss of focus without release: the key must not stick
            user32.PostMessageW(hwnd, WM_KILLFOCUS, 0, 0)
            time.sleep(0.5)
            k3 = kamera(bild(hwnd, os.path.join(a.out, "partie_3_fokus_weg.png")))
            time.sleep(1.5)
            k4 = kamera(bild(hwnd, os.path.join(a.out, "partie_4_fokus_weg.png")))
            pruefe(erg, "Loss of focus: camera stands (nothing sticks)", abs(k4 - k3) < STEHT_PX,
                   f"Minikarte x {k3:.1f} -> {k4:.1f}")
            user32.PostMessageW(hwnd, WM_SETFOCUS, 0, 0)
            taste(hwnd, "LEFT", False)   # late release: discarded (the key no longer counts as pressed)
            time.sleep(0.5)
            # press and release the right arrow: camera moves and stands afterwards
            taste(hwnd, "RIGHT", True)
            time.sleep(0.3)
            taste(hwnd, "RIGHT", False)
            time.sleep(0.5)
            k5 = kamera(bild(hwnd, os.path.join(a.out, "partie_5_rechts_los.png")))
            time.sleep(1.5)
            k6 = kamera(bild(hwnd, os.path.join(a.out, "partie_6_rechts_los.png")))
            pruefe(erg, "Right arrow: moved", k5 > k4 + 2, f"minimap x {k4:.1f} -> {k5:.1f}")
            pruefe(erg, "Right arrow released: camera stands", abs(k6 - k5) < STEHT_PX,
                   f"Minikarte x {k5:.1f} -> {k6:.1f}")
        # Alt+M (WM_SYSKEYDOWN): test aids side bar at the left edge
        links = (0, 60, 200, 420)
        b6 = bild(hwnd, os.path.join(a.out, "partie_6b_vor_alt_m.png"))
        taste(hwnd, "LMENU", True, alt=True)
        time.sleep(0.2)
        taste(hwnd, "M", True, alt=True)
        time.sleep(0.2)
        taste(hwnd, "M", False, alt=True)
        taste(hwnd, "LMENU", False, alt=False)
        time.sleep(1.5)
        b7 = bild(hwnd, os.path.join(a.out, "partie_7_alt_m.png"))
        pruefe(erg, "Alt+M: test aids bar opens", unterschied(b6, b7, links) > 3.0,
               f"deviation left {unterschied(b6, b7, links):.2f}")
        lauf.warte_auf("TASTE_PARTIE_ENDE", frist=900)
    finally:
        code = lauf.ende()
    pruefe(erg, "Game run ends cleanly", code == 0, f"exit code {code}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--out", default="tastatur-out")
    ap.add_argument("--map", default="Alpine Assault")
    ap.add_argument("--nur", choices=("menue", "game"))
    a = ap.parse_args()
    if Image is None:
        print("Pillow missing (pip install pillow)")
        return 2
    os.makedirs(a.out, exist_ok=True)
    erg = []
    for name, fn in (("menue", lauf_menue), ("game", lauf_partie)):
        if a.nur and a.nur != name:
            continue
        try:
            fn(a, erg)
        except Fehler as e:
            pruefe(erg, name, False, str(e))
    fehler = [e for e in erg if not e[1]]
    print(f"KEYBOARD_TEST_DONE {len(erg) - len(fehler)}/{len(erg)} passed")
    return 0 if not fehler else 1


if __name__ == "__main__":
    sys.exit(main())
