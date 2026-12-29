# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Textures of the models (gen_models), painted by formulas: walls, roofs, metal, treads, cloth, glass, light, trees.

Names start with "tm"; "zhcatm..." carries a team colour mask in its alpha channel. Opaque textures have 24 bits,
the others 32. tmpanel and tmbrick have a normal map next to them (<name>_nrm.dds).
"""
import math
import random

from gen_util import dds_bc7, noise_pixels, tga_bytes

TEX = 'Art/Textures/'


def _grain(size, seed, contrast=0.3):
    """Tiling brightness factors around 1 - contrast / 2 .. 1 + contrast / 2, row by row."""
    raw = noise_pixels(size, (200, 200, 200), seed, contrast)
    mean = sum(raw[::3]) / (size * size)
    return [v / mean for v in raw[::3]]


def _clamp(v):
    return 0 if v < 0 else 255 if v > 255 else int(v)


def paint(size, seed, contrast, fn, bits=24):
    """fn(x, y, g) -> (r, g, b[, a]); g is the grain factor, y counts from the top."""
    grain = _grain(size, seed, contrast)
    out = bytearray()
    for y in range(size):
        for x in range(size):
            c = fn(x, y, grain[y * size + x])
            out += bytes((_clamp(c[2]), _clamp(c[1]), _clamp(c[0]))) if bits == 24 else bytes((_clamp(c[2]), _clamp(c[1]), _clamp(c[0]), _clamp(c[3])))
    return tga_bytes(size, size, bytes(out), bits)


def _grey(v, tint=(1.0, 1.0, 1.0)):
    return (v * tint[0], v * tint[1], v * tint[2])


# --- opaque surfaces -------------------------------------------------------------------------

def _concrete(x, y, g):
    v = 178 * g
    if x % 64 == 0 or y % 64 == 0:
        v *= 0.72
    if (x % 64 in (6, 58)) and (y % 64 in (6, 58)):
        v *= 0.6
    return _grey(v, (1.0, 0.98, 0.94))


def _asphalt(x, y, g):
    v = 92 * g + ((x * 37 + y * 91) % 17) - 8
    return _grey(v, (1.0, 1.0, 1.03))


def _panel(x, y, g):
    """Painted sheet metal: plates 32 x 64 with seams, highlights and rivets."""
    row = y // 32
    px, py = (x + 32 * (row % 2)) % 64, y % 32
    v = 205 * g
    if px == 0 or py == 0:
        v = 92
    elif px == 1 or py == 1:
        v = 236
    elif px in (5, 59) and py in (5, 6, 26, 27):
        v = 150
    return _grey(v)


def _rust(x, y, g):
    v = _panel(x, y, g)[0]
    r = max(0.0, (g - 1.0) * 6)
    return (v * (1 - 0.2 * r), v * (1 - 0.45 * r), v * (1 - 0.65 * r))


def _brick(x, y, g):
    row = y // 8
    px, py = (x + 8 * (row % 2)) % 16, y % 8
    if px == 0 or py == 0:
        return _grey(168 * g, (1.0, 0.96, 0.9))
    k = random.Random(row * 131 + ((x + 8 * (row % 2)) % 128) // 16).uniform(0.82, 1.1) * g
    return (164 * k, 92 * k, 70 * k)


def _plaster(x, y, g):
    v = 214 * g
    return (v, v * 0.95, v * 0.84)


def _corrugated(x, y, g):
    v = 150 * g * (1.0 + 0.32 * math.sin(2 * math.pi * x / 8))
    if y % 64 == 0:
        v *= 0.6
    return _grey(v)


def _tiles(x, y, g):
    row = y // 16
    px, py = (x + 8 * (row % 2)) % 16 - 7.5, y % 16
    v = (0.75 + 0.3 * math.cos(px / 7.5 * 1.3)) * (0.7 + 0.35 * py / 15.0) * g
    return (176 * v, 86 * v, 62 * v)


def _metal(x, y, g):
    v = 104 * g + (6 if (x + y * 3) % 23 == 0 else 0)
    return _grey(v, (0.97, 1.0, 1.06))


def _rubber(x, y, g):
    v = 46 * g * (1.35 if (x + (y // 4) * 4) % 16 < 9 else 0.75)
    return _grey(v)


def _tread(x, y, g):
    """Track links; the pattern repeats along u, the direction the tank draw module scrolls."""
    px = x % 16
    if px < 2:
        v = 24
    elif 6 <= px <= 9 and 8 < y % 64 < 56:
        v = 132
    else:
        v = 74
    if y % 64 in (0, 1, 62, 63) or 28 < y % 64 < 35:
        v *= 0.6
    return _grey(v * g, (1.0, 0.97, 0.9))


def _wood(x, y, g):
    board = y // 16
    v = (0.85 + 0.15 * math.sin((x + 40 * board) * 0.11 + 2.0 * math.sin(y * 0.7))) * g
    if y % 16 == 0 or (x + board * 48) % 128 == 0:
        v *= 0.45
    return (158 * v, 116 * v, 72 * v)


def _sandbag(x, y, g):
    row = y // 16
    px, py = ((x + 16 * (row % 2)) % 32 - 15.5) / 16, (y % 16 - 7.5) / 8
    v = 1.15 - 0.75 * max(abs(px) ** 4, abs(py) ** 3)
    return (182 * v * g, 160 * v * g, 116 * v * g)


def _hazard(x, y, g):
    return (222 * g, 176 * g, 40 * g) if (x + y) % 32 < 16 else (38 * g, 36 * g, 34 * g)


def _snow(x, y, g):
    v = 236 * (0.7 + 0.3 * g)
    return (v * 0.97, v * 0.985, v * 1.03)


def _char(x, y, g):
    v = 78 * g * (0.75 + 0.25 * math.sin(x * 0.31 + 3 * math.sin(y * 0.17)))
    ember = 60 if g > 1.13 else 0
    return (v + ember, v * 0.9 + ember * 0.3, v * 0.82)


def _rock(x, y, g):
    v = 142 * g * (0.86 + 0.14 * math.sin(y * 0.4 + 2.2 * math.sin(x * 0.12)))
    return (v, v * 0.96, v * 0.88)


def _camo(colours):
    def fn(x, y, g):
        a = math.sin(x * 0.0982 + 1.7 * math.sin(y * 0.0491)) + math.sin(y * 0.1473 + 1.3 * math.sin(x * 0.0982 + 1.0))
        c = colours[0] if a > 0.55 else colours[1] if a > -0.6 else colours[2]
        s = g * (0.55 if x % 64 == 0 or y % 64 == 0 else 1.0)
        return tuple(k * s for k in c)
    return fn


def _solar(x, y, g):
    if x % 16 == 0 or y % 16 == 0:
        return (150, 156, 164)
    return (26 * g, 44 * g, 104 * g + (x % 16) * 2)


def _window(x, y, g):
    """One window by day: frame, cross bar, a sky gradient in the panes."""
    if x < 5 or x > 58 or y < 5 or y > 58 or 30 <= x <= 33:
        return (188 * g, 186 * g, 178 * g)
    k = 1.0 - y / 90.0
    streak = 34 if 14 < (x + y) % 40 < 22 else 0
    return (48 * k + streak, 72 * k + streak, 98 * k + streak)


def _window_lit(x, y, g):
    if x < 5 or x > 58 or y < 5 or y > 58 or 30 <= x <= 33:
        return (70, 62, 50)
    k = 0.8 + 0.2 * math.cos((x - 32) / 20.0) * math.cos((y - 26) / 24.0)
    return (255 * k, 214 * k * g, 130 * k * g)


def _soldier(cloth, vest):
    """Quarters: cloth (top left), vest with pouches (top right), skin (bottom left), boots and gloves (bottom right)."""
    def fn(x, y, g):
        if y < 64 and x < 64:
            a = math.sin(x * 0.29 + 2 * math.sin(y * 0.2)) + math.sin(y * 0.33)
            k = g * (0.78 if a > 0.5 else 1.0 if a > -0.7 else 1.18)
            return tuple(c * k for c in cloth)
        if y < 64:
            k = g * (0.6 if (x % 16 < 2 or y % 22 < 2) else 1.0)
            return tuple(c * k for c in vest)
        if x < 64:
            return (206 * g, 158 * g, 124 * g)
        return _grey(58 * g, (1.0, 0.92, 0.84))
    return fn


# --- textures with alpha ---------------------------------------------------------------------

def _glass(x, y, g):
    streak = 60 if 20 < (x + y) % 64 < 32 else 0
    return (70 + streak, 104 + streak, 128 + streak, 118 + streak)


def _grate(x, y, g):
    """Wire mesh with a frame, for the alpha test."""
    wire = (x + y) % 16 < 2 or (x - y) % 16 < 2 or x % 64 < 3 or y % 64 < 3
    return (150 * g, 154 * g, 158 * g, 255 if wire else 0)


def _flash(x, y, g):
    """A muzzle flash seen from the side: bright at the left edge, spikes to the right; black adds nothing."""
    u, v = x / 63.0, (y - 31.5) / 31.5
    w = 0.16 + 0.5 * math.sin(math.pi * min(1.0, u * 1.25)) * (0.7 + 0.3 * math.cos(u * 17))
    k = max(0.0, 1.0 - abs(v) / max(w, 0.01)) * (1.0 - u) ** 0.6
    return (255 * min(1, 1.6 * k), 210 * k, 110 * k * k)


def _glow(x, y, g):
    r = math.hypot(x - 31.5, y - 31.5) / 31.5
    k = max(0.0, 1.0 - r) ** 2
    return (255 * k, 246 * k, 215 * k)


def _tree(crown):
    """Atlas of a tree: bark in the left quarter, leaves on a transparent ground in the rest."""
    rnd = random.Random(crown[0] * 7 + crown[1])
    leaves = [(rnd.uniform(38, 122), rnd.uniform(6, 122), rnd.uniform(0, 3.14), rnd.uniform(0.7, 1.2)) for _ in range(230)]
    alpha = {}
    for cx, cy, a, k in leaves:
        if math.hypot(cx - 80, cy - 64) > 56:
            continue
        ca, sa = math.cos(a), math.sin(a)
        for y in range(int(cy) - 7, int(cy) + 8):
            for x in range(int(cx) - 7, int(cx) + 8):
                u, v = (x - cx) * ca + (y - cy) * sa, -(x - cx) * sa + (y - cy) * ca
                if (u / 6.5) ** 2 + (v / 3.2) ** 2 < 1.0 and 34 <= x < 128 and 0 <= y < 128:
                    alpha[(x, y)] = k * (0.8 if abs(v) < 0.6 else 1.0)

    def fn(x, y, g):
        if x < 32:
            v = g * (0.75 + 0.25 * math.sin(x * 0.9 + 2 * math.sin(y * 0.12)))
            return (112 * v, 86 * v, 62 * v, 255)
        k = alpha.get((x, y))
        if k is None:
            return (crown[0] * 0.7, crown[1] * 0.7, crown[2] * 0.7, 0)
        return (crown[0] * k * g, crown[1] * k * g, crown[2] * k * g, 255)
    return fn


def _team(x, y, g):
    """Painted plate in the team colour: the engine shifts the hue where alpha is low; edges and rivets stay grey."""
    px, py = x % 32, y % 32
    if px == 0 or py == 0:
        return (80, 80, 80, 255)
    if px in (4, 27) and py in (4, 27):
        return (190, 190, 190, 255)
    v = 214 * g
    return (v, v * 0.2, v * 0.16, 0)


def _flag(x, y, g):
    """Cloth in the team colour with a light band and an own emblem (a ring)."""
    r = math.hypot(x - 64, (y - 64) * 1.2)
    if 20 < r < 30 or abs(y - 64) < 5:
        return (232 * g, 230 * g, 220 * g, 255)
    v = 205 * g
    return (v, v * 0.18, v * 0.15, 0)


def _track(x, y, g):
    """Tread print on the ground: two rows of cleats, alpha blended."""
    v = 1.0 if (y % 8) < 5 and (4 < x < 24 or 40 < x < 60) else 0.25 if (2 < x < 26 or 38 < x < 62) else 0.0
    return (52, 44, 34, 190 * v)


def _normals(size, height, strength):
    """Normal map (R, G = slope in image axes with G up, B = gloss, A = 0) of a tiling height field, all mip levels."""
    h = [height(x, y) for y in range(size) for x in range(size)]
    level = bytearray()
    for y in range(size):
        for x in range(size):
            dx = (h[y * size + (x - 1) % size] - h[y * size + (x + 1) % size]) * strength
            dy = (h[((y + 1) % size) * size + x] - h[((y - 1) % size) * size + x]) * strength
            length = math.sqrt(dx * dx + dy * dy + 1.0)
            level += bytes((128, _clamp(127.5 + 127.5 * dy / length), _clamp(127.5 + 127.5 * dx / length), 0))
    levels, current, n = [bytes(level)], level, size
    while n > 1:
        half = n // 2
        nxt = bytearray()
        for y in range(half):
            for x in range(half):
                a, b = ((2 * y) * n + 2 * x) * 4, ((2 * y + 1) * n + 2 * x) * 4
                for c in range(4):
                    nxt.append((current[a + c] + current[a + 4 + c] + current[b + c] + current[b + 4 + c] + 2) // 4)
        levels.append(bytes(nxt))
        current, n = nxt, half
    return dds_bc7(size, levels)


def _panel_height(x, y):
    row = y // 32
    px, py = (x + 32 * (row % 2)) % 64, y % 32
    if px == 0 or py == 0:
        return 0.0
    return 1.6 if px in (5, 59) and py in (5, 6, 26, 27) else 1.0


def _brick_height(x, y):
    row = y // 8
    px, py = (x + 8 * (row % 2)) % 16, y % 8
    return 0.0 if px == 0 or py == 0 else 1.0


OPAQUE = {
    # name: (size, seed, contrast, painter)
    'tmconcrete': (128, 401, 0.3, _concrete), 'tmasphalt': (128, 402, 0.3, _asphalt), 'tmpanel': (128, 403, 0.12, _panel),
    'tmrust': (128, 404, 0.5, _rust), 'tmbrick': (128, 405, 0.25, _brick), 'tmplaster': (128, 406, 0.2, _plaster),
    'tmcorrugated': (128, 407, 0.25, _corrugated), 'tmtiles': (128, 408, 0.25, _tiles), 'tmmetal': (128, 409, 0.25, _metal),
    'tmrubber': (64, 410, 0.2, _rubber), 'tmtread': (64, 411, 0.25, _tread), 'tmwood': (128, 412, 0.25, _wood),
    'tmsandbag': (64, 413, 0.25, _sandbag), 'tmhazard': (64, 414, 0.25, _hazard), 'tmsnow': (64, 415, 0.3, _snow),
    'tmchar': (128, 416, 0.7, _char), 'tmrock': (128, 417, 0.5, _rock), 'tmsolar': (64, 418, 0.15, _solar),
    'tmcamoa': (128, 419, 0.2, _camo(((104, 122, 132), (140, 152, 156), (74, 88, 98)))),
    'tmcamob': (128, 420, 0.2, _camo(((168, 142, 96), (190, 168, 124), (122, 100, 68)))),
    'tmwindow': (64, 421, 0.1, _window), 'tmwindowlit': (64, 422, 0.1, _window_lit),
    'tmsoldiera': (128, 423, 0.25, _soldier((112, 128, 134), (72, 84, 92))),
    'tmsoldierb': (128, 424, 0.25, _soldier((164, 142, 100), (108, 86, 58))),
    'tmflash': (64, 425, 0.1, _flash), 'tmglow': (64, 426, 0.0, _glow),
}
MASKED = {
    'tmglass': (64, 431, 0.1, _glass), 'tmgrate': (64, 432, 0.2, _grate), 'zhcatmteam': (64, 433, 0.15, _team),
    'zhcatmflag': (128, 434, 0.25, _flag), 'tmtrack': (64, 435, 0.2, _track),
    'tmtreea': (128, 436, 0.3, _tree((92, 128, 52))), 'tmtreeb': (128, 437, 0.3, _tree((58, 98, 60))),
    'tmtreec': (128, 438, 0.3, _tree((176, 118, 48))),
}


def textures():
    """rel path -> bytes"""
    out = {}
    for name, (size, seed, contrast, fn) in OPAQUE.items():
        out[TEX + name + '.tga'] = paint(size, seed, contrast, fn)
    for name, (size, seed, contrast, fn) in MASKED.items():
        out[TEX + name + '.tga'] = paint(size, seed, contrast, fn, 32)
    out[TEX + 'tmpanel_nrm.dds'] = _normals(128, _panel_height, 0.9)
    out[TEX + 'tmbrick_nrm.dds'] = _normals(128, _brick_height, 1.0)
    return out
