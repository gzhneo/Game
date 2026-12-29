# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Modelling kit of the test data set: shapes, models with bones and several meshes, W3D files.

Geo collects triangles (planes, boxes, cylinders, domes, free lofts). Model holds bones and one Geo per bone,
material and mesh name and writes a W3D file with HIERARCHY, meshes and HLOD; animation_w3d() writes an animation
for the bones of a model. Everything is authored in model space (x forward, y left, z up, ground at z = 0); the
writer moves the vertices into the space of their bone. Bones are never turned in the rest pose.
"""
import math
import struct

from gen_util import _chunk, _name, plane

ATTR_TWO_SIDED = 0x2000
ATTR_CAST_SHADOW = 0x8000
ATTR_SKIN = 0x20000
ATTR_CAMERA_ALIGNED = 0x10000

# Shader bytes: depth compare, depth mask, colour mask, dest blend, fog, primary gradient, secondary gradient, src blend,
# texturing, detail colour, detail alpha, preset, alpha test, post detail colour, post detail alpha, padding
SHADERS = {
    'solid': bytes((3, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0)),
    'test': bytes((3, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0)),
    'alpha': bytes((3, 0, 0, 5, 0, 1, 0, 2, 1, 0, 0, 0, 0, 0, 0, 0)),
    'add': bytes((3, 0, 0, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0)),
}


class Material:
    """texture file, shader mode (SHADERS), colour, own light, highlight, mesh attributes, texture mapper.

    scroll: linear offset of the texture per second (u, v) as a W3D stage mapper; the tank draw module takes such
    a mapper over for the treads. shade: darker vertex colours near the ground and on undersides."""

    def __init__(self, texture, mode='solid', colour=(255, 255, 255), emissive=(0, 0, 0), specular=(0, 0, 0),
                 shininess=8.0, attributes=None, scroll=None, texel=16.0, shade=True, opacity=1.0):
        self.texture, self.mode, self.colour, self.emissive = texture, mode, colour, emissive
        self.specular, self.shininess, self.scroll, self.texel = specular, shininess, scroll, texel
        self.shade, self.opacity = shade, opacity
        if attributes is None:
            attributes = {'solid': ATTR_CAST_SHADOW, 'test': ATTR_CAST_SHADOW | ATTR_TWO_SIDED,
                          'alpha': 0, 'add': ATTR_TWO_SIDED}[mode]
        self.attributes = attributes

    def but(self, **changes):
        m = Material(self.texture)
        m.__dict__.update(self.__dict__)
        m.__dict__.update(changes)
        return m


def _norm(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
    return (v[0] / length, v[1] / length, v[2] / length)


AXES = {'x': ((0, 1, 0), (0, 0, 1), (1, 0, 0)), 'y': ((0, 0, 1), (1, 0, 0), (0, 1, 0)), 'z': ((1, 0, 0), (0, 1, 0), (0, 0, 1))}


class Geo:
    """Triangles of one mesh; texel: world units per repeat of the texture. bone: bone index of a skin."""

    def __init__(self, texel=16.0):
        self.v, self.n, self.t, self.f, self.b = [], [], [], [], []
        self.texel = texel
        self.bone = 0

    def _vertex(self, p, n, uv):
        self.v.append(p)
        self.n.append(n)
        self.t.append(uv)
        self.b.append(self.bone)
        return len(self.v) - 1

    def project(self, p, n, texel=None):
        t = texel or self.texel
        ax, ay, az = abs(n[0]), abs(n[1]), abs(n[2])
        if az >= ax and az >= ay:
            return (p[0] / t, p[1] / t)
        if ax >= ay:
            return (p[1] / t, p[2] / t)
        return (p[0] / t, p[2] / t)

    def poly(self, pts, uvs=None):
        """A flat convex polygon, counter-clockwise from its front."""
        n = None
        for k in range(1, len(pts) - 1):        # the first corners may coincide
            c, _ = plane(pts[0], pts[k], pts[k + 1])
            if abs(c[0]) + abs(c[1]) + abs(c[2]) > 0.5:
                n = c
                break
        if n is None:
            return
        idx = [self._vertex(p, n, uvs[i] if uvs else self.project(p, n)) for i, p in enumerate(pts)]
        for k in range(1, len(pts) - 1):
            if len({pts[0], pts[k], pts[k + 1]}) == 3:
                self.f.append((idx[0], idx[k], idx[k + 1]))

    def quad01(self, a, b, c, d):
        """A quad that shows the texture exactly once."""
        self.poly([a, b, c, d], [(0, 0), (1, 0), (1, 1), (0, 1)])

    def loft(self, rings, caps=(True, True), smooth=False, texel=None, closed=True):
        """Skin over rings of equally many points, each counter-clockwise seen against the direction of the loft."""
        m = len(rings[0])
        count = m if closed else m - 1
        if smooth:
            t = texel or self.texel
            normals = []
            for i, ring in enumerate(rings):
                row = []
                for j in range(m):
                    acc = [0.0, 0.0, 0.0]
                    for i0 in (i - 1, i):
                        for j0 in (j - 1, j):
                            if 0 <= i0 < len(rings) - 1 and (closed or 0 <= j0 < m - 1):
                                a, b = rings[i0][j0 % m], rings[i0][(j0 + 1) % m]
                                c, d = rings[i0 + 1][(j0 + 1) % m], rings[i0 + 1][j0 % m]
                                n, _ = plane(a, b, c) if a != b else plane(a, c, d)
                                acc = [acc[k] + n[k] for k in range(3)]
                    row.append(_norm(acc))
                normals.append(row)
            base, along = [], 0.0
            girth = max(sum(math.dist(r[j], r[(j + 1) % m]) for j in range(m)) for r in rings)
            repeat = max(1, round(girth / t)) if closed else girth / t
            for i, ring in enumerate(rings):
                if i:
                    along += math.dist(ring[0], rings[i - 1][0])
                base.append([self._vertex(ring[j % m], normals[i][j % m], (repeat * j / m, along / t)) for j in range(count + 1)])
            for i in range(len(rings) - 1):
                for j in range(count):
                    a, b, c, d = base[i][j], base[i][j + 1], base[i + 1][j + 1], base[i + 1][j]
                    if self.v[a] != self.v[b]:
                        self.f.append((a, b, c))
                    if self.v[c] != self.v[d]:
                        self.f.append((a, c, d))
        else:
            for i in range(len(rings) - 1):
                for j in range(count):
                    a, b = rings[i][j], rings[i][(j + 1) % m]
                    c, d = rings[i + 1][(j + 1) % m], rings[i + 1][j]
                    self.poly([p for k, p in enumerate((a, b, c, d)) if p != (a, b, c, d)[k - 1]] or [a, b, c, d])
        if caps[0]:
            self.poly(list(reversed(rings[0])))
        if caps[1]:
            self.poly(list(rings[-1]))

    def frustum(self, lo, hi, top=None, caps=(True, True)):
        """A box from corner lo to corner hi; top = (x0, x1, y0, y1) shrinks or shifts its upper face."""
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        tx0, tx1, ty0, ty1 = top or (x0, x1, y0, y1)
        self.loft([[(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)],
                   [(tx0, ty0, z1), (tx1, ty0, z1), (tx1, ty1, z1), (tx0, ty1, z1)]], caps)

    def box(self, cx, cy, cz, sx, sy, sz):
        """A box by its centre and size."""
        self.frustum((cx - sx / 2, cy - sy / 2, cz - sz / 2), (cx + sx / 2, cy + sy / 2, cz + sz / 2))

    def block(self, cx, cy, z0, sx, sy, h, bevel=0.6):
        """A box standing on z0 with chamfered vertical and upper edges."""
        bevel = min(bevel, sx / 4.2, sy / 4.2, h / 2)
        def ring(inset, z, b):
            x, y = sx / 2 - inset, sy / 2 - inset
            return [(cx + px, cy + py, z) for px, py in ((-x + b, -y), (x - b, -y), (x, -y + b), (x, y - b),
                                                         (x - b, y), (-x + b, y), (-x, y - b), (-x, -y + b))]
        self.loft([ring(0, z0, bevel), ring(0, z0 + h - bevel, bevel), ring(bevel, z0 + h, bevel)], (False, True))

    def cylinder(self, start, length, r0, r1=None, axis='z', segments=10, caps=(True, True), texel=None):
        r1 = r0 if r1 is None else r1
        e1, e2, a = AXES[axis]
        rings = []
        for t, r in ((0.0, r0), (1.0, r1)):
            ring = []
            for j in range(segments):
                phi = 2 * math.pi * j / segments
                c, s = math.cos(phi) * r, math.sin(phi) * r
                ring.append(tuple(start[k] + e1[k] * c + e2[k] * s + a[k] * length * t for k in range(3)))
            rings.append(ring)
        self.loft(rings, caps, True, texel)

    def lathe(self, centre, profile, segments=12, caps=(True, True), axis='z', texel=None):
        """Profile = [(radius, height), ...] from the start to the end of the axis, turned about it."""
        e1, e2, a = AXES[axis]
        rings = []
        for r, h in profile:
            rings.append([tuple(centre[k] + (e1[k] * math.cos(2 * math.pi * j / segments) + e2[k] * math.sin(2 * math.pi * j / segments)) * r
                                + a[k] * h for k in range(3)) for j in range(segments)])
        self.loft(rings, caps, True, texel)

    def dome(self, centre, r, height=None, segments=12, rings=4):
        h = height or r
        self.lathe(centre, [(r * math.cos(math.pi / 2 * i / rings) if i < rings else 0.0, h * math.sin(math.pi / 2 * i / rings))
                            for i in range(rings + 1)], segments, (False, False))

    def sphere(self, centre, r, segments=8, rings=6, squash=1.0):
        self.lathe(centre, [(r * math.sin(math.pi * i / rings) if 0 < i < rings else 0.0, -r * squash * math.cos(math.pi * i / rings))
                            for i in range(rings + 1)], segments, (False, False))

    def beam(self, a, b, width, height=None):
        """A square bar between two points."""
        height = height or width
        d = _norm([b[k] - a[k] for k in range(3)])
        up = (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)
        side = _norm((up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0]))
        top = (d[1] * side[2] - d[2] * side[1], d[2] * side[0] - d[0] * side[2], d[0] * side[1] - d[1] * side[0])
        rings = []
        for p in (a, b):
            rings.append([tuple(p[k] + side[k] * sx * width / 2 + top[k] * sy * height / 2 for k in range(3))
                          for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        self.loft(rings)

    def slab(self, centre, size, yaw=0.0, pitch=0.0, roll=0.0):
        """A box turned about its centre (radians)."""
        cy, sy, cp, sp, cr, sr = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)

        def turn(x, y, z):
            y, z = y * cr - z * sr, y * sr + z * cr
            x, z = x * cp + z * sp, -x * sp + z * cp
            return (centre[0] + x * cy - y * sy, centre[1] + x * sy + y * cy, centre[2] + z)
        hx, hy, hz = (s / 2 for s in size)
        self.loft([[turn(x, y, z) for x, y in ((-hx, -hy), (hx, -hy), (hx, hy), (-hx, hy))] for z in (-hz, hz)])

    def prism(self, outline, lo, hi, axis='y'):
        """A convex outline drawn out along an axis; outline points in the plane of the two other axes, for axis y
        as (x, z), for axis x as (y, z), for axis z as (x, y)."""
        if axis == 'y':
            at = lambda p, d: (p[0], d, p[1])
        elif axis == 'x':
            at = lambda p, d: (d, p[0], p[1])
        else:
            at = lambda p, d: (p[0], p[1], d)
        area = sum(outline[i - 1][0] * outline[i][1] - outline[i][0] * outline[i - 1][1] for i in range(len(outline)))
        # x and z axis: counter-clockwise outline; the y axis turns the plane over
        if (area > 0) == (axis == 'y'):
            outline = list(reversed(outline))
        self.loft([[at(p, lo) for p in outline], [at(p, hi) for p in outline]])

    def gable(self, x0, x1, y0, y1, z, height, overhang=0.0, ends=None):
        """A saddle roof along x: two slopes and the two gables, the latter as part of ends (a geometry of the wall)."""
        ym = (y0 + y1) / 2
        o = overhang
        drop = height * o / ((y1 - y0) / 2)
        a, b, c, d = (x0 - o, y0 - o, z - drop), (x1 + o, y0 - o, z - drop), (x1 + o, y1 + o, z - drop), (x0 - o, y1 + o, z - drop)
        e, f = (x0 - o, ym, z + height), (x1 + o, ym, z + height)
        self.poly([a, b, f, e])
        self.poly([c, d, e, f])
        ends = ends or self
        ends.poly([(x1, y0, z), (x1, y1, z), (x1, ym, z + height)])
        ends.poly([(x0, y1, z), (x0, y0, z), (x0, ym, z + height)])
        self.poly([d, c, b, a])

    def add(self, other):
        base = len(self.v)
        self.v += other.v
        self.n += other.n
        self.t += other.t
        self.b += other.b
        self.f += [(a + base, b + base, c + base) for a, b, c in other.f]


class Model:
    """Bones plus meshes. skeleton: name of another W3D file whose hierarchy the model uses (its bones must be
    declared here in the same order); without it the file holds its own hierarchy."""

    def __init__(self, name, skeleton=None):
        self.name = name
        self.skeleton = skeleton
        self.bones = [('ROOTTRANSFORM', None, (0.0, 0.0, 0.0))]
        self.index = {'ROOT': 0}
        self.meshes = {}                # mesh name -> [bone name, material, Geo, skin, extra attributes]
        self.unnamed = {}               # (bone, material key) -> mesh name

    def bone(self, name, pos, parent='ROOT'):
        self.index[name] = len(self.bones)
        self.bones.append((name, self.index[parent], tuple(float(c) for c in pos)))
        return name

    def geo(self, material, bone='ROOT', name=None):
        """The Geo of a material on a bone, created on first use; name: fixed mesh name (treads, flashes, ...)."""
        key = (bone, id(material), name)
        if key not in self.unnamed:
            self.unnamed[key] = name or 'M%02d' % len(self.meshes)
            self.meshes[self.unnamed[key]] = [bone, material, Geo(material.texel), False]
        return self.meshes[self.unnamed[key]][2]

    def skin(self, material, name='Body'):
        """A Geo whose vertices follow the bone set in geo.bone (index, see on())."""
        if name not in self.meshes:
            self.meshes[name] = ['ROOT', material, Geo(material.texel), True]
        return self.meshes[name][2]

    def triangles(self):
        return sum(len(m[2].f) for m in self.meshes.values())

    def snow(self, material):
        """Moves all triangles of solid meshes that face up to a layer of snow (material)."""
        for bone, mat, geo, skin in list(self.meshes.values()):
            if skin or mat.mode != 'solid' or mat.emissive != (0, 0, 0):
                continue
            keep = [f for f in geo.f if geo.n[f[0]][2] < 0.65]
            top = [f for f in geo.f if geo.n[f[0]][2] >= 0.65]
            if not top:
                continue
            layer = self.geo(material, bone)
            seen = {}
            for f in top:
                tri = []
                for i in f:
                    if i not in seen:
                        seen[i] = layer._vertex(geo.v[i], geo.n[i], (geo.v[i][0] / material.texel, geo.v[i][1] / material.texel))
                    tri.append(seen[i])
                layer.f.append(tuple(tri))
            geo.f = keep

    def w3d(self):
        meshes = {n: m for n, m in self.meshes.items() if m[2].f}
        height = max((p[2] for m in meshes.values() for p in m[2].v), default=1.0)
        out = b''
        if self.skeleton is None:
            out += hierarchy_chunk(self.name, self.bones)
        for name, (bone, material, geo, skin) in meshes.items():
            out += self._mesh(name, bone, material, geo, skin, height)
        subs = b''.join(_chunk(0x704, struct.pack('<I', self.index[m[0]]) + ('%s.%s' % (self.name, n)).encode('ascii')[:31].ljust(32, b'\0'))
                        for n, m in meshes.items())
        out += _chunk(0x700, _chunk(0x701, struct.pack('<II', 0x10000, 1) + _name(self.name) + _name(self.skeleton or self.name)) +
                      _chunk(0x702, _chunk(0x703, struct.pack('<If', len(meshes), 3.4e38)) + subs, True), True)
        return out

    def _mesh(self, name, bone, material, geo, skin, height):
        used = sorted({i for f in geo.f for i in f}, key=(lambda i: (geo.b[i], i)) if skin else None)
        remap = {i: k for k, i in enumerate(used)}
        if len(used) > 0xFFFF or 3 * len(geo.f) > 0xFFFF:
            raise ValueError('%s.%s: %d vertices, %d triangles; the engine counts indices with 16 bits' % (self.name, name, len(used), len(geo.f)))
        pivot = self.bones[self.index[bone]][2]
        origin = [self.bones[geo.b[i]][2] if skin else pivot for i in used]
        world = [geo.v[i] for i in used]
        local = [tuple(p[k] - o[k] for k in range(3)) for p, o in zip(world, origin)]
        normals = [geo.n[i] for i in used]
        # a skin keeps its bounds in model space
        box = world if skin else local
        lo = [min(v[k] for v in box) for k in range(3)]
        hi = [max(v[k] for v in box) for k in range(3)]
        centre = [(lo[k] + hi[k]) / 2 for k in range(3)]
        radius = math.dist(lo, hi) / 2
        channels = 1 | 2 | 4 | (8 if material.shade else 0) | (0x10 if skin else 0)
        header = struct.pack('<II', (4 << 16) | 2, material.attributes | (ATTR_SKIN if skin else 0)) + _name(name) + _name(self.name)
        header += struct.pack('<IIIIiII', len(geo.f), len(used), 1, 0, 0, 0, 0) + struct.pack('<II', channels, 1)
        header += struct.pack('<10f', *lo, *hi, *centre, radius)
        body = _chunk(0x1F, header)
        body += _chunk(0x02, b''.join(struct.pack('<3f', *p) for p in local))
        body += _chunk(0x03, b''.join(struct.pack('<3f', *n) for n in normals))
        if skin:
            body += _chunk(0x0E, b''.join(struct.pack('<H6x', geo.b[i]) for i in used))
        tris = []
        for a, b, c in geo.f:
            a, b, c = remap[a], remap[b], remap[c]
            n, d = plane(local[a], local[b], local[c])
            tris.append(struct.pack('<4I4f', a, b, c, 0, *n, d))
        body += _chunk(0x20, b''.join(tris))
        body += _chunk(0x22, b''.join(struct.pack('<I', i) for i in range(len(used))))
        body += _chunk(0x28, struct.pack('<4I', 1, 1, 1, 1))
        body += _chunk(0x29, SHADERS[material.mode])
        rgb = lambda c: bytes(c) + b'\0'
        vmat = struct.pack('<I', 0x00040000 if material.scroll else 0) + rgb(material.colour) + rgb(material.colour) + rgb(material.specular)
        vmat += rgb(material.emissive) + struct.pack('<3f', material.shininess, material.opacity, 0.0)
        entry = _chunk(0x2C, name.encode('ascii') + b'\0') + _chunk(0x2D, vmat)
        if material.scroll:
            entry += _chunk(0x2E, ('UPerSec=%g\r\nVPerSec=%g\r\n' % material.scroll).encode('ascii') + b'\0')
        body += _chunk(0x2A, _chunk(0x2B, entry, True), True)
        body += _chunk(0x30, _chunk(0x31, _chunk(0x32, material.texture.encode('ascii') + b'\0'), True), True)
        one = struct.pack('<I', 0)
        passes = _chunk(0x39, one) + _chunk(0x3A, one)
        if material.shade:
            colours = bytearray()
            for p, n in zip(world, normals):
                s = 0.66 + 0.34 * min(1.0, max(0.0, p[2]) / (0.35 * height + 0.01))
                if n[2] < -0.3:
                    s *= 0.7
                colours += bytes(int(c * s) for c in material.colour) + b'\xff'
            passes += _chunk(0x3B, bytes(colours))
        passes += _chunk(0x48, _chunk(0x49, one) + _chunk(0x4A, b''.join(struct.pack('<2f', *geo.t[i]) for i in used)), True)
        body += _chunk(0x38, passes, True)
        return _chunk(0x00, body, True)


def hierarchy_chunk(name, bones):
    pivots = b''
    for bname, parent, pos in bones:
        base = bones[parent][2] if parent is not None else (0.0, 0.0, 0.0)
        rel = [pos[k] - base[k] for k in range(3)]
        pivots += _name(bname) + struct.pack('<I3f3f4f', 0xFFFFFFFF if parent is None else parent, *rel, 0, 0, 0, 0, 0, 0, 1)
    return _chunk(0x100, _chunk(0x101, struct.pack('<I', 0x40001) + _name(name) + struct.pack('<I3f', len(bones), 0, 0, 0)) + _chunk(0x102, pivots), True)


def quat(axis, degrees):
    a = math.radians(degrees) / 2
    s = math.sin(a)
    return {'x': (s, 0, 0, math.cos(a)), 'y': (0, s, 0, math.cos(a)), 'z': (0, 0, s, math.cos(a))}[axis]


def quat_mul(a, b):
    """First b, then a."""
    return (a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2])


def animation_w3d(name, skeleton, index, frames, tracks, rate=30):
    """An animation file. index: bone name -> number (Model.index). tracks: bone name -> {'turn': f(frame) -> quaternion,
    'move': f(frame) -> (x, y, z), 'show': f(frame) -> bool}; every function gets the frame number 0 .. frames - 1."""
    out = _chunk(0x201, struct.pack('<I', 0x40001) + _name(name) + _name(skeleton) + struct.pack('<II', frames, rate))
    for bone, track in tracks.items():
        pivot = index[bone]
        if 'move' in track:
            values = [track['move'](i) for i in range(frames)]
            for k in range(3):
                if any(v[k] for v in values):
                    out += _chunk(0x202, struct.pack('<6H', 0, frames - 1, 1, k, pivot, 0) + b''.join(struct.pack('<f', v[k]) for v in values))
        if 'turn' in track:
            data, last = b'', None
            for i in range(frames):
                q = track['turn'](i)
                if last and sum(a * b for a, b in zip(q, last)) < 0:     # shortest way between neighbouring keys
                    q = tuple(-c for c in q)
                data += struct.pack('<4f', *q)
                last = q
            out += _chunk(0x202, struct.pack('<6H', 0, frames - 1, 4, 6, pivot, 0) + data)
        if 'show' in track:
            bits = bytearray((frames + 7) // 8)
            for i in range(frames):
                if track['show'](i):
                    bits[i // 8] |= 1 << (i % 8)
            out += _chunk(0x203, struct.pack('<4HB', 0, frames - 1, 0, pivot, 1) + bytes(bits))
    return _chunk(0x200, out, True)


def animated_skeleton(data):
    """The skeleton an animation file (animation_w3d) belongs to, None for any other file."""
    if struct.unpack_from('<I', data)[0] != 0x200:
        return None
    return data[36:52].split(b'\0')[0].decode('ascii')       # two chunk headers, version, name
