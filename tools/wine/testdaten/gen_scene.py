# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""The picture behind the loading, title and score screens: a base at dusk, drawn from the models of the data set.

A small software renderer with perspective, depth buffer, shadows on the ground and haze; standard library only.
"""
import math

import gen_portrait

SUN = (-0.62, 0.42, 0.40)       # towards the sun: low, behind the base
HAZE = (196, 128, 92)
EYE, TARGET, FOV = (-128.0, -96.0, 40.0), (18.0, 4.0, 17.0), 46.0


def _norm(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _hash(x, y):
    n = (x * 374761393 + y * 668265263) & 0xffffffff
    n = ((n ^ (n >> 13)) * 1274126177) & 0xffffffff
    return ((n ^ (n >> 16)) & 1023) / 1023.0


def _smooth(x, y):
    """Value noise, 0 to 1."""
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a = _hash(ix, iy) * (1 - fx) + _hash(ix + 1, iy) * fx
    b = _hash(ix, iy + 1) * (1 - fx) + _hash(ix + 1, iy + 1) * fx
    return a * (1 - fy) + b * fy


def placed(red, blue):
    """What stands where: (side letter, part, x, y, turn in degrees, team colour)."""
    return [('B', 'Headquarters', 62, 18, 200, blue), ('B', 'PowerPlant', 84, -52, 180, blue), ('B', 'Barracks', 10, 62, 215, blue),
            ('B', 'Factory', 118, 70, 200, blue), ('B', 'Bunker', -26, 34, 215, blue),
            ('B', 'Tank', -58, -30, 200, blue), ('B', 'Tank', -34, -62, 208, blue), ('B', 'Scout', -8, -34, 190, blue),
            ('B', 'Transport', 26, -48, 200, blue), ('B', 'Artillery', -14, 2, 212, blue),
            ('B', 'Rifleman', -78, -50, 205, blue), ('B', 'Rifleman', -70, -56, 220, blue), ('B', 'Rocketeer', -74, -42, 200, blue),
            ('B', 'Rifleman', -52, -74, 200, blue), ('B', 'Rocketeer', -60, -70, 215, blue)]


def render(width, height, red, blue):
    """BGRA pixels, rows from the top."""
    forward = _norm(tuple(TARGET[k] - EYE[k] for k in range(3)))
    right = _norm(_cross(forward, (0, 0, 1)))
    up = _cross(right, forward)
    focal = width / 2 / math.tan(math.radians(FOV / 2))
    sun = _norm(SUN)
    view = lambda p: (sum((p[k] - EYE[k]) * right[k] for k in range(3)), sum((p[k] - EYE[k]) * up[k] for k in range(3)),
                      sum((p[k] - EYE[k]) * forward[k] for k in range(3)))
    faces, shadow = [], bytearray(width * height)

    def spans(pts):
        """Pixels of a triangle with their barycentric weights; pts: (x, y) on the screen."""
        (ax, ay), (bx, by), (cx, cy) = pts
        area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        if abs(area) < 1e-6:
            return
        y0, y1 = max(0, int(min(ay, by, cy))), min(height - 1, int(max(ay, by, cy)) + 1)
        x0, x1 = max(0, int(min(ax, bx, cx))), min(width - 1, int(max(ax, bx, cx)) + 1)
        sv, sw = (cy - ay) / area, -(by - ay) / area
        for y in range(y0, y1 + 1):
            v = ((x0 + 0.5 - ax) * (cy - ay) - (y + 0.5 - ay) * (cx - ax)) / area
            w = ((bx - ax) * (y + 0.5 - ay) - (by - ay) * (x0 + 0.5 - ax)) / area
            for x in range(x0, x1 + 1):
                if v >= 0 and w >= 0 and v + w <= 1:
                    yield y * width + x, v, w
                v += sv
                w += sw

    screen = lambda q: (width / 2 + focal * q[0] / q[2], height / 2 - focal * q[1] / q[2])
    for letter, part, px, py, turn, team in placed(red, blue):
        model = gen_portrait.model_of(letter, part)
        c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        for name, (bone, material, geo, skin) in model.meshes.items():
            if material.mode == 'add' or name.startswith('ARMOR') or not geo.f:
                continue
            world = [(px + p[0] * c - p[1] * s, py + p[0] * s + p[1] * c, p[2]) for p in geo.v]
            eye = [view(p) for p in world]
            ground = [view((p[0] - sun[0] * p[2] / sun[2], p[1] - sun[1] * p[2] / sun[2], 0.0)) for p in world]
            for a, b, d in geo.f:
                if min(ground[a][2], ground[b][2], ground[d][2]) > 4 and material.mode != 'alpha':
                    for at, _, _ in spans([screen(ground[k]) for k in (a, b, d)]):
                        shadow[at] = 1
                if min(eye[a][2], eye[b][2], eye[d][2]) > 4:
                    n = geo.n[a]
                    faces.append((material.mode == 'alpha', name, material, team, (n[0] * c - n[1] * s, n[0] * s + n[1] * c, n[2]),
                                  [eye[k] for k in (a, b, d)], [geo.t[k] for k in (a, b, d)]))
    out = bytearray(width * height * 4)
    depth = [0.0] * (width * height)            # 1 / distance
    glow = _norm(tuple(sun[k] for k in range(3)))
    for y in range(height):
        for x in range(width):
            sx, sy = (x + 0.5 - width / 2) / focal, (height / 2 - y - 0.5) / focal
            ray = _norm(tuple(forward[k] + right[k] * sx + up[k] * sy for k in range(3)))
            at = y * width + x
            if ray[2] < -0.012:                 # ground
                t = -EYE[2] / ray[2]
                gx, gy = EYE[0] + ray[0] * t, EYE[1] + ray[1] * t
                near = 1.0 / (1.0 + t * 0.004)
                n = _smooth(gx * 0.05, gy * 0.05) * 0.6 + _smooth(gx * 0.31, gy * 0.31) * 0.4 * near
                grain = (_smooth(gx * 1.7, gy * 1.7) - 0.5) * near
                yard = max(0.0, min(1.0, 1.6 - math.hypot(gx - 40, gy - 10) / 95 + (n - 0.5)))
                col = [104 + 26 * n, 92 + 28 * n, 58 + 20 * n]
                col = [col[k] + ((132, 112, 88)[k] - col[k]) * yard for k in range(3)]
                if yard > 0.75 and (int(gx // 16) + int(gy // 16)) % 2 == 0:
                    col = [v * 0.95 for v in col]
                if shadow[at]:
                    f, tint = 0.40, (0.86, 0.94, 1.18)
                else:
                    f, tint = 0.92, (1.12, 0.94, 0.76)
                f *= 1 + 0.35 * grain
                haze = min(1.0, max(0.0, (t - 130) / 700)) ** 0.8
                rgb = [col[k] * f * tint[k] * (1 - haze) + HAZE[k] * haze for k in range(3)]
            else:                               # sky with clouds and the sun behind them
                h = max(0.0, ray[2])
                low, high = (232, 150, 92), (44, 60, 92)
                f = min(1.0, h * 2.6) ** 0.7
                rgb = [low[k] + (high[k] - low[k]) * f for k in range(3)]
                u, v = ray[0] / (h + 0.12), ray[1] / (h + 0.12)
                cloud = _smooth(u * 1.1, v * 1.1) * 0.5 + _smooth(u * 2.7, v * 2.7) * 0.3 + _smooth(u * 6.1, v * 6.1) * 0.2
                cloud = max(0.0, min(1.0, (cloud - 0.46) * 3.4)) * min(1.0, h * 9)
                rgb = [rgb[k] + ((206, 132, 108)[k] * (1 - 0.5 * f) - rgb[k]) * cloud * 0.6 for k in range(3)]
                s = max(0.0, sum(ray[k] * glow[k] for k in range(3)))
                rgb = [rgb[k] + (255, 210, 150)[k] * (0.55 * s ** 24 + 0.25 * s ** 4) for k in range(3)]
                a = math.atan2(ray[1], ray[0])
                for far, rise in ((0.62, 0.075), (0.34, 0.042)):        # two rows of hills
                    ridge = rise * (0.35 + _smooth(a * 5 + far * 40, far) + 0.35 * _smooth(a * 19 + far * 90, far))
                    if ray[2] < ridge:
                        rgb = [HAZE[k] * far + (52, 50, 62)[k] * (1 - far) for k in range(3)]
            o = at * 4
            out[o], out[o + 1], out[o + 2], out[o + 3] = [max(0, min(255, int(rgb[k]))) for k in (2, 1, 0)] + [255]
    faces.sort(key=lambda f: f[0])
    for blend, name, material, team, n, eye, uv in faces:
        front = _cross(tuple(eye[1][k] - eye[0][k] for k in range(3)), tuple(eye[2][k] - eye[0][k] for k in range(3)))
        if sum(front[k] * eye[0][k] for k in range(3)) >= 0 and not material.attributes & 0x2000:
            facing = -front[2]
            if facing <= 0:
                continue
        size, step, texels = gen_portrait._texture(material.texture)
        colour = team if name.startswith('HOUSECOLOR') else material.colour
        masked = material.texture.startswith('zhca')
        direct = max(0.0, sum(n[k] * sun[k] for k in range(3)))
        sky = 0.34 + 0.16 * n[2]
        bright = 0.75 if any(material.emissive) else 0.0
        light = [min(1.7, sky * a + 1.15 * direct * b + bright) for a, b in ((0.92, 1.18), (0.98, 0.94), (1.14, 0.66))]
        inv = [1 / e[2] for e in eye]
        for at, v, w in spans([screen(e) for e in eye]):
            u = 1 - v - w
            z = u * inv[0] + v * inv[1] + w * inv[2]
            if z <= depth[at]:
                continue
            s = (u * uv[0][0] * inv[0] + v * uv[1][0] * inv[1] + w * uv[2][0] * inv[2]) / z
            t = (u * uv[0][1] * inv[0] + v * uv[1][1] * inv[1] + w * uv[2][1] * inv[2]) / z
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
            haze = min(0.8, max(0.0, (1 / z - 130) / 700))
            q = at * 4
            for k in range(3):
                c = min(255.0, rgb[k] * light[k]) * (1 - haze) + HAZE[k] * haze
                out[q + 2 - k] = min(255, int(out[q + 2 - k] * (1 - alpha) + c * alpha))
    for y in range(height):                     # darker towards the rim
        for x in range(width):
            f = 1.0 - 0.55 * (((x / width - 0.5) ** 2 + (y / height - 0.5) ** 2) * 2) ** 1.2
            o = (y * width + x) * 4
            for k in range(3):
                out[o + k] = int(out[o + k] * f)
    return bytes(out)
