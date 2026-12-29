# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Interface pictures of the test data set and their MappedImage definitions.

Four textures: testui.tga (buttons, panels, gadget parts, marks, logo; gen_ui_paint), testhud.tga (control bars and side
badges), testcameo.tga (cameos of the objects, command and side symbols, 128 x 96 cells) and testload.tga (the picture
behind the loading, title and score screens; gen_scene). basic() paints all of them with the standard library;
full(built) lays the Blender pictures over cameos and loading screen (folder of gen_polyhaven.built_dir, needs Pillow).
"""
import gen_logic
import gen_portrait
import gen_scene
import gen_ui_paint
from gen_util import tga_bytes

SIZE = 1024
UI = 'testui.tga'
HUD, HUD_H = 'testhud.tga', 512
CAMEO = 'testcameo.tga'
LOAD = 'testload.tga'
CELL_W, CELL_H = 128, 96
LOAD_W, LOAD_H = 800, 600
LOAD_NAMES = ('TestLoadScreen', 'TitleScreen', 'MutiPlayer_ScoreScreen')     # the last two are asked for by the engine

ICONS = ('Stop', 'AttackMove', 'Sell', 'Rally', 'Cancel', 'Exit', 'Beacon', 'Generic')


def _side_colour(side):
    return {s: c for s, t, d, c in gen_logic.SIDES}.get(side, (150, 164, 170))


def _pictures():
    """The painted pictures, split into the textures UI and HUD: file -> (pictures, places, height)."""
    sides = [(side, colour) for side, tmpl, disp, colour in gen_logic.SIDES] + [('Observer', _side_colour(None))]
    every = gen_ui_paint.pictures(sides, [colour for name, colour in gen_logic.MP_COLORS])
    out = {}
    for tex, height in ((UI, SIZE), (HUD, HUD_H)):
        part = {n: p for n, p in every.items() if n.startswith(('BarBack_', 'Emblem_')) == (tex == HUD)}
        places, used = gen_ui_paint.pack(part, SIZE)
        assert used <= height, '%s is full' % tex
        out[tex] = (part, places, height)
    return out


def cameo_names():
    """Cameo cells in order: built objects per side, neutral objects, command symbols, side symbols."""
    names = []
    for side, tmpl, disp, colour in gen_logic.SIDES:
        for part in gen_logic.MODEL_PARTS:
            if part != 'SupplyPile':
                names.append(('Cameo_' + gen_logic.model_name(side, part), side, part))
    names.append(('Cameo_TestSupplyPile', None, 'SupplyPile'))
    names += [('Icon_' + i, None, i) for i in ICONS]
    names += [('Icon_Side_' + side, side, 'Side') for side, tmpl, disp, colour in gen_logic.SIDES]
    return names


def cameo_rects():
    cols = SIZE // CELL_W
    return {name: ((i % cols) * CELL_W, (i // cols) * CELL_H, CELL_W, CELL_H)
            for i, (name, side, part) in enumerate(cameo_names())}


def mapped_images():
    """Data/INI/MappedImages/TextureSize_512/TestUI.ini"""
    out = ['; Interface pictures of the test data set (gen_ui_art)\n']
    sheets = [(tex, SIZE, height, places) for tex, (_, places, height) in _pictures().items()]
    sheets += [(CAMEO, SIZE, SIZE, cameo_rects()), (LOAD, SIZE, SIZE, {name: (0, 0, LOAD_W, LOAD_H) for name in LOAD_NAMES})]
    for tex, width, height, rects in sheets:
        for name, (x, y, w, h) in sorted(rects.items()):
            out.append('MappedImage %s\n  Texture = %s\n  TextureWidth = %d\n  TextureHeight = %d\n'
                       '  Coords = Left:%d Top:%d Right:%d Bottom:%d\nEnd\n' % (name, tex, width, height, x, y, x + w, y + h))
    return '\n'.join(out)


def _bgra(pic):
    """TGA byte order of an RGBA picture."""
    px = bytearray(pic.px)
    px[0::4], px[2::4] = pic.px[2::4], pic.px[0::4]
    return bytes(px)


def _rgba(w, h, bgra):
    pic = gen_ui_paint.Pic(w, h)
    pic.px[:] = bgra
    pic.px[0::4], pic.px[2::4] = bgra[2::4], bgra[0::4]
    return pic


def _cameo(side, part):
    """Picture of an object: the model before a gradient in the colour of its side; objects made of boxes get a symbol."""
    pic = gen_ui_paint.Pic(CELL_W, CELL_H)
    base = _side_colour(side) if side else (110, 122, 128)
    model = gen_portrait.model_of(side[4] if side else None, part) if gen_logic.rich(part) else None
    if model:
        back = tuple((v + 90) // 3 for v in base)
        pic.paste(_rgba(CELL_W, CELL_H, gen_portrait.render(model, CELL_W, CELL_H, base, back)), 0, 0)
    else:
        gen_ui_paint.symbol(pic, 'Generic')
    pic.shape(gen_ui_paint.cutbox(1, 1, CELL_W - 1, CELL_H - 1), gen_ui_paint.mix(base, gen_ui_paint.LIGHT, 0.2), 1.0, line=2.0)
    return pic


def sheets(photo=lambda name, side, part: None, scene=None):
    """file name -> picture. photo(name, side, part): a finished cameo or None; scene: a finished loading picture."""
    out = {tex: gen_ui_paint.paint_all(part, places, SIZE, height)[0] for tex, (part, places, height) in _pictures().items()}
    cam = gen_ui_paint.Pic(SIZE, SIZE)
    places = cameo_rects()
    for name, side, part in cameo_names():
        pic = photo(name, side, part)
        if pic is None and name.startswith('Icon_'):
            pic = gen_ui_paint.Pic(CELL_W, CELL_H)
            gen_ui_paint.symbol(pic, part, _side_colour(side))
            if part == 'Side':
                gen_ui_paint.mark(pic, side[4], CELL_W / 2, CELL_H / 2 - 5, 40)
        cam.paste(pic or _cameo(side, part), *places[name][:2])
    out[CAMEO] = cam
    load = gen_ui_paint.Pic(SIZE, SIZE)
    red, blue = [colour for side, tmpl, disp, colour in gen_logic.SIDES][:2]
    load.paste(scene or _rgba(LOAD_W, LOAD_H, gen_scene.render(LOAD_W, LOAD_H, red, blue)), 0, 0)
    out[LOAD] = load
    return out


def _files(pictures):
    return {'Art/Textures/' + tex: tga_bytes(pic.w, pic.h, _bgra(pic), 32) for tex, pic in pictures.items()}


def basic():
    """rel path -> bytes of the textures, standard library only."""
    return _files(sheets())


def full(built=None, supply_cameo=None):
    """rel path -> bytes with the pictures of the Blender build: cameos <part>_<side>_cameo.png and scene.png in the folder built."""
    import os
    from PIL import Image

    def read(path, w, h):
        with Image.open(path) as image:
            return _rgba(w, h, image.convert('RGBA').resize((w, h), Image.LANCZOS).tobytes('raw', 'BGRA'))

    def photo(name, side, part):
        path = supply_cameo if part == 'SupplyPile' else os.path.join(built, '%s_%s_cameo.png' % (part, side)) if built else None
        if name.startswith('Icon_') or not path or not os.path.exists(path):
            return None
        pic = gen_ui_paint.Pic(CELL_W, CELL_H)
        base = _side_colour(side)
        pic.fade(gen_ui_paint.shade(base, 0.6), gen_ui_paint.shade(base, 0.25))
        pic.over(read(path, CELL_W, CELL_H), 0, 0)
        pic.shape(gen_ui_paint.cutbox(1, 1, CELL_W - 1, CELL_H - 1), gen_ui_paint.mix(base, gen_ui_paint.LIGHT, 0.2), 1.0, line=2.0)
        return pic
    scene = os.path.join(built, 'scene.png') if built else None
    return _files(sheets(photo, read(scene, LOAD_W, LOAD_H) if scene and os.path.exists(scene) else None))
