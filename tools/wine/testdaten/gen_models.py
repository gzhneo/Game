# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""The models of the test data set: buildings, vehicles, aircraft, soldiers and civil objects of own design.

Every builder gets a Look (side, state of damage, night) and returns a Model (gen_w3d). Side A builds with sheet metal
and concrete, side B with brick, plaster and tiles. Together the models use what the engine can do with a W3D file:
bones and several meshes, turrets with recoiling barrels and muzzle flashes, treads and wheels, skins, looping and
one-shot animations, visibility channels, shared skeletons, alpha test, translucent and additive meshes, team colour as
material and as texture, vertex colours, and one file per state (damaged, badly damaged, rubble, night, snow).

gen_draw writes the W3D files of all models and the matching draw modules for the object INI.
"""
import math
import random

from gen_w3d import Material, Model, animation_w3d, quat, quat_mul

TWO = 0x2000 | 0x8000       # two-sided, casts shadows

SKELETON = 'TM_Soldier'     # shared hierarchy of all soldiers
SCAFFOLDS = {'S': (18, 18, 16), 'M': (46, 36, 20), 'L': (60, 60, 26)}


class Look:
    """Materials of a side in a state: body 0 intact, 1 damaged, 2 badly damaged."""

    def __init__(self, side, body=0, night=False):
        self.side, self.body, self.night = side, body, night
        self.a = side == 'A'
        dim = (1.0, 0.78, 0.56)[body]
        c = lambda *rgb: tuple(int(v * dim) for v in rgb)
        steel = c(176, 192, 210) if self.a else c(206, 186, 156)
        self.panel = Material('tmrust.tga' if body else 'tmpanel.tga', colour=steel, texel=20.0)
        self.wall = self.panel if self.a else Material('tmbrick.tga', colour=c(236, 226, 214), texel=14.0)
        self.wall2 = Material('tmconcrete.tga', colour=c(214, 220, 226), texel=18.0) if self.a else \
            Material('tmplaster.tga', colour=c(240, 226, 200), texel=20.0)
        self.base = Material('tmconcrete.tga', colour=c(190, 192, 194) if self.a else c(200, 190, 172), texel=22.0)
        self.asphalt = Material('tmasphalt.tga', colour=c(230, 230, 230), texel=24.0)
        self.roof = Material('tmcorrugated.tga', colour=c(150, 168, 186), texel=16.0) if self.a else \
            Material('tmtiles.tga', colour=c(235, 225, 215), texel=12.0)
        self.metal = Material('tmmetal.tga', colour=c(200, 205, 212), specular=(60, 60, 64), texel=12.0)
        self.dark = Material('tmmetal.tga', colour=c(96, 98, 104), texel=12.0)
        self.camo = Material('tmcamoa.tga' if self.a else 'tmcamob.tga', colour=c(235, 235, 235), specular=(40, 40, 40), texel=18.0)
        self.rubber = Material('tmrubber.tga', colour=c(220, 220, 220), texel=4.0)
        self.tread = Material('tmtread.tga', colour=c(225, 220, 210), scroll=(0.0, 0.0), texel=4.0)
        self.hazard = Material('tmhazard.tga', colour=c(240, 240, 240), texel=6.0)
        self.sand = Material('tmsandbag.tga', colour=c(235, 230, 220), texel=5.0)
        self.wood = Material('tmwood.tga', colour=c(225, 220, 215), texel=12.0)
        self.char = Material('tmchar.tga', colour=(230, 225, 220), texel=16.0)
        self.solar = Material('tmsolar.tga', colour=c(240, 240, 240), specular=(140, 140, 150), shininess=20.0, texel=8.0)
        self.glass = Material('tmglass.tga', 'alpha', colour=c(235, 240, 245), specular=(160, 160, 170), shininess=24.0, texel=10.0, shade=False)
        self.grate = Material('tmgrate.tga', 'test', colour=c(225, 225, 225), texel=5.0)
        self.flash = Material('tmflash.tga', 'add', shade=False)
        self.glow = Material('tmglow.tga', 'add', shade=False)
        self.house = Material('tmpanel.tga', colour=(255, 255, 255), texel=12.0, shade=False)
        self.team = Material('zhcatmteam.tga', colour=c(255, 255, 255), texel=8.0)
        if body == 2:
            self.window = Material('tmchar.tga', colour=(70, 70, 74), texel=8.0)
        elif night:
            self.window = Material('tmwindowlit.tga', colour=(255, 255, 255), emissive=(230, 215, 180), shade=False)
        else:
            self.window = Material('tmwindow.tga', colour=c(245, 245, 245), specular=(90, 90, 96), shininess=16.0)


# ---------------------------------------------------------------------------------------------
# Building blocks

def panel(geo, side, at, u0, u1, z0, z1):
    """One picture on a wall that faces side ('x+', 'x-', 'y+', 'y-') at the coordinate at."""
    if side == 'x+':
        geo.quad01((at, u0, z0), (at, u1, z0), (at, u1, z1), (at, u0, z1))
    elif side == 'x-':
        geo.quad01((at, u1, z0), (at, u0, z0), (at, u0, z1), (at, u1, z1))
    elif side == 'y+':
        geo.quad01((u1, at, z0), (u0, at, z0), (u0, at, z1), (u1, at, z1))
    else:
        geo.quad01((u0, at, z0), (u1, at, z0), (u1, at, z1), (u0, at, z1))


def windows(m, L, side, at, u0, u1, z0, rows=1, cols=4, w=3.0, h=3.4, floor=6.0, sill=True):
    """Rows of windows with sills on a wall."""
    glass, trim = m.geo(L.window), m.geo(L.base)
    sign = 1 if side[1] == '+' else -1
    step = (u1 - u0) / cols
    for r in range(rows):
        z = z0 + r * floor
        for c in range(cols):
            u = u0 + (c + 0.5) * step
            panel(glass, side, at + sign * 0.12, u - w / 2, u + w / 2, z, z + h)
            if sill:
                size = (0.7, w + 0.8, 0.4) if side[0] == 'x' else (w + 0.8, 0.7, 0.4)
                pos = (at + sign * 0.3, u) if side[0] == 'x' else (u, at + sign * 0.3)
                trim.box(pos[0], pos[1], z - 0.3, *size)


def lamp(m, L, x, y, z, bone='ROOT', size=5.0):
    """A small lamp; at night a glow (two crossed quads) around it."""
    m.geo(L.dark, bone).box(x, y, z, 0.9, 0.9, 0.9)
    if L.night:
        g, s = m.geo(L.glow, bone), size / 2
        g.quad01((x - s, y, z - s), (x + s, y, z - s), (x + s, y, z + s), (x - s, y, z + s))
        g.quad01((x, y - s, z - s), (x, y + s, z - s), (x, y + s, z + s), (x, y - s, z + s))


def vent(m, L, x, y, z, bone=None, r=2.2):
    """A roof fan: drum, ring, grate; its blades turn with a bone."""
    m.geo(L.metal).lathe((x, y, z), [(r + 0.5, 0), (r + 0.5, 1.6), (r, 1.6), (r, 0.6)], 12, (False, False))
    b = m.bone(bone, (x, y, z + 0.9)) if bone else 'ROOT'
    g = m.geo(L.dark, b)
    for k in range(4):
        a = math.pi / 2 * k
        g.slab((x + math.cos(a) * r / 2, y + math.sin(a) * r / 2, z + 0.9), (r, 0.9, 0.16), a, 0.0, 0.5)
    g.cylinder((x, y, z + 0.6), 0.7, 0.5, segments=6)


def air_conditioner(m, L, x, y, z, s=3.0):
    m.geo(L.metal).block(x, y, z, s, s * 0.8, s * 0.6, 0.2)
    panel(m.geo(L.grate), 'x+', x + s / 2 + 0.05, y - s * 0.35, y + s * 0.35, z + 0.2, z + s * 0.5)


def pipe(m, L, pts, r=0.7, material=None):
    g = m.geo(material or L.metal)
    for a, b in zip(pts, pts[1:]):
        g.beam(a, b, r * 1.8)
    for p in pts[1:-1]:
        g.sphere(p, r * 1.25, 6, 4)


def fence(m, L, pts, h=4.0):
    """A wire mesh fence (alpha test) between posts."""
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        m.geo(L.grate).poly([(x0, y0, 0.2), (x1, y1, 0.2), (x1, y1, h), (x0, y0, h)],
                            [(0, 0), (math.dist((x0, y0), (x1, y1)) / 6, 0), (math.dist((x0, y0), (x1, y1)) / 6, h / 6), (0, h / 6)])
    for x, y in pts:
        m.geo(L.metal).box(x, y, h / 2 + 0.2, 0.5, 0.5, h + 0.4)


def sandbags(m, L, x0, x1, y, rows=2, axis='x'):
    """A wall of sandbags along x (or along y at x = y, axis 'y')."""
    g = m.geo(L.sand)
    n = max(1, int(abs(x1 - x0) / 2.4))
    for r in range(rows):
        for k in range(n - r % 2):
            u = x0 + (k + 0.5 + 0.5 * (r % 2)) * (x1 - x0) / n
            p, s = ((u, y), (2.4, 1.3)) if axis == 'x' else ((y, u), (1.3, 2.4))
            g.block(p[0], p[1], r * 0.95, s[0], s[1], 1.0, 0.3)


def crate(m, L, x, y, z, s=2.4, bone='ROOT', name=None):
    g = m.geo(L.wood, bone, name)
    g.block(x, y, z, s, s, s, 0.12)
    for dx in (-1, 1):
        g.box(x + dx * s * 0.42, y, z + s / 2, s * 0.12, s * 1.04, s * 1.02)


def antenna(m, L, x, y, z, h, blink=None):
    g = m.geo(L.metal)
    g.cylinder((x, y, z), h, 0.35, 0.12, segments=5)
    for k in range(3):
        g.box(x, y, z + h * (0.55 + 0.15 * k), 0.15, 2.4 - 0.6 * k, 0.15)
    if blink:
        b = m.bone(blink, (x, y, z + h + 0.4))
        m.geo(Material('tmglow.tga', colour=(230, 40, 30), emissive=(220, 30, 20), shade=False), b).sphere((x, y, z + h + 0.4), 0.5, 6, 4)
        g = m.geo(L.glow.but(colour=(255, 90, 70)), b)
        g.quad01((x - 1.6, y, z + h - 1.2), (x + 1.6, y, z + h - 1.2), (x + 1.6, y, z + h + 2), (x - 1.6, y, z + h + 2))
        g.quad01((x, y - 1.6, z + h - 1.2), (x, y + 1.6, z + h - 1.2), (x, y + 1.6, z + h + 2), (x, y - 1.6, z + h + 2))


def flag(m, L, x, y, z, h=14.0, w=8.0):
    """A pole with a cloth that hangs on five bones (skin); the bones wave in the animation flag_tracks()."""
    m.geo(L.metal).cylinder((x, y, z), h, 0.3, 0.2, segments=6)
    m.geo(L.metal).sphere((x, y, z + h), 0.5, 6, 4)
    cloth = Material('zhcatmflag.tga', attributes=TWO, shade=False)
    g = m.skin(cloth, 'Flag')
    parent = 'ROOT'
    columns = []
    for k in range(6):
        u = k / 5
        px = x - u * w
        if k < 5:
            parent = m.bone('FLAG%02d' % (k + 1), (px, y, z + h - 2.5), parent)
        g.bone = m.index['FLAG%02d' % min(5, k + 1)]
        columns.append([g._vertex((px, y, z + h - 5.2 + 4.8 * v), (0, -1, 0), (u, v)) for v in (0, 0.5, 1)])
    for c0, c1 in zip(columns, columns[1:]):
        for k in range(2):
            g.f += [(c1[k], c0[k], c0[k + 1]), (c1[k], c0[k + 1], c1[k + 1])]


def flag_tracks(frames):
    return {'FLAG%02d' % (k + 1): {'turn': lambda i, k=k: quat('z', (6 + 6 * k) * math.sin(2 * math.pi * (3 * i / frames) - 0.9 * k))}
            for k in range(5)}


def rubble_heap(m, L, cx, cy, sx, sy, h, seed, count):
    """Broken slabs, bent beams and dust, higher in the middle."""
    rnd = random.Random(seed)
    m.geo(L.char).lathe((cx, cy, 0), [(max(sx, sy) * 0.52, 0), (max(sx, sy) * 0.38, h * 0.25), (max(sx, sy) * 0.15, h * 0.42), (0, h * 0.45)], 11, (False, False))
    for k in range(count):
        a, r = rnd.uniform(0, 2 * math.pi), math.sqrt(rnd.random())
        x, y = cx + math.cos(a) * r * sx * 0.45, cy + math.sin(a) * r * sy * 0.45
        z = (1 - r) * h * 0.55 + 0.6
        size = (rnd.uniform(1.5, 0.16 * sx + 2), rnd.uniform(1.2, 0.12 * sy + 2), rnd.uniform(0.5, 1.6))
        m.geo((L.char, L.wall, L.wall2, L.base)[k % 4]).slab((x, y, z), size, rnd.uniform(0, 3.1), rnd.uniform(-0.6, 0.6), rnd.uniform(-0.6, 0.6))
    for k in range(count // 5):
        x, y = cx + rnd.uniform(-0.3, 0.3) * sx, cy + rnd.uniform(-0.3, 0.3) * sy
        m.geo(L.dark).beam((x, y, 0), (x + rnd.uniform(-4, 4), y + rnd.uniform(-4, 4), h * rnd.uniform(0.5, 1.0)), 0.6)


def wreck(m, L, seed, size, hits=3):
    """Damage to a finished building or vehicle: dents in all meshes on the root bone, scorched slabs, loose parts."""
    if not L.body:
        return
    rnd = random.Random(seed * 10 + L.body)
    sx, sy, sz = size
    impacts = []
    for _ in range(hits * L.body):
        a = rnd.uniform(0, 2 * math.pi)
        impacts.append((math.cos(a) * sx * 0.42, math.sin(a) * sy * 0.42, rnd.uniform(0.3, 0.95) * sz, rnd.uniform(0.12, 0.22) * max(sx, sy)))
    for name, (bone, mat, geo, skin) in m.meshes.items():
        if bone != 'ROOT' or skin:
            continue
        for i, p in enumerate(geo.v):
            for hx, hy, hz, r in impacts:
                d = math.dist(p, (hx, hy, hz))
                if d < r and p[2] > 0.5:
                    k = 0.35 * (1 - d / r) * L.body
                    p = (p[0] * (1 - 0.35 * k), p[1] * (1 - 0.35 * k), max(0.0, p[2] - 0.22 * k * r))
            geo.v[i] = p
    for hx, hy, hz, r in impacts:
        m.geo(L.char).slab((hx * 1.04, hy * 1.04, hz * 0.7), (r * 0.8, r * 0.7, r * 0.35), rnd.uniform(0, 3), rnd.uniform(-0.8, 0.8), rnd.uniform(-0.8, 0.8))
        m.geo(L.dark).beam((hx * 0.8, hy * 0.8, hz * 0.6), (hx * 1.15, hy * 1.15, hz * rnd.uniform(0.7, 1.1)), 0.5)
    for k in range(5 * L.body):
        a = rnd.uniform(0, 2 * math.pi)
        s = rnd.uniform(0.8, 2.2)
        m.geo(L.char).slab((math.cos(a) * sx * 0.5, math.sin(a) * sy * 0.5, s * 0.25), (s, s * 0.7, s * 0.5), a, 0.2, 0.1)
    m.bone('SMOKE01', (impacts[0][0] * 0.8, impacts[0][1] * 0.8, impacts[0][2]))
    if L.body > 1:
        m.bone('FIRE01', (impacts[1][0] * 0.8, impacts[1][1] * 0.8, impacts[1][2]))


# ---------------------------------------------------------------------------------------------
# Buildings

def headquarters(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 56, 56, 1.6, 0.8)
    m.geo(L.asphalt).box(20, 0, 1.65, 15, 16, 0.12)
    wall, wall2, roof, metal = m.geo(L.wall), m.geo(L.wall2), m.geo(L.roof), m.geo(L.metal)
    house = m.geo(L.house, name='HOUSECOLOR01')
    # main block with two floors
    wall.block(-7, 2, 1.6, 38, 36, 13, 0.7)
    wall2.block(-7, 2, 14.4, 39.4, 37.4, 1.0, 0.3)
    for side, at, u0, u1 in (('y+', 20, -24, 10), ('y-', -16, -24, 10), ('x-', -26, -14, 18)):
        windows(m, L, side, at, u0, u1, 4.2, 2, 6, 3.4, 3.6, 5.6)
    windows(m, L, 'x+', 12, 8, 19, 4.2, 2, 2, 3.4, 3.6, 5.6)
    windows(m, L, 'x+', 12, -15, -6, 9.8, 1, 2, 3.4, 3.6)
    # entrance with a gate, canopy and steps
    m.geo(L.dark).box(12.2, 1, 5.4, 0.8, 11, 7.6)
    panel(m.geo(L.hazard), 'x+', 12.7, -4.8, 6.8, 9.2, 10.2)
    for y in (-5.6, 7.6):
        wall2.block(14, y, 1.6, 2, 1.6, 8.6, 0.3)
        lamp(m, L, 15.3, y, 7.6)
    house.box(14.5, 1, 10.7, 6.5, 15.6, 0.7)
    for k in range(3):
        m.geo(L.base).box(14 + k * 1.4, 1, 2.3 - 0.35 * k, 1.4, 11, 0.8)
    # supply dock beside the main block: platform, crane, crates
    m.geo(L.hazard).box(-7, -20, 2.1, 30, 1, 1.0)
    m.geo(L.base).box(-7, -23, 2.1, 30, 7, 1.0)
    crate(m, L, -18, -23.5, 2.6)
    crate(m, L, -15.2, -23.2, 2.6)
    crate(m, L, -16.7, -23.4, 5.0)
    crate(m, L, 5, -23, 2.6, 2.8)
    b = m.bone('CRANE01', (-7, -21, 2.6))
    g = m.geo(L.metal, b)
    g.cylinder((-7, -21, 2.6), 12.5, 0.9, 0.7, segments=8)
    m.geo(L.hazard, b).beam((-11, -21, 14.6), (3, -21, 14.6), 1.1)
    g.beam((-7, -21, 18), (2.4, -21, 15), 0.25)
    g.beam((-7, -21, 18), (-10.6, -21, 15), 0.25)
    g.cylinder((-7, -21, 14.8), 3.4, 0.4, 0.2, segments=6)
    g.beam((2.2, -21, 14.4), (2.2, -21, 9), 0.18)
    crate(m, L, 2.2, -21, 7, 2.0, b)
    # tower with a glazed control room
    tx, ty = (-12, 8) if L.a else (-14, 10)
    if L.a:
        wall.block(tx, ty, 15, 13, 13, 9, 0.6)
        windows(m, L, 'x+', tx + 6.5, ty - 6, ty + 6, 17, 1, 3, 2.8, 4)
        windows(m, L, 'y+', ty + 6.5, tx - 6, tx + 6, 17, 1, 3, 2.8, 4)
        wall2.block(tx, ty, 24, 15, 15, 1, 0.3)
        m.geo(L.dark).block(tx, ty, 25, 9, 9, 4.4, 0.3)
        m.geo(L.glass).frustum((tx - 6, ty - 6, 25), (tx + 6, ty + 6, 29.4), (tx - 7, tx + 7, ty - 7, ty + 7), (False, False))
        for sx in (-1, 1):
            for sy in (-1, 1):
                metal.beam((tx + 6 * sx, ty + 6 * sy, 25), (tx + 7 * sx, ty + 7 * sy, 29.4), 0.5)
        house.block(tx, ty, 29.4, 15.4, 15.4, 1.2, 0.4)
        air_conditioner(m, L, 2, 12, 15.4, 4)
        air_conditioner(m, L, 2, 7, 15.4, 4)
        vent(m, L, -20, -8, 15.4, 'FAN01')
        vent(m, L, -14, -8, 15.4, 'FAN02')
        dish_at = (3, -7)
    else:
        roof.gable(-26.5, -2, -16.6, 20.6, 15.4, 8.5, 1.2, m.geo(L.wall))
        wall.cylinder((tx + 16, ty - 2, 15), 11, 5.6, 5.6, segments=14)
        for k in range(7):
            a = 2 * math.pi * k / 7
            wall2.slab((tx + 16 + math.cos(a) * 5.7, ty - 2 + math.sin(a) * 5.7, 21), (0.6, 2.0, 3.0), a)
        wall2.cylinder((tx + 16, ty - 2, 25.4), 1.0, 6.8, 6.8, segments=14)
        for k in range(14):
            a = 2 * math.pi * k / 14
            metal.beam((tx + 16 + math.cos(a) * 6.4, ty - 2 + math.sin(a) * 6.4, 26.4), (tx + 16 + math.cos(a) * 6.4, ty - 2 + math.sin(a) * 6.4, 29.6), 0.3)
        roof.lathe((tx + 16, ty - 2, 29.4), [(7.4, 0), (5, 2.6), (1.4, 4.8), (0, 5.2)], 14, (True, False))
        house.cylinder((tx + 16, ty - 2, 24.4), 1.0, 5.9, 5.9, segments=14)
        for x in (-20, -8):
            wall.block(x, -6, 17, 3, 3, 9, 0.3)
            wall2.block(x, -6, 26, 3.6, 3.6, 0.7, 0.2)
        dish_at = (6, -10)
    # radar dish that turns
    dx, dy = dish_at
    metal.cylinder((dx, dy, 15.4), 3.4, 1.4, 1.0, segments=8)
    d = m.bone('DISH01', (dx, dy, 18.8))
    dish(m, L, dx, dy, 18.8, 5.4, d)
    antenna(m, L, -24, 18, 15.4, 12, 'BLINK01')
    flag(m, L, 24, 24, 1.6)
    # yard: sandbags, barrels, fence
    sandbags(m, L, 10, 26, -26.5)
    sandbags(m, L, 16, 25, 26.5, 2, 'x')
    for x, y in ((8, 23.5), (10, 24.3), (9.4, 22)):
        m.geo(L.hazard).cylinder((x, y, 1.6), 2.6, 1.0, segments=9)
    fence(m, L, [(-27, -27), (-27, 27), (4, 27)])
    # supply trucks: way into the dock and out of it
    m.bone('DOCKSTART', (-7, -52, 0))
    m.bone('DOCKACTION', (-7, -41, 0))
    m.bone('DOCKEND', (-32, -52, 0))
    for k in range(5):
        m.bone('DOCKWAITING%02d' % (k + 1), (-7 + 18 * k, -66, 0))
    wreck(m, L, 11, (44, 44, 26))
    return m


def dish(m, L, x, y, z, r, bone):
    """A bowl on a fork with its receiver on a tripod; looks along +x and up."""
    metal = m.geo(L.metal, bone)
    metal.box(x, y, z + 0.8, 1.4, r * 0.9, 1.0)
    for s in (-1, 1):
        metal.box(x, y + s * r * 0.4, z + 2.2, 1.0, 0.6, 3.2)
    bowl = m.geo(L.metal.but(attributes=TWO, colour=(230, 232, 236)), bone)
    rings = []
    for k in range(4):
        rr, dd = r * (k + 0.05) / 3, 0.32 * r * (k / 3) ** 2
        ring = []
        for j in range(12):
            a = 2 * math.pi * j / 12
            px, py, pz = dd, math.cos(a) * rr, math.sin(a) * rr
            ring.append((x + px * 0.88 - pz * 0.47, y + py, z + 3.4 + px * 0.47 + pz * 0.88))
        rings.append(ring[::-1])        # the hollow side is the front
    bowl.loft(rings, (True, False), True, 8.0)
    tip = (x + 0.6 * r * 0.88, y, z + 3.4 + 0.6 * r * 0.47)
    for a in (0.5, 2.6, 4.7):
        py, pz = math.cos(a) * r * 0.9, math.sin(a) * r * 0.9
        metal.beam((x + 0.26 * r * 0.88 - pz * 0.47, y + py, z + 3.4 + 0.26 * r * 0.47 + pz * 0.88), tip, 0.2)
    metal.box(*tip, 0.8, 0.8, 0.8)


def power_plant(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 34, 34, 1.4, 0.6)
    metal, wall, wall2 = m.geo(L.metal), m.geo(L.wall), m.geo(L.wall2)
    house = m.geo(L.house, name='HOUSECOLOR01')
    if L.a:
        # reactor: ribbed drum with a dome, two cooling fans, control house
        wall2.lathe((-4, 3, 1.4), [(11.4, 0), (11.4, 2), (10.4, 3), (10.4, 11)], 20, (False, True))
        for k in range(10):
            a = 2 * math.pi * k / 10
            metal.beam((-4 + math.cos(a) * 11, 3 + math.sin(a) * 11, 1.4), (-4 + math.cos(a) * 10.7, 3 + math.sin(a) * 10.7, 13.2), 0.9)
        house.lathe((-4, 3, 12.4), [(11.2, 0), (11.2, 1.2)], 20)
        m.geo(L.panel).dome((-4, 3, 13.6), 9.6, 9.4, 20, 5)
        metal.cylinder((-4, 3, 22.4), 2.6, 1.6, 1.2, segments=10)
        lamp(m, L, -4, 3, 25.4, size=8)
        wall.block(11, -8, 1.4, 10, 13, 8, 0.5)
        windows(m, L, 'x+', 16, -14, -2, 4, 1, 3, 2.8, 3)
        windows(m, L, 'y-', -14.5, 6.5, 15.5, 4, 1, 2, 2.8, 3)
        vent(m, L, 11, -11, 9.4, 'FAN01', 2.6)
        vent(m, L, 11, -5, 9.4, 'FAN02', 2.6)
        pipe(m, L, [(4, 8, 4), (12, 8, 4), (12, 0, 4)], 0.9)
        pipe(m, L, [(4, 10, 8), (14, 10, 8), (14, 10, 1.4)], 0.6)
        smoke = (-4, 3, 25)
    else:
        # coal plant: hall with a tiled roof, two chimneys, conveyor and coal heap
        wall.block(-4, 3, 1.4, 22, 18, 11, 0.4)
        m.geo(L.roof).gable(-15, 7, -6, 12, 12.4, 5.6, 0.9, m.geo(L.wall))
        windows(m, L, 'y+', 12, -14, 6, 4, 1, 5, 2.4, 5)
        windows(m, L, 'x+', 7, -4, 10, 4, 1, 3, 2.4, 5)
        for x, y in ((-10, -9.5), (-1, -9.5)):
            wall.lathe((x, y, 1.4), [(3.2, 0), (2.7, 9), (2.1, 25.5)], 12, (False, True))
            house.lathe((x, y, 23.4), [(2.45, 0), (2.4, 1.5)], 12)
            wall2.lathe((x, y, 26.6), [(2.5, 0), (2.5, 0.8), (1.6, 0.8), (1.6, -1)], 12, (True, False))
        m.geo(L.char).lathe((12, -9, 1.4), [(5.4, 0), (3.6, 2.6), (1, 4.2), (0, 4.4)], 9, (False, False))
        m.geo(L.dark).beam((11, -8, 5.2), (5.5, 2, 12.8), 2.0, 0.6)
        for t in (0.25, 0.75):
            x, y, z = 11 - 5.5 * t, -8 + 10 * t, 5.2 + 7.6 * t
            metal.beam((x, y, 1.4), (x, y, z), 0.5)
        b = m.bone('FAN01', (7.6, 3, 10.4))
        g = m.geo(L.dark, b)
        for k in range(4):
            a = math.pi / 2 * k
            g.slab((7.7, 3 + math.cos(a) * 1.1, 10.4 + math.sin(a) * 1.1), (0.2, 0.8 + 1.2 * abs(math.cos(a)), 0.8 + 1.2 * abs(math.sin(a))), 0.0, 0.0, 0.4)
        smoke = (-10, -9.5, 27.6)
        m.bone('PLUME02', (-1, -9.5, 27.6))
    m.bone('PLUME01', smoke)
    # transformers with insulators, fence around them
    for k in range(3):
        x = 5 + 4.2 * k
        metal.block(x, 13.6, 1.4, 3, 3, 3.6, 0.3)
        for dx in (-0.8, 0.8):
            m.geo(L.wall2).lathe((x + dx, 13.6, 5), [(0.45, 0), (0.25, 0.5), (0.45, 0.9), (0.25, 1.4), (0.1, 1.8)], 6)
    fence(m, L, [(2.6, 16.6), (16.4, 16.6), (16.4, 10.6)], 3.4)
    wreck(m, L, 12, (28, 28, 22))
    return m


def barracks(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 44, 30, 1.2, 0.6)
    wall, wall2, metal = m.geo(L.wall), m.geo(L.wall2), m.geo(L.metal)
    house = m.geo(L.house, name='HOUSECOLOR01')
    wall.block(-4, 0, 1.2, 34, 22, 10, 0.4)
    if L.a:
        # half-round hall roof with ribs
        def arch(x, r=11.0, h=6.4):
            return [(x, math.cos(math.pi * k / 10) * r, 11.2 + math.sin(math.pi * k / 10) * h) for k in range(11)]
        m.geo(L.roof).loft([arch(-21), arch(13)], (False, False), True, 8.0, closed=False)
        wall2.poly(list(reversed(arch(-21))))
        wall2.poly(arch(13))
        for x in (-21, -12.5, -4, 4.5, 13):
            for a, b in zip(arch(x, 11.3, 6.8), arch(x, 11.3, 6.8)[1:]):
                metal.beam(a, b, 0.5)
    else:
        m.geo(L.roof).gable(-21, 13, -11, 11, 11.2, 7.0, 1.0, m.geo(L.wall))
        for x in (-14, -2):
            wall.block(x, 5, 13, 2.2, 2.2, 7.5, 0.2)
    windows(m, L, 'y+', 11, -20, 12, 4, 1, 7, 2.6, 3.8)
    windows(m, L, 'y-', -11, -20, 12, 4, 1, 7, 2.6, 3.8)
    # entrance hall towards +x
    wall2.block(16, 0, 1.2, 8, 12, 8, 0.4)
    house.block(16.4, 0, 9.2, 9.6, 13.4, 0.9, 0.3)
    m.geo(L.dark).box(20.1, 0, 4.2, 0.4, 5, 6)
    panel(m.geo(L.window), 'x+', 20.1, -5.2, -3, 4, 7)
    panel(m.geo(L.window), 'x+', 20.1, 3, 5.2, 4, 7)
    for y in (-3.2, 3.2):
        lamp(m, L, 20.7, y, 7.8)
    # watch platform on stilts
    for dx in (-2.4, 2.4):
        for dy in (-2.4, 2.4):
            m.geo(L.wood).beam((15.5 + dx, 11 + dy, 1.2), (15.5 + dx, 11 + dy, 12), 0.6)
    m.geo(L.wood).box(15.5, 11, 12.2, 6.4, 6.4, 0.5)
    fence(m, L, [(12.4, 7.9), (18.6, 7.9), (18.6, 14.1), (12.4, 14.1)], 0.1)
    for a, b in (((12.4, 7.9), (18.6, 7.9)), ((18.6, 7.9), (18.6, 14.1)), ((18.6, 14.1), (12.4, 14.1)), ((12.4, 14.1), (12.4, 7.9))):
        m.geo(L.wood).beam((a[0], a[1], 14.2), (b[0], b[1], 14.2), 0.35)
        m.geo(L.wood).beam((a[0], a[1], 12.4), (a[0], a[1], 18), 0.4)
    m.geo(L.roof).loft([[(12, 7.5, 17.8), (19, 7.5, 17.8), (19, 14.5, 17.8), (12, 14.5, 17.8)], [(15.4, 10.9, 20.2), (15.6, 10.9, 20.2), (15.6, 11.1, 20.2), (15.4, 11.1, 20.2)]])
    flag(m, L, 19.5, -12.5, 1.2, 13, 7)
    sandbags(m, L, 9, 20, -14.4)
    crate(m, L, 6, -13.2, 1.2)
    crate(m, L, 3.2, -13, 1.2, 2.0)
    antenna(m, L, -18, 0, 17 if L.a else 18, 7, 'BLINK01')
    wreck(m, L, 13, (36, 22, 16))
    return m


def factory(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 52, 40, 1.2, 0.6)
    m.geo(L.asphalt).box(23, 1, 1.25, 6, 20, 0.12)
    wall, wall2, metal, roof = m.geo(L.wall), m.geo(L.wall2), m.geo(L.metal), m.geo(L.roof)
    house = m.geo(L.house, name='HOUSECOLOR01')
    # hall: side walls, back wall, front wall around the gate; the inside is open for the view through the gate
    wall.box(-3, 17.3, 8.2, 42, 1.4, 14)
    wall.box(-3, -15.3, 8.2, 42, 1.4, 14)
    wall.box(-23.3, 1, 8.2, 1.4, 34, 14)
    for y0, y1 in ((-16, -8), (10, 18)):
        wall.box(17.3, (y0 + y1) / 2, 8.2, 1.4, y1 - y0, 14)
    wall.box(17.3, 1, 13.9, 1.4, 18, 2.6)
    m.geo(L.asphalt).box(-3, 1, 1.3, 40, 32, 0.16)
    m.geo(L.dark).box(-22.4, 1, 7, 0.3, 30, 11)
    # gate that rolls up behind the lintel (bone DOOR01)
    d = m.bone('DOOR01', (18.4, 1, 1.4))
    g = m.geo(L.panel, d)
    for k in range(6):
        g.box(18.4, 1, 2.4 + 1.9 * k, 0.5, 17.6, 1.7)
    m.geo(L.hazard, d).box(18.45, 1, 1.75, 0.7, 17.6, 0.7)
    house.box(18.9, 1, 14.6, 2.2, 21, 3.2)
    for y in (-8.8, 10.8):
        m.geo(L.hazard).box(18.7, y, 7, 1.8, 1.4, 11.4)
        lamp(m, L, 19.9, y, 12.4)
    if L.a:
        # saw-tooth roof with a glass front in every tooth
        for k in range(4):
            x = -24 + 10.5 * k
            roof.poly([(x, -16, 15.2), (x + 10.5, -16, 15.2), (x + 10.5, 18, 20.2), (x + 10.5, 18, 20.2)][:1] + [(x + 10.5, -16, 20.2), (x + 10.5, 18, 20.2), (x, 18, 15.2)])
            wall2.poly([(x, -16, 15.2), (x + 10.5, -16, 15.2), (x + 10.5, -16, 20.2)])
            wall2.poly([(x + 10.5, 18, 15.2), (x, 18, 15.2), (x + 10.5, 18, 20.2)])
            for j in range(5):
                panel(m.geo(L.window), 'x+', x + 10.52, -15.6 + 6.7 * j, -9.4 + 6.7 * j, 15.5, 19.9)
            wall2.box(x + 10.5, 1, 20.3, 0.7, 34.6, 0.6)
    else:
        # curved roof on trusses, two brick stacks
        def arch(x):
            return [(x, 1 + math.cos(math.pi * k / 10) * 17.6, 15.2 + math.sin(math.pi * k / 10) * 6.0) for k in range(11)]
        m.geo(Material('tmcorrugated.tga', colour=(150, 104, 84), texel=16.0)).loft([arch(-24.6), arch(18.6)], (False, False), True, 8.0, closed=False)
        wall.poly(list(reversed(arch(-24))))
        wall.poly(arch(18))
        for x in (-16, -6, 4):
            for y in (-5, 7):
                m.geo(L.glass).slab((x, 1 + y, 20.9 - abs(y) * 0.12), (6, 4, 0.5), 0, 0, -y * 0.05)
        for x in (-19, -13):
            wall.block(x, 14, 15, 3, 3, 9, 0.25)
            wall2.block(x, 14, 24, 3.6, 3.6, 0.6, 0.2)
        m.bone('PLUME01', (-19, 14, 24.8))
    windows(m, L, 'y+', 18, -22, 16, 5, 1, 7, 3.0, 4.6)
    windows(m, L, 'y-', -16, -22, 16, 5, 1, 7, 3.0, 4.6)
    # travelling crane along the side
    for x in (-20, -2, 14):
        metal.beam((x, -18.6, 1.2), (x, -18.6, 12), 0.8)
    m.geo(L.hazard).beam((-22, -18.6, 12.3), (16, -18.6, 12.3), 0.9)
    c = m.bone('CRANE01', (-14, -18.6, 12.6))
    m.geo(L.metal, c).block(-14, -18.6, 12.7, 3, 2.2, 1.8, 0.2)
    m.geo(L.metal, c).beam((-14, -18.6, 12.7), (-14, -18.6, 6.4), 0.2)
    m.geo(L.dark, c).box(-14, -18.6, 5.6, 3.4, 1.6, 1.6)
    vent(m, L, -10, 21 - 4.5, 19 if L.a else 18.6, 'FAN01', 1.8) if L.a else None
    pipe(m, L, [(-20, 19, 1.4), (-20, 19, 9), (-8, 19, 9), (-8, 19, 1.4)], 0.6)
    for k in range(4):
        m.geo(L.metal).cylinder((21 + (k % 2) * 2.1, -14 + (k // 2) * 2.1, 1.2), 2.8, 0.95, segments=9)
    m.geo(L.rubber).cylinder((-24.8, -12, 2.4), 1.0, 1.4, axis='x', segments=10)
    wreck(m, L, 14, (44, 34, 20))
    return m


def laboratory(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 40, 34, 1.4, 0.8)
    wall, wall2, metal = m.geo(L.wall), m.geo(L.wall2), m.geo(L.metal)
    house = m.geo(L.house, name='HOUSECOLOR01')
    wall.block(-8, 0, 1.4, 20, 28, 12, 0.6)
    for side, at, u0, u1 in (('y+', 14, -17, 1), ('y-', -14, -17, 1), ('x-', -18, -13, 13)):
        windows(m, L, side, at, u0, u1, 3.6, 2, 4, 2.8, 3.2, 5.2)
    house.block(-8, 0, 13.4, 21, 29, 0.9, 0.3)
    # glazed hall with a core that glows
    m.geo(L.glass).lathe((10, 0, 1.4), [(8.6, 0), (8.6, 7), (7.2, 10.4), (4.2, 12.8), (0, 13.6)], 16, (False, False))
    for k in range(8):
        a = 2 * math.pi * k / 8
        prof = [(8.7, 1.4), (8.7, 8.4), (7.3, 11.8), (4.3, 14.2), (0.2, 15.1)]
        for (r0, z0), (r1, z1) in zip(prof, prof[1:]):
            metal.beam((10 + math.cos(a) * r0, math.sin(a) * r0, z0), (10 + math.cos(a) * r1, math.sin(a) * r1, z1), 0.35)
    metal.lathe((10, 0, 1.4), [(3.2, 0), (2.4, 1.4), (1.4, 2)], 10)
    core = m.bone('CORE01', (10, 0, 7))
    lit = Material('tmglow.tga', colour=(90, 200, 230), emissive=(60, 170, 210), shade=False)
    m.geo(lit, core).lathe((10, 0, 7), [(0, -3), (2, -1), (2, 1), (0, 3)], 6, (False, False))
    for k in range(3):
        a = 2 * math.pi * k / 3
        m.geo(L.metal, core).box(10 + math.cos(a) * 3.4, math.sin(a) * 3.4, 7, 0.8, 0.8, 2.6)
    # solar field on the roof, tanks, small dish
    for k in range(3):
        m.geo(L.solar).slab((-12, -8.5 + 8.5 * k, 16.4), (8, 7, 0.4), 0, -0.45, 0)
        metal.beam((-14, -8.5 + 8.5 * k, 14.3), (-14, -8.5 + 8.5 * k, 17.6), 0.4)
        metal.beam((-10, -8.5 + 8.5 * k, 14.3), (-10, -8.5 + 8.5 * k, 15.4), 0.4)
    d = m.bone('DISH01', (-3, 8, 14.3))
    dish(m, L, -3, 8, 14.3, 3.2, d)
    for y in (-12.6, 12.6):
        wall2.cylinder((13, y, 3.6), 5, 2.6, segments=12, axis='x') if L.a else wall2.dome((14, y, 1.4), 3.4, 6)
        m.geo(L.dark).box(15.5, y, 2.4, 1, 4, 2.4)
    antenna(m, L, -4, -10, 14.3, 9, 'BLINK01')
    wreck(m, L, 15, (34, 28, 16))
    return m


def bunker(name, L):
    """Low garrison building; FIREPOINT bones stand behind the slits."""
    m = Model(name)
    wall2, base = m.geo(L.wall2), m.geo(L.base)
    base.loft([[(-13, -10, 0), (13, -10, 0), (13, 10, 0), (-13, 10, 0)], [(-10, -7.4, 5), (10, -7.4, 5), (10, 7.4, 5), (-10, 7.4, 5)]])
    for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        wall2.block(sx * 8.6, sy * 6, 5, 2.6, 2.6, 2.2, 0.2)
    m.geo(L.dark).block(0, 0, 5, 17, 12, 2.0, 0.1)
    wall2.block(0, 0, 7, 21, 15.4, 1.8, 0.6)
    m.geo(L.house, name='HOUSECOLOR01').block(0, 0, 8.8, 8, 6, 0.5, 0.1)
    if L.a:
        antenna(m, L, -7, 4, 8.8, 6)
    else:
        sandbags(m, L, -8, 8, 0, 1)
    m.geo(L.dark).box(-11.8, 0, 2.6, 1.4, 4, 4.6)
    sandbags(m, L, -6, 6, 11.2)
    sandbags(m, L, -6, 6, -11.2)
    sandbags(m, L, -5, 5, 14, 2, 'y')
    for k, (x, y) in enumerate(((9.6, 3), (9.6, -3), (3, 6.8), (3, -6.8), (-5, 6.8), (-5, -6.8), (-9.6, 3), (-9.6, -3))):
        m.bone('FIREPOINT%02d' % (k + 1), (x, y, 6))
    wreck(m, L, 16, (22, 16, 8), 2)
    return m


def garrison_flag(name):
    """Shown on a bunker while somebody is inside."""
    L = Look('A')
    m = Model(name)
    flag(m, L, 0, 0, 9, 9, 6)
    return m


def tower(name, L):
    m = Model(name)
    m.geo(L.base).lathe((0, 0, 0), [(8, 0), (8, 1.4), (6.8, 2.2)], 8)
    m.geo(L.wall).lathe((0, 0, 2.2), [(5.4, 0), (4.2, 15)], 8, (False, True))
    for k in range(4):
        a = math.pi / 2 * k + math.pi / 4
        m.geo(L.metal).beam((math.cos(a) * 6.4, math.sin(a) * 6.4, 1.6), (math.cos(a) * 4.5, math.sin(a) * 4.5, 16.4), 0.8)
    m.geo(L.wall2).lathe((0, 0, 16.6), [(6.6, 0), (6.6, 1.4)], 8)
    m.geo(L.house, name='HOUSECOLOR01').lathe((0, 0, 14.4), [(4.9, 0), (4.8, 1.4)], 8)
    lamp(m, L, 6.2, 0, 15.4)
    t = m.bone('TURRET01', (0, 0, 18.2))
    m.geo(L.dark, t).cylinder((0, 0, 18), 1.0, 4.4, segments=12)
    if L.a:
        g = m.geo(L.panel, t)
        g.frustum((-4.6, -3.6, 19), (3.6, 3.6, 23), (-3.8, 2.2, -2.8, 2.8))
        for s in (-1, 1):
            m.geo(L.team, t).box(-1, s * 3.4, 20.6, 5, 0.6, 2.2)
        e = m.bone('TURRETEL01', (2.4, 0, 21), t)
        for k, y in enumerate((1.5, -1.5)):
            b = m.bone('BARREL%02d' % (k + 1), (3, y, 21), e)
            m.geo(L.metal, b).cylinder((2, y, 21), 9, 0.65, 0.5, 'x', 8)
            m.geo(L.dark, b).cylinder((9.4, y, 21), 2, 0.85, 0.85, 'x', 8)
            muzzle(m, L, k + 1, (11.4, y, 21), b)
    else:
        # beam tower: stacked rings and a glowing ball
        m.geo(L.metal, t).lathe((0, 0, 19), [(3, 0), (1.4, 1), (1.1, 6)], 10)
        for z in (20.6, 22.2, 23.8):
            m.geo(Material('tmmetal.tga', colour=(210, 140, 80), specular=(120, 90, 60)), t).lathe((0, 0, z), [(1.2, -0.35), (2.4, 0), (1.2, 0.35)], 12, (False, False))
        e = m.bone('TURRETEL01', (0, 0, 26.4), t)
        m.geo(Material('tmglow.tga', colour=(120, 190, 255), emissive=(90, 160, 240), shade=False), e).sphere((0, 0, 26.4), 1.9, 10, 8)
        muzzle(m, L, 1, (2.0, 0, 26.4), e, 5.0)
    wreck(m, L, 17, (10, 10, 18), 2)
    return m


def muzzle(m, L, number, pos, parent, size=7.0):
    """Muzzle bone (effects, projectiles) and a flash on a bone of its own that the draw module hides."""
    m.bone('MUZZLE%02d' % number, pos, parent)
    f = m.bone('MUZZLEFX%02d' % number, pos, parent)
    g = m.geo(L.flash, f, 'Flash%02d' % number)
    x, y, z = pos
    s = size * 0.32
    g.quad01((x, y - s, z), (x + size, y - s, z), (x + size, y + s, z), (x, y + s, z))
    g.quad01((x, y, z - s), (x + size, y, z - s), (x + size, y, z + s), (x, y, z + s))


def radar(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 24, 24, 1.2, 0.5)
    m.geo(L.wall).block(-2, 0, 1.2, 17, 18, 8, 0.4)
    windows(m, L, 'y+', 9, -10, 6, 4, 1, 4, 2.6, 3)
    windows(m, L, 'y-', -9, -10, 6, 4, 1, 4, 2.6, 3)
    windows(m, L, 'x+', 6.5, 1, 8, 4, 1, 2, 2.6, 3)
    m.geo(L.dark).box(6.6, -4, 4, 0.4, 4, 5.6)
    m.geo(L.house, name='HOUSECOLOR01').block(-2, 0, 9.2, 18, 19, 0.8, 0.2)
    m.geo(L.metal).lathe((-2, 0, 10), [(3.4, 0), (2.2, 2.6)], 10)
    d = m.bone('DISH01', (-2, 0, 12.6))
    dish(m, L, -2, 0, 12.6, 7.4, d)
    antenna(m, L, 4, 6.6, 10, 10, 'BLINK01')
    antenna(m, L, -8.4, -7, 10, 7)
    air_conditioner(m, L, 3.6, -5.6, 10, 2.6)
    fence(m, L, [(11.4, -11.4), (11.4, 11.4), (-11.4, 11.4)], 3.4)
    wreck(m, L, 18, (20, 18, 12), 2)
    return m


def airfield(name, L):
    m = Model(name)
    m.geo(L.asphalt).block(0, 0, 0, 60, 60, 1.0, 0.6)
    line = m.geo(Material('tmplaster.tga', colour=(230, 230, 215), texel=20.0, shade=False))
    wall, wall2, metal = m.geo(L.wall), m.geo(L.wall2), m.geo(L.metal)
    house = m.geo(L.house, name='HOUSECOLOR01')
    # four parking places with marks
    for col, x in enumerate((2, 20)):
        for row, y in enumerate((14, -14)):
            for dx in (-7.4, 7.4):
                line.box(x + dx, y, 1.05, 0.7, 17, 0.12)
            line.box(x, y + (8.2 if y > 0 else -8.2), 1.05, 15.4, 0.7, 0.12)
            line.box(x, y, 1.05, 0.7, 6, 0.12)
            m.geo(L.hazard).box(x, y + (9.6 if y > 0 else -9.6), 1.3, 10, 0.8, 0.8)
            lamp(m, L, x + 8.2, y + (8.2 if y > 0 else -8.2), 1.4, size=4)
    for k in range(6):
        line.box(-5 + 6 * k, 0, 1.05, 3.4, 0.7, 0.12)
    # hangar with a half-round roof
    def arch(x, r, h, z=6.0):
        return [(x, math.cos(math.pi * k / 12) * r, z + math.sin(math.pi * k / 12) * h) for k in range(13)]
    wall.box(-20, 17.4, 3.4, 16, 1.2, 5.4)
    wall.box(-20, -17.4, 3.4, 16, 1.2, 5.4)
    wall.poly([(-28, 18, 1), (-28, -18, 1), (-28, -18, 6), (-28, 18, 6)])
    wall.poly(list(reversed(arch(-28, 18, 9))))
    m.geo(L.roof.but(attributes=TWO)).loft([arch(-28.4, 18.4, 9.2), arch(-11.6, 18.4, 9.2)], (False, False), True, 8.0, closed=False)
    house.loft([arch(-12.4, 18.8, 9.6), arch(-11.4, 18.8, 9.6)], (False, False), False, None, closed=False)
    m.geo(L.dark).poly(arch(-26, 17.6, 8.8))
    m.geo(L.dark).poly([(-26, -17.6, 1), (-26, 17.6, 1), (-26, 17.6, 6), (-26, -17.6, 6)])
    for y in (-13, 13):
        m.geo(L.panel).box(-12.4, y, 4.8, 0.6, 9, 7.6)
    # control tower
    wall2.block(-20, -24.5, 1, 9, 9, 13, 0.4)
    m.geo(L.dark).block(-20, -24.5, 14, 7, 7, 4, 0.2)
    m.geo(L.glass).frustum((-25, -29.5, 14), (-15, -19.5, 18), (-26, -14, -30, -19), (False, False))
    house.block(-20, -24.5, 18, 12, 11, 0.9, 0.3)
    windows(m, L, 'x+', -15.5, -29, -20, 4, 2, 2, 2.6, 3.4, 5)
    antenna(m, L, -22, -26, 18.9, 7, 'BLINK01')
    d = m.bone('DISH01', (-18, -23, 18.9))
    dish(m, L, -18, -23, 18.9, 2.6, d)
    # fuel tanks and wind sock
    for x in (-24, -18):
        metal.cylinder((x, 24, 3.4), 5, 2.2, axis='y', segments=12)
        m.geo(L.dark).box(x, 26.4, 1.6, 3.2, 3, 1.2)
    metal.cylinder((27, 27, 1), 9, 0.25, segments=6)
    m.geo(L.hazard.but(attributes=TWO)).cylinder((21.8, 27, 9.4), 5, 0.5, 1.0, 'x', 8, (False, False))
    wreck(m, L, 19, (50, 50, 14))
    return m


def superweapon(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 30, 30, 1.6, 0.6)
    metal, wall = m.geo(L.metal), m.geo(L.wall)
    m.geo(L.wall2).lathe((-2, 0, 1.6), [(9, 0), (9, 3), (7.2, 5), (5.4, 5), (5.4, 1)], 16, (False, False))
    m.geo(L.hazard).lathe((-2, 0, 4.7), [(7.4, 0), (7.4, 0.5), (5.4, 0.5)], 16, (False, False))
    # rocket on its table
    r = m.bone('ROCKET01', (-2, 0, 4))
    m.geo(L.wall2, r).lathe((-2, 0, 5), [(1.8, 0), (2.6, 2), (2.6, 17), (1.6, 22), (0, 25.6)], 14, (True, False))
    m.geo(L.team, r).lathe((-2, 0, 12), [(2.68, 0), (2.68, 3)], 14, (False, False))
    m.geo(L.hazard, r).lathe((-2, 0, 20), [(2.7, 0), (2.7, 1)], 14, (False, False))
    for k in range(4):
        a = math.pi / 2 * k + math.pi / 4
        m.geo(L.metal, r).slab((-2 + math.cos(a) * 3.4, math.sin(a) * 3.4, 7.4), (2.6, 0.4, 4.6), a, 0.25)
    # gantry with braces
    for dx in (0, 4):
        for dy in (-2, 2):
            metal.beam((8 + dx, dy, 1.6), (8 + dx, dy, 30), 0.7)
    for k in range(7):
        z = 3 + 4 * k
        for dy in (-2, 2):
            metal.beam((8, dy, z), (12, dy, z + 4), 0.35)
        for dx in (8, 12):
            metal.beam((dx, -2, z + 4), (dx, 2, z), 0.35)
            metal.beam((dx, -2, z), (dx, 2, z), 0.35)
    for z in (13, 22):
        arm = m.bone('ARM%02d' % (1 if z == 13 else 2), (8, 0, z))
        m.geo(L.hazard, arm).box(4.4, 0, z, 7.4, 1.4, 1.0)
        m.geo(L.metal, arm).box(1.4, 0, z, 1.0, 4.4, 1.2)
    m.geo(L.house, name='HOUSECOLOR01').box(10, 0, 30.3, 5.4, 5.4, 0.7)
    antenna(m, L, 10, 0, 30.6, 4, 'BLINK01')
    wall.block(-2, 12, 1.6, 14, 5, 5, 0.3)
    windows(m, L, 'y+', 14.5, -9, 5, 3.6, 1, 4, 2.4, 2.2)
    for x, y in ((-12, -12), (-12, 12), (12, -12)):
        metal.cylinder((x, y, 1.6), 6, 1.9, segments=10)
        metal.dome((x, y, 7.6), 1.9, 1.2, 10, 3)
    pipe(m, L, [(-12, -10, 3), (-8, -4, 3)], 0.6)
    fence(m, L, [(-14.4, -14.4), (14.4, -14.4), (14.4, 14.4)], 3.4)
    wreck(m, L, 20, (26, 26, 20))
    return m


def outpost(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 14, 14, 0.8, 0.4)
    m.geo(L.wall).block(-1, 0, 0.8, 9, 9, 6, 0.4)
    m.geo(L.house, name='HOUSECOLOR01').block(-1, 0, 6.8, 10.4, 10.4, 0.8, 0.3)
    windows(m, L, 'y+', 4.5, -5, 3, 3, 1, 2, 2.2, 2.4)
    windows(m, L, 'y-', -4.5, -5, 3, 3, 1, 2, 2.2, 2.4)
    m.geo(L.dark).box(3.6, 0, 3, 0.3, 2.8, 4.4)
    antenna(m, L, -3, 2, 7.6, 7, 'BLINK01')
    sandbags(m, L, -4, 5, 6.2)
    sandbags(m, L, -4, 5, -6.2)
    crate(m, L, 5.4, 4, 0.8, 1.6)
    wreck(m, L, 21, (10, 10, 7), 2)
    return m


def hole(name, L):
    """A pit with a frame of beams, a ladder and earth around it."""
    m = Model(name)
    earth = m.geo(Material('tmrock.tga', colour=(170, 136, 100), texel=10.0))
    earth.lathe((0, 0, 0), [(8, 0), (6.4, 1.8), (4.4, 1.6), (3.8, 0.1)], 12, (False, False))
    m.geo(L.char).lathe((0, 0, 0.1), [(3.9, 0), (0, 0.02)], 12, (False, False))
    for a in range(4):
        x, y = math.cos(a * math.pi / 2) * 4, math.sin(a * math.pi / 2) * 4
        m.geo(L.wood).beam((x + y * 0.9, y - x * 0.9, 1.6), (x - y * 0.9, y + x * 0.9, 1.6), 0.6)
    for s in (-0.6, 0.6):
        m.geo(L.wood).beam((-3, s, 0), (-4.6, s, 4), 0.25)
    rubble_heap(m, L, 5.4, -4.6, 5, 5, 2.4, 5, 8)
    m.geo(L.house, name='HOUSECOLOR01').box(-5.4, 4.4, 2.6, 0.3, 3, 1.6)
    m.geo(L.wood).beam((-5.4, 4.4, 0), (-5.4, 4.4, 2.6), 0.4)
    return m


def rubble(name, L, size, seed):
    m = Model(name)
    sx, sy, h = size
    m.geo(L.base).block(0, 0, 0, sx, sy, 0.8, 0.4)
    rubble_heap(m, L, 0, 0, sx * 0.9, sy * 0.9, h, seed, 46 if sx > 25 else 22)
    rnd = random.Random(seed)
    for sxx, syy in ((-1, -1), (1, 1), (-1, 1)):
        x, y = sxx * sx * 0.38, syy * sy * 0.38
        k = rnd.uniform(0.5, 1.0) * h
        m.geo(L.wall).frustum((x - 3, y - 0.7, 0), (x + 3, y + 0.7, k), (x - 3, x + rnd.uniform(-2, 1.5), y - 0.7, y + 0.7))
        m.geo(L.wall).frustum((x - 0.7, y - 3, 0), (x + 0.7, y + 3, k * 0.8), (x - 0.7, x + 0.7, y - 1, y + 3))
    m.bone('SMOKE01', (0, 0, h * 0.5))
    m.bone('FIRE01', (sx * 0.2, -sy * 0.2, h * 0.4))
    return m


def scaffold(name, size):
    """Poles, planks and nets around a building site."""
    L = Look('A')
    m = Model(name)
    sx, sy, h = size
    pole, plank = m.geo(L.metal), m.geo(L.wood)
    xs = [-sx / 2 + sx * k / max(2, round(sx / 9)) for k in range(max(2, round(sx / 9)) + 1)]
    ys = [-sy / 2 + sy * k / max(2, round(sy / 9)) for k in range(max(2, round(sy / 9)) + 1)]
    ring = [(x, -sy / 2) for x in xs] + [(sx / 2, y) for y in ys[1:]] + [(x, sy / 2) for x in reversed(xs[:-1])] + [(-sx / 2, y) for y in reversed(ys[1:-1])]
    for k, (x, y) in enumerate(ring):
        pole.beam((x, y, 0), (x, y, h), 0.4)
        x1, y1 = ring[(k + 1) % len(ring)]
        for z in (h * 0.33, h * 0.66, h):
            plank.beam((x, y, z), (x1, y1, z), 1.6, 0.25)
            pole.beam((x, y, z + 1.4), (x1, y1, z + 1.4), 0.2)
        if k % 2 == 0:
            pole.beam((x, y, 0), (x1, y1, h * 0.33), 0.25)
        elif k % 4 == 1:
            m.geo(L.grate).poly([(x, y, h * 0.33), (x1, y1, h * 0.33), (x1, y1, h * 0.66), (x, y, h * 0.66)],
                                [(0, 0), (2, 0), (2, 1), (0, 1)])
    return m


# ---------------------------------------------------------------------------------------------
# Vehicles

def track_belt(m, L, side, x0, x1, y, width, r, bogies=4, number=1, bone='ROOT'):
    """A caterpillar track: belt (scrolling texture, mesh TREADSL.. / TREADSR..), wheels and a skirt."""
    belt = m.geo(L.tread, bone, 'TREADS%s%02d' % ('L' if side > 0 else 'R', number))
    outline = []
    for k in range(7):                          # front half circle, bottom to top
        a = -math.pi / 2 + math.pi * k / 6
        outline.append((x1 - r + math.cos(a) * r, r + math.sin(a) * r))
    for k in range(7):
        a = math.pi / 2 + math.pi * k / 6
        outline.append((x0 + r + math.cos(a) * r, r + math.sin(a) * r))
    y0, y1 = y - width / 2, y + width / 2
    run = 0.0
    for k, p in enumerate(outline):
        q = outline[(k + 1) % len(outline)]
        length = math.dist(p, q)
        if length < 1e-6:
            continue
        # outside: seen from outside the belt runs counter-clockwise in the x-z plane
        belt.poly([(p[0], y1, p[1]), (p[0], y0, p[1]), (q[0], y0, q[1]), (q[0], y1, q[1])][::-1],
                  [(run / 4, 0), (run / 4, 1), ((run + length) / 4, 1), ((run + length) / 4, 0)][::-1])
        run += length
    dark = m.geo(L.dark, bone)
    for yy, turn in ((y1, True), (y0, False)):
        pts = [(p[0] * 1.0, yy, p[1]) for p in outline]
        dark.poly(list(reversed(pts)) if turn else pts)
    out = y + side * (width / 2 + 0.05)
    wheels = m.geo(L.metal, bone)
    for k in range(bogies):
        x = x0 + r + (x1 - x0 - 2 * r) * k / (bogies - 1)
        wheels.cylinder((x, out - (0.35 if side < 0 else 0), r * 0.92), 0.35, r * 0.72, axis='y', segments=9)
        dark.cylinder((x, out - (0.5 if side < 0 else -0.15), r * 0.92), 0.35, r * 0.25, axis='y', segments=6)


def wheel(m, L, bone, x, y, r, width):
    """A wheel on its own bone (the truck draw module turns and steers it)."""
    b = m.bone(bone, (x, y, r))
    s = 1 if y > 0 else -1
    m.geo(L.rubber, b).lathe((x, y - width / 2, r), [(r * 0.55, 0), (r * 0.94, 0), (r, width * 0.2), (r, width * 0.8), (r * 0.94, width), (r * 0.55, width)], 14, axis='y')
    hub = m.geo(L.metal, b)
    hub.cylinder((x, y + s * width / 2 - (0.15 if s < 0 else 0), r), 0.15, r * 0.5, axis='y', segments=8)
    for k in range(4):
        a = math.pi / 2 * k
        hub.box(x + math.cos(a) * r * 0.32, y + s * (width / 2 + 0.18), r + math.sin(a) * r * 0.32, 0.3, 0.2, 0.3)


def tank(name, L):
    m = Model(name)
    camo, dark, metal = m.geo(L.camo), m.geo(L.dark), m.geo(L.metal)
    for s in (1, -1):
        track_belt(m, L, s, -10, 10, s * 4.7, 2.6, 1.7, 6)
    # hull: sloped bow, engine deck
    camo.prism([(-9.4, 1.6), (8.6, 1.2), (10.2, 2.6), (7.0, 4.8), (-9.6, 4.8)], -3.4, 3.4)
    for s in (1, -1):
        camo.box(-0.6, s * 4.7, 4.1, 18.4, 2.9, 0.5)
        m.geo(L.team).prism([(-9.4, 2.7), (8.4, 2.7), (9.4, 3.9), (-9.4, 3.9)], s * 6.0 - 0.12, s * 6.0 + 0.12)
    for k in range(5):
        dark.box(-8.4 + 0.8 * k, 0, 4.95, 0.45, 5, 0.3)
    for s in (1, -1):
        metal.cylinder((-10.4, s * 2.2, 3.6), 1.4, 0.5, axis='x', segments=8)
        lamp(m, L, 8.6, s * 2.6, 4.3, size=3)
        metal.beam((9.4, s * 1.8, 2.1), (10.6, s * 1.8, 2.1), 0.5)
    # extra armour, shown by the upgrade; on bones of its own, because hiding a mesh also hides what hangs on the bones
    # below that of the mesh
    for s in (1, -1):
        g = m.geo(L.panel, m.bone('PLATES%02d' % (1 if s > 0 else 2), (0, 0, 0)), 'ARMOR%02d' % (1 if s > 0 else 2))
        for k in range(5):
            g.block(-7.2 + 3.6 * k, s * 6.55, 1.5, 3.3, 0.5, 2.6, 0.15)
    t = m.bone('TURRET01', (-0.8, 0, 4.9))
    tc = m.geo(L.camo, t)
    m.geo(L.dark, t).cylinder((-0.8, 0, 4.7), 0.5, 3.4, segments=14)
    if L.a:
        tc.loft([[(-5.2, -2.6, 5.2), (1.4, -3.4, 5.2), (3.4, -1.4, 5.2), (3.4, 1.4, 5.2), (1.4, 3.4, 5.2), (-5.2, 2.6, 5.2)],
                 [(-4.8, -2.0, 7.8), (0.6, -2.4, 7.8), (1.8, -1.0, 7.8), (1.8, 1.0, 7.8), (0.6, 2.4, 7.8), (-4.8, 2.0, 7.8)]])
    else:
        tc.lathe((-0.8, 0, 5.2), [(3.9, 0), (4.0, 0.7), (3.4, 1.8), (2.0, 2.6), (0, 2.8)], 14, (True, False))
    m.geo(L.dark, t).block(-5.4, 0, 5.6, 1.8, 4.4, 1.6, 0.2)
    m.geo(L.metal, t).cylinder((-1.8, 1.2, 7.7), 0.5, 1.0, segments=9)
    m.geo(L.team, t).cylinder((-1.8, 1.2, 8.15), 0.12, 0.85, segments=9)
    m.geo(L.metal, t).cylinder((-4.4, -1.8, 7.4), 4.6, 0.12, 0.05, segments=4)
    mg = m.geo(L.dark, t)
    mg.box(0.2, 1.2, 8.7, 2.6, 0.35, 0.4)
    mg.beam((-0.6, 1.2, 7.9), (-0.6, 1.2, 8.6), 0.3)
    e = m.bone('TURRETEL01', (2.2, 0, 6.4), t)
    m.geo(L.dark, e).box(2.6, 0, 6.4, 1.8, 1.9, 1.5)
    for k, y in enumerate((0,) if L.a else (0.75, -0.75)):
        b = m.bone('BARREL%02d' % (k + 1), (3.2, y, 6.4), e)
        g = m.geo(L.camo, b)
        g.cylinder((3, y, 6.4), 3.6, 0.55, 0.5, 'x', 9)
        g.cylinder((6.6, y, 6.4), 4.4, 0.4, 0.36, 'x', 9)
        m.geo(L.dark, b).cylinder((9.8 if L.a else 10.6, y, 6.4), 1.5, 0.62, 0.62, 'x', 9)
        muzzle(m, L, k + 1, (12.2, y, 6.4), b, 6.0)
    m.bone('TREADFX01', (-9.6, 4.7, 0.4))
    m.bone('TREADFX02', (-9.6, -4.7, 0.4))
    wreck(m, L, 31, (18, 11, 6), 1)
    return m


def dozer(name, L):
    m = Model(name)
    yellow = m.geo(Material('tmpanel.tga', colour=tuple(int(v * (1, .78, .56)[L.body]) for v in (232, 184, 56)), texel=10.0))
    dark, metal = m.geo(L.dark), m.geo(L.metal)
    for s in (1, -1):
        track_belt(m, L, s, -7.4, 5.4, s * 3.8, 2.0, 1.5, 5)
    yellow.prism([(-7, 1.6), (5, 1.6), (5.4, 3.4), (4.8, 5.2), (-1, 5.4), (-7, 4.8)], -2.6, 2.6)
    m.geo(L.team).box(-1, 0, 4.0, 11.2, 5.5, 0.7)
    for k in range(4):
        dark.box(5.35, 0, 2.6 + 0.6 * k, 0.3, 3.6, 0.25)
    metal.cylinder((2.4, 1.2, 5.2), 3.0, 0.35, 0.3, segments=7)
    # cab
    for dx in (-4.6, -1.2):
        for dy in (-2, 2):
            yellow.beam((dx, dy, 5), (dx, dy, 9), 0.4)
    m.geo(L.glass).frustum((-4.5, -1.9, 5), (-1.3, 1.9, 8.8), None, (False, False))
    yellow.block(-2.9, 0, 9, 4.6, 5, 0.6, 0.2)
    dark.box(-3.6, 0, 6, 1.2, 1.6, 2)
    b = m.bone('LAMP01', (-2.9, 0, 9.6))
    m.geo(Material('tmglow.tga', colour=(255, 160, 40), emissive=(230, 130, 20), shade=False), b).cylinder((-2.9, 0, 9.6), 0.8, 0.45, segments=7)
    # blade on its arms
    b = m.bone('BLADE01', (-2, 0, 1.8))
    for s in (1, -1):
        m.geo(L.dark, b).beam((-2, s * 5.2, 1.8), (6.6, s * 5.0, 1.4), 0.7)
    blade = m.geo(L.metal.but(attributes=TWO), b)
    prof = [(7.6, 0.1), (6.9, 1.0), (6.7, 2.2), (6.9, 3.4), (7.4, 4.4)]
    for (xa, za), (xb, zb) in zip(prof, prof[1:]):
        blade.slab(((xa + xb) / 2, 0, (za + zb) / 2), (0.35, 11.6, math.dist((xa, za), (xb, zb)) + 0.12), 0, math.atan2(xb - xa, zb - za))
    m.geo(L.hazard, b).box(7.7, 0, 0.35, 0.3, 11.6, 0.6)
    # ripper at the back
    for s in (-1.4, 1.4):
        dark.beam((-7, s, 3), (-8.8, s, 0.6), 0.5)
    wreck(m, L, 32, (12, 9, 7), 1)
    return m


def collector(name, L):
    """Supply truck with a tilting trailer bed; three containers appear with the load."""
    m = Model(name)
    dark, metal, camo = m.geo(L.dark), m.geo(L.metal), m.geo(L.camo)
    dark.box(0, 0, 2.0, 17.6, 3.4, 0.9)
    cab = m.bone('CAB01', (5.8, 0, 2.4))
    g = m.geo(L.camo, cab)
    g.prism([(3.6, 2.2), (9.0, 2.2), (9.2, 4.6), (7.6, 7.6), (3.8, 7.8)], -3.4, 3.4)
    m.geo(L.team, cab).box(6.3, 0, 4.0, 5.9, 7.0, 0.7)
    gl = m.geo(L.window, cab)
    gl.quad01((9.24, -2.9, 4.8), (9.24, 2.9, 4.8), (7.72, 2.9, 7.4), (7.72, -2.9, 7.4))
    for side, y in (('y+', 3.45), ('y-', -3.45)):
        panel(gl, side, y, 4.6, 7.2, 5, 7.2)
    m.geo(L.dark, cab).box(9.2, 0, 2.6, 0.7, 6.6, 0.9)
    for s in (2.4, -2.4):
        lamp(m, L, 9.4, s, 3.6, cab, 3)
    metal.cylinder((3.0, 2.8, 2.6), 6.4, 0.4, 0.35, segments=7)
    # bed with stakes
    camo.box(-3.6, 0, 2.9, 11.6, 7.2, 0.7)
    for x in (-9, -5.5, -2, 1.6):
        for s in (1, -1):
            metal.beam((x, s * 3.5, 3), (x, s * 3.5, 5.4), 0.3)
    for s in (1, -1):
        m.geo(L.wood).box(-3.7, s * 3.5, 4.4, 11.4, 0.25, 1.0)
    for k, x in enumerate((-7.2, -3.6, 0.0)):
        crate(m, L, x, 0, 3.3, 3.2, m.bone('LOAD%02d' % (k + 1), (x, 0, 3.3)), 'LOAD%02d' % (k + 1))
    for bone, x, y in (('TIREFL', 6.2, 3.6), ('TIREFR', 6.2, -3.6), ('TIREML', -3.6, 3.6), ('TIREMR', -3.6, -3.6), ('TIRERL', -7.4, 3.6), ('TIRERR', -7.4, -3.6)):
        wheel(m, L, bone, x, y, 1.5, 1.3)
    wreck(m, L, 33, (16, 8, 6), 1)
    return m


def scout(name, L):
    """Light car with a machine gun in a ring."""
    m = Model(name)
    camo, dark, metal = m.geo(L.camo), m.geo(L.dark), m.geo(L.metal)
    camo.prism([(-6.6, 1.5), (6.4, 1.5), (6.8, 2.8), (6.2, 3.8), (2.6, 4.2), (-6.6, 4.2)], -2.9, 2.9)
    if L.a:
        camo.frustum((-3.4, -2.6, 4.2), (2.4, 2.6, 6.4), (-3.0, 0.9, -2.2, 2.2))
        m.geo(L.window).quad01((2.42, -2.3, 4.4), (2.42, 2.3, 4.4), (1.02, 2.0, 6.3), (1.02, -2.0, 6.3))
    else:
        for s in (2.4, -2.4):
            for x in (-3.2, 1.6):
                metal.beam((x, s, 4.2), (x, s, 6.6), 0.3)
            metal.beam((-3.2, s, 6.6), (1.6, s, 6.6), 0.3)
        m.geo(L.glass).quad01((2.4, -2.3, 4.2), (2.4, 2.3, 4.2), (1.7, 2.2, 6.4), (1.7, -2.2, 6.4))
        dark.box(-1, 0, 4.8, 2, 4, 1.2)
    m.geo(L.team).box(4.6, 0, 4.0, 3.0, 4.4, 0.5)
    for s in (1.9, -1.9):
        lamp(m, L, 6.8, s, 3.0, size=3)
        dark.box(-0.2, s * 1.55, 2.3, 5.4, 0.5, 0.5)
    dark.box(6.9, 0, 1.9, 0.5, 5.4, 0.6)
    m.geo(L.rubber).cylinder((-7.2, 0, 3.4), 0.8, 1.2, axis='x', segments=12)
    metal.cylinder((-5.8, 2.2, 4.2), 5, 0.1, 0.05, segments=4)
    t = m.bone('TURRET01', (-1.6, 0, 6.5))
    m.geo(L.dark, t).cylinder((-1.6, 0, 6.3), 0.5, 1.5, segments=12)
    m.geo(L.camo, t).slab((-0.2, 0, 7.5), (0.3, 2.6, 1.6), 0, -0.3)
    e = m.bone('TURRETEL01', (-1.0, 0, 7.6), t)
    b = m.bone('BARREL01', (-0.6, 0, 7.6), e)
    m.geo(L.dark, b).box(-0.8, 0, 7.6, 2.0, 0.5, 0.6)
    m.geo(L.metal, b).cylinder((0.2, 0, 7.6), 3.4, 0.2, 0.18, 'x', 7)
    muzzle(m, L, 1, (3.7, 0, 7.6), b, 3.6)
    for bone, x, y in (('TIREFL', 4.2, 3.0), ('TIREFR', 4.2, -3.0), ('TIRERL', -4.4, 3.0), ('TIRERR', -4.4, -3.0)):
        wheel(m, L, bone, x, y, 1.5, 1.2)
    wreck(m, L, 34, (12, 6, 5), 1)
    return m


def artillery(name, L):
    """Self-propelled howitzer: long barrel that rises, spade at the back."""
    m = Model(name)
    camo, dark, metal = m.geo(L.camo), m.geo(L.dark), m.geo(L.metal)
    for s in (1, -1):
        track_belt(m, L, s, -10.4, 9.6, s * 4.4, 2.2, 1.6, 6)
    camo.prism([(-10, 1.6), (9, 1.4), (10, 2.8), (8.2, 4.6), (-10, 4.6)], -3.3, 3.3)
    m.geo(L.team).box(-1, 0, 4.0, 19.4, 6.8, 0.5)
    camo.frustum((3.6, -2.8, 4.6), (8, 2.8, 6.6), (3.8, 6.8, -2.4, 2.4))
    panel(m.geo(L.window), 'x+', 7.6, -1.8, 1.8, 5.0, 6.2)
    metal.beam((-10, 2.4, 2.4), (-12, 2.4, 0.6), 0.5)
    metal.beam((-10, -2.4, 2.4), (-12, -2.4, 0.6), 0.5)
    dark.slab((-12.1, 0, 1.0), (0.5, 7, 2.2), 0, 0.4)
    t = m.bone('TURRET01', (-4, 0, 4.8))
    m.geo(L.dark, t).cylinder((-4, 0, 4.6), 0.6, 3.2, segments=12)
    g = m.geo(L.camo, t)
    if L.a:
        g.frustum((-8, -3.2, 5.2), (0, 3.2, 9.6), (-7.6, -1.4, -2.6, 2.6))
    else:
        for s in (2.6, -2.6):
            g.prism([(-7.4, 5.2), (-0.8, 5.2), (-1.8, 9.0), (-6.6, 8.2)], s - 0.35, s + 0.35)
        m.geo(L.dark, t).box(-6.4, 0, 6.4, 1.4, 4.4, 2.2)
    e = m.bone('TURRETEL01', (-3, 0, 7.4), t)
    m.geo(L.dark, e).box(-2.6, 0, 7.4, 4, 2, 2)
    b = m.bone('BARREL01', (-1, 0, 7.4), e)
    m.geo(L.camo, b).cylinder((-1, 0, 7.4), 6, 0.8, 0.66, 'x', 10)
    m.geo(L.metal, b).cylinder((5, 0, 7.4), 9, 0.52, 0.46, 'x', 10)
    m.geo(L.dark, b).cylinder((13.4, 0, 7.4), 1.8, 0.85, 0.75, 'x', 8)
    m.geo(L.metal, e).cylinder((-0.6, 0, 8.4), 4.4, 0.3, axis='x', segments=7)
    muzzle(m, L, 1, (15.4, 0, 7.4), b, 9.0)
    wreck(m, L, 35, (18, 9, 6), 1)
    return m


def transport(name, L):
    """Personnel carrier on eight wheels with a rear ramp; passengers leave over EXIT bones."""
    m = Model(name)
    camo, dark, metal = m.geo(L.camo), m.geo(L.dark), m.geo(L.metal)
    camo.loft([[(-9.6, -3.0, 1.6), (8, -3.0, 1.6), (9.6, -2.2, 2.4), (9.6, 2.2, 2.4), (8, 3.0, 1.6), (-9.6, 3.0, 1.6)],
               [(-9.8, -3.9, 3.8), (7.4, -3.9, 3.8), (10.2, -2.4, 3.8), (10.2, 2.4, 3.8), (7.4, 3.9, 3.8), (-9.8, 3.9, 3.8)],
               [(-9.2, -2.9, 6.9), (4.4, -2.9, 6.9), (5.6, -1.8, 6.9), (5.6, 1.8, 6.9), (4.4, 2.9, 6.9), (-9.2, 2.9, 6.9)]])
    for s in (1, -1):
        m.geo(L.team).slab((-2.4, s * 3.5, 5.4), (10, 0.2, 1.4), 0, 0, s * 0.31)
        for k in range(3):
            dark.slab((-7 + 4 * k, s * 3.2, 6.2), (0.9, 0.3, 0.6), 0, 0, s * 0.31)
        lamp(m, L, 9.8, s * 1.9, 4.4, size=3)
    m.geo(L.window).quad01((7.9, 0.3, 5.3), (7.9, 1.8, 5.3), (6.5, 1.6, 6.2), (6.5, 0.3, 6.2))
    m.geo(L.window).quad01((7.9, -1.8, 5.3), (7.9, -0.3, 5.3), (6.5, -0.3, 6.2), (6.5, -1.6, 6.2))
    r = m.bone('RAMP01', (-9.7, 0, 2.0))
    m.geo(L.panel, r).box(-9.95, 0, 4.2, 0.4, 5.0, 4.4)
    m.geo(L.hazard, r).box(-10.05, 0, 2.2, 0.5, 5.0, 0.6)
    t = m.bone('TURRET01', (-1, 0, 6.9))
    m.geo(L.dark, t).cylinder((-1, 0, 6.8), 0.4, 1.9, segments=12)
    m.geo(L.camo, t).lathe((-1, 0, 7.2), [(1.8, 0), (1.6, 0.9), (0.9, 1.5)], 8)
    e = m.bone('TURRETEL01', (0.2, 0, 8.0), t)
    b = m.bone('BARREL01', (0.4, 0, 8.0), e)
    m.geo(L.metal, b).cylinder((0.2, 0, 8.0), 4.2, 0.26, 0.2, 'x', 7)
    muzzle(m, L, 1, (4.5, 0, 8.0), b, 3.6)
    metal.cylinder((-8, 2.2, 6.9), 5, 0.1, 0.05, segments=4)
    for k, x in enumerate((6.4, 2.2, -2.6, -6.8)):
        for s in (1, -1):
            wheel(m, L, 'TIRE%d%s' % (k + 1, 'L' if s > 0 else 'R'), x, s * 3.5, 1.6, 1.3)
    m.bone('EXITSTART01', (-11, 0, 0))
    m.bone('EXITEND01', (-24, 0, 0))
    for k in range(3):
        m.bone('FIREPOINT%02d' % (k + 1), (-7 + 4 * k, 0, 7.4))
    wreck(m, L, 36, (18, 8, 6), 1)
    return m


def flak(name, L):
    """Anti-air vehicle: four barrels and a radar plate that turns."""
    m = Model(name)
    camo, dark = m.geo(L.camo), m.geo(L.dark)
    for s in (1, -1):
        track_belt(m, L, s, -9, 9, s * 4.2, 2.2, 1.5, 5)
    camo.prism([(-8.6, 1.5), (8, 1.4), (9, 2.6), (7, 4.4), (-8.8, 4.4)], -3.1, 3.1)
    m.geo(L.team).box(-1, 0, 3.8, 17, 6.4, 0.5)
    for k in range(4):
        dark.box(-7.8 + 0.8 * k, 0, 4.55, 0.4, 4.4, 0.25)
    t = m.bone('TURRET01', (0, 0, 4.6))
    m.geo(L.dark, t).cylinder((0, 0, 4.4), 0.5, 3.0, segments=12)
    m.geo(L.camo, t).frustum((-3.6, -2.4, 4.9), (2.6, 2.4, 7.8), (-3.2, 1.8, -1.9, 1.9))
    p = m.bone('DISH01', (-2.6, 0, 7.8), t)
    m.geo(L.metal, p).cylinder((-2.6, 0, 7.8), 1.6, 0.25, segments=6)
    m.geo(L.metal, p).slab((-2.4, 0, 10), (0.4, 3.6, 1.8), 0, -0.2)
    e = m.bone('TURRETEL01', (0.6, 0, 6.6), t)
    for k, (y, z) in enumerate(((3.1, 7.0), (3.1, 6.0), (-3.1, 7.0), (-3.1, 6.0))):
        m.geo(L.dark, e).box(0, y, z, 3.4, 0.8, 0.8)
        b = m.bone('BARREL%02d' % (k + 1), (1.4, y, z), e)
        m.geo(L.metal, b).cylinder((1.4, y, z), 6.4, 0.24, 0.2, 'x', 7)
        muzzle(m, L, k + 1, (7.9, y, z), b, 3.6)
    wreck(m, L, 37, (16, 9, 6), 1)
    return m


def seeker(name, L):
    """Reconnaissance vehicle: mast with a turning sensor head on four wheels."""
    m = Model(name)
    camo, dark, metal = m.geo(L.camo), m.geo(L.dark), m.geo(L.metal)
    camo.prism([(-6.4, 1.4), (6, 1.4), (6.8, 2.6), (4.6, 4.6), (-6.4, 4.6)], -2.7, 2.7)
    camo.frustum((-5.4, -2.4, 4.6), (1.4, 2.4, 6.0), (-5, 0.4, -2, 2))
    m.geo(L.team).box(-0.6, 0, 3.6, 12, 5.6, 0.5)
    m.geo(L.window).quad01((6.1, -1.9, 3.3), (6.1, 1.9, 3.3), (4.8, 1.9, 4.5), (4.8, -1.9, 4.5))
    metal.cylinder((-2.6, 0, 6), 4.2, 0.5, 0.35, segments=8)
    d = m.bone('DISH01', (-2.6, 0, 10.2))
    m.geo(L.dark, d).cylinder((-2.6, 0, 10.2), 1.0, 0.8, segments=8)
    m.geo(L.metal, d).slab((-2.0, 0, 12), (0.4, 4.6, 2.0), 0, -0.15)
    m.geo(L.dark, d).box(-3.2, 0, 11.6, 0.8, 1.4, 1.2)
    t = m.bone('TURRET01', (2.4, 0, 4.8))
    m.geo(L.dark, t).cylinder((2.4, 0, 4.6), 0.6, 0.9, segments=8)
    muzzle(m, L, 1, (4.8, 0, 5.4), m.bone('BARREL01', (2.6, 0, 5.4), t), 3.0)
    m.geo(L.metal, 'BARREL01').cylinder((2.6, 0, 5.4), 2.2, 0.18, axis='x', segments=6)
    for bone, x, y in (('TIREFL', 4.2, 2.8), ('TIREFR', 4.2, -2.8), ('TIRERL', -4.2, 2.8), ('TIRERR', -4.2, -2.8)):
        wheel(m, L, bone, x, y, 1.4, 1.1)
    wreck(m, L, 38, (12, 6, 6), 1)
    return m


def worker(name, L):
    """Small tracked loader."""
    m = Model(name)
    body = m.geo(Material('tmpanel.tga', colour=(222, 150, 60), texel=8.0))
    for s in (1, -1):
        track_belt(m, L, s, -5, 4, s * 2.9, 1.5, 1.2, 4)
    body.prism([(-4.8, 1.3), (3.8, 1.3), (3.4, 3.8), (-4.8, 4.2)], -2.0, 2.0)
    m.geo(L.team).box(-1, 0, 3.0, 8, 4.3, 0.5)
    for x in (-3.6, -0.6):
        for y in (-1.6, 1.6):
            m.geo(L.dark).beam((x, y, 4), (x, y, 7), 0.3)
    body.box(-2.1, 0, 7.1, 4, 4, 0.4)
    m.geo(L.dark).box(-2.6, 0, 4.8, 1.2, 1.4, 1.6)
    b = m.bone('BLADE01', (-1, 0, 2))
    for s in (1.6, -1.6):
        m.geo(L.dark, b).beam((-1, s, 2.4), (4.6, s, 1.2), 0.4)
    m.geo(L.metal, b).prism([(4.6, 0.2), (6.8, 0.2), (6.4, 0.8), (5.0, 2.2), (4.6, 2.2)], -2.8, 2.8)
    return m


# ---------------------------------------------------------------------------------------------
# Aircraft

def rotor(m, L, bone, x, y, z, r, blades, parent='ROOT', axis='z'):
    b = m.bone(bone, (x, y, z), parent)
    g = m.geo(L.dark, b)
    if axis == 'z':
        g.cylinder((x, y, z - 0.3), 0.9, 0.45, segments=7)
    else:
        g.cylinder((x, y - 0.2, z), 0.4, 0.3, axis='y', segments=6)
    for k in range(blades):
        a = 2 * math.pi * k / blades
        if axis == 'z':
            g.slab((x + math.cos(a) * r / 2, y + math.sin(a) * r / 2, z + 0.3), (r, 0.7, 0.12), a, 0, 0.12)
        else:
            g.slab((x + math.cos(a) * r / 2, y, z + math.sin(a) * r / 2), (r, 0.1, 0.35), 0, -a)


def copter(name, L):
    m = Model(name)
    camo, dark = m.geo(L.camo), m.geo(L.dark)
    camo.loft([[(x + sx * 0, y * w, zc + z * h) for y, z in ((-0.6, -1), (0.6, -1), (1, -0.2), (1, 0.4), (0.5, 1), (-0.5, 1), (-1, 0.4), (-1, -0.2))]
               for x, w, h, zc, sx in ((-9.6, 0.35, 0.4, 5.0, 0), (-4, 0.8, 0.9, 4.6, 0), (-1.5, 1.9, 1.9, 4.0, 0), (3, 1.9, 1.8, 3.8, 0), (6.6, 1.1, 1.0, 3.2, 0), (8.4, 0.4, 0.4, 2.9, 0))])
    m.geo(L.glass).loft([[(x, y * w, 4.2 + z * h) for y, z in ((-1, 0), (1, 0), (0.7, 0.8), (0, 1), (-0.7, 0.8))] for x, w, h in ((2, 1.5, 2.0), (4.6, 1.4, 1.9), (7.2, 0.5, 0.2))])
    m.geo(L.team).box(-5.6, 0, 5.0, 3.0, 1.5, 0.9)
    camo.prism([(-10.4, 5), (-8.8, 5), (-9.6, 8.2), (-10.8, 8.2)], -0.2, 0.2)
    camo.box(-8.6, 0, 5.2, 1.4, 4.4, 0.2)
    for s in (1, -1):
        camo.box(0.4, s * 2.9, 3.6, 2.2, 2.6, 0.3)
        dark.cylinder((-0.8, s * 3.8, 3.0), 3.4, 0.7, axis='x', segments=9)
        dark.beam((-3, s * 1.6, 0.4), (4.2, s * 1.6, 0.4), 0.35)
        for x in (-1.6, 2.6):
            dark.beam((x, s * 1.4, 2.6), (x, s * 1.6, 0.4), 0.25)
        muzzle(m, L, 1 if s > 0 else 2, (2.8, s * 3.8, 3.0), 'ROOT', 3.4)
    dark.cylinder((0, 0, 5.8), 1.6, 0.9, 0.5, segments=8)
    rotor(m, L, 'ROTOR01', 0, 0, 7.6, 10, 4 if L.a else 3)
    rotor(m, L, 'ROTOR02', -10, 0.5, 7.2, 1.7, 3, axis='y')
    wreck(m, L, 41, (14, 4, 5), 1)
    return m


def flyer(name, L):
    """Hover craft with four ducted fans."""
    m = Model(name)
    camo = m.geo(L.camo)
    camo.loft([[(x, y * w, 3.4 + z * h) for y, z in ((-0.7, -1), (0.7, -1), (1, 0), (0.6, 1), (-0.6, 1), (-1, 0))]
               for x, w, h in ((-8, 0.9, 0.7), (-4, 2.1, 1.5), (2, 2.1, 1.6), (6.4, 1.2, 0.9), (8.6, 0.3, 0.3))])
    m.geo(L.glass).loft([[(x, y * w, 4.2 + z * h) for y, z in ((-1, 0), (1, 0), (0.5, 1), (-0.5, 1))] for x, w, h in ((0.6, 1.5, 1.4), (3.6, 1.3, 1.4), (6.4, 0.5, 0.2))])
    m.geo(L.team).box(-4, 0, 5.0, 4, 2.4, 0.3)
    for k, (x, y) in enumerate(((4, 7.6), (4, -7.6), (-4.4, 7.6), (-4.4, -7.6))):
        camo.beam((x * 0.8, math.copysign(1.8, y), 3.6), (x, math.copysign(5.2, y), 3.6), 1.2, 0.5)
        m.geo(L.metal.but(attributes=TWO)).lathe((x, y, 3.0), [(2.9, 0), (3.1, 0.6), (2.8, 1.4)], 14, (False, False))
        rotor(m, L, 'ROTOR%02d' % (k + 1), x, y, 3.5, 2.6, 4)
    b = m.bone('BARREL01', (5, 0, 2.2))
    m.geo(L.dark, b).cylinder((5, 0, 2.2), 3.4, 0.25, axis='x', segments=7)
    muzzle(m, L, 1, (8.4, 0, 2.2), b, 3.4)
    wreck(m, L, 42, (14, 6, 4), 1)
    return m


def jet(name, L):
    m = Model(name)
    camo, dark = m.geo(L.camo), m.geo(L.dark)
    camo.loft([[(x, y * w, 3.2 + z * h) for y, z in ((-0.8, -1), (0.8, -1), (1, 0), (0.5, 1), (-0.5, 1), (-1, 0))]
               for x, w, h in ((-9.6, 1.3, 0.9), (-3, 1.6, 1.2), (3, 1.2, 1.1), (8, 0.6, 0.6), (11.6, 0.1, 0.1))])
    m.geo(L.glass).loft([[(x, y * w, 3.9 + z * h) for y, z in ((-1, 0), (1, 0), (0.4, 1), (-0.4, 1))] for x, w, h in ((1.4, 0.7, 0.7), (3.8, 0.7, 0.9), (6.6, 0.3, 0.1))])
    span = 9.6 if L.a else 8.4
    for s in (1, -1):
        wing = [(3.4, 1.0), (-7.4, 1.0), (-7.0, span), (-4.6, span)] if L.a else [(1.6, 1.0), (-4.6, 1.0), (-7.4, span), (-5.6, span)]
        camo.prism([(x, y * s) for x, y in wing], 2.95, 3.25, 'z')
        m.geo(L.team).prism([(x, y * s) for x, y in ((-6.6, span * 0.78), (-4.6, span * 0.78), (-5.4, span * 0.97), (-6.8, span * 0.97))], 3.26, 3.34, 'z')
        camo.prism([(-9.8, 3.4), (-6.2, 3.4), (-8.8, 6.6), (-10.4, 6.6)], s * 1.3 - 0.12, s * 1.3 + 0.12)
        dark.cylinder((-10.6, s * 0.8, 3.2), 1.4, 0.75, axis='x', segments=9)
        dark.box(1.8, s * 1.4, 2.9, 2.4, 0.6, 1.1)
        for k in (0.45, 0.7):
            m.geo(L.wall2).cylinder((-5, s * span * k, 2.4), 4.4, 0.28, 0.2, 'x', 7)
        b = m.bone('BURNER%02d' % (1 if s > 0 else 2), (-10.8, s * 0.8, 3.2))
        g = m.geo(L.flash.but(colour=(180, 200, 255)), b, 'AFTERBURN%02d' % (1 if s > 0 else 2))
        for up in ((0, 0.9, 0), (0, 0, 0.9)):
            c = (-10.6, s * 0.8, 3.2)
            p = lambda x, k: (x, c[1] + up[1] * k, c[2] + up[2] * k)
            g.quad01(p(-10.6, 1), p(-17, 1), p(-17, -1), p(-10.6, -1))
        dark.beam((-2, s * 1.6, 2.6), (-2, s * 2.0, 0.8), 0.25)
        m.geo(L.rubber).cylinder((-2, s * 2.0 - 0.2, 0.6), 0.4, 0.6, axis='y', segments=8)
        muzzle(m, L, 1 if s > 0 else 2, (0, s * span * 0.45, 2.4), 'ROOT', 3.0)
    dark.beam((6, 0, 2.7), (6.2, 0, 0.8), 0.25)
    m.geo(L.rubber).cylinder((6.2, -0.2, 0.6), 0.4, 0.6, axis='y', segments=8)
    wreck(m, L, 43, (18, 6, 4), 1)
    return m


# ---------------------------------------------------------------------------------------------
# Soldiers: one skeleton, one set of animations, several figures

SOLDIER_BONES = [('HIP', (0, 0, 6.0), 'ROOT'), ('CHEST', (0, 0, 7.8), 'HIP'), ('HEAD', (0, 0, 10.9), 'CHEST'),
                 ('ARML', (0, 1.75, 10.1), 'CHEST'), ('FOREL', (0, 1.9, 8.2), 'ARML'), ('ARMR', (0, -1.75, 10.1), 'CHEST'),
                 ('FORER', (0, -1.9, 8.2), 'ARMR'), ('LEGL', (0, 0.8, 6.0), 'HIP'), ('SHINL', (0, 0.85, 3.1), 'LEGL'),
                 ('LEGR', (0, -0.8, 6.0), 'HIP'), ('SHINR', (0, -0.85, 3.1), 'LEGR'), ('GUN', (0.1, -1.9, 6.4), 'FORER'),
                 ('MUZZLE01', (0.1, -1.9, 1.9), 'GUN'), ('MUZZLEFX01', (0.1, -1.9, 1.9), 'GUN')]


def soldier_rig(name, skeleton=SKELETON):
    m = Model(name, skeleton)
    for bone, pos, parent in SOLDIER_BONES:
        m.bone(bone, pos, parent)
    return m


def soldier(name, L, kind='Rifleman'):
    m = soldier_rig(name)
    cloth = Material('tmsoldiera.tga' if L.a else 'tmsoldierb.tga', shade=False)
    g = m.skin(cloth)

    def part(bone, quarter, make):
        """Adds a shape to a bone and squeezes its texture coordinates into a quarter of the texture."""
        first = len(g.v)
        g.bone = m.index[bone]
        make(g)
        us, vs = [t[0] for t in g.t[first:]], [t[1] for t in g.t[first:]]
        u0, v0, du, dv = min(us), min(vs), (max(us) - min(us)) or 1.0, (max(vs) - min(vs)) or 1.0
        qx, qy = {'cloth': (0, 0.5), 'vest': (0.5, 0.5), 'skin': (0, 0), 'dark': (0.5, 0)}[quarter]
        for i in range(first, len(g.v)):
            g.t[i] = (qx + 0.03 + 0.44 * (g.t[i][0] - u0) / du, qy + 0.03 + 0.44 * (g.t[i][1] - v0) / dv)

    part('HIP', 'cloth', lambda g: g.lathe((0, 0, 5.4), [(1.0, 0), (1.35, 0.8), (1.25, 2.2)], 8))
    part('CHEST', 'vest', lambda g: g.loft([[(math.cos(a) * rx, math.sin(a) * ry, z) for a in [2 * math.pi * k / 10 for k in range(10)]]
                                            for rx, ry, z in ((1.05, 1.3, 7.4), (1.25, 1.55, 8.8), (1.2, 1.6, 9.8), (0.6, 0.8, 10.6))], (True, True), True))
    part('CHEST', 'dark', lambda g: g.block(-1.55, 0, 7.8, 1.1, 2.0, 2.4, 0.2))
    for y in (-0.7, 0.1, 0.9):
        part('CHEST', 'vest', lambda g, y=y: g.box(1.25, y - 0.1, 8.0, 0.5, 0.6, 0.9))
    part('HEAD', 'skin', lambda g: g.sphere((0.05, 0, 11.6), 0.78, 9, 7, 1.15))
    if kind == 'Shade':
        part('HEAD', 'cloth', lambda g: g.lathe((-0.15, 0, 11.0), [(1.25, 0), (1.05, 0.8), (0.8, 1.6), (0, 2.2)], 10, (False, False)))
        part('CHEST', 'cloth', lambda g: g.lathe((-0.2, 0, 4.6), [(2.0, 0), (1.7, 3.2), (1.5, 5.4), (0.7, 6.4)], 10, (False, False)))
    else:
        part('HEAD', 'vest', lambda g: g.lathe((0, 0, 11.55), [(1.08, 0), (1.0, 0.5), (0.7, 1.0), (0, 1.25)], 10, (True, False)))
        part('HEAD', 'dark', lambda g: g.box(0.78, 0, 11.75, 0.3, 1.3, 0.4))
    for s, upper, fore in ((1, 'ARML', 'FOREL'), (-1, 'ARMR', 'FORER')):
        part(upper, 'cloth', lambda g: g.lathe((0, s * 1.8, 8.1), [(0.45, 0), (0.52, 1.0), (0.58, 1.9), (0.2, 2.3)], 7))
        part(fore, 'cloth', lambda g: g.lathe((0, s * 1.9, 6.7), [(0.36, 0), (0.46, 1.5)], 7))
        part(fore, 'dark', lambda g: g.sphere((0.05, s * 1.9, 6.35), 0.42, 6, 5))
    for s, thigh, shin in ((1, 'LEGL', 'SHINL'), (-1, 'LEGR', 'SHINR')):
        part(thigh, 'cloth', lambda g: g.lathe((0, s * 0.8, 3.0), [(0.55, 0), (0.75, 2.0), (0.8, 3.0)], 8))
        part(shin, 'cloth', lambda g: g.lathe((0, s * 0.85, 1.0), [(0.42, 0), (0.55, 2.2)], 8))
        part(shin, 'dark', lambda g: g.lathe((0, s * 0.85, 0.4), [(0.5, 0), (0.5, 1.4)], 7))
        part(shin, 'dark', lambda g: g.block(0.35, s * 0.85, 0, 1.8, 0.9, 0.6, 0.15))
    if kind != 'Shade':
        band = m.geo(L.house.but(shade=False), 'CHEST', 'HOUSECOLOR01')
        for s in (1, -1):
            band.block(0, s * 1.75, 9.6, 1.1, 0.7, 0.8, 0.2)
        m.geo(L.house, 'HEAD', 'HOUSECOLOR02').lathe((0, 0, 11.75), [(1.12, 0), (1.09, 0.3)], 10, (False, False))
    else:
        m.geo(L.house, 'CHEST', 'HOUSECOLOR01').box(1.45, 0, 9.4, 0.2, 1.0, 0.5)
    # the weapon hangs along the forearm; a raised arm points it forward
    steel, x, y = m.geo(L.dark, 'GUN'), 0.1, -1.9
    if kind == 'Rocketeer':
        m.geo(L.camo, 'GUN').cylinder((x + 0.9, y, 1.6), 8.2, 0.55, segments=9)
        steel.cylinder((x + 0.9, y, 1.2), 0.8, 0.75, 0.6, segments=9)
        steel.cylinder((x + 0.9, y, 9.4), 0.9, 0.5, 0.8, segments=9)
        steel.box(x + 0.3, y, 6.0, 0.5, 0.4, 1.4)
        m.geo(L.hazard, 'GUN').lathe((x + 0.9, y, 1.0), [(0.3, 0), (0.42, 0.7)], 8)
    else:
        long = 1.0 if kind == 'Rifleman' else 1.7
        steel.box(x, y, 5.4, 0.55, 0.35, 2.4)
        steel.box(x + 0.5, y, 5.2, 0.7, 0.25, 0.5)
        m.geo(L.wood if not L.a else L.camo, 'GUN').box(x - 0.05, y, 7.4, 0.6, 0.35, 1.8)
        m.geo(L.metal, 'GUN').cylinder((x, y, 4.3 - 2.2 * long), 2.2 * long, 0.13, segments=6)
        steel.box(x - 0.5, y, 5.8, 0.25, 0.25, 1.1 * long)
    f = m.geo(L.flash, 'MUZZLEFX01', 'Flash01')
    a = (x, y, 1.9)
    f.quad01((a[0], a[1] + 0.9, a[2]), (a[0], a[1] + 0.9, a[2] - 2.8), (a[0], a[1] - 0.9, a[2] - 2.8), (a[0], a[1] - 0.9, a[2]))
    f.quad01((a[0] + 0.9, a[1], a[2]), (a[0] + 0.9, a[1], a[2] - 2.8), (a[0] - 0.9, a[1], a[2] - 2.8), (a[0] - 0.9, a[1], a[2]))
    for mesh in m.meshes.values():      # vertex colours would keep a soldier in stealth from fading: opacity is a value of the material
        mesh[1] = mesh[1].but(shade=False)
    return m


def pose(**degrees):
    """Bone turns about y (a positive leg or arm angle swings it back); a pair (y, z) adds a turn about z."""
    out = {}
    for bone, a in degrees.items():
        out[bone] = quat_mul(quat('z', a[1]), quat('y', a[0])) if isinstance(a, tuple) else quat('y', a)
    return out


CARRY = dict(ARMR=22, FORER=-82, ARML=(-34, -26), FOREL=(-46, -34), HEAD=0, CHEST=4)
AIM = dict(ARMR=-58, FORER=-32, ARML=(-70, -30), FOREL=(-14, -14), HEAD=6, CHEST=-1)


def _blend(a, b, t):
    get = lambda v: v if isinstance(v, tuple) else (v, 0.0)
    out = {}
    for k in set(a) | set(b):
        (ay, az), (by, bz) = get(a.get(k, 0.0)), get(b.get(k, 0.0))
        out[k] = (ay + (by - ay) * t, az + (bz - az) * t)
    return out


def _tracks(frames, at, moves=None):
    """tracks for animation_w3d from at(frame) -> pose in degrees (dict) and moves(frame) -> shift of the hip."""
    names = sorted(set(k for i in range(frames) for k in at(i)))
    poses = [pose(**at(i)) for i in range(frames)]
    tracks = {n: {'turn': lambda i, n=n: poses[i].get(n, (0.0, 0.0, 0.0, 1.0))} for n in names}
    if moves:
        tracks.setdefault('HIP', {})['move'] = moves
    return tracks


def soldier_animations():
    """name -> bytes of the shared animations: stand, idle (look around), walk, aim, walk while aiming, raise the
    weapon, die."""
    index = soldier_rig('x').index
    tau = 2 * math.pi

    def stand(i):
        w = math.sin(tau * i / 60)
        return dict(_blend(CARRY, {}, 0), CHEST=4 + 1.2 * w, HEAD=-1.5 * w, LEGL=(1, 6), LEGR=(-1, -6))

    def idle(i):
        w = math.sin(tau * i / 90)
        look = 42 * math.sin(tau * i / 90) * (1 if i < 45 else 0.8)
        return dict(CARRY, CHEST=(4 + w, look * 0.3), HEAD=(-3, look), LEGL=(1, 6), LEGR=(-1, -6))

    def stride(i, n, upper):
        a = tau * i / n
        s = math.sin(a)
        return dict(upper, LEGL=-32 * s, LEGR=32 * s, SHINL=18 + 26 * max(0.0, math.cos(a)), SHINR=18 + 26 * max(0.0, -math.cos(a)),
                    CHEST=(8, 7 * s), HIP=(0, -4 * s))

    def die(i):
        t = min(1.0, i / 22.0)
        k = t * t * (3 - 2 * t)
        flat = dict(HIP=-88, CHEST=-6, HEAD=-14, ARMR=(-120, 40), FORER=-20, ARML=(-140, -50), FOREL=-25, LEGL=(-6, 14), LEGR=(12, -10), SHINL=26, SHINR=8)
        return _blend(CARRY, flat, k)

    def fall(i):
        t = min(1.0, i / 22.0)
        return (-1.6 * t, 0.0, -5.0 * t * t)
    bob = lambda n: (lambda i: (0.0, 0.0, -0.18 + 0.18 * math.cos(2 * tau * i / n)))
    sets = {
        'TM_SolStand': (60, stand, None), 'TM_SolIdle': (90, idle, None),
        'TM_SolWalk': (22, lambda i: stride(i, 22, CARRY), bob(22)),
        'TM_SolAim': (30, lambda i: dict(AIM, CHEST=(-1, 1.5 * math.sin(tau * i / 30)), LEGL=(-14, 6), LEGR=(12, -10), SHINL=10, SHINR=4), None),
        'TM_SolAimWalk': (22, lambda i: stride(i, 22, AIM), bob(22)),
        'TM_SolRaise': (9, lambda i: dict(_blend(CARRY, AIM, i / 8.0), LEGL=(-14 * i / 8.0, 6), LEGR=(12 * i / 8.0, -8)), None),
        'TM_SolDie': (32, die, fall),
    }
    return {name: animation_w3d(name, SKELETON, index, n, _tracks(n, at, moves)) for name, (n, at, moves) in sets.items()}


# ---------------------------------------------------------------------------------------------
# Neutral objects

def supply_pile(name):
    """Crates on pallets; every crate has its own bone and mesh, so that the pile shrinks (supply draw module)."""
    L = Look('B')
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 26, 26, 0.7, 0.3)
    for x in (-8, 0, 8):
        for y in (-8, 0, 8):
            for k in (-2.4, 0, 2.4):
                m.geo(L.wood).box(x + k, y, 1.0, 1.2, 7, 0.5)
    number = 0
    spots = [(x, y, 1.3) for y in (-8, 0, 8) for x in (-8, 0, 8)] + [(x, y, 6.5) for y in (-6.4, 1.2) for x in (-6.4, 1, 8)] + [(-2, -2, 11.7), (4.4, -3, 11.7)]
    for x, y, z in spots:
        number += 1
        n = 'SUPPLY%02d' % number
        b = m.bone(n, (x, y, z))
        if number % 4 == 0:
            g = m.geo(L.panel.but(colour=(180, 150, 60)), b, n)
            g.block(x, y, z, 6.4, 5.4, 5, 0.3)
            for k in range(3):
                g.box(x - 2 + 2 * k, y, z + 2.5, 0.5, 5.7, 5.2)
        else:
            crate(m, L, x, y, z, 5.0, b, n)
    for x, y in ((11.4, 11), (11.6, 8.6), (9.4, 11.6)):
        m.geo(L.hazard).cylinder((x, y, 0.7), 2.8, 1.0, segments=9)
    return m


def rock(name, seed, size=(16, 14, 13)):
    """A boulder: rings of a sphere, each point pushed in or out."""
    m = Model(name)
    rnd = random.Random(seed)
    for cx, cy, s in ((0, 0, 1.0), (size[0] * 0.36, size[1] * 0.3, 0.45), (-size[0] * 0.38, -size[1] * 0.24, 0.38)):
        rings = []
        for i in range(6):
            t = i / 5
            r = math.cos(t * 1.45) ** 0.7
            rings.append([(cx + math.cos(2 * math.pi * j / 10) * r * s * size[0] / 2 * rnd.uniform(0.8, 1.08),
                           cy + math.sin(2 * math.pi * j / 10) * r * s * size[1] / 2 * rnd.uniform(0.8, 1.08),
                           max(0.0, (t * size[2] + (rnd.uniform(-0.8, 0.8) if i else 0)) * s)) for j in range(10)])
        m.geo(Material('tmrock.tga', colour=(210, 206, 196), texel=14.0)).loft(rings, (False, True))
    return m


def rally_marker(name):
    L = Look('A')
    m = Model(name)
    m.geo(Material('tmhazard.tga', colour=(250, 240, 120), texel=3.0)).lathe((0, 0, 0), [(2.4, 0), (2.4, 0.4), (0.4, 0.8), (0.3, 9)], 10)
    m.geo(L.house.but(attributes=TWO), name='HOUSECOLOR01').poly([(0, 0, 9), (-5, 0, 7.6), (0, 0, 6)])
    return m


def ring_marker(name, colour, r=4.0):
    """A flat ring with four arrows (move hint, placement cursor)."""
    m = Model(name)
    mat = Material('tmpanel.tga', colour=colour, emissive=tuple(c // 2 for c in colour), shade=False, texel=6.0, attributes=0)
    m.geo(mat).lathe((0, 0, 0.2), [(r * 0.8, 0), (r, 0), (r, 0.4), (r * 0.8, 0.4), (r * 0.8, 0)], 16, (False, False))
    for k in range(4):
        a = math.pi / 2 * k
        c, s = math.cos(a), math.sin(a)
        at = lambda u, v: (c * u - s * v, s * u + c * v)
        m.geo(mat).prism([at(r * 1.1, -1), at(r * 1.7, 0), at(r * 1.1, 1)], 0.2, 0.6, 'z')
    return m


def debris(name, kind):
    L = Look('A', 2)
    m = Model(name)
    if kind == 0:
        m.geo(L.char).slab((0, 0, 1), (3, 2.4, 1.0), 0.4, 0.3, 0.2)
        m.geo(L.dark).beam((-1, 0, 0.6), (1.4, 0.6, 2.2), 0.4)
    elif kind == 1:
        m.geo(L.rubber).cylinder((0, -0.6, 1.4), 1.2, 1.4, axis='y', segments=12)
        m.geo(L.dark).cylinder((0, -0.7, 1.4), 1.4, 0.6, axis='y', segments=8)
    else:
        m.geo(L.camo).slab((0, 0, 0.8), (4.6, 2.6, 0.4), 0.2, 0.25, -0.2)
        m.geo(L.camo).slab((0.8, 0.8, 1.2), (2, 1.6, 0.4), 1.0, -0.5, 0.3)
    return m


def missile(name, side):
    L = Look(side)
    m = Model(name)
    m.geo(L.wall2).lathe((-2.4, 0, 0), [(0.3, 0), (0.38, 0.4), (0.38, 3.6), (0, 4.8)], 8, (True, False), 'x')
    for k in range(4):
        a = math.pi / 2 * k
        m.geo(L.hazard).slab((-1.9, math.cos(a) * 0.55, math.sin(a) * 0.55), (0.9, 0.7 * abs(math.cos(a)) + 0.08, 0.7 * abs(math.sin(a)) + 0.08))
    g = m.geo(L.flash)
    for up in ((0.5, 0), (0, 0.5)):
        g.quad01((-2.4, up[0], up[1]), (-6, up[0], up[1]), (-6, -up[0], -up[1]), (-2.4, -up[0], -up[1]))
    return m


def shell(name):
    L = Look('A')
    m = Model(name)
    m.geo(L.metal).lathe((-1.2, 0, 0), [(0.4, 0), (0.45, 1.4), (0.3, 2.2), (0, 2.8)], 8, (True, False), 'x')
    m.geo(L.hazard).lathe((-0.8, 0, 0), [(0.47, 0), (0.47, 0.4)], 8, (False, False), 'x')
    return m


def garrison_flash(name):
    """Muzzle flash of a soldier who fires out of a building."""
    L = Look('A')
    m = Model(name)
    g = m.geo(L.flash)
    g.quad01((0.5, -1.3, 0), (5, -1.3, 0), (5, 1.3, 0), (0.5, 1.3, 0))
    g.quad01((0.5, 0, -1.3), (5, 0, -1.3), (5, 0, 1.3), (0.5, 0, 1.3))
    return m


def house(name, L, kind):
    """Civil buildings that infantry can occupy: 0 village house, 1 shop, 2 block of flats."""
    m = Model(name)
    plaster = Material('tmplaster.tga', colour=((236, 216, 170), (190, 204, 214), (214, 206, 196))[kind] if not L.body else (150, 138, 120), texel=22.0)
    wall, base = m.geo(plaster), m.geo(L.base)
    if kind == 0:
        base.block(0, 0, 0, 26, 20, 1, 0.4)
        wall.block(-1, 0, 1, 20, 14, 9, 0.3)
        m.geo(L.roof if not L.a else Look('B', L.body).roof).gable(-11, 9, -7, 7, 10, 6.4, 1.1, wall)
        m.geo(Look('B', L.body).wall).block(-7, 3.6, 11, 2.2, 2.2, 7, 0.2)
        for side, at in (('y+', 7), ('y-', -7)):
            windows(m, L, side, at, -10, 8, 4, 1, 4, 2.6, 3.2)
        windows(m, L, 'x-', -11, -6, 6, 4, 1, 2, 2.6, 3.2)
        m.geo(L.wood).box(9.1, 0, 4, 0.4, 3, 6)
        m.geo(L.wood).box(10.4, 0, 7.6, 3, 6, 0.4)
        for y in (-2.7, 2.7):
            m.geo(L.wood).beam((11.6, y, 1), (11.6, y, 7.6), 0.35)
        fence(m, L, [(12.6, 9.6), (-12.6, 9.6), (-12.6, -9.6)], 2.6)
        size = (22, 16, 14)
    elif kind == 1:
        base.block(0, 0, 0, 30, 24, 1, 0.4)
        wall.block(-2, 0, 1, 22, 20, 11, 0.4)
        base.block(-2, 0, 12, 23.4, 21.4, 1.2, 0.3)
        windows(m, L, 'x+', 9, -9.6, 9.6, 2.4, 1, 3, 5.4, 5.4)
        windows(m, L, 'x+', 9, -9, 9, 8.8, 1, 5, 2.2, 2.4)
        windows(m, L, 'y+', 10, -12, 8, 3, 2, 4, 2.6, 3, 5)
        windows(m, L, 'y-', -10, -12, 8, 3, 2, 4, 2.6, 3, 5)
        for k in range(5):
            m.geo(Material('tmhazard.tga', colour=(230, 130, 110), texel=5.0)).slab((11, -8 + 4 * k, 8.2), (4.4, 3.8, 0.25), 0, 0.28)
        air_conditioner(m, L, -6, 4, 13.2, 3.6)
        vent(m, L, -6, -5, 13.2, 'FAN01')
        m.geo(L.hazard).box(-2, 0, 15, 0.8, 14, 3)
        size = (24, 20, 13)
    else:
        base.block(0, 0, 0, 30, 24, 1.2, 0.5)
        wall.block(0, 0, 1.2, 26, 20, 31, 0.4)
        for side, at, u0, u1, n in (('y+', 10, -12, 12, 5), ('y-', -10, -12, 12, 5), ('x-', -13, -9, 9, 3), ('x+', 13, -9, 9, 3)):
            windows(m, L, side, at, u0, u1, 7.4, 4, n, 2.8, 3.2, 6.0)
        for r in range(4):
            for y in (-6, 6):
                base.box(14.2, y, 6.4 + 6 * r, 2.8, 5, 0.5)
                m.geo(L.grate).poly([(15.6, y - 2.5, 6.6 + 6 * r), (15.6, y + 2.5, 6.6 + 6 * r), (15.6, y + 2.5, 8.6 + 6 * r), (15.6, y - 2.5, 8.6 + 6 * r)], [(0, 0), (1, 0), (1, 0.4), (0, 0.4)])
        m.geo(L.dark).box(13.1, 0, 3.8, 0.4, 5, 5)
        base.box(14.6, 0, 7.0, 3, 7, 0.5)
        base.block(0, 0, 32.2, 27.4, 21.4, 1, 0.3)
        wall.block(-6, 0, 33.2, 8, 7, 4, 0.3)
        antenna(m, L, 6, 4, 33.2, 8)
        air_conditioner(m, L, 6, -5, 33.2, 3.4)
        size = (26, 20, 30)
    corners = [(size[0] * 0.46 * sx, size[1] * 0.46 * sy) for sx, sy in ((1, 0), (1, 0.7), (1, -0.7), (0, 1), (0, -1), (-1, 0), (-0.6, 1), (-0.6, -1))]
    for k, (x, y) in enumerate(corners):
        m.bone('FIREPOINT%02d' % (k + 1), (x, y, 5.5))
    wreck(m, L, 50 + kind, size)
    return m


def silo(name, L):
    """Fuel tanks with stairs and pipes; burns when destroyed."""
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 24, 18, 0.8, 0.4)
    for x in (-5.4, 5.4):
        m.geo(L.panel.but(colour=(214, 214, 206))).lathe((x, 0, 0.8), [(4.6, 0), (4.6, 12)], 16, (False, True))
        m.geo(L.metal).dome((x, 0, 12.8), 4.6, 1.8, 16, 3)
        m.geo(L.hazard).lathe((x, 0, 9.4), [(4.66, 0), (4.66, 1.2)], 16, (False, False))
        for k in range(9):
            a = 0.35 * k
            m.geo(L.dark).slab((x + math.cos(a) * 5.2, math.sin(a) * 5.2, 1.6 + 1.3 * k), (1.4, 1.2, 0.25), a)
    pipe(m, L, [(-5.4, -6.4, 0.8), (-5.4, -6.4, 3), (5.4, -6.4, 3), (5.4, -6.4, 0.8)], 0.6)
    m.geo(L.metal).box(0, -7.4, 1.8, 2.4, 1.4, 2.4)
    wreck(m, L, 60, (20, 12, 12))
    return m


def water_tower(name, L):
    m = Model(name)
    for k in range(4):
        a = math.pi / 2 * k + math.pi / 4
        m.geo(L.metal).beam((math.cos(a) * 5.4, math.sin(a) * 5.4, 0), (math.cos(a) * 3.4, math.sin(a) * 3.4, 18), 0.7)
        b = a + math.pi / 2
        for z0, z1, r0, r1 in ((1, 9, 5.3, 4.4), (9, 17, 4.4, 3.5)):
            m.geo(L.metal).beam((math.cos(a) * r0, math.sin(a) * r0, z0), (math.cos(b) * r1, math.sin(b) * r1, z1), 0.25)
        m.geo(L.base).block(math.cos(a) * 5.4, math.sin(a) * 5.4, 0, 2, 2, 0.8, 0.2)
    m.geo(L.wood).lathe((0, 0, 18), [(5, 0), (5.4, 0.4), (5.4, 8), (5.2, 8.4)], 16)
    for z in (19.6, 22, 24.6):
        m.geo(L.dark).lathe((0, 0, z), [(5.5, 0), (5.5, 0.35)], 16, (False, False))
    m.geo(Look('B', L.body).roof).lathe((0, 0, 26.4), [(6, 0), (3, 2.4), (0, 3.8)], 16, (True, False))
    pipe(m, L, [(0, 0, 0), (0, 0, 18)], 0.6)
    wreck(m, L, 61, (11, 11, 22), 2)
    return m


def street_lamp(name, L):
    m = Model(name)
    m.geo(L.base).block(0, 0, 0, 1.6, 1.6, 0.8, 0.2)
    m.geo(L.metal).cylinder((0, 0, 0.8), 12, 0.3, 0.2, segments=7)
    m.geo(L.metal).beam((0, 0, 12.6), (3.4, 0, 13.2), 0.35)
    m.geo(L.dark).box(3.8, 0, 13.0, 2.0, 0.9, 0.5)
    m.geo(L.window).box(3.8, 0, 12.7, 1.5, 0.7, 0.2)
    if L.night:
        lamp(m, L, 3.8, 0, 12.4, size=7)
        cone = m.geo(L.glow.but(colour=(90, 84, 64)))
        for k in range(3):
            a = math.pi / 3 * k
            c, s = math.cos(a) * 6, math.sin(a) * 6
            cone.poly([(3.8 - c, -s, 0.3), (3.8 + c, s, 0.3), (3.8 + c * 0.1, s * 0.1, 12.6), (3.8 - c * 0.1, -s * 0.1, 12.6)], [(0.2, 0.5), (0.8, 0.5), (0.52, 0.9), (0.48, 0.9)])
    return m


def fence_piece(name):
    L = Look('A')
    m = Model(name)
    fence(m, L, [(0, -10), (0, -3.3), (0, 3.3), (0, 10)], 6)
    m.geo(L.metal).beam((0, -10, 6.2), (0, 10, 6.2), 0.25)
    return m


def crates(name):
    L = Look('B')
    m = Model(name)
    crate(m, L, 0, 0, 0, 4)
    crate(m, L, 4.6, 0.8, 0, 3.4)
    crate(m, L, 1.4, 0.4, 4, 3)
    m.geo(L.hazard).cylinder((-3.6, 2, 0), 3.4, 1.2, segments=10)
    m.geo(L.metal).cylinder((-3.8, -1, 0), 3.4, 1.2, segments=10)
    return m


def car_wreck(name):
    """A burnt-out car."""
    L = Look('B', 2)
    m = Model(name)
    m.geo(L.char).prism([(-6, 0.8), (6, 0.8), (6.2, 2.6), (3, 3.2), (1.6, 5), (-3, 5), (-4.6, 3.2), (-6.2, 3)][:4] + [(-6.2, 3)], -2.6, 2.6)
    m.geo(L.dark).frustum((-4.4, -2.4, 3), (2.6, 2.4, 5.2), (-3, 1.2, -2, 2))
    for x, y in ((4, 2.7), (4, -2.7), (-4, 2.7)):
        m.geo(L.rubber).cylinder((x, y - 0.4, 1), 0.8, 1.1, axis='y', segments=10)
    m.geo(L.char).slab((5, 3.6, 0.4), (3, 1.6, 0.4), 0.7, 0.1, 0.2)
    m.bone('SMOKE01', (3.4, 0, 3))
    return m


def tree(name, texture, kind, seed):
    """One mesh for the tree buffer: trunk with branches from the bark strip, crown of crossed leaf cards."""
    m = Model(name)
    g = m.geo(Material(texture, 'test', shade=True, colour=(255, 255, 255)), name='Tree')
    rnd = random.Random(seed)

    def bark(a, b, r0, r1, n=6):
        d = [b[k] - a[k] for k in range(3)]
        e1 = (1, 0, 0) if abs(d[2]) > abs(d[0]) else (0, 0, 1)
        e2 = (0, 1, 0)
        rings = []
        for p, r in ((a, r0), (b, r1)):
            rings.append([tuple(p[k] + (e1[k] * math.cos(2 * math.pi * j / n) + e2[k] * math.sin(2 * math.pi * j / n)) * r for k in range(3)) for j in range(n)])
        if e1[0] == 0 and d[0] < 0 or e1[0] and d[2] < 0:
            rings = [list(reversed(q)) for q in rings]
        first = len(g.v)
        g.loft(rings, (False, True), True, 8.0)
        for i in range(first, len(g.v)):
            g.t[i] = (0.02 + 0.2 * abs(g.t[i][0] % 2 - 1), min(0.98, max(0.02, 0.02 + 0.12 * abs(g.t[i][1]))))

    def card(c, s, yaw, tilt=0.0):
        dx, dy = math.cos(yaw) * s, math.sin(yaw) * s
        ux, uy, uz = -math.sin(yaw) * math.sin(tilt) * s, math.cos(yaw) * math.sin(tilt) * s, math.cos(tilt) * s
        pts = [(c[0] - dx - ux, c[1] - dy - uy, c[2] - uz), (c[0] + dx - ux, c[1] + dy - uy, c[2] - uz),
               (c[0] + dx + ux, c[1] + dy + uy, c[2] + uz), (c[0] - dx + ux, c[1] - dy + uy, c[2] + uz)]
        first = len(g.v)
        g.poly(pts, [(0.28, 0.02), (0.98, 0.02), (0.98, 0.98), (0.28, 0.98)])
        g.poly(list(reversed(pts)), [(0.28, 0.98), (0.98, 0.98), (0.98, 0.02), (0.28, 0.02)])
        for i in range(first, len(g.v)):     # light the crown like a ball
            p = g.v[i]
            n = (p[0] - 0, p[1] - 0, p[2] - c[2] + s)
            k = math.sqrt(sum(q * q for q in n)) or 1
            g.n[i] = tuple(q / k for q in n)
    if kind == 'bush':
        for k in range(5):
            card((rnd.uniform(-1.5, 1.5), rnd.uniform(-1.5, 1.5), 2.6), 3.0, math.pi * k / 5)
    elif kind == 'conifer':
        bark((0, 0, 0), (0, 0, 22), 1.0, 0.2)
        for level in range(6):
            s, z = 7.4 - 1.1 * level, 6 + 3.6 * level
            for k in range(3):
                card((0, 0, z), s, math.pi * k / 3 + level * 0.5, 0.0)
            card((0, 0, z - s * 0.2), s * 0.8, level * 0.7, 1.35)
    else:
        bark((0, 0, 0), (0.6, 0.2, 10), 1.2, 0.8)
        for k in range(5):
            a = 2 * math.pi * k / 5 + 0.4
            tip = (0.6 + math.cos(a) * 4.6, 0.2 + math.sin(a) * 4.6, 14 + rnd.uniform(-1, 2))
            bark((0.6, 0.2, 9 + 0.4 * k), tip, 0.5, 0.2, 5)
            for j in range(2):
                card((tip[0], tip[1], tip[2] + 1), 5.0 + rnd.uniform(-0.6, 0.8), rnd.uniform(0, 3.1), rnd.uniform(-0.4, 0.4))
        for k in range(4):
            card((0.6, 0.2, 18), 5.8, math.pi * k / 4, 0.15 * (k - 1.5))
    # the tree buffer takes the vertices as they are, without the bone
    return m


# ---------------------------------------------------------------------------------------------
# Catalogue

# part -> (builder, scaffold size, footprint and height of the rubble)
BUILDINGS = {
    'Headquarters': (headquarters, 'L', (54, 54, 11)), 'PowerPlant': (power_plant, 'M', (32, 32, 8)),
    'Barracks': (barracks, 'M', (42, 28, 7)), 'Factory': (factory, 'M', (50, 38, 9)),
    'Laboratory': (laboratory, 'M', (38, 32, 8)), 'Bunker': (bunker, 'S', (24, 18, 4)),
    'Tower': (tower, 'S', (13, 13, 5)), 'Radar': (radar, 'S', (22, 22, 6)), 'Airfield': (airfield, 'L', (58, 58, 7)),
    'Superweapon': (superweapon, 'M', (28, 28, 9)), 'Outpost': (outpost, 'S', (13, 13, 4)),
}
# part -> (builder, kind of draw module: treads, wheels or plain)
VEHICLES = {'Tank': (tank, 'treads'), 'Dozer': (dozer, 'treads'), 'Collector': (collector, 'wheels'), 'Scout': (scout, 'wheels'),
            'Artillery': (artillery, 'treads'), 'Transport': (transport, 'wheels'), 'Flak': (flak, 'treads'),
            'Seeker': (seeker, 'wheels'), 'Worker': (worker, 'treads'), 'Copter': (copter, 'plain'), 'Flyer': (flyer, 'plain'), 'Jet': (jet, 'plain')}
SOLDIERS = ('Rifleman', 'Rocketeer', 'Shade')

# Civil objects: object name -> (model, builder of a Look)
CIVIL = {
    'TestHouse': lambda n, L: house(n, L, 0), 'TestShop': lambda n, L: house(n, L, 1), 'TestFlats': lambda n, L: house(n, L, 2),
    'TestSilo': silo, 'TestWaterTower': water_tower, 'TestLamp': street_lamp,
}
CIVIL_RUBBLE = {'TestHouse': (24, 18, 6), 'TestShop': (28, 22, 6), 'TestFlats': (28, 22, 9), 'TestSilo': (22, 16, 5), 'TestWaterTower': (12, 12, 5)}
TREES = {'TestTreeA': ('tmtreea.tga', 'round', 71), 'TestTreeB': ('tmtreeb.tga', 'conifer', 72), 'TestTreeC': ('tmtreec.tga', 'round', 73),
         'TestBush': ('tmtreea.tga', 'bush', 74)}

SNOW = Material('tmsnow.tga', colour=(250, 252, 255), texel=14.0, attributes=0)

# Frames of the looping animation of the buildings and vehicles with moving parts
LOOP = 180


def _short(model):
    """Base of the animation names of a model (15 characters at most, with a suffix of three)."""
    return model[:12]


def turning_tracks(m):
    """Tracks of the looping animation for whatever the model has: dish, fans, rotors, beacons, crane, core, flag."""
    tau = 2 * math.pi
    out = {}
    for bone in m.index:
        turn = lambda axis, turns: {'turn': lambda i, axis=axis, turns=turns: quat(axis, 360.0 * turns * i / LOOP)}
        if bone.startswith('DISH'):
            out[bone] = turn('z', 1)
        elif bone.startswith('FAN'):
            out[bone] = turn('x' if m.bones[m.index[bone]][2][0] > 7 and m.bones[m.index[bone]][2][2] > 10 and 'Power' in m.name else 'z', 12)
        elif bone.startswith('ROTOR'):
            out[bone] = turn('y' if 'Copter' in m.name and bone == 'ROTOR02' else 'z', 40 if bone == 'ROTOR01' else -40)
        elif bone.startswith('BLINK') or bone == 'LAMP01':
            out[bone] = {'show': lambda i: i % 30 < 15}
        elif bone.startswith('CORE'):
            out[bone] = {'turn': lambda i: quat('z', 360.0 * 3 * i / LOOP), 'move': lambda i: (0.0, 0.0, 0.8 * math.sin(tau * i / LOOP * 2))}
        elif bone == 'CRANE01' and '_HQ' in m.name:
            out[bone] = {'turn': lambda i: quat('z', 70 * math.sin(tau * i / LOOP))}
        elif bone == 'CRANE01':
            out[bone] = {'move': lambda i: (13 - 13 * math.cos(tau * i / LOOP), 0.0, 0.0)}
        elif bone.startswith('ARM0'):
            out[bone] = {'turn': lambda i: quat('z', 0.0)}
    if 'FLAG01' in m.index:
        out.update(flag_tracks(LOOP))
    return out


def door_animation(m, name):
    """The gate goes up in 30 frames; the draw module plays it backwards to close. The other parts keep turning."""
    tracks = {b: {k: (lambda i, f=f: f(i)) for k, f in t.items()} for b, t in turning_tracks(m).items()}
    tracks['DOOR01'] = {'move': lambda i: (0.0, 0.0, 11.0 * i / 29)}
    return animation_w3d(name, m.name, m.index, 30, tracks)


def blade_animation(m, name):
    """The blade digs and lifts (while the vehicle builds)."""
    tracks = {b: t for b, t in turning_tracks(m).items() if b != 'LAMP01'}
    tracks['BLADE01'] = {'turn': lambda i: quat('y', -7 - 7 * math.cos(2 * math.pi * i / 40))}
    if 'LAMP01' in m.index:
        tracks['LAMP01'] = {'show': lambda i: i % 10 < 5}
    return animation_w3d(name, m.name, m.index, 40, tracks)


def building_files(model, builder, rubble_size, seed):
    """All files of a building: intact with the skeleton, variants on the same skeleton, animations."""
    out = {}
    side = model[1] if model[0] == 'T' and model[2] == '_' else 'B'
    first = builder(model, Look(side))
    out[model] = first.w3d()
    for suffix, L, snow in (('D', Look(side, 1), False), ('E', Look(side, 2), False), ('N', Look(side, 0, True), False), ('S', Look(side), True)):
        v = builder(model + suffix, L)
        if snow:
            v.snow(SNOW)
        if v.bones == first.bones:
            v.skeleton = model
        out[model + suffix] = v.w3d()
        tracks = turning_tracks(v)
        if v.skeleton is None and tracks:       # additional bones (smoke, fire): animation of its own
            out[_short(model) + 'L' + suffix] = animation_w3d(_short(model) + 'L' + suffix, v.name, v.index, LOOP, tracks)
        if v.skeleton is None and 'DOOR01' in v.index:
            out[_short(model) + 'O' + suffix] = door_animation(v, _short(model) + 'O' + suffix)
    if rubble_size:
        out[model + 'R'] = rubble(model + 'R', Look(side, 2), rubble_size, seed).w3d()
    tracks = turning_tracks(first)
    if tracks:
        out[_short(model) + 'L'] = animation_w3d(_short(model) + 'L', model, first.index, LOOP, tracks)
    if 'DOOR01' in first.index:
        out[_short(model) + 'O'] = door_animation(first, _short(model) + 'O')
    return out
