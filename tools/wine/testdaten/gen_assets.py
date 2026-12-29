# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Textures and models of the test data set, all computed here.

Terrain textures are noise over a base colour. The models come from gen_models (textures: gen_model_textures); the simple
ones (generate.py --simple, --rund, --teamfarbe, --polyhaven) are boxes. Interface pictures: gen_ui_art. Nothing is derived
from third-party or EA images; the optional photo textures come from gen_polyhaven.
"""
import gen_draw
import gen_logic
import gen_ui
from gen_util import box_mesh_w3d, card_mesh_w3d, dds_bc7, ellipsoid_mesh_w3d, model_w3d, noise_pixels, tga_bytes
from gen_w3d import animated_skeleton

TILE = 64


def terrain_textures(seed=100):
    """rel path -> bytes, Art/Terrain/<name>.tga; a class of n x n tiles is n*64 pixels square."""
    out = {}
    for i, (name, tiles, base, cls) in enumerate(gen_ui.TERRAIN):
        size = tiles * TILE
        out['Art/Terrain/%s.tga' % name.lower()] = tga_bytes(size, size, noise_pixels(size, base, seed + i))
    return out


def other_textures(seed=200):
    """Water, sky, road, and the fixed names the terrain drawing loads."""
    out = {}
    tex = 'Art/Textures/'
    out[tex + 'testwater.tga'] = tga_bytes(128, 128, noise_pixels(128, (52, 96, 128), seed))
    out[tex + 'testsky.tga'] = tga_bytes(128, 128, noise_pixels(128, (150, 180, 215), seed + 1))
    out[tex + 'noise0000.tga'] = tga_bytes(64, 64, noise_pixels(64, (160, 160, 160), seed + 2))
    out[tex + 'watersurfacebubbles.tga'] = tga_bytes(64, 64, noise_pixels(64, (24, 24, 24), seed + 3))
    ramp = [min(255, int(255 * 4 * min(x + 0.5, 63.5 - x) / 64)) for x in range(64)]
    edge = b''.join(bytes((0, 0, 0, a)) for a in ramp) * 64
    out[tex + 'twalphaedge.tga'] = tga_bytes(64, 64, edge, 32)
    road = bytearray()
    for y in range(128):
        for x in range(128):
            v = 150 if (y < 10 or y >= 118) else 96 + (x * 7 + y * 3) % 9
            road += bytes((v, v, v))
    out[tex + 'exmask_g.tga'] = tga_bytes(64, 64, noise_pixels(64, (128, 128, 128), seed + 4))
    # fixed names the renderer loads; grey noise, nearly white for the first two (the terrain shader multiplies with them)
    for k, name in enumerate(('TSNoiseUrb', 'TSCloudMed', 'EXScorch01', 'tsmoonlarg', 'exlaser', 'TBBib', 'TBRedBib')):
        grey = 232 if k < 2 else 128
        out[tex + name.lower() + '.tga'] = tga_bytes(64, 64, noise_pixels(64, (grey, grey, grey), seed + 10 + k))
    out[tex + 'exscorch01.tga'] = scorch_texture(seed + 18)
    out[tex + 'testroad.tga'] = tga_bytes(128, 128, bytes(road))
    if gen_logic.TRACK_MARKS:
        out[tex + 'testtrack.tga'] = track_texture()
    if TEAM_COLOUR:
        out[tex + TEAM_COLOUR_TEXTURE] = team_colour_texture()
    out.update(particle_textures(seed + 20))
    out.update(cutout_textures(seed + 40))
    if gen_logic.RICH:
        import gen_model_textures
        out.update(gen_model_textures.textures())
    return out


def scorch_texture(seed, size=256):
    """Nine scorch marks, soft dark blots with rays, transparent in between. The terrain takes mark c, r from the
    unit square at 1.5 c, 1.5 r of a texture four units wide (BaseHeightMapRenderObjClass::updateScorches)."""
    import math
    import random
    rnd = random.Random(seed)
    unit = size // 4
    out = bytearray(bytes((14, 12, 10, 0)) * (size * size))
    for mark in range(9):
        left, top = mark % 3 * unit * 3 // 2, mark // 3 * unit * 3 // 2
        waves = [(k, rnd.uniform(0.02, 0.09), rnd.uniform(0, 2 * math.pi)) for k in (2, 3, 5, 7, 11, 17)]
        for y in range(unit):
            for x in range(unit):
                dx, dy = (x + 0.5) / unit * 2 - 1, (y + 0.5) / unit * 2 - 1
                angle = math.atan2(dy, dx)
                r = math.hypot(dx, dy) / (0.72 + sum(a * math.sin(k * angle + p) for k, a, p in waves))
                alpha = max(0.0, min(1.0, 1.25 * (1.0 - r))) * max(0.0, min(1.0, 6 * (1 - math.hypot(dx, dy))))
                out[((top + y) * size + left + x) * 4 + 3] = int(215 * alpha * (0.82 + 0.18 * rnd.random()))
    return tga_bytes(size, size, bytes(out), 32)


def cutout_textures(seed, size=128):
    """Pictures with holes (alpha 0): testtree.tga, a trunk under a crown of round clumps of leaves with gaps, and
    testfence.tga, posts, rails and a diagonal mesh."""
    import math
    import random
    rnd = random.Random(seed)
    clumps = [(64 + 38 * math.cos(a) * r, 46 + 34 * math.sin(a) * r, rnd.uniform(9, 15))
              for a, r in ((rnd.uniform(0, 2 * math.pi), math.sqrt(rnd.random())) for _ in range(34))]
    tree, fence = bytearray(), bytearray()
    for y in range(size):
        for x in range(size):
            leaf = min(math.hypot(x - cx, y - cy) / r for cx, cy, r in clumps) < 0.92
            trunk = y > 50 and abs(x - 64) < 4 + (y - 50) / 26
            v = rnd.uniform(0.75, 1.15)
            b, g, r = (38, 104, 58) if leaf else (40, 66, 96)
            tree += bytes((int(b * v), int(g * v), int(r * v), 255 if leaf or trunk else 0))
            wire = (x + y) % 16 < 2 or (x - y) % 16 < 2
            solid = x < 8 or y < 7 or 116 < y < 123
            fence += bytes((150, 158, 165, 255)) if solid else bytes((120, 126, 130, 255 if wire else 0))
    return {'Art/Terrain/testtree.tga': tga_bytes(size, size, bytes(tree), 32),
            'Art/Textures/testfence.tga': tga_bytes(size, size, bytes(fence), 32)}


def particle_textures(seed, size=64):
    """The particle textures of ParticleSystem.ini: testsmoke.tga, a soft round puff (white, the alpha falls off
    outwards, a little noise; ALPHA shader), testring.tga, a bright ring on black, and testglow.tga, a soft glow on black
    (ADDITIVE shader: black adds nothing)."""
    import math
    import random
    rnd = random.Random(seed)
    half = (size - 1) / 2.0
    smoke, ring, glow = bytearray(), bytearray(), bytearray()
    for y in range(size):
        for x in range(size):
            r = math.hypot(x - half, y - half) / half
            a = max(0.0, 1.0 - r) ** 1.5 * (0.8 + 0.2 * rnd.random())
            smoke += bytes((255, 255, 255, int(255 * a)))
            v = int(255 * math.exp(-((r - 0.7) / 0.12) ** 2)) if r <= 1.0 else 0
            ring += bytes((v, v, v))
            g = int(255 * max(0.0, 1.0 - r) ** 2)
            glow += bytes((g, g, g))
    return {'Art/Textures/testsmoke.tga': tga_bytes(size, size, bytes(smoke), 32),
            'Art/Textures/testring.tga': tga_bytes(size, size, bytes(ring)),
            'Art/Textures/testglow.tga': tga_bytes(size, size, bytes(glow))}


def track_texture(size=64):
    """Two dark treads with bars on a clear ground (32 bit), as the marks on the ground (TrackMarks)."""
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            across = min(x, size - 1 - x) / size
            edge = max(0.0, min(1.0, min(across - 0.04, 0.26 - across) * 24))
            bar = 1.0 if (y // 4) % 2 else 0.6
            pixels += bytes((38, 48, 56, int(150 * edge * bar)))
    return tga_bytes(size, size, pixels, 32)


def silent_wav(seconds=0.5, rate=8000):
    """8 bit mono PCM silence; the music track the engine wants to find."""
    import struct
    n = int(seconds * rate)
    data = b'\x80' * n
    fmt = struct.pack('<HHIIHH', 1, 1, rate, rate, 1, 8)
    return (b'RIFF' + struct.pack('<I', 4 + 8 + len(fmt) + 8 + len(data)) + b'WAVE' +
            b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(data)) + data)


STRUCTURES = ('Headquarters', 'PowerPlant', 'Barracks', 'Factory', 'Superweapon')

# --teamfarbe: the units (not the structures) carry a team colour texture; the engine blends the side's colour in
# where its alpha is low (W3DAssetManager, names starting with ZHCA).
TEAM_COLOUR = False
TEAM_COLOUR_TEXTURE = 'zhca_testunit.tga'

# --rund: the units are coarse ellipsoids with smooth normals and a white highlight, for the lighting per pixel; their
# texture has a normal map next to it (<name>_nrm.dds), for the normal maps of models lit per pixel
ROUND = False
ROUND_TEXTURE = 'testround.tga'


def round_textures(size=128):
    """rel path -> bytes: light grey colour texture and its normal map, a grid of round bumps (R, G = slope in image
    axes with G up, B = gloss 128, A = 0), with a full mip chain of box-filtered levels."""
    import math
    colour = noise_pixels(64, (200, 200, 200), 300, 0.2)
    cells = 8
    level = bytearray()
    for y in range(size):
        for x in range(size):
            fx = (x + 0.5) * cells / size % 1.0 - 0.5
            fy = (y + 0.5) * cells / size % 1.0 - 0.5
            r = math.hypot(fx, fy)
            nx = ny = 0.0
            if r < 0.4:
                s = math.sin(r / 0.4 * math.pi) * 0.8		# slope of a cosine bump
                nx, ny = s * fx / max(r, 1e-6), -s * fy / max(r, 1e-6)
            nz = math.sqrt(max(0.0, 1.0 - nx * nx - ny * ny))
            length = math.sqrt(nx * nx + ny * ny + nz * nz)
            rr = int(round(127.5 + 127.5 * nx / length))
            gg = int(round(127.5 + 127.5 * ny / length))
            level += bytes((128, gg, rr, 0))
    levels, current, n = [bytes(level)], level, size
    while n > 1:
        h = n // 2
        nxt = bytearray()
        for y in range(h):
            for x in range(h):
                for c in range(4):
                    nxt.append((current[((2 * y) * n + 2 * x) * 4 + c] + current[((2 * y) * n + 2 * x + 1) * 4 + c] +
                                current[((2 * y + 1) * n + 2 * x) * 4 + c] + current[((2 * y + 1) * n + 2 * x + 1) * 4 + c] + 2) // 4)
        levels.append(bytes(nxt))
        current, n = nxt, h
    return {'Art/Textures/' + ROUND_TEXTURE: tga_bytes(64, 64, colour),
            'Art/Textures/' + ROUND_TEXTURE.replace('.tga', '_nrm.dds'): dds_bc7(size, levels)}


def team_colour_texture(size=64):
    """Grey (alpha 255) with diagonal bands of a saturated red the engine turns to the side's hue: alpha 0, 128 and a
    soft edge. The engine keeps value and scales saturation (hue shift), so grey texels would stay grey; as BGRA."""
    pixels = bytearray()
    for y in range(size):
        for x in range(size):
            grey = 150 + ((x * 7 + y * 13) % 23)
            band = (x + y) % 32
            if band < 16:
                alpha = 0 if band < 8 else 128 if band < 12 else 255 - 16 * (16 - band)
                red = 120 + band * 8
                pixels += bytes((red // 5, red // 4, red, alpha))
            else:
                pixels += bytes((grey, grey, grey, 255))
    return tga_bytes(size, size, pixels, 32)


def models(textured=False):
    """rel path -> bytes, Art/W3D/<name>.w3d: the simple models (one mesh per file, the mesh carries the file's name),
    replaced by the detailed ones where gen_logic.rich() says so.

    textured: structures and units reference the photo textures of gen_polyhaven.MODEL."""
    out = {}
    for side, tmpl, disp, colour in gen_logic.SIDES:
        for part, boxes in gen_logic.MODEL_PARTS.items():
            if part == 'SupplyPile':
                continue
            name = gen_logic.model_name(side, part)
            if gen_logic.SUSPENSION and part in gen_logic.BONE_MODELS:
                bones, parts = gen_logic.BONE_MODELS[part]
                meshes = []
                for mesh, bone, shapes in parts:
                    tread = mesh.startswith('TREADS')
                    meshes.append((mesh, bone, box_mesh_w3d(mesh, shapes, (255, 255, 255) if tread else colour,
                                                            'noise0000.tga' if tread else None, 6.0, name, tread)))
                out['Art/W3D/%s.w3d' % name] = model_w3d(name, bones, meshes)
                continue
            texture = ('testbuilding.tga' if part in STRUCTURES else 'testunit.tga') if textured else None
            tint = colour
            if TEAM_COLOUR and part not in STRUCTURES:
                texture, tint = TEAM_COLOUR_TEXTURE, (255, 255, 255)	# white material: grey and team colour show as they are
            if ROUND and part not in STRUCTURES:
                lo = [min(b[k] - b[k + 3] / 2 for b in boxes) for k in range(3)]
                hi = [max(b[k] + b[k + 3] / 2 for b in boxes) for k in range(3)]
                out['Art/W3D/%s.w3d' % name] = ellipsoid_mesh_w3d(name, lo, hi, tint, (255, 255, 255), 24.0,
                                                                   texture=ROUND_TEXTURE)
                continue
            out['Art/W3D/%s.w3d' % name] = box_mesh_w3d(name, boxes, tint, texture)
    out['Art/W3D/TestBoat.w3d'] = box_mesh_w3d('TestBoat', gen_logic.BOAT_PARTS, (150, 155, 165))
    out['Art/W3D/TestTree.w3d'] = card_mesh_w3d('TestTree', [(-13, 0, 13, 0, 30, 1), (0, -13, 0, 13, 30, 1)], (255, 255, 255), 'testtree.tga')
    out['Art/W3D/TestFence.w3d'] = card_mesh_w3d('TestFence', [(0, -24, 0, 24, 12, 4)], (255, 255, 255), 'testfence.tga')
    out['Art/W3D/TestSupplyPile.w3d'] = box_mesh_w3d('TestSupplyPile', gen_logic.MODEL_PARTS['SupplyPile'], (200, 170, 60))
    out['Art/W3D/TestRock.w3d'] = box_mesh_w3d('TestRock', [(0, 0, 6, 16, 14, 12), (3, 2, 12, 8, 8, 6)], (120, 116, 108))
    out['Art/W3D/TestRallyMarker.w3d'] = box_mesh_w3d('TestRallyMarker', [(0, 0, 4, 2, 2, 8)], (240, 240, 60))
    out['Art/W3D/TestDebris.w3d'] = box_mesh_w3d('TestDebris', [(0, 0, 1, 3, 3, 2)], (110, 110, 110))
    out['Art/W3D/TestMoveHint.w3d'] = box_mesh_w3d('TestMoveHint', [(0, 0, 0.5, 6, 6, 1)], (60, 220, 60))
    # placement cursor, fixed names in the engine
    out['Art/W3D/Locater01.w3d'] = box_mesh_w3d('Locater01', [(0, 0, 0.5, 8, 8, 1)], (60, 220, 60))
    out['Art/W3D/Locater02.w3d'] = box_mesh_w3d('Locater02', [(0, 0, 1, 2, 12, 2)], (60, 220, 60))
    if gen_logic.RICH:
        simple = {gen_logic.model_name(side, part) for side in ('TestAlpha', 'TestBravo') for part in gen_logic.SIMPLE_PARTS}
        unused = [gen_logic.model_name(side, part) for side in ('TestAlpha', 'TestBravo')
                  for part in list(gen_draw.gen_models.BUILDINGS) + list(gen_draw.gen_models.VEHICLES) + ['Shade', 'Hole'] if part not in gen_logic.MODEL_PARTS]
        rich = {name: data for name, data in gen_draw.files().items()
                if name not in simple and not any(name.startswith(u) for u in unused)}
        for name, data in rich.items():
            skeleton = animated_skeleton(data)     # an animation without its model is rejected by the game
            if skeleton is None or skeleton in rich:
                out['Art/W3D/%s.w3d' % name] = data
    return out
