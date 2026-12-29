# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Painter of the interface pictures: buttons, panels, gadget parts, the control bar, symbols, the logo.

Every picture is drawn from smooth shapes (signed distance functions) in one look: dark blue-grey steel with cut corners
and an amber accent. pictures() lists all of them as name -> (width, height, paint function); gen_ui_art packs them
into textures. The names in capitals further down (FrameT, PowerPointG, SCVeter1 ...) are the ones the engine asks for.
Own design, standard library only.
"""
import math

INK = (12, 16, 19)
STEEL = ((74, 87, 94), (38, 46, 51))        # button from top to bottom
STEEL_HI = ((104, 121, 129), (54, 65, 71))
PLATE = ((50, 60, 66), (27, 33, 37))         # panel
EDGE = (118, 134, 140)
AMBER = (240, 172, 64)
LIGHT = (226, 232, 230)
RED, GREEN, YELLOW = (214, 70, 52), (92, 190, 96), (232, 200, 72)


class Pic:
    """RGBA picture, rows from the top."""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = bytearray(w * h * 4)

    def dot(self, x, y, c, a):
        """One pixel over the present one; a from 0 to 1."""
        if a <= 0.003:
            return
        o = (y * self.w + x) * 4
        p = self.px
        under = p[o + 3] / 255.0
        a = min(1.0, a)
        total = a + under * (1.0 - a)
        for k in range(3):
            p[o + k] = min(255, max(0, int((c[k] * a + p[o + k] * under * (1.0 - a)) / total + 0.5)))
        p[o + 3] = min(255, int(total * 255 + 0.5))

    def fade(self, top, bottom, alpha=1.0, x0=0, y0=0, x1=None, y1=None):
        """Opaque or see-through vertical gradient over a rectangle; replaces what was there."""
        x1, y1 = self.w if x1 is None else x1, self.h if y1 is None else y1
        for y in range(y0, y1):
            t = (y - y0) / max(1, y1 - y0 - 1)
            row = bytes([int(top[k] + (bottom[k] - top[k]) * t + 0.5) for k in range(3)] + [int(alpha * 255)])
            self.px[(y * self.w + x0) * 4:(y * self.w + x1) * 4] = row * (x1 - x0)

    def shape(self, dist, colour, alpha=1.0, box=None, line=0.0, glow=0.0):
        """Fills where dist(x, y) < 0 (smooth edge); line: only a line of that width along the edge; glow: a halo that far
        outwards. colour: a tuple or colour(x, y). box limits the pixels looked at."""
        x0, y0, x1, y1 = box or (0, 0, self.w, self.h)
        flat = None if callable(colour) else colour
        for y in range(max(0, int(y0)), min(self.h, int(math.ceil(y1)))):
            for x in range(max(0, int(x0)), min(self.w, int(math.ceil(x1)))):
                d = dist(x + 0.5, y + 0.5)
                if line:
                    a = 0.5 + line / 2 - abs(d)
                elif glow:
                    a = 1.0 if d <= 0 else max(0.0, 1 - d / glow) ** 2
                else:
                    a = 0.5 - d
                if a > 0:
                    self.dot(x, y, flat or colour(x + 0.5, y + 0.5), min(1.0, a) * alpha)

    def cut(self, x, y, w, h):
        out = Pic(w, h)
        for row in range(h):
            o = ((y + row) * self.w + x) * 4
            out.px[row * w * 4:(row + 1) * w * 4] = self.px[o:o + w * 4]
        return out

    def paste(self, other, x, y):
        for row in range(other.h):
            o = ((y + row) * self.w + x) * 4
            self.px[o:o + other.w * 4] = other.px[row * other.w * 4:(row + 1) * other.w * 4]

    def over(self, other, x, y, alpha=1.0):
        for yy in range(other.h):
            for xx in range(other.w):
                o = (yy * other.w + xx) * 4
                if other.px[o + 3] and 0 <= x + xx < self.w and 0 <= y + yy < self.h:
                    self.dot(x + xx, y + yy, other.px[o:o + 3], other.px[o + 3] / 255.0 * alpha)


# ---------------------------------------------------------------------------------------------
# Distances

def cutbox(x0, y0, x1, y1, cut=0.0, corners='abcd'):
    """Rectangle with cut corners; corners: a upper left, b upper right, c lower right, d lower left."""
    cx, cy, hx, hy = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2

    def dist(x, y):
        dx, dy = abs(x - cx) - hx, abs(y - cy) - hy
        d = max(dx, dy)
        if cut and ('a' if x < cx else 'b') + ('d' if x < cx else 'c') and (('a' if x < cx else 'b') if y < cy else ('d' if x < cx else 'c')) in corners:
            d = max(d, (dx + dy + cut) * 0.7071)
        return d
    return dist


def circle(cx, cy, r):
    return lambda x, y: math.hypot(x - cx, y - cy) - r


def stroke(points, width, closed=False):
    """A line through points with round joints."""
    pairs = list(zip(points, points[1:])) + ([(points[-1], points[0])] if closed else [])

    def dist(x, y):
        best = 1e9
        for (ax, ay), (bx, by) in pairs:
            ux, uy = bx - ax, by - ay
            n = ux * ux + uy * uy
            t = max(0.0, min(1.0, ((x - ax) * ux + (y - ay) * uy) / n)) if n else 0.0
            best = min(best, math.hypot(x - ax - ux * t, y - ay - uy * t))
        return best - width / 2
    return dist


def polygon(points):
    pairs = list(zip(points, points[1:] + points[:1]))

    def dist(x, y):
        best, inside = 1e9, False
        for (ax, ay), (bx, by) in pairs:
            ux, uy = bx - ax, by - ay
            n = ux * ux + uy * uy
            t = max(0.0, min(1.0, ((x - ax) * ux + (y - ay) * uy) / n)) if n else 0.0
            best = min(best, math.hypot(x - ax - ux * t, y - ay - uy * t))
            if (ay > y) != (by > y) and x < ax + (y - ay) * ux / uy:
                inside = not inside
        return -best if inside else best
    return dist


def star(cx, cy, r, inner=0.42, points=5):
    return polygon([(cx + (r if k % 2 == 0 else r * inner) * math.sin(math.pi * k / points),
                     cy - (r if k % 2 == 0 else r * inner) * math.cos(math.pi * k / points)) for k in range(points * 2)])


def mix(a, b, t):
    return tuple(a[k] + (b[k] - a[k]) * t for k in range(3))


def shade(c, f):
    return tuple(min(255, max(0, v * f)) for v in c)


def down(top, bottom, y0, y1):
    """Colour that runs from top to bottom."""
    return lambda x, y: mix(top, bottom, max(0.0, min(1.0, (y - y0) / (y1 - y0))))


# ---------------------------------------------------------------------------------------------
# Buttons and gadget parts

BTN_END, BTN_MID, BTN_H = 12, 32, 32
STATES = 'NHPD'         # normal, mouse over, pushed or selected, disabled


def _plate(p, state, x0, y0, x1, y1, cut, corners='ac'):
    """A raised steel plate in one of the button states."""
    top, bottom = {'N': STEEL, 'H': STEEL_HI, 'P': ((44, 40, 30), (104, 78, 36)), 'D': ((46, 51, 54), (32, 36, 39))}[state]
    body = cutbox(x0 + 1, y0 + 1, x1 - 1, y1 - 1, cut, corners)
    p.shape(cutbox(x0, y0, x1, y1, cut, corners), INK, 0.9)
    p.shape(body, down(top, bottom, y0, y1), 0.72 if state == 'D' else 0.97)
    if state != 'D':
        inner = cutbox(x0 + 2, y0 + 2, x1 - 2, y1 - 2, cut, corners)
        p.shape(lambda x, y: max(abs(inner(x, y)) - 0.4, y - y0 - 4 if state != 'P' else y1 - 4 - y), LIGHT, 0.34)
    p.shape(cutbox(x0 + 1.5, y0 + 1.5, x1 - 1.5, y1 - 1.5, cut, corners), {'N': EDGE, 'H': AMBER, 'P': AMBER, 'D': (74, 82, 86)}[state],
            {'N': 0.65, 'H': 1.0, 'P': 0.9, 'D': 0.6}[state], line=1.0)


def button_strip(state):
    """One button of 2 x BTN_END + BTN_MID; the three pieces are cut from it."""
    w = 2 * BTN_END + BTN_MID
    p = Pic(w, BTN_H)
    _plate(p, state, 0, 0, w, BTN_H, 8)
    if state != 'D':
        mark = AMBER if state != 'P' else (255, 214, 130)
        p.shape(cutbox(5, 11, 7.5, BTN_H - 8), mark, 0.95 if state != 'N' else 0.75)
    return p


def _piece(state, piece):
    x, w = {'L': (0, BTN_END), 'M': (BTN_END, BTN_MID), 'R': (BTN_END + BTN_MID, BTN_END)}[piece]
    return lambda p: p.paste(button_strip(state).cut(x, 0, w, BTN_H), 0, 0)


def _arrow(p, cx, cy, r, turn, colour, alpha=1.0):
    """A triangle; turn 0 points up, 1 right, 2 down, 3 left."""
    c, s = [(1, 0), (0, 1), (-1, 0), (0, -1)][turn]
    pts = [(0, -r * 0.62), (r, r * 0.55), (-r, r * 0.55)]
    p.shape(polygon([(cx + x * c - y * s, cy + x * s + y * c) for x, y in pts]), colour, alpha)


def _small(state, turn):
    """Scroll and drop-down buttons: a plate with an arrow."""
    def paint(p):
        _plate(p, state, 0, 0, p.w, p.h, 4, 'ac')
        _arrow(p, p.w / 2, p.h / 2, p.w * 0.22, turn, {'N': LIGHT, 'H': AMBER, 'P': (255, 220, 140), 'D': (90, 98, 102)}[state])
    return paint


def _thumb(state):
    def paint(p):
        _plate(p, state, 0, 0, p.w, p.h, 3, 'abcd')
        for k in (-3, 0, 3):
            p.shape(cutbox(p.w * 0.3, p.h / 2 + k - 0.6, p.w * 0.7, p.h / 2 + k + 0.6), AMBER if state != 'D' else EDGE, 0.8)
    return paint


FIELD_W = {'L': 6, 'M': 16, 'S': 4, 'R': 6}


def _field(state, piece):
    """Sunk text field in pieces (left, middle, small middle, right)."""
    def paint(p):
        w = 40
        whole = Pic(w, p.h)
        whole.shape(cutbox(0, 0, w, p.h), {'N': (9, 13, 15), 'H': (16, 21, 23), 'D': (20, 24, 27)}[state], 0.9)
        whole.shape(cutbox(1, 1, w - 1, 3), (0, 0, 0), 0.55)
        whole.shape(cutbox(0.5, 0.5, w - 0.5, p.h - 0.5), {'N': (92, 105, 110), 'H': AMBER, 'D': (56, 63, 67)}[state], 0.95, line=1.0)
        x = {'L': 0, 'M': 12, 'S': 12, 'R': w - p.w}[piece]
        p.paste(whole.cut(x, 0, p.w, p.h), 0, 0)
    return paint


def _row(state, piece):
    """Selected line of a list."""
    def paint(p):
        c = {'N': (150, 104, 36), 'H': (176, 124, 46), 'D': (70, 72, 70)}[state]
        p.fade(shade(c, 1.15), shade(c, 0.7), 0.9)
        p.fade(shade(c, 1.5), shade(c, 1.5), 0.9, y1=1)
        if piece == 'L':
            p.fade(AMBER, AMBER, 1.0, x1=3)
    return paint


def _check(state, on):
    def paint(p):
        n = p.w
        p.shape(cutbox(1, 1, n - 1, n - 1, 4, 'ac'), (9, 13, 15), 0.95 if state != 'D' else 0.6)
        p.shape(cutbox(1.5, 1.5, n - 1.5, n - 1.5, 4, 'ac'), {'N': EDGE, 'H': AMBER, 'D': (66, 74, 78)}[state], 0.95, line=1.6)
        if on:
            tick = stroke([(n * 0.26, n * 0.52), (n * 0.44, n * 0.70), (n * 0.76, n * 0.30)], n * 0.14)
            c = AMBER if state != 'D' else (120, 112, 96)
            if state != 'D':
                p.shape(tick, c, 0.35, glow=5.0)
            p.shape(tick, c)
    return paint


def _segment(kind):
    """One segment of a slider: filled, empty, and the light behind them under the mouse."""
    def paint(p):
        if kind == 'light':
            p.shape(cutbox(2, 2, p.w - 2, p.h - 2, 3), AMBER, 0.30, glow=3.0)
            return
        p.shape(cutbox(2, 0, p.w - 2, p.h, 3, 'ac'), INK, 0.95)
        c = ((250, 196, 96), (186, 120, 34)) if kind == 'full' else ((40, 48, 52), (26, 31, 34))
        p.shape(cutbox(3, 1, p.w - 3, p.h - 1, 3, 'ac'), down(c[0], c[1], 0, p.h))
    return paint


def _bar_back(piece):
    def paint(p):
        whole = Pic(48, p.h)
        whole.shape(cutbox(0, 0, 48, p.h, 5, 'ac'), INK, 0.95)
        whole.shape(cutbox(1.5, 1.5, 46.5, p.h - 1.5, 5, 'ac'), EDGE, 0.7, line=1.0)
        whole.shape(cutbox(3, 4, 45, p.h - 4, 2, 'ac'), (20, 25, 28))
        p.paste(whole.cut({'L': 0, 'M': 16, 'S': 16, 'R': 48 - p.w}[piece], 0, p.w, p.h), 0, 0)
    return paint


def _bar_fill(colour):
    """Repeating piece of a progress bar: a slanted segment pattern."""
    def paint(p):
        p.fade(mix(colour, LIGHT, 0.45), shade(colour, 0.62))
        for y in range(p.h):
            for x in range(p.w):
                if (x + y // 2) % 8 == 0:
                    p.dot(x, y, INK, 0.45)
    return paint


# ---------------------------------------------------------------------------------------------
# Panels: a stretched plate with edges and corners laid over it (gen_wnd.frame)

def _noise(x, y):
    n = (x * 374761393 + y * 668265263) & 0xffffffff
    n = ((n ^ (n >> 13)) * 1274126177) & 0xffffffff
    return ((n ^ (n >> 16)) & 255) / 255.0 - 0.5


def _panel(top, bottom, alpha):
    def paint(p):
        for y in range(p.h):
            t = y / (p.h - 1)
            c = mix(top, bottom, t)
            for x in range(p.w):
                u = x / (p.w - 1) - 0.5
                f = 1.06 - 0.55 * u * u + 0.05 * _noise(x, y // 2) + 0.05 * _noise(x // 3, y)
                o = (y * p.w + x) * 4
                p.px[o:o + 4] = bytes([min(255, int(c[0] * f)), min(255, int(c[1] * f)), min(255, int(c[2] * f)), int(alpha * 255)])
    return paint


CORNER = 28             # size of the corner pieces and
RIM = 6                 # width of the edges, in units of the 800 x 600 layout; painted twice as large


def _corner(which):
    """Corner of a panel with a bracket; which as in cutbox."""
    def paint(p):
        n = p.w
        q = Pic(n, n)
        q.shape(lambda x, y: min(x, y) - RIM * 2, down((92, 105, 111), (48, 57, 62), 0, n))
        q.shape(lambda x, y: abs(min(x, y) - 1.0) - 1.0, INK)
        q.shape(lambda x, y: abs(min(x, y) - 3.2) - 0.6, LIGHT, 0.35)
        q.shape(lambda x, y: abs(min(x, y) - RIM * 2 + 1.0) - 1.2, INK, 0.85)
        q.shape(stroke([(RIM * 2 + 7, n - 8), (RIM * 2 + 7, RIM * 2 + 7), (n - 8, RIM * 2 + 7)], 3.4), AMBER, 0.9)
        q.shape(circle(RIM, RIM, 3.2), (150, 164, 168))
        q.shape(stroke([(RIM - 2, RIM + 2), (RIM + 2, RIM - 2)], 1.2), INK)
        for y in range(n):
            for x in range(n):
                sx = x if which in 'ad' else n - 1 - x
                sy = y if which in 'ab' else n - 1 - y
                p.px[(y * n + x) * 4:(y * n + x) * 4 + 4] = q.px[(sy * n + sx) * 4:(sy * n + sx) * 4 + 4]
    return paint


def _rim(which):
    """Straight edge (t, b, l, r): stretched along the panel."""
    def paint(p):
        deep = RIM * 2
        for y in range(p.h):
            for x in range(p.w):
                d = {'t': y, 'b': p.h - 1 - y, 'l': x, 'r': p.w - 1 - x}[which] + 0.5
                c = mix((92, 105, 111), (48, 57, 62), d / deep)
                if d < 2 or d > deep - 2.2:
                    c = INK
                elif 2.6 < d < 3.8:
                    c = mix(c, LIGHT, 0.35)
                p.dot(x, y, c, 1.0)
    return paint


def _box(p):
    """Panel with its frame in one picture: message boxes grow with their text, and only a window around the text does."""
    _panel(PLATE[0], PLATE[1], 0.97)(p)

    def put(paint, w, h, x0, y0, x1, y1):       # a piece painted at twice the size
        q = Pic(w * 2, h * 2)
        paint(q)
        for y in range(y0, y1):
            for x in range(x0, x1):
                sx, sy = (x - x0) % w, (y - y0) % h
                four = [((sy * 2 + b) * w * 2 + sx * 2 + a) * 4 for a in (0, 1) for b in (0, 1)]
                alpha = [q.px[o + 3] for o in four]
                if sum(alpha):
                    p.dot(x, y, [sum(q.px[o + k] * a for o, a in zip(four, alpha)) / sum(alpha) for k in range(3)], sum(alpha) / 1020)
    put(_rim('t'), 8, RIM, CORNER, 0, p.w - CORNER, RIM)
    put(_rim('b'), 8, RIM, CORNER, p.h - RIM, p.w - CORNER, p.h)
    put(_rim('l'), RIM, 8, 0, CORNER, RIM, p.h - CORNER)
    put(_rim('r'), RIM, 8, p.w - RIM, CORNER, p.w, p.h - CORNER)
    for which, x, y in (('a', 0, 0), ('b', p.w - CORNER, 0), ('c', p.w - CORNER, p.h - CORNER), ('d', 0, p.h - CORNER)):
        put(_corner(which), CORNER, CORNER, x, y, x + CORNER, y + CORNER)


def _header(p):
    """Bar behind the title of a panel, fades out to the right."""
    for y in range(p.h):
        for x in range(p.w):
            u, v = x / p.w, y / p.h
            c = mix((104, 80, 38), (44, 38, 28), v)
            a = 0.92 * (1 - u) ** 0.8
            p.dot(x, y, c, a)
            if y >= p.h - 2:
                p.dot(x, y, AMBER, 0.95 * (1 - u) ** 0.6)
    p.shape(cutbox(0, 0, 4, p.h), AMBER)


def _stripes(p):
    """Slanted warning stripes at the right end of a title bar."""
    for y in range(p.h):
        for x in range(p.w):
            band = (x + (p.h - y)) / 14.0
            on = band % 2 < 1
            p.dot(x, y, AMBER if on else INK, (0.55 if on else 0.35) * min(1.0, x / (p.w * 0.7)))


def _scrim(strong):
    """Dark wash for the main menu: from the edge inwards."""
    def paint(p):
        for y in range(p.h):
            t = y / (p.h - 1)
            for x in range(p.w):
                p.dot(x, y, (6, 9, 11), strong * (1 - t) ** 1.6)
    return paint


def _flip(paint):
    def out(p):
        q = Pic(p.w, p.h)
        paint(q)
        for y in range(p.h):
            p.px[y * p.w * 4:(y + 1) * p.w * 4] = q.px[(p.h - 1 - y) * p.w * 4:(p.h - y) * p.w * 4]
    return out


def _strip(p):
    """Line of a table."""
    p.fade((120, 138, 146), (90, 104, 112), 0.16)
    p.fade(LIGHT, LIGHT, 0.10, y1=1)


# ---------------------------------------------------------------------------------------------
# Logo: letters from strokes

LETTERS = {
    'G': [[(1, 0.16), (0.82, 0), (0.18, 0), (0, 0.18), (0, 0.82), (0.18, 1), (0.82, 1), (1, 0.82), (1, 0.54), (0.58, 0.54)]],
    'Z': [[(0, 0), (1, 0), (0, 1), (1, 1)]],
    'H': [[(0, 0), (0, 1)], [(1, 0), (1, 1)], [(0, 0.5), (1, 0.5)]],
    'N': [[(0, 1), (0, 0), (1, 1), (1, 0)]],
    'E': [[(1, 0), (0, 0), (0, 1), (1, 1)], [(0, 0.5), (0.8, 0.5)]],
    'O': [[(0.18, 0), (0.82, 0), (1, 0.18), (1, 0.82), (0.82, 1), (0.18, 1), (0, 0.82), (0, 0.18), (0.18, 0)]],
    'T': [[(0, 0), (1, 0)], [(0.5, 0), (0.5, 1)]],
    'S': [[(1, 0.12), (0.84, 0), (0.16, 0), (0, 0.14), (0, 0.36), (0.16, 0.5), (0.84, 0.5), (1, 0.64), (1, 0.86), (0.84, 1), (0.16, 1), (0, 0.88)]],
    'D': [[(0, 0), (0.74, 0), (1, 0.24), (1, 0.76), (0.74, 1), (0, 1), (0, 0)]],
    'A': [[(0, 1), (0, 0.26), (0.24, 0), (0.76, 0), (1, 0.26), (1, 1)], [(0, 0.6), (1, 0.6)]],
    '?': [[(0, 0.2), (0.2, 0), (0.8, 0), (1, 0.2), (1, 0.4), (0.5, 0.62), (0.5, 0.72)], [(0.5, 0.98), (0.5, 1)]],
    '$': [[(1, 0.2), (0.84, 0.1), (0.16, 0.1), (0, 0.24), (0, 0.4), (0.16, 0.5), (0.84, 0.5), (1, 0.62), (1, 0.78), (0.84, 0.9), (0.16, 0.9), (0, 0.8)],
          [(0.5, -0.06), (0.5, 1.06)]],
    'B': [[(0, 0), (0.7, 0), (0.92, 0.2), (0.7, 0.48), (0, 0.48)], [(0.7, 0.48), (1, 0.72), (0.74, 1), (0, 1), (0, 0)]],
}


def text(p, word, x, y, w, h, gap, width, slant=0.0):
    """Distance function and box of a word; w, h: size of one letter."""
    parts = []
    for ch in word:
        if ch != ' ':
            parts += [stroke([(x + u * w + (1 - v) * h * slant, y + v * h) for u, v in line], width) for line in LETTERS[ch]]
        x += w + gap if ch != ' ' else gap * 1.6
    return lambda px, py: min(d(px, py) for d in parts)


def _logo(p):
    word = text(p, 'GZH NEO', 26, 30, 50, 66, 22, 14, 0.16)
    box = (0, 6, p.w, 122)
    near = {}

    def dist(x, y):         # used by several layers
        k = (x, y)
        if k not in near:
            near[k] = word(x, y)
        return near[k]
    p.shape(lambda x, y: dist(x, y) - 2, (0, 0, 0), 0.55, box, glow=12.0)
    p.shape(lambda x, y: dist(x, y) - 4, INK, 1.0, box)
    p.shape(dist, lambda x, y: mix((250, 246, 232), (176, 188, 190), (y - 24) / 78) if y < 62 else mix((236, 176, 74), (170, 104, 28), (y - 62) / 40), 1.0, box)
    p.shape(lambda x, y: abs(dist(x, y) + 1.6) - 0.5, (255, 255, 250), 0.5, (0, 20, p.w, 62))
    p.shape(polygon([(20, 116), (330, 116), (322, 121), (20, 121)]), AMBER, 0.95)
    sub = text(p, 'TEST DATA', 342, 111, 9, 11, 6, 2.2)
    p.shape(lambda x, y: sub(x, y) - 1.5, INK, 0.9, (330, 100, p.w, 130))
    p.shape(sub, LIGHT, 1.0, (330, 100, p.w, 130))


# ---------------------------------------------------------------------------------------------
# Command symbols (cells of the cameo texture) and side badges

def symbol(p, kind, colour=None):
    """A command symbol on a dark plate."""
    w, h = p.w, p.h
    cx, cy = w / 2, h / 2
    p.fade((58, 69, 75), (22, 27, 30))
    p.shape(circle(cx, cy, h * 0.62), (96, 112, 118), 0.22, glow=h * 0.3)
    s = h / 96.0
    at = lambda *pts: [(cx + x * s, cy + y * s) for x, y in pts]

    def ink(d, c, box=None):
        p.shape(d, (0, 0, 0), 0.5, box, glow=4.0 * s)
        p.shape(d, c, 1.0, box)
    if kind == 'Stop':
        ink(polygon([(cx + 34 * s * math.cos(math.pi / 8 + k * math.pi / 4), cy + 34 * s * math.sin(math.pi / 8 + k * math.pi / 4)) for k in range(8)]), RED)
        p.shape(cutbox(cx - 18 * s, cy - 5 * s, cx + 18 * s, cy + 5 * s), LIGHT)
    elif kind == 'AttackMove':
        p.shape(circle(cx, cy, 25 * s), RED, 1.0, line=5 * s)
        for a in (((-38, 0), (-13, 0)), ((13, 0), (38, 0)), ((0, -38), (0, -13)), ((0, 13), (0, 38))):
            ink(stroke(at(*a), 5 * s), LIGHT)
        p.shape(circle(cx, cy, 4 * s), AMBER)
    elif kind == 'Sell':
        ink(text(p, '$', cx - 17 * s, cy - 28 * s, 34 * s, 56 * s, 0, 8 * s), AMBER)
    elif kind == 'Rally':
        ink(stroke(at((-18, 36), (-18, -36)), 5 * s), LIGHT)
        ink(polygon(at((-15, -36), (30, -24), (-15, -8))), AMBER)
        p.shape(lambda x, y: math.hypot((x - cx + 18 * s) / 2.4, y - cy - 36 * s) - 6 * s, LIGHT, 0.8, line=2.0)
    elif kind == 'Cancel':
        for a in (((-24, -24), (24, 24)), ((-24, 24), (24, -24))):
            ink(stroke(at(*a), 11 * s), RED)
    elif kind == 'Exit':
        ink(stroke(at((6, -16), (6, -30), (-34, -30), (-34, 30), (6, 30), (6, 16)), 5 * s), LIGHT)
        ink(polygon(at((-12, -8), (18, -8), (18, -20), (40, 0), (18, 20), (18, 8), (-12, 8))), AMBER)
    elif kind == 'Beacon':
        ink(polygon(at((0, 36), (-14, 6), (14, 6))), AMBER)
        ink(circle(cx, cy - 8 * s, 16 * s), AMBER)
        p.shape(circle(cx, cy - 8 * s, 6 * s), INK)
        for r in (25, 34):
            d = circle(cx, cy - 8 * s, r * s)
            p.shape(lambda x, y: max(abs(d(x, y)) - 1.6 * s, y - cy + 14 * s), LIGHT, 0.8)
    elif kind == 'Side':
        shield = polygon(at((-30, -34), (30, -34), (30, 4), (0, 40), (-30, 4)))
        p.shape(shield, (0, 0, 0), 0.6, glow=8 * s)
        p.shape(shield, down(mix(colour, LIGHT, 0.25), shade(colour, 0.6), cy - 34 * s, cy + 40 * s))
        p.shape(shield, LIGHT, 0.95, line=3 * s)
    else:
        ink(polygon(at((0, -30), (26, -15), (26, 15), (0, 30), (-26, 15), (-26, -15))), EDGE)
        ink(circle(cx, cy, 10 * s), AMBER)
    p.shape(cutbox(1, 1, w - 1, h - 1), EDGE, 0.9, line=2.0)


def emblem(p, colour, letter):
    """Badge of a side without a background."""
    s = p.h / 96.0
    cx, cy = p.w / 2, p.h / 2
    shield = polygon([(cx + x * s, cy + y * s) for x, y in ((-34, -38), (34, -38), (34, 6), (0, 44), (-34, 6))])
    p.shape(shield, down(mix(colour, LIGHT, 0.3), shade(colour, 0.5), 0, p.h))
    p.shape(shield, LIGHT, 0.95, line=3.5 * s)
    mark(p, letter, cx, cy - 4 * s, 40 * s)


def mark(p, letter, cx, cy, h):
    if letter in LETTERS:
        d = text(p, letter, cx - h * 0.33, cy - h / 2, h * 0.66, h, 0, h * 0.18)
        p.shape(d, INK, 0.7, glow=h * 0.12)
        p.shape(d, LIGHT)


# ---------------------------------------------------------------------------------------------
# Control bar

BAR_W, BAR_H = 800, 124         # layout units; the bar covers y 476 to 600
RADAR = (6, 8, 122, 120)
INFO = (148, 6, 206, 26)
POWER = (148, 30, 206, 42)
RANK = (150, 48, 164, 118)
PORTRAIT = (602, 8, 726, 84)
UPGRADES = [(604 + k * 25, 90, 626 + k * 25, 112) for k in range(5)]
EMBLEM = (734, 34, 790, 90)
COMMANDS = [(214 + (k % 6) * 63, 10 + (k // 6) * 37, 274 + (k % 6) * 63, 44 + (k // 6) * 37) for k in range(18)]


def _sunk(p, rect, light=0.8, fill=(8, 12, 14)):
    x0, y0, x1, y1 = rect
    box = (x0 - 3, y0 - 3, x1 + 3, y1 + 3)
    p.shape(cutbox(x0 - 2, y0 - 2, x1 + 2, y1 + 2), INK, 1.0, box)
    p.shape(cutbox(x0 - 1.5, y0 - 1.5, x1 + 1.5, y1 + 1.5), EDGE, light, box, line=1.0)
    p.shape(cutbox(x0, y0, x1, y1), fill, 1.0, box)


def control_bar(colour):
    """Back of the control bar for one side: plate, sunk radar, displays, command grid, portrait."""
    def paint(p):
        for y in range(p.h):
            t = y / (p.h - 1)
            for x in range(p.w):
                c = mix((62, 73, 79), (24, 29, 32), t)
                f = 1.0 + 0.10 * _noise(x // 5, y) + 0.05 * _noise(x, y)
                p.px[(y * p.w + x) * 4:(y * p.w + x) * 4 + 4] = bytes([min(255, int(v * f)) for v in c] + [255])
        p.fade(INK, INK, y1=1)
        p.fade(mix(colour, LIGHT, 0.25), colour, y0=1, y1=4)
        p.fade(INK, INK, y0=4, y1=5)
        for x in (125, 145, 208, 597, 729):          # seams between the plates
            p.fade(INK, INK, x0=x, x1=x + 1, y0=5)
            p.fade(EDGE, STEEL[1], 1.0, x0=x + 1, x1=x + 2, y0=5)
        _sunk(p, RADAR, 1.0, (7, 16, 13))
        cx, cy = (RADAR[0] + RADAR[2]) / 2, (RADAR[1] + RADAR[3]) / 2
        box = RADAR
        for r in (18, 36, 54):
            p.shape(circle(cx, cy, r), (60, 130, 92), 0.45, box, line=1.0)
        for a in (((RADAR[0], cy), (RADAR[2], cy)), ((cx, RADAR[1]), (cx, RADAR[3]))):
            p.shape(lambda x, y, d=stroke(a, 1.0): max(d(x, y), cutbox(*RADAR)(x, y)), (60, 130, 92), 0.45, box)
        _sunk(p, INFO)
        _sunk(p, POWER)
        _sunk(p, RANK)
        for rect in COMMANDS:
            _sunk(p, rect, 0.45, (17, 22, 25))
            mx, my = (rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2
            p.shape(stroke([(mx - 4, my), (mx + 4, my)], 1.2), EDGE, 0.25, rect)
        _sunk(p, PORTRAIT, 1.0, (14, 19, 22))
        for rect in UPGRADES:
            _sunk(p, rect, 0.5)
        for x, y in ((4, 120), (796, 120), (796, 10), (4, 10)):
            p.shape(circle(x if x < 400 else x - 1, y, 2.2), (150, 164, 168), 1.0, (x - 5, y - 5, x + 5, y + 5))
        for k in range(5):                              # vents beside the emblem
            p.shape(cutbox(738, 98 + k * 4, 786, 100 + k * 4), INK, 0.9, (736, 96, 790, 120))
    return paint


def _hud(kind, state):
    """Small round-off buttons of the control bar: options, talk, idle worker, beacon, ranks, larger or smaller bar."""
    def paint(p):
        n = p.w
        _plate(p, state, 0, 0, n, n, 6, 'ac')
        c = {'N': LIGHT, 'H': AMBER, 'P': (255, 224, 150), 'D': (92, 100, 104)}[state]
        k = n / 36.0
        at = lambda *pts: [(x * k, y * k) for x, y in pts]
        if kind == 'Options':
            for y, x in ((11, 23), (18, 13), (25, 20)):
                p.shape(stroke(at((8, y), (28, y)), 2.2 * k), c)
                p.shape(circle(x * k, y * k, 3.6 * k), c)
        elif kind == 'Talk':
            p.shape(cutbox(7 * k, 9 * k, 29 * k, 23 * k, 4 * k), c)
            p.shape(polygon(at((12, 21), (20, 21), (12, 30))), c)
            for x in (13, 18, 23):
                p.shape(circle(x * k, 16 * k, 1.6 * k), INK)
        elif kind == 'Worker':          # helmet over a spanner
            p.shape(lambda x, y: max(math.hypot(x - 18 * k, y - 18 * k) - 9 * k, y - 18 * k), c)
            p.shape(stroke(at((7, 20), (29, 20)), 3 * k), c)
            p.shape(stroke(at((11, 27), (25, 27)), 3.4 * k), c, 0.8)
        elif kind == 'Beacon':
            p.shape(polygon(at((18, 30), (12, 17), (24, 17))), c)
            p.shape(circle(18 * k, 13 * k, 6.6 * k), c)
            p.shape(circle(18 * k, 13 * k, 2.4 * k), INK)
        elif kind == 'Rank':
            p.shape(star(18 * k, 19 * k, 12 * k), c)
        elif kind in ('Up', 'Down'):
            for dy in (-5, 4):
                _arrow(p, 18 * k, (18 + dy) * k, 8 * k, 0 if kind == 'Up' else 2, c)
    return paint


HUD_BUTTONS = ('Options', 'Talk', 'Worker', 'Beacon', 'Rank', 'Up', 'Down')


def _slot(p):
    """Empty place of the shortcut bar and the production queue."""
    p.shape(cutbox(0, 0, p.w, p.h, 6, 'ac'), INK, 0.75)
    p.shape(cutbox(1.5, 1.5, p.w - 1.5, p.h - 1.5, 6, 'ac'), EDGE, 0.7, line=1.2)


def _purchase(p):
    """Back of the window that spends rank points: head line and three bands for the ranks."""
    _panel(PLATE[0], PLATE[1], 0.95)(p)
    p.shape(cutbox(1, 1, p.w - 1, p.h - 1, 10, 'ac'), EDGE, 1.0, line=2.0)
    p.shape(cutbox(5, 5, p.w - 5, p.h - 5, 10, 'ac'), INK, 0.8, line=1.0)
    for y0, y1 in ((76, 114), (116, 190), (196, 236)):
        p.shape(cutbox(0, y0, p.w, y1), (10, 14, 16), 0.0)
        p.shape(cutbox(4, y0, p.w - 4, y1, 4, 'ac'), (10, 14, 16), 0.55, (0, y0 - 1, p.w, y1 + 1))
        p.shape(cutbox(4, y0, 7, y1), AMBER, 0.9, (0, y0 - 1, 10, y1 + 1))


def _power(colour):
    def paint(p):
        p.fade(mix(colour, LIGHT, 0.5), shade(colour, 0.6))
        p.fade(INK, INK, 0.7, x0=p.w - 1)
    return paint


def _needle(p):
    p.shape(polygon([(p.w / 2, 0), (p.w - 0.5, p.h * 0.5), (p.w * 0.66, p.h), (p.w * 0.34, p.h), (0.5, p.h * 0.5)]), LIGHT)
    p.shape(polygon([(p.w / 2, 0), (p.w - 0.5, p.h * 0.5), (p.w * 0.66, p.h), (p.w * 0.34, p.h), (0.5, p.h * 0.5)]), INK, 1.0, line=1.0)


def _help(part):
    """Tooltip box in three parts from top to bottom."""
    def paint(p):
        whole = Pic(p.w, 64)
        whole.fade((40, 49, 54), (18, 23, 26), 0.94)
        whole.shape(cutbox(1, 1, p.w - 1, 63, 8, 'bd'), EDGE, 1.0, line=1.6)
        whole.fade(AMBER, AMBER, 1.0, x0=3, x1=6, y0=3, y1=61)
        for y in range(64):         # nothing outside the cut corners
            for x in range(p.w):
                if cutbox(0, 0, p.w, 64, 8, 'bd')(x + 0.5, y + 0.5) > 0:
                    whole.px[(y * p.w + x) * 4 + 3] = 0
        p.paste(whole.cut(0, {'top': 0, 'middle': 28, 'bottom': 64 - p.h}[part], p.w, p.h), 0, 0)
    return paint


# ---------------------------------------------------------------------------------------------
# Marks in the world and in lists

def _chevrons(count, colour=AMBER):
    def paint(p):
        gap = p.h / (count + 1.6)
        for k in range(count):
            y = p.h * 0.5 + (k - (count - 1) / 2) * gap
            d = stroke([(p.w * 0.16, y + p.h * 0.10), (p.w * 0.5, y - p.h * 0.12), (p.w * 0.84, y + p.h * 0.10)], max(1.6, p.h * 0.10))
            p.shape(d, INK, 0.95, glow=2.0)
            p.shape(d, colour)
    return paint


def _pip(colour, full, tall=False):
    def paint(p):
        d = cutbox(1, 1, p.w - 1, p.h - 1, 2, 'ac' if not tall else 'ab')
        p.shape(d, INK, 0.9)
        p.shape(cutbox(2, 2, p.w - 2, p.h - 2, 2, 'ac' if not tall else 'ab'), colour if full else (48, 54, 57))
    return paint


def _star(colour, full=True):
    def paint(p):
        d = star(p.w / 2, p.h * 0.53, p.h * 0.46)
        p.shape(d, INK, 0.8, glow=2.5)
        p.shape(d, down(mix(colour, LIGHT, 0.5), shade(colour, 0.75), 0, p.h), 1.0 if full else 0.35)
        p.shape(d, mix(colour, LIGHT, 0.3), 0.9, line=1.0)
    return paint


def _coin(p):
    p.shape(circle(p.w / 2, p.h / 2, p.w * 0.47), INK)
    p.shape(circle(p.w / 2, p.h / 2, p.w * 0.42), down((255, 216, 120), (190, 124, 36), 0, p.h))
    p.shape(text(p, '$', p.w * 0.34, p.h * 0.25, p.w * 0.32, p.h * 0.5, 0, p.w * 0.09), (70, 44, 12))


def _house(p):
    w, h = p.w, p.h
    d = polygon([(w * 0.5, h * 0.08), (w * 0.94, h * 0.44), (w * 0.82, h * 0.44), (w * 0.82, h * 0.9), (w * 0.18, h * 0.9), (w * 0.18, h * 0.44), (w * 0.06, h * 0.44)])
    p.shape(d, INK, 0.9, glow=2.5)
    p.shape(d, (110, 196, 220))
    p.shape(cutbox(w * 0.42, h * 0.58, w * 0.58, h * 0.9), INK)


def _unknown(p):
    _panel((40, 49, 54), (18, 23, 26), 1.0)(p)
    for k in range(0, p.w, 16):
        p.fade(EDGE, EDGE, 0.10, x0=k, x1=k + 1)
        p.fade(EDGE, EDGE, 0.10, y0=k, y1=k + 1)
    mark(p, '?', p.w / 2, p.h / 2, p.h * 0.5)


def _badge(letter, colour):
    def paint(p):
        p.shape(circle(p.w / 2, p.h / 2, p.w * 0.46), INK)
        p.shape(circle(p.w / 2, p.h / 2, p.w * 0.40), down(mix(colour, LIGHT, 0.3), shade(colour, 0.6), 0, p.h))
        mark(p, letter, p.w / 2, p.h / 2, p.h * 0.48)
    return paint


def _reticle(p):
    c = p.w / 2
    p.shape(circle(c, c, p.w * 0.36), AMBER, 1.0, line=2.0)
    for a in ((0, 1), (0, -1), (1, 0), (-1, 0)):
        p.shape(stroke([(c + a[0] * p.w * 0.26, c + a[1] * p.w * 0.26), (c + a[0] * p.w * 0.47, c + a[1] * p.w * 0.47)], 2.0), AMBER)


def _overlay(push):
    """Laid over a command button under the mouse and while pushed."""
    def paint(p):
        if push:
            p.fade((0, 0, 0), (0, 0, 0), 0.35)
        p.shape(cutbox(1, 1, p.w - 1, p.h - 1), AMBER, 1.0, line=3.0)
        if not push:
            p.shape(cutbox(3, 3, p.w - 3, p.h * 0.4), LIGHT, 0.14)
    return paint


def _thin(which):
    """Thin frame of the map preview: 5 pixel pieces, the line on the side of the picture."""
    def paint(p):
        n = p.w
        for y in range(n):
            for x in range(n):
                u, v = (x + 0.5) / n, (y + 0.5) / n
                d = {'T': [v], 'B': [1 - v], 'L': [u], 'R': [1 - u], 'UL': [u, v], 'UR': [1 - u, v], 'LL': [u, 1 - v], 'LR': [1 - u, 1 - v],
                     'H': [abs(v - 0.5) + 0.35], 'V': [abs(u - 0.5) + 0.35]}[which]
                near = min(d)
                p.dot(x, y, AMBER if 0.35 <= near < 0.7 else INK, 0.95 if near < 0.9 or which in ('H', 'V') and near < 0.6 else 0.0)
    return paint


def _start(state):
    """Start position on the map preview (the engine writes the number on it)."""
    def paint(p):
        c = p.w / 2
        p.shape(circle(c, c, p.w * 0.46), INK, 0.95)
        p.shape(circle(c, c, p.w * 0.38), {'N': (66, 78, 84), 'H': (150, 106, 40), 'P': (190, 130, 44), 'D': (52, 60, 64)}[state])
        p.shape(circle(c, c, p.w * 0.42), AMBER if state != 'D' else EDGE, 1.0, line=1.8)
    return paint


def _glow(p):
    for y in range(p.h):
        for x in range(p.w):
            d = math.hypot((x + 0.5) / p.w - 0.5, (y + 0.5) / p.h - 0.5) * 2
            p.dot(x, y, (255, 214, 140), max(0.0, 1 - d) ** 2)


def _sweep(p):
    """Gradient that runs along a window while it fades in."""
    for x in range(p.w):
        t = 1 - abs(2 * (x + 0.5) / p.w - 1)
        for y in range(p.h):
            p.dot(x, y, (255, 206, 120), t * t * 0.8)


def pictures(sides, colours):
    """name -> (width, height, paint). sides: (side name, colour); colours: colours of the players for their loading bars."""
    out = {}
    for st in STATES:
        for piece, w in (('L', BTN_END), ('M', BTN_MID), ('R', BTN_END)):
            out['Btn%s_%s' % (piece, st)] = (w, BTN_H, _piece(st, piece))
        for name, turn in (('ScrollUp', 0), ('ScrollDown', 2), ('Drop', 2)):
            out['%s_%s' % (name, st)] = (28, 28, _small(st, turn))
        out['ScrollThumb_' + st] = (28, 28, _thumb(st))
        out['SliderThumb_' + st] = (18, 24, _thumb(st))
        out['Start_' + st] = (32, 32, _start(st))
        for kind in HUD_BUTTONS:
            out['Hud%s_%s' % (kind, st)] = (36, 36, _hud(kind, st))
        if st != 'P':
            for piece, w in FIELD_W.items():
                out['Field%s_%s' % (piece, st)] = (w, 28, _field(st, piece))
                out['Row%s_%s' % (piece, st)] = (w, 20, _row(st, piece))
            out['CheckOff_' + st] = (28, 28, _check(st, False))
            out['CheckOn_' + st] = (28, 28, _check(st, True))
    out.update({
        'SegmentFull': (12, 12, _segment('full')), 'SegmentEmpty': (12, 12, _segment('empty')), 'SegmentLight': (16, 16, _segment('light')),
        'BarL': (10, 24, _bar_back('L')), 'BarM': (16, 24, _bar_back('M')), 'BarS': (4, 24, _bar_back('S')), 'BarR': (10, 24, _bar_back('R')),
        'LoadingBar_Progress': (16, 16, _bar_fill(AMBER)),
        'Panel': (256, 256, _panel(PLATE[0], PLATE[1], 0.97)), 'MessagePanel': (360, 200, _box), 'PanelDark': (128, 128, _panel((26, 32, 36), (13, 17, 19), 0.95)),
        'ListBack': (64, 128, _panel((12, 16, 18), (18, 23, 26), 0.88)),
        'RimT': (16, RIM * 2, _rim('t')), 'RimB': (16, RIM * 2, _rim('b')), 'RimL': (RIM * 2, 16, _rim('l')), 'RimR': (RIM * 2, 16, _rim('r')),
        'CornerA': (CORNER * 2, CORNER * 2, _corner('a')), 'CornerB': (CORNER * 2, CORNER * 2, _corner('b')),
        'CornerC': (CORNER * 2, CORNER * 2, _corner('c')), 'CornerD': (CORNER * 2, CORNER * 2, _corner('d')),
        'TitleBar': (256, 40, _header), 'TitleStripes': (96, 40, _stripes), 'TableRow': (64, 24, _strip),
        'ScrimTop': (16, 128, _scrim(0.85)), 'ScrimBottom': (16, 128, _flip(_scrim(0.95))),
        'Logo': (512, 136, _logo), 'LogoGlow': (128, 32, _glow), 'MainMenuPulse': (128, 16, _glow), 'Gradient': (64, 16, _sweep),
        'SlotEmpty': (64, 52, _slot), 'PurchasePanel': (360, 320, _purchase),
        # names the engine asks for
        'PowerPointG': (5, 12, _power(GREEN)), 'PowerPointY': (5, 12, _power(YELLOW)), 'PowerPointR': (5, 12, _power(RED)),
        'PowerBarSlider': (10, 14, _needle),
        'GenExpBar1': (16, 4, _power(AMBER)), 'GenExpBarTop1': (16, 3, _power((255, 226, 160))), 'GenExpBarBottom1': (16, 3, _power((190, 120, 30))),
        'Helpbox-top': (256, 28, _help('top')), 'Helpbox-middle': (256, 8, _help('middle')), 'Helpbox-bottom': (256, 28, _help('bottom')),
        'FrameT': (20, 20, _thin('T')), 'FrameB': (20, 20, _thin('B')), 'FrameL': (20, 20, _thin('L')), 'FrameR': (20, 20, _thin('R')),
        'FrameCornerUL': (20, 20, _thin('UL')), 'FrameCornerUR': (20, 20, _thin('UR')), 'FrameCornerLL': (20, 20, _thin('LL')),
        'FrameCornerLR': (20, 20, _thin('LR')), 'FrameCornerHorizontal': (20, 20, _thin('H')), 'FrameCornerVertical': (20, 20, _thin('V')),
        'Cash': (32, 32, _coin), 'TecBuilding': (32, 32, _house), 'UnknownMap': (128, 128, _unknown),
        'GameinfoRANDOM': (32, 32, _badge('?', EDGE)), 'GameinfoOBSRVR': (32, 32, _badge('O', (90, 150, 180))),
        'HeroReticle': (32, 32, _reticle), 'Cameo_hilited': (64, 48, _overlay(False)), 'Cameo_push': (64, 48, _overlay(True)),
        'SCVeter1': (24, 24, _chevrons(1)), 'SCVeter2': (24, 24, _chevrons(2)), 'SCVeter3': (24, 24, _star(AMBER)),
        'SSChevron1L': (48, 40, _chevrons(1)), 'SSChevron2L': (48, 40, _chevrons(2)), 'SSChevron3L': (48, 40, _star(AMBER)),
        'SCPAmmoFull': (8, 12, _pip(AMBER, True, True)), 'SCPAmmoEmpty': (8, 12, _pip(AMBER, False, True)),
        'SCPPipFull': (12, 12, _pip(GREEN, True)), 'SCPPipEmpty': (12, 12, _pip(GREEN, False)),
        'BarButtonGenStarON': (24, 24, _star(AMBER)), 'BarButtonGenStarOFF': (24, 24, _star(EDGE, False)), 'RedYell_Star': (24, 24, _star(RED)),
        'Star-Bronze': (24, 24, _star((190, 116, 62))), 'Star-Silver': (24, 24, _star((190, 200, 206))), 'Star-Gold': (24, 24, _star(YELLOW)),
        'TestIcon': (64, 48, _badge('T', EDGE)),
    })
    for k, colour in enumerate(colours):
        out['LoadingBar_ProgressCenter%d' % k] = (16, 16, _bar_fill(colour))
    for side, colour in sides:
        out['BarBack_' + side] = (BAR_W, BAR_H, control_bar(colour))
        out['Emblem_' + side] = (96, 96, lambda p, c=colour, s=side: emblem(p, c, s[4] if s.startswith('Test') else 'O'))
    return out


def pack(items, width):
    """Places pictures in shelves of a texture: name -> (x, y, w, h), and the height used. Each keeps a border of one pixel,
    filled with its own edge, so that a stretched picture does not pick up its neighbour."""
    rects, x, y, shelf = {}, 0, 0, 0
    for name, (w, h, _) in sorted(items.items(), key=lambda item: (-item[1][1], -item[1][0], item[0])):
        if x + w + 2 > width:
            x, y, shelf = 0, y + shelf, 0
        rects[name] = (x + 1, y + 1, w, h)
        x += w + 2
        shelf = max(shelf, h + 2)
    return rects, y + shelf


def paint_all(items, rects, width, height):
    """The texture with all pictures at their places."""
    sheet = Pic(width, height)
    done = {}
    for name, (w, h, paint) in items.items():
        p = Pic(w, h)
        paint(p)
        done[name] = p
        x, y = rects[name][:2]
        edge = Pic(w + 2, h + 2)
        for row in range(h + 2):
            o = min(h - 1, max(0, row - 1)) * w * 4
            line = p.px[o:o + w * 4]
            edge.px[row * (w + 2) * 4:(row + 1) * (w + 2) * 4] = line[:4] + line + line[-4:]
        sheet.paste(edge, x - 1, y - 1)
    return sheet, done
