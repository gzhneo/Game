# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Conifer from a CC0 scan (Poly Haven) for the tree buffer of the engine.
#
# Zero Hour draws trees through W3DTreeBuffer (W3DTreeDraw): a single mesh per tree kind, all trees in one
# vertex buffer (at most 30,000 vertices for all visible trees), texture from the INI (TextureName, TGA under
# Art\Terrain) as a tile block in the tree atlas (64 tiles, UV clamped to 0..1), alpha test, two-sided, light per
# vertex from the normals, wind in the vertex shader by height above the foot point, falling over as a matrix. Generals draws
# the same tree as an ordinary W3D model (W3DModelDraw, texture from the model, burnt version _B with the
# bone AFLAME01 for the fire). The replacement keeps to the budget of the tree buffer (60 vertices): folded, obliquely
# hanging branch layers (diamonds, seen from above) around a trunk, plus two crossed vertical cards for the
# outline -- all alpha test cards with images rendered from the scan. The W3D skeleton (names, head,
# shader, material, bones) is written by w3d_geruest.py by its own recipe; no EA file is read.
#
# Usage:
#   blender --background --factory-startup --python baum_ersetzen.py -- sprites <job.json> <object>
#   python baum_ersetzen.py textur <job.json> <object>          (without Blender: atlas, TGA, PNG)
#   python baum_ersetzen.py modell <job.json> <object>          (without Blender: all versions, W3D)
#   python baum_ersetzen.py paket <job.json> <object>           (without Blender: paket*.json per level)
#   blender ... --python baum_ersetzen.py -- ansicht <job.json> <object> [--ea=<ea.w3d>]   (EA only for comparison)
#
# Texture layout (UV, v upwards; 256 x 256 = 4 x 4 tiles, ID without ZHTS -- the atlas stays unchanged for the
# other trees):  side image u 0..0.42 | layer image top u 0.43..0.85 v 0.58..1 | layer image bottom
# u 0.43..0.85 v 0.08..0.5 | bark u 0.86..1 (like EA: the pine stump PTStumpPine uses the same TGA with
# u 0.855..0.996 and thus keeps getting bark).
import json
import math
import os
import sys

try:
    import bpy  # noqa: F401
    IN_BLENDER = True
except ImportError:
    IN_BLENDER = False

if IN_BLENDER:
    ARGV = sys.argv[sys.argv.index('--') + 1:]
else:
    ARGV = sys.argv[1:]
SCHRITT, AUFTRAG_DATEI, NAME = ARGV[0], ARGV[1], ARGV[2]
OPT = {}
for a in ARGV[3:]:
    k, _, v = a.partition('=')
    OPT[k.lstrip('-')] = v
AUFTRAG = json.load(open(AUFTRAG_DATEI, encoding='utf-8'))
CFG = dict(AUFTRAG.get('vorgaben', {}))
CFG.update(AUFTRAG['objekte'][NAME])
CFG.update(OPT)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
import pfade  # noqa: E402
ARBEIT_WURZEL = pfade.unter_werkzeuge(CFG.get('arbeit', 'cc0/arbeit'))
ARBEIT = os.path.join(ARBEIT_WURZEL, NAME)
MODELLE = pfade.unter_werkzeuge(CFG.get('modelle', 'cc0/modelle'))
N = int(CFG.get('atlas_groesse', 256))
# Texture levels: level -> (edge length of the atlas TGA, tile scale s of the ID ZHTS<s>,
# edge length of the DDS for Generals). A tree may occupy at most 10 x 10 tiles in the atlas
# (WorldHeightMap::countTiles): SD 640 (tiles 64), HD 1280 (ZHTS2, tiles 128), UHD 2560 (ZHTS4).
STUFEN = {k: tuple(v) for k, v in (CFG.get('stufen') or {'sd': [N, 0, N]}).items()}
# areas in the atlas (u0, v0, u1, v1), v upwards
BEREICH = {
    'seite': (0.0, 0.0, 0.42, 1.0),
    'schicht_oben': (0.43, 0.58, 0.85, 1.0),
    'schicht_unten': (0.43, 0.08, 0.85, 0.50),
    'rinde': (0.86, 0.0, 1.0, 1.0),
}
SCHICHTEN = {'schicht_oben': (0.58, 0.80), 'schicht_unten': (0.28, 0.50)}   # slices of the scan (share of the height)


def log(*a):
    print('BAUM', NAME, *a, flush=True)


def kegel(t):
    """Squash of the crown over the height t (0..1): from 'kegel_ab' it tapers linearly to the tip. The scan fir has
    a cylindrical crown; from above it would read like a leaf tree. The EA pine is a cone -- so the
    tree stays recognisable as a conifer from the game view. Acts the same on layers and side image."""
    ab = float(CFG.get('kegel_ab', 0.4))
    spitze = float(CFG.get('kegel_spitze', 0.06))
    if t <= ab:
        return 1.0
    return max(spitze, 1 - (1 - spitze) * (t - ab) / (1 - ab))


# ------------------------------------------------------------------------------------------------
# Step 1 (Blender): render images from the scan, measure the outline
# ------------------------------------------------------------------------------------------------
def sprites():
    import bpy
    import numpy as np
    from mathutils import Vector
    bpy.ops.wm.open_mainfile(filepath=os.path.join(MODELLE, CFG['quelle']))
    baum = bpy.data.objects[CFG['quelle_objekt']]
    for o in bpy.data.objects:
        o.hide_render = o is not baum
    for c in bpy.data.collections:
        c.hide_render = False
    os.makedirs(ARBEIT, exist_ok=True)
    # outline: radius over the height (vertices of the twig faces), centre = trunk foot
    me = baum.data
    co = np.empty(len(me.vertices) * 3); me.vertices.foreach_get('co', co); co = co.reshape(-1, 3)
    M = np.array(baum.matrix_world); co = co @ M[:3, :3].T + M[:3, 3]
    z0, z1 = co[:, 2].min(), co[:, 2].max()
    hoehe = z1 - z0
    unten = co[co[:, 2] < z0 + 0.05 * hoehe]
    mitte = np.array([np.median(unten[:, 0]), np.median(unten[:, 1])])
    r = np.hypot(co[:, 0] - mitte[0], co[:, 1] - mitte[1])
    profil = []
    for i in range(20):
        a, b = z0 + hoehe * i / 20, z0 + hoehe * (i + 1) / 20
        m = (co[:, 2] >= a) & (co[:, 2] < b)
        profil.append(float(np.percentile(r[m], 97)) if m.sum() > 20 else 0.0)
    r_max = max(profil)
    log('SCAN height %.2f centre %.2f %.2f r_max %.2f profile %s' % (hoehe, mitte[0], mitte[1], r_max,
                                                                  [round(p / r_max, 2) for p in profil]))
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = int(CFG.get('proben', 48))
    sc.cycles.use_denoising = False
    sc.render.film_transparent = True
    sc.view_settings.view_transform = 'Standard'
    sc.view_settings.look = 'None'
    sc.render.image_settings.file_format = 'PNG'
    sc.render.image_settings.color_mode = 'RGBA'
    # light: uniform sky (occlusion between the twigs) and sun vertically from above -- rotation-invariant, every
    # tree on the map is rotated differently; the engine adds the direction of the map light per vertex
    welt = bpy.data.worlds.new('himmel'); welt.use_nodes = True
    welt.node_tree.nodes['Background'].inputs['Color'].default_value = (0.85, 0.9, 1.0, 1)
    welt.node_tree.nodes['Background'].inputs['Strength'].default_value = float(CFG.get('himmel', 0.9))
    sc.world = welt
    for o in list(bpy.data.objects):
        if o.type == 'LIGHT':
            bpy.data.objects.remove(o, do_unlink=True)
    sonne = bpy.data.objects.new('sonne', bpy.data.lights.new('sonne', 'SUN'))
    sonne.data.energy = float(CFG.get('sonne', 2.5))
    sonne.data.angle = math.radians(20)
    sc.collection.objects.link(sonne)
    info = {'hoehe': hoehe, 'z0': z0, 'mitte': mitte.tolist(), 'r_max': r_max, 'profil': [p / r_max for p in profil],
            'bilder': {}}

    def kamera(name, ort, ziel, breite, hoch, clip=None):
        cam = bpy.data.objects.new(name, bpy.data.cameras.new(name))
        sc.collection.objects.link(cam)
        cam.data.type = 'ORTHO'
        cam.data.ortho_scale = max(breite, hoch)
        cam.location = ort
        cam.rotation_euler = (Vector(ziel) - Vector(ort)).to_track_quat('-Z', 'Y').to_euler()
        if clip:
            cam.data.clip_start, cam.data.clip_end = clip
        else:
            cam.data.clip_start, cam.data.clip_end = 0.01, 1000
        sc.camera = cam
        aufl = int(CFG.get('render', 1024))
        sc.render.resolution_x = max(8, int(round(aufl * breite / max(breite, hoch))))
        sc.render.resolution_y = max(8, int(round(aufl * hoch / max(breite, hoch))))
        sc.render.filepath = os.path.join(ARBEIT, 'sprite_%s.png' % name)
        bpy.ops.render.render(write_still=True)
        info['bilder'][name] = {'breite': breite, 'hoehe': hoch, 'datei': sc.render.filepath}
        log('BILD', name, sc.render.resolution_x, 'x', sc.render.resolution_y)

    # side image: frame exactly trunk foot to tip, width 2 r_max
    breite = 2 * r_max * 1.04
    zm = z0 + hoehe / 2
    kamera('seite', (mitte[0], mitte[1] - 100, zm), (mitte[0], mitte[1], zm), breite, hoehe)
    # layer images: from above, only a slice of the tree (clip planes of the camera)
    for name, (a, b) in SCHICHTEN.items():
        za, zb = z0 + a * hoehe, z0 + b * hoehe
        rr = max(p for i, p in enumerate(profil) if a <= (i + 0.5) / 20 <= b) * 1.04
        ob = z1 + 5
        kamera(name, (mitte[0], mitte[1], ob), (mitte[0], mitte[1], z0), 2 * rr, 2 * rr, clip=(ob - zb, ob - za))
        info['bilder'][name]['r'] = rr
    json.dump(info, open(os.path.join(ARBEIT, 'sprites.json'), 'w'), indent=1)


# ------------------------------------------------------------------------------------------------
# Step 2 (Python with PIL): assemble the atlas, match colour to fixed target values
# ------------------------------------------------------------------------------------------------
def textur():
    global N
    for stufe, (groesse, _s, _d) in STUFEN.items():
        N = groesse
        textur_stufe('' if stufe == 'sd' else '_' + stufe)


def textur_stufe(endung):
    import numpy as np
    from PIL import Image
    info = json.load(open(os.path.join(ARBEIT, 'sprites.json')))
    atlas = np.zeros((N, N, 4), np.float32)

    def bereich_px(b):
        u0, v0, u1, v1 = BEREICH[b]
        return int(round(u0 * N)), int(round((1 - v1) * N)), int(round(u1 * N)), int(round((1 - v0) * N))

    def einsetzen(b, bild):
        x0, y0, x1, y1 = bereich_px(b)
        # shrink premultiplied (no dark fringes at transparent edges)
        a = np.asarray(bild.convert('RGBA'), np.float32) / 255
        vm = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], 2)
        klein = np.stack([np.asarray(Image.fromarray(vm[..., c]).resize((x1 - x0, y1 - y0), Image.LANCZOS))
                          for c in range(4)], 2)
        klein = np.clip(klein, 0, 1)
        atlas[y0:y1, x0:x1] = klein

    for b in ('seite', 'schicht_oben', 'schicht_unten'):
        einsetzen(b, Image.open(info['bilder'][b]['datei']))
    # squash the side image row by row towards the centre (cone), the twigs stay twigs
    x0, y0, x1, y1 = bereich_px('seite')
    teil = atlas[y0:y1, x0:x1].copy()
    h, w = teil.shape[:2]
    xs = np.arange(w) + 0.5 - w / 2
    for y in range(h):
        f = kegel(1 - (y + 0.5) / h)
        quelle = xs / f + w / 2 - 0.5
        for c in range(4):
            teil[y, :, c] = np.interp(quelle, np.arange(w), teil[y, :, c], left=0, right=0)
    atlas[y0:y1, x0:x1] = teil
    # bark: bark texture of the scan, tiled vertically
    rinde = Image.open(os.path.join(MODELLE, CFG['rinde'])).convert('RGB')
    x0, y0, x1, y1 = bereich_px('rinde')
    w, h = x1 - x0, y1 - y0
    rinde = rinde.resize((w * 3, int(w * 3 * rinde.size[1] / rinde.size[0])), Image.LANCZOS)
    streifen = rinde.crop((0, 0, w * 3, rinde.size[1])).resize((w, max(1, rinde.size[1] // 3)), Image.LANCZOS)
    s = np.asarray(streifen, np.float32) / 255
    reihen = np.concatenate([s] * (h // s.shape[0] + 1), 0)[:h]
    atlas[y0:y1, x0:x1, :3] = reihen
    atlas[y0:y1, x0:x1, 3] = 1
    # colour: premultiplied -> straight; foliage and bark per channel to fixed target values (mean/spread, sRGB 0..1) from
    # the job ("farbziel") -- the tool reads no EA file
    alpha = atlas[..., 3]
    rgb = np.where(alpha[..., None] > 1e-4, atlas[..., :3] / np.maximum(alpha[..., None], 1e-4), 0)
    farbziel = CFG['farbziel']
    laub = np.zeros((N, N), bool)
    for b in ('seite', 'schicht_oben', 'schicht_unten'):
        x0, y0, x1, y1 = bereich_px(b)
        laub[y0:y1, x0:x1] = True
    rin = np.zeros((N, N), bool)
    x0, y0, x1, y1 = bereich_px('rinde'); rin[y0:y1, x0:x1] = True
    for maske, ziel, name, kontrast in ((laub & (alpha > 0.5), farbziel['laub'], 'Laub', float(CFG.get('kontrast', 1.0))),
                                        (rin, farbziel['rinde'], 'Rinde', 1.0)):
        m, s_ = rgb[maske].mean(0), rgb[maske].std(0)
        mz, sz = np.array(ziel['mittel']), np.array(ziel['streuung']) * kontrast
        anteil = float(CFG.get('farbe_angleichen', 1.0))
        bereich = (laub if name == 'Laub' else rin)
        neu = (rgb - m) * np.where(s_ > 1e-4, sz / np.maximum(s_, 1e-4), 1) + mz
        rgb = np.where(bereich[..., None], anteil * neu + (1 - anteil) * rgb, rgb)
        log('FARBE %s Scan %s / %s -> Ziel %s / %s' % (name, np.round(m, 3), np.round(s_, 3), np.round(mz, 3),
                                                     np.round(sz, 3)))
    rgb = np.clip(rgb, 0, 1)
    # continue colour into transparent pixels (mip levels, bilinear filtering in the atlas)
    sicht = alpha > 0.5
    for _ in range(12):
        summe = np.zeros_like(rgb); anz = np.zeros(sicht.shape, np.float32)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            summe += np.roll(np.roll(rgb * sicht[..., None], dy, 0), dx, 1)
            anz += np.roll(np.roll(sicht.astype(np.float32), dy, 0), dx, 1)
        neu = (anz > 0) & ~sicht
        rgb[neu] = summe[neu] / anz[neu][:, None]
        sicht = sicht | neu
    # alpha hard (alpha test): threshold such that the coverage is kept
    a8 = np.where(alpha >= float(CFG.get('alpha_schwelle', 0.45)), 255, 0).astype(np.uint8)
    rgba = np.concatenate([np.clip(rgb * 255 + 0.5, 0, 255).astype(np.uint8), a8[..., None]], 2)
    os.makedirs(os.path.join(ARBEIT, 'textur'), exist_ok=True)
    Image.fromarray(rgba, 'RGBA').save(os.path.join(ARBEIT, 'textur', CFG['textur'] + endung + '.png'))
    vorschau = Image.new('RGBA', (N, N), (255, 0, 255, 255))
    vorschau.alpha_composite(Image.fromarray(rgba, 'RGBA'))
    vorschau.convert('RGB').save(os.path.join(ARBEIT, 'textur', 'vorschau%s.png' % endung))
    # burnt versions (Generals: PTPine01_B): charred -- dark, desaturated, embers at the tips gone
    for f in CFG.get('fassungen', {}).values():
        if 'textur' in f:
            l = (rgba[..., :3].astype(np.float32) @ np.array([0.3, 0.59, 0.11]))[..., None]
            d = (l + (rgba[..., :3] - l) * float(f.get('saettigung', 0.15))) * float(f.get('dunkel', 0.35))
            Image.fromarray(np.concatenate([np.clip(d, 0, 255).astype(np.uint8), a8[..., None]], 2), 'RGBA').save(
                os.path.join(ARBEIT, 'textur', f['textur'] + endung + '.png'))
    log('TEXTUR', CFG['textur'] + endung, N, 'x', N, 'foliage coverage %.2f' % (a8[laub] > 0).mean())


# ------------------------------------------------------------------------------------------------
# Step 3 (Python): build the mesh and write it with the own skeleton (w3d_geruest.py)
# ------------------------------------------------------------------------------------------------
def netz_bauen(hoehe, r_baum, mitte, info):
    """Tree with foot at `mitte` (terrain z 0), height `hoehe`, crown radius `r_baum`: diamond layers, two crossed
    cards, trunk. Returns (vertices, faces, uv, kind per vertex, centre); UV with v upwards."""
    profil = info['profil']

    def r_bei(t):
        i = min(19, max(0, int(t * 20)))
        return profil[i] * r_baum

    ecken, flaechen, uvs, art = [], [], [], []

    def uv_in(b, u, v):
        u0, v0, u1, v1 = BEREICH[b]
        return (u0 + (u1 - u0) * u, v0 + (v1 - v0) * v)

    def quad(p, uv, a):
        i = len(ecken)
        ecken.extend(p); uvs.extend(uv); art.extend([a] * 4)
        flaechen.append((i, i + 1, i + 2))
        flaechen.append((i, i + 2, i + 3))

    # crossed cards (outline): frame of the side image = 2 r_max x height
    halb = r_baum * 1.04
    for k in range(int(CFG.get('karten', 2))):
        w = math.pi * k / int(CFG.get('karten', 2)) + math.radians(float(CFG.get('karten_winkel', 20)))
        dx, dy = math.cos(w) * halb, math.sin(w) * halb
        p = [(mitte[0] - dx, mitte[1] - dy, 0.0), (mitte[0] + dx, mitte[1] + dy, 0.0),
             (mitte[0] + dx, mitte[1] + dy, hoehe), (mitte[0] - dx, mitte[1] - dy, hoehe)]
        quad(p, [uv_in('seite', 0, 0), uv_in('seite', 1, 0), uv_in('seite', 1, 1), uv_in('seite', 0, 1)], 'karte')
    # layers: folded diamonds (ridge on top, sides hang outwards), each layer rotated a further 45 degrees
    n = int(CFG.get('schichten', 10))
    t0, t1 = float(CFG.get('schicht_von', 0.16)), float(CFG.get('schicht_bis', 0.93))
    for i in range(n):
        t = t0 + (t1 - t0) * i / (n - 1)
        b = 'schicht_unten' if t < 0.5 else 'schicht_oben'
        # the layer image reaches to r of the disc; diamond so large that its inscribed square carries the frame
        r = max(r_bei(t) * kegel(t), 0.08 * r_baum) * 1.04 * float(CFG.get('schicht_faktor', 1.0))
        e = r * math.sqrt(2)                       # half diagonal of the diamond
        haengen = e * float(CFG.get('haengen', 0.30))
        w = math.radians(45 * i + 10 * (i % 3))
        z = t * hoehe
        c, s = math.cos(w), math.sin(w)

        def pt(x, y, dz):
            return (mitte[0] + c * x - s * y, mitte[1] + s * x + c * y, z + dz)
        # vertices: right (outside, low), front (ridge), left (outside, low), back (ridge); UV: corners of the image frame
        p = [pt(e, 0, -haengen), pt(0, e, 0), pt(-e, 0, -haengen), pt(0, -e, 0)]
        uv = [uv_in(b, 1, 0), uv_in(b, 1, 1), uv_in(b, 0, 1), uv_in(b, 0, 0)]
        i0 = len(ecken)
        ecken.extend(p); uvs.extend(uv); art.extend(['schicht'] * 4)
        # fold along the ridge (front-back): triangles (right, front, back) and (left, back, front)
        flaechen.append((i0, i0 + 1, i0 + 3))
        flaechen.append((i0 + 2, i0 + 3, i0 + 1))
    # trunk: four-sided pyramid, bark
    sb = float(CFG.get('stamm', 0.8))
    spitze = (mitte[0], mitte[1], hoehe * 0.97)
    boden = [(mitte[0] + sb * math.cos(math.radians(45 + 90 * k)), mitte[1] + sb * math.sin(math.radians(45 + 90 * k)),
              -0.05) for k in range(4)]
    for k in range(4):
        i = len(ecken)
        ecken.extend([boden[k], boden[(k + 1) % 4], spitze])
        uvs.extend([uv_in('rinde', 0.05, 0), uv_in('rinde', 0.95, 0), uv_in('rinde', 0.5, 1)])
        art.extend(['stamm'] * 3)
        flaechen.append((i, i + 1, i + 2))
    return ecken, flaechen, uvs, art, mitte


def baum_normalen(ecken, mitte):
    """Foliage upwards and somewhat outwards (soft, rotation-invariant lighting like a cone), trunk horizontally
    outwards. The engine lights trees only per vertex."""
    aussen = float(CFG.get('normale_aussen', 0.45))
    out = []
    for p in ecken:
        dx, dy = p[0] - mitte[0], p[1] - mitte[1]
        l = math.hypot(dx, dy) or 1.0
        n = (dx / l, dy / l, 0.3) if l < 1.2 else (dx / l * aussen, dy / l * aussen, 1.0)
        b = math.sqrt(sum(c * c for c in n))
        out.append(tuple(c / b for c in n))
    return out


def modell():
    """All versions without Blender: mesh from netz_bauen (foot at the origin, dimensions from the job: "hoehe",
    "kronen_halbmesser"), skeleton from w3d_geruest.baum (names of the INIs, bones from the geometry)."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import w3d_geruest
    info = json.load(open(os.path.join(ARBEIT, 'sprites.json')))
    paket = []
    fassungen = [(CFG['modell'], CFG['textur'])] + [(f['modell'], f.get('textur', CFG['textur']))
                                                    for f in CFG.get('fassungen', {}).values()]
    for modellname, textur_name in fassungen:
        ecken, flaechen, uvs, _art, mitte = netz_bauen(float(CFG['hoehe']), float(CFG['kronen_halbmesser']), (0.0, 0.0),
                                                       info)
        # UV unchanged (v upwards) as before in the export of the Blender add-on
        g = {'ecken': ecken, 'normalen': baum_normalen(ecken, mitte), 'dreiecke': flaechen, 'uv': uvs}
        ziel = os.path.join(ARBEIT, 'export', modellname.upper() + '.w3d')
        os.makedirs(os.path.dirname(ziel), exist_ok=True)
        open(ziel, 'wb').write(w3d_geruest.baum(modellname, g, textur_name + '.tga'))
        log('EXPORT %s %d vertices %d triangles texture %s' % (ziel, len(ecken), len(flaechen), textur_name))
        paket.append(['Art\\W3D\\%s.W3D' % modellname, ziel])
    # textures: Generals reads the texture from the model (DDS), Zero Hour the atlas tile block from Art\Terrain (TGA)
    json.dump(paket, open(os.path.join(ARBEIT, 'paket_modelle.json'), 'w'), indent=1)


def paket_schreiben():
    """Entries for the test archive per level (natur_bauen.py packen --stufe=..): models, DDS per texture (Generals reads
    the texture from the model, edge length a power of two), TGA with ID ZHTS<s> for the Zero Hour atlas."""
    import numpy as np
    from PIL import Image
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    from build_texture_tiers import build_mips, encode_dds, encode_tga
    texturen = {CFG['textur']} | {f.get('textur', CFG['textur']) for f in CFG.get('fassungen', {}).values()}
    for stufe, (groesse, kachel, dds_groesse) in STUFEN.items():
        endung = '' if stufe == 'sd' else '_' + stufe
        paket = json.load(open(os.path.join(ARBEIT, 'paket_modelle.json')))
        for t in sorted(texturen):
            bild = Image.open(os.path.join(ARBEIT, 'textur', t + endung + '.png')).convert('RGBA')
            if bild.size[0] != dds_groesse:
                rgb = bild.convert('RGB').resize((dds_groesse, dds_groesse), Image.LANCZOS)
                a = bild.getchannel('A').resize((dds_groesse, dds_groesse), Image.BILINEAR).point(lambda v: 255 if v >= 128 else 0)
                bild = Image.merge('RGBA', (*rgb.split(), a))
            dds = os.path.join(ARBEIT, 'textur', t.lower() + endung + '.dds')
            open(dds, 'wb').write(encode_dds(build_mips(np.asarray(bild).copy(), 'DXT5', 'binary'), 'DXT5'))
            paket.append([r'Art\Textures\%s.dds' % t.lower(), dds])
        for tga_name, t in CFG.get('atlas_tga', {}).items():
            rgba = np.asarray(Image.open(os.path.join(ARBEIT, 'textur', t + endung + '.png')).convert('RGBA')).copy()
            tga = os.path.join(ARBEIT, 'textur', os.path.splitext(tga_name)[0] + endung + '.tga')
            open(tga, 'wb').write(encode_tga(rgba, 'binary', int(kachel)))
            paket.append([r'Art\Terrain\%s' % tga_name, tga])
        json.dump(paket, open(os.path.join(ARBEIT, 'paket%s.json' % endung), 'w'), indent=1)
        log('PAKET', stufe, [p[0] for p in paket])


def ansicht():
    """New (and with --ea=<file> for comparison the EA model) each on its own (same camera), Cycles with alpha test,
    view as in the game (52 degrees) and from the side -> ansicht/<ea|neu>_<rts|seite>.png. Produces images only."""
    import addon_utils
    import bpy
    from mathutils import Vector
    addon_utils.enable('io_mesh_w3d', default_set=True, persistent=False)
    os.makedirs(os.path.join(ARBEIT, 'ansicht'), exist_ok=True)
    laeufe = [('neu', os.path.join(ARBEIT, 'export', CFG['modell'].upper() + '.w3d'), CFG['textur'])]
    if CFG.get('ea'):
        laeufe.insert(0, ('ea', CFG['ea'], None))
    for fassung, datei, bildname in laeufe:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        addon_utils.enable('io_mesh_w3d', default_set=True, persistent=False)
        bpy.ops.import_mesh.westwood_w3d(filepath=datei)
        bild = bpy.data.images.load(os.path.join(ARBEIT, 'textur', bildname + '.png')) if bildname else None
        for o in bpy.data.objects:
            if o.type == 'MESH':
                for m in o.data.materials:
                    for nd in m.node_tree.nodes:
                        if nd.type == 'TEX_IMAGE' and bild:
                            nd.image = bild
        bpy.ops.mesh.primitive_plane_add(size=400, location=(0, 0, 0))
        boden = bpy.context.active_object
        bm = bpy.data.materials.new('boden'); bm.use_nodes = True
        bm.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.18, 0.2, 0.08, 1)
        boden.data.materials.append(bm)
        sc = bpy.context.scene
        sc.render.engine = 'CYCLES'
        sc.cycles.samples = 32
        sc.render.resolution_x, sc.render.resolution_y = 700, 800
        welt = bpy.data.worlds.new('w'); welt.use_nodes = True
        welt.node_tree.nodes['Background'].inputs['Color'].default_value = (0.55, 0.6, 0.7, 1)
        sc.world = welt
        sonne = bpy.data.objects.new('s', bpy.data.lights.new('s', 'SUN'))
        sonne.data.energy = 3
        sonne.rotation_euler = (math.radians(40), 0, math.radians(30))
        sc.collection.objects.link(sonne)
        for name, el, abst in (('rts', 52, 150), ('seite', 5, 150)):
            cam = bpy.data.objects.new(name, bpy.data.cameras.new(name))
            sc.collection.objects.link(cam)
            cam.data.type = 'ORTHO'
            cam.data.ortho_scale = 60
            ziel = Vector((0, 0, 22))
            cam.location = ziel + Vector((0, -abst * math.cos(math.radians(el)), abst * math.sin(math.radians(el))))
            cam.rotation_euler = (ziel - cam.location).to_track_quat('-Z', 'Y').to_euler()
            sc.camera = cam
            sc.render.filepath = os.path.join(ARBEIT, 'ansicht', '%s_%s.png' % (fassung, name))
            bpy.ops.render.render(write_still=True)
            log('BILD', sc.render.filepath)


if __name__ == '__main__':
    {'sprites': sprites, 'textur': textur, 'modell': modell, 'paket': paket_schreiben, 'ansicht': ansicht}[SCHRITT]()
