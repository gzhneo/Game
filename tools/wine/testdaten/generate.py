#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Writes a complete, minimal game data folder without EA files.

    python3 tools/wine/testdaten/generate.py <target folder> [--big <archive name>] [--polyhaven [1k|2k|4k]] [--superwaffe]
                                             [--gegnerarten [--ohne-turmskript]] [--kameraskripte] [--mehrspielerskript]
                                             [--leuchtfeuer] [--wiederaufbau] [--wiederaufbau-loch] [--teamfarbe] [--winter|--rock] [--tracks] [--rund]
                                             [--grossverbraucher] [--schlag] [--flugfeld]
                                             [--generalspunkte] [--schlachtplan] [--simple] [--all] [--sound]

The folder holds what Zero Hour needs to start and to run an AI-against-AI skirmish: INI files,
texts, window layouts, textures, W3D models and maps, all computed by this script (standard library only,
same output on every run). The engine reads loose files before archives, so the folder next to
GZHNeoZH.exe is enough.

The models are detailed (gen_models: buildings with damage, night, snow and rubble variants, vehicles with treads,
wheels, turrets and recoil, animated soldiers, a town with trees) and use most of what the model code of the engine
can do. --simple writes one box model per object instead and leaves out rocketeer, scout car, artillery, transport,
laboratory, bunker and the town maps: smaller, faster, and the least that runs a match.

--all switches on everything that adds objects or effects and goes together: --schlag, --flugfeld (with
--gegnerarten), --generalspunkte, --schlachtplan, --leuchtfeuer, --wiederaufbau-loch, --partikel.

--polyhaven replaces the terrain noise and the flat model colours with CC0 photo textures from Poly Haven
and the rock and supply pile boxes with Poly Haven models; with Blender (BLENDER or PATH) structures,
vehicles and the soldier are built in Blender with Poly Haven textures. Source resolution default 2k;
needs Pillow, downloads and builds once into a cache (see gen_polyhaven.py). Game logic and maps stay
the same.

--superwaffe gives each side a superweapon building (no power, limited by the superweapon option) with two
places in its build list, for tests of the AI with limited superweapons (-superweaponLimit).

--grossverbraucher (with --superwaffe) lets that building use 12 energy, more than the 8 of a power plant, for tests of
the power supply of the AI.

--schlag (includes --superwaffe) gives that building a power that hits a spot (reload 60 s), for tests of the targets and the
timing of superweapons.

--gegnerarten gives each side an armed tower (the script builds up to five), an aircraft, an anti-air
vehicle, a stealthed infantry unit and a stealth-detecting radar; the script teams field aircraft and
stealthed units. For tests of the enemy model of the new AI (fortified, air, stealth). --ohne-turmskript
leaves the towers out of build list and scripts (they stay buildable), for the base defences of the turtle.

--flugfeld (includes --gegnerarten) gives each side an airfield with four parking places, a helicopter and a jet with four
missiles that reloads there, for tests of the air missions of the new AI.

--generalspunkte adds two sciences for general points, an area strike and a repair by the headquarters,
in two orders of purchase, for tests of the combined attack and the choice of sciences of the new AI.

--schlachtplan lets the headquarters choose one of the three battle plans, for tests of the new AI.

--teamfarbe gives the units (not the structures) a team colour texture (zhca_testunit.tga, alpha as mask), for
the team colour blend in the shader.

--rund makes the units coarse ellipsoids with smooth normals and a white highlight, textured with testround.tga and
its normal map testround_nrm.dds (round bumps), for the lighting per pixel of the models and their normal maps
(-effects modellight).

--winter writes ProjectData/INI/BodenDetail.ini (loose, also with --big) with detail materials for the test terrain:
grass, earth, rock as snow ground, sand. A map with snow ground, for the flat snow of the rock layer
(-effects terrainrock,flatsnow), and with snow as its weather, for the lying snow on objects (-effects snowcover); run_game.sh links the rest of ProjectData from the build.
--rock writes the same file with rock as rock, for the rock layer and the rock mantle on the map TestBerge (-effects terrainrock,rockmantle).

--tracks lets the vehicles leave track marks, with --winter for the ruts in snow (-effects snowtracks).

--sound adds tones for the sound manager and the video player: a click for the menu buttons, a looping positional
sound at the headquarters, weapon sounds, music and speech started by a script of the shell map, and a logo video
with a sound track (gen_sound.py; needs the ffmpeg program). Maps and logic of the skirmishes stay the same.

--leuchtfeuer gives each side a beacon (BeaconName), for the beacons between the new AI and a human partner.

--wiederaufbau gives each side an outpost in its build list (built at the start, automatic, three rebuilds)
that falls down by itself after a minute, for the rebuild of the classic AI. --wiederaufbau-loch also makes the
outpost leave a rebuild hole (as GLA buildings do) whose own worker rebuilds it.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gen_assets  # noqa: E402
import gen_logic  # noqa: E402
import gen_map  # noqa: E402
import gen_sound  # noqa: E402
import gen_ui  # noqa: E402
import gen_ui_art  # noqa: E402
import gen_wnd  # noqa: E402

GROUND = None         # detail materials written, see below
SOUND = False

# --winter, --rock: detail materials of the test terrain (WorldHeightMap.cpp, TERRAIN_DETAIL_MATERIALS)
WINTER_GROUND = {'TestGrass': 'gras', 'TestDirt': 'erde', 'TestRock': 'schnee', 'TestSand': 'sand'}
ROCK_GROUND = dict(WINTER_GROUND, TestRock='fels')
from gen_util import big_archive, write_bytes, write_text  # noqa: E402


def build(root, big=None, polyhaven=None):
    """Writes everything below root; returns the list of relative paths.

    With big (an archive name such as "TestDataZH.big") the files go into that archive instead of
    loose files, except what the engine must find as a file (Maps/MapCache.ini is read from the folder)."""
    written = []
    packed = []

    def text(rel, content, crlf=True):
        if big:
            packed.append((rel, content.replace('\r\n', '\n').replace('\n', '\r\n').encode('latin-1', 'replace') if crlf else content.encode('latin-1', 'replace')))
        else:
            write_text(root, rel, content, crlf)
        written.append(rel)

    def binary(rel, content):
        if big:
            packed.append((rel, content))
        else:
            write_bytes(root, rel, content)
        written.append(rel)

    # INI: interface, audio, language, terrain, water; a file of the game logic replaces an empty one
    logic = gen_logic.logic_files()
    for rel, content in sorted(gen_ui.ini_files().items()):
        if rel not in logic:
            text(rel, content)
    # INI: game logic
    for rel, content in sorted(logic.items()):
        text(rel, content)
    text('Data/INI/Default/GameData.ini', gen_logic.game_data())
    text('Data/INI/GameData.ini', '; overrides of Default/GameData.ini: none\n')
    text('Data/INI/CommandButton.ini', gen_logic.command_buttons())
    text('Data/INI/CommandSet.ini', gen_logic.command_sets())
    text('Data/INI/Multiplayer.ini', gen_logic.multiplayer())
    text('Data/INI/MappedImages/TextureSize_512/TestUI.ini', gen_ui_art.mapped_images())
    # texts (the engine reads Data/Generals.str when it exists)
    text('Data/Generals.str', gen_logic.strings())
    if gen_map.MULTIPLAYER_SCRIPTS:
        binary('Data/Scripts/MultiplayerScripts.scb', gen_map.multiplayer_scripts())
    # windows
    for rel, content in sorted(gen_wnd.window_files().items()):
        text('Window/' + rel, content)
    # textures and models
    built = None
    if polyhaven:
        import gen_polyhaven
        built = gen_polyhaven.built_dir(polyhaven)
        art = gen_ui_art.full(built)
        terrain = gen_polyhaven.terrain_textures(polyhaven)
        for rel, content in sorted(gen_polyhaven.model_textures(polyhaven).items()):
            binary(rel, content)
        write_text(root, 'POLYHAVEN_CC0.txt', gen_polyhaven.credits(), False)
    else:
        art = gen_ui_art.basic()
        terrain = gen_assets.terrain_textures()
    for rel, content in sorted(terrain.items()):
        binary(rel, content)
    for rel, content in sorted(gen_assets.other_textures().items()):
        binary(rel, content)
    if gen_assets.ROUND:
        for rel, content in sorted(gen_assets.round_textures().items()):
            binary(rel, content)
    for rel, content in sorted(art.items()):
        binary(rel, content)
    if SOUND:
        for rel, content in sorted(gen_sound.files().items()):
            binary(rel, content)
    else:
        binary(gen_ui.MUSIC_FILE, gen_assets.silent_wav())
    models = gen_assets.models(bool(polyhaven))
    if polyhaven:
        models.update(gen_polyhaven.prop_models(polyhaven))
        if built:
            models.update(gen_polyhaven.built_models(built))
    for rel, content in sorted(models.items()):
        binary(rel, content)
    # maps and the map list
    cache = ['; MapCache of the test data set\n']
    # The wall maps only on request: they would change the map list that the menu tests click in.
    walls = (('TestGap', gen_map.gap_map, 'MAP:TestSzene', 2), ('TestWall', gen_map.wall_map, 'MAP:TestSzene', 2),
             ('TestPass', gen_map.pass_map, 'MAP:TestLang', 2)) if gen_logic.WALLS else ()
    for name, maker, tag, players in (('TestSkirmish', gen_map.skirmish_map, 'MAP:TestSkirmish', 2),
                                      ('TestVersus', gen_map.versus_map, 'MAP:TestVersus', 2),
                                      ('TestWeit', gen_map.wide_map, 'MAP:TestWeit', 8),
                                      ('TestSzene', gen_map.scene_map, 'MAP:TestSzene', 2),
                                      ('TestLang', gen_map.long_map, 'MAP:TestLang', 2),
                                      ('TestBerge', gen_map.mountain_map, 'MAP:TestBerge', 2),
                                      ('TestWasser', gen_map.water_map, 'MAP:TestWasser', 2),
                                      ('TestWasserNacht', gen_map.night_water_map, 'MAP:TestWasserNacht', 2),
                                      ('TestShell', gen_map.shell_map, 'MAP:TestShell', 0)) + ((
                                          ('TestTown', gen_map.town_map, 'MAP:TestTown', 2),
                                          ('TestTownNight', lambda: gen_map.town_map('TestTownNight', 4), 'MAP:TestTownNight', 2),
                                          ('TestTownSnow', lambda: gen_map.town_map('TestTownSnow', 2, True), 'MAP:TestTownSnow', 2)) if gen_logic.RICH else ()) + walls:
        data, info = maker()
        rel = 'Maps/%s/%s.map' % (name, name)
        binary(rel, data)
        if 'preview' in info:
            binary('Maps/%s/%s.tga' % (name, name), info['preview'])
        cache.append(gen_map.map_cache_entry(rel, data, info, tag, players))
    for name in ('TestWasser', 'TestWasserNacht'):
        text('Maps/%s/map.ini' % name, gen_ui.water_map_ini())
    text('Maps/MapCache.ini', '\n'.join(cache))
    if GROUND:
        lines = ['; BodenDetail.ini of the test data set (--winter, --rock): test terrain -> detail material']
        lines += ['%-24s = %s' % (name.lower() + '.tga', GROUND[name]) for name, _, _, _ in gen_ui.TERRAIN]
        write_text(root, 'ProjectData/INI/BodenDetail.ini', '\n'.join(lines) + '\n')
        written.append('ProjectData/INI/BodenDetail.ini')
    if big:
        write_bytes(root, big, big_archive(sorted(packed)))
    return written


def main():
    ap = argparse.ArgumentParser(usage=__doc__.strip().splitlines()[2].strip())
    ap.add_argument('root')
    ap.add_argument('--big')
    ap.add_argument('--polyhaven', nargs='?', const='2k', choices=('1k', '2k', '4k'))
    ap.add_argument('--superwaffe', action='store_true')
    ap.add_argument('--grossverbraucher', action='store_true')
    ap.add_argument('--schlag', action='store_true')
    ap.add_argument('--gegnerarten', action='store_true')
    ap.add_argument('--flugfeld', action='store_true')
    ap.add_argument('--generalspunkte', action='store_true')
    ap.add_argument('--schlachtplan', action='store_true')
    ap.add_argument('--ohne-turmskript', action='store_true')
    ap.add_argument('--leuchtfeuer', action='store_true')
    ap.add_argument('--wiederaufbau', action='store_true')
    ap.add_argument('--wiederaufbau-loch', action='store_true')
    ap.add_argument('--teamfarbe', action='store_true')
    ground = ap.add_mutually_exclusive_group()
    ground.add_argument('--winter', action='store_true')
    ground.add_argument('--rock', action='store_true')
    ap.add_argument('--sound', action='store_true')
    ap.add_argument('--tracks', action='store_true', help='vehicles leave track marks on the ground')
    ap.add_argument('--rund', action='store_true')
    ap.add_argument('--simple', action='store_true', help='box models, the first eight kinds of objects only')
    ap.add_argument('--all', action='store_true', help='all additional objects and effects together')
    ap.add_argument('--partikel', action='store_true',
                    help='particle systems at the structures: streak, heat haze, volume, additive, multiplied, alpha tested, wind')
    ap.add_argument('--suspension', action='store_true',
                    help='vehicles with bones: treads, wheels with suspension, a tank with turret and recoil')
    ap.add_argument('--attached', action='store_true',
                    help='--suspension, and effects at the vehicles: particles at bones, a rotating light, a laser')
    ap.add_argument('--kameraskripte', action='store_true',
                    help='Skirmish map with camera scripts on the civilian side (gen_map.camera_scripts)')
    ap.add_argument('--walls', action='store_true', help='maps TestGap, TestWall and TestPass (a wall between the starts)')
    ap.add_argument('--mehrspielerskript', action='store_true',
                    help='Data/Scripts/MultiplayerScripts.scb with one script (gen_map.multiplayer_scripts)')
    a = ap.parse_args()
    if a.all:
        a.schlag = a.flugfeld = a.generalspunkte = a.schlachtplan = a.leuchtfeuer = a.wiederaufbau_loch = a.partikel = True
    if a.simple:
        gen_logic.disable_rich()
    elif a.polyhaven or a.rund or a.teamfarbe:
        gen_logic.SIMPLE_PARTS = set(gen_logic.UNITS) | (
            {'Headquarters', 'PowerPlant', 'Barracks', 'Factory', 'Superweapon', 'SupplyPile'} if a.polyhaven else set())
    elif a.suspension or a.attached:
        gen_logic.SIMPLE_PARTS = set(gen_logic.BONE_MODELS)     # box models with bones instead of the detailed ones
    gen_map.CAMERA_SCRIPTS = a.kameraskripte
    gen_map.MULTIPLAYER_SCRIPTS = a.mehrspielerskript
    if a.schlag:
        gen_logic.STRIKE = True
    if a.superwaffe or a.schlag:
        gen_logic.enable_superweapon()
    if a.grossverbraucher:
        gen_logic.SUPERWEAPON_ENERGY = -12
    if a.gegnerarten:
        gen_logic.enable_variety()
    if a.generalspunkte:
        gen_logic.SCIENCES = True
    if a.schlachtplan:
        gen_logic.BATTLE_PLANS = True
    if a.flugfeld:
        gen_logic.enable_airfield()
    if a.ohne_turmskript:
        gen_logic.TOWER_SCRIPT = False
    if a.leuchtfeuer:
        gen_logic.BEACONS = True
    if a.partikel:
        gen_logic.PARTICLES = True
    if a.suspension or a.attached:
        gen_logic.SUSPENSION = True
    gen_logic.ATTACHED = a.attached
    if a.teamfarbe:
        gen_assets.TEAM_COLOUR = True
    if a.tracks:
        gen_logic.TRACK_MARKS = True
    if a.rund:
        gen_assets.ROUND = True
    global GROUND
    GROUND = WINTER_GROUND if a.winter else ROCK_GROUND if a.rock else None
    if a.winter:
        gen_map.SNOWY = True
    if a.sound or os.environ.get('GZH_TEST_SOUND'):
        global SOUND
        SOUND = gen_logic.SOUND = gen_map.SOUND = True
    gen_logic.WALLS = a.walls
    if a.wiederaufbau:
        gen_logic.enable_rebuild()
    if a.wiederaufbau_loch:
        gen_logic.enable_rebuild_hole()
    root, big = a.root, a.big
    files = build(root, big, a.polyhaven)
    if big:
        print('%d files in archive %s' % (len(files), os.path.join(root, big)))
    else:
        size = sum(os.path.getsize(os.path.join(root, *f.split('/'))) for f in files)
        print('%d files (%d KB) to %s' % (len(files), size // 1024, root))
    return 0


if __name__ == '__main__':
    sys.exit(main())
