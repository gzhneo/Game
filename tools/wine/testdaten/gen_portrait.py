# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Small pictures of the models for the buttons (cameos): a plain software renderer with depth buffer and textures.

Reads the textures of gen_model_textures back from their TGA bytes; standard library only.
"""
import math

import gen_model_textures
import gen_models

_textures = {}
_LIGHT = (0.36, -0.48, 0.80)


def _texture(name):
    """(size, bytes per pixel, pixels with the bottom row first) of a square texture."""
    if not _textures:
        for path, data in gen_model_textures.textures().items():
            if path.endswith('.tga'):
                _textures[path.rsplit('/', 1)[1]] = (data[12] | data[13] << 8, data[16] // 8, data[18:])
    return _textures[name]


def model_of(side, part):
    """The intact model of a part, or None."""
    g, look = gen_models, gen_models.Look(side or 'B')
    if part in g.BUILDINGS:
        return g.BUILDINGS[part][0]('x', look)
    if part in g.VEHICLES:
        return g.VEHICLES[part][0]('x', look)
    if part in g.SOLDIERS:
        return g.soldier('x', look, part)
    return {'Hole': lambda: g.hole('x', look), 'SupplyPile': lambda: g.supply_pile('x')}.get(part, lambda: None)()


def render(model, width, height, team, background, yaw=-35.0, pitch=28.0):
    """Pixels (BGRA, rows from the top) of a model seen from the front left above, over a vertical gradient."""
    cy, sy, cp, sp = (f(math.radians(a)) for a, f in ((yaw, math.cos), (yaw, math.sin), (pitch, math.cos), (pitch, math.sin)))

    def view(p):
        x, y = p[0] * cy + p[1] * sy, -p[0] * sy + p[1] * cy
        return (y, p[2] * cp - x * sp, x * cp + p[2] * sp)         # right, up, towards the eye
    parts = []
    lo, hi = [1e9, 1e9], [-1e9, -1e9]
    for name, (bone, material, geo, skin) in model.meshes.items():
        if material.mode == 'add' or name.startswith('ARMOR') or not geo.f:
            continue
        points = [view(p) for p in geo.v]
        parts.append((name, material, geo, points))
        for p in points:
            for k in range(2):
                lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])
    scale = min((width - 8) / (hi[0] - lo[0]), (height - 8) / (hi[1] - lo[1]))
    ox, oy = width / 2 - scale * (lo[0] + hi[0]) / 2, height / 2 + scale * (lo[1] + hi[1]) / 2
    out = bytearray()
    for y in range(height):
        shade = 1.25 - 0.7 * y / height
        out += bytes((min(255, int(background[2] * shade)), min(255, int(background[1] * shade)), min(255, int(background[0] * shade)), 255)) * width
    depth = [-1e9] * (width * height)
    parts.sort(key=lambda part: part[1].mode == 'alpha')
    for name, material, geo, points in parts:
        size, step, texels = _texture(material.texture)
        colour = team if name.startswith('HOUSECOLOR') else material.colour
        blend = material.mode == 'alpha'
        masked = material.texture.startswith('zhca')
        for a, b, c in geo.f:
            (ax, ay, az), (bx, by, bz), (cx, cy_, cz) = points[a], points[b], points[c]
            area = (bx - ax) * (cy_ - ay) - (by - ay) * (cx - ax)
            if area <= 1e-9:
                if not material.attributes & 0x2000 or area > -1e-9:
                    continue
            n = geo.n[a]
            light = 0.6 + 0.75 * max(0.0, n[0] * _LIGHT[0] + n[1] * _LIGHT[1] + n[2] * _LIGHT[2]) + (0.5 if any(material.emissive) else 0.0)
            px = [(ox + scale * p[0], oy - scale * p[1]) for p in (points[a], points[b], points[c])]
            x0, x1 = max(0, int(min(p[0] for p in px))), min(width - 1, int(max(p[0] for p in px)) + 1)
            y0, y1 = max(0, int(min(p[1] for p in px))), min(height - 1, int(max(p[1] for p in px)) + 1)
            ta, tb, tc = geo.t[a], geo.t[b], geo.t[c]
            for y in range(y0, y1 + 1):
                for x in range(x0, x1 + 1):
                    wx, wy = (x + 0.5 - ox) / scale, (oy - y - 0.5) / scale
                    v = ((wx - ax) * (cy_ - ay) - (wy - ay) * (cx - ax)) / area
                    w = ((bx - ax) * (wy - ay) - (by - ay) * (wx - ax)) / area
                    if v < 0 or w < 0 or v + w > 1:
                        continue
                    u = 1 - v - w
                    z = u * az + v * bz + w * cz
                    at = y * width + x
                    if z <= depth[at]:
                        continue
                    s, t = u * ta[0] + v * tb[0] + w * tc[0], u * ta[1] + v * tb[1] + w * tc[1]
                    o = (int((t % 1.0) * size) % size * size + int((s % 1.0) * size) % size) * step
                    texel = texels[o:o + step]
                    if material.mode == 'test' and texel[3] < 128:
                        continue
                    rgb = [texel[2] * colour[0] / 255, texel[1] * colour[1] / 255, texel[0] * colour[2] / 255]
                    if masked and texel[3] < 128:
                        rgb = [team[k] * max(texel[:3]) / 255 for k in range(3)]
                    alpha = texel[3] / 255 if blend else 1.0
                    if not blend:
                        depth[at] = z
                    for k in range(3):
                        q = at * 4 + 2 - k
                        out[q] = min(255, int(out[q] * (1 - alpha) + min(255.0, rgb[k] * light) * alpha))
    return bytes(out)
