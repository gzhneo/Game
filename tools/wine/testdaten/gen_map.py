# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Maps of the test data set: skirmish maps for two and for eight players and a small shell map.

The chunk format is the one of Code/Tools/Editors/MapEditor/Model (Chunk.cpp, MapIO.cpp); the reader in the
game is Code/GameEngine/GameLogic/Map and W3DDevice/GameClient/Terrain/WorldHeightMap.cpp.
Heights are computed from smooth noise, the start areas are flattened.
"""
import math
import random

import gen_logic
import gen_ui
from gen_util import ChunkFile, Crc, tga_bytes

CELL = 10.0            # world units per height map cell
HEIGHT_UNIT = 0.625    # world units per height value (MAP_HEIGHT_SCALE)
SNOWY = False          # weather of the maps (generate.py --winter)


def heights(width, height, border, starts, seed, flat_radius=22):
    """Height values 0..255: gentle hills, flat around the start positions (world units)."""
    rnd = random.Random(seed)
    phases = [(rnd.random() * 6.28, rnd.random() * 6.28) for _ in range(4)]
    out = bytearray()
    for y in range(height):
        for x in range(width):
            wx, wy = (x - border) * CELL, (y - border) * CELL
            v = 40.0
            for k, (px, py) in enumerate(phases):
                f = 0.012 * (k + 1)
                v += 9.0 / (k + 1) * math.sin(wx * f + px) * math.cos(wy * f * 1.3 + py)
            # flatten near the starts
            for sx, sy in starts:
                d = math.hypot(wx - sx, wy - sy) / (flat_radius * CELL)
                if d < 1.0:
                    t = d * d * (3 - 2 * d)
                    v = 40.0 * (1 - t) + v * t
            out.append(max(0, min(255, int(round(v)))))
    return bytes(out)


def mountain_heights(width, height, border, starts, seed):
    """Height values for the mountain map: a massif across the middle with cliffs, terraces, gullies and an isolated
    rock; flat ground around the start positions. Slopes from walkable to nearly vertical."""
    lattice = {}

    def value(x, y, octave):
        ix, iy = math.floor(x), math.floor(y)
        tx, ty = x - ix, y - iy
        tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)

        def corner(i, j):
            key = (ix + i, iy + j, octave)
            if key not in lattice:
                lattice[key] = random.Random('%d %d %d %d' % (seed, key[0], key[1], octave)).random()
            return lattice[key]
        return ((corner(0, 0) * (1 - tx) + corner(1, 0) * tx) * (1 - ty)
                + (corner(0, 1) * (1 - tx) + corner(1, 1) * tx) * ty)

    def noise(x, y, first, octaves=4):
        return (sum(value(x * 2 ** k + 7.3 * k, y * 2 ** k + 3.1 * k, first + k) * 0.5 ** k for k in range(octaves))
                / sum(0.5 ** k for k in range(octaves)))

    def ramp(a, b, v):
        t = max(0.0, min(1.0, (v - a) / (b - a)))
        return t * t * (3 - 2 * t)

    out = []
    for y in range(height):
        for x in range(width):
            wx, wy = (x - border) * CELL, (y - border) * CELL
            u, v = x / width, y / height
            massif = (noise(u * 5, v * 5, 0) + 0.34 * math.exp(-((v - 0.52 - 0.10 * math.sin(5 * u)) / 0.13) ** 2)
                      + 0.45 * math.exp(-((u - 0.77) ** 2 + (v - 0.24) ** 2) / 0.0035))
            edge = 0.06 * (noise(u * 22, v * 22, 10, 3) - 0.5)
            ridge = 1 - abs(2 * noise(u * 9, v * 9, 20, 3) - 1)
            h = (24 + 10 * noise(u * 12, v * 12, 30) + 52 * ramp(0.61, 0.66, massif + edge)
                 + (16 + 34 * ridge) * ramp(0.70, 0.77, massif + edge) + 40 * ramp(0.78, 1.0, massif) * ridge ** 1.5)
            near = min(math.hypot(wx - sx, wy - sy) for sx, sy in starts)
            t = ramp(200.0, 330.0, near)
            out.append(26 * (1 - t) + 0.85 * h * t)
    # one light smoothing, as the brushes of a map editor leave it
    smooth = bytearray()
    for y in range(height):
        for x in range(width):
            total = weight = 0.0
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    xx, yy = min(width - 1, max(0, x + dx)), min(height - 1, max(0, y + dy))
                    k = (2 - abs(dx)) * (2 - abs(dy))
                    total += k * out[yy * width + xx]
                    weight += k
            smooth.append(max(0, min(255, int(round(total / weight / HEIGHT_UNIT)))))
    return bytes(smooth)


def preview_tga(width, height, border, starts, hm, scenery=(), water=(), size=128):
    """Map preview for the skirmish menu (Maps/<name>/<name>.tga, 128 x 128, MapUtil getMapPreviewImage):
    the playable area from above, grass and the dirt around the starts as in blend_tile_chunk, shaded by
    the slope towards a light from the upper left; streets, houses and trees of the scenery as marks, water where an
    area of water lies above the ground. Row 0 is the north edge (largest y)."""
    playable = width - 2 * border
    rnd = random.Random(5)
    marks = {}
    to_px = lambda x, y: (int(x / CELL * size / playable), int(size - 1 - y / CELL * size / playable))

    def mark(x, y, r, colour):
        cx, cy = to_px(x, y)
        for py in range(cy - r, cy + r + 1):
            for px in range(cx - r, cx + r + 1):
                marks[(px, py)] = colour
    road = None
    for x, y, angle, name, flags in sorted(scenery, key=lambda o: 0 if o[4] else 1 if 'Tree' in o[3] or 'Bush' in o[3] else 2):
        if flags == ROAD_START:
            road = (x, y)
        elif flags == ROAD_END:
            for k in range(101):
                mark(road[0] + (x - road[0]) * k / 100, road[1] + (y - road[1]) * k / 100, 1, (108, 106, 100))
        elif 'Tree' in name or 'Bush' in name:
            mark(x, y, 0, (44, 78, 34))
        elif name in ('TestHouse', 'TestShop', 'TestFlats', 'TestSilo', 'TestWaterTower'):
            mark(x, y, 2 if name == 'TestFlats' else 1, (176, 92, 66) if name == 'TestHouse' else (190, 184, 170))
    px = bytearray()
    for row in range(size):
        y = border + int((size - 1 - row) * playable / size)
        for col in range(size):
            x = border + int(col * playable / size)
            wx, wy = (x - border) * CELL, (y - border) * CELL
            near = any(math.hypot(wx - sx, wy - sy) < 130 for sx, sy in starts)
            base = (128, 104, 74) if near else (92, 124, 58)
            h = hm[y * width + x]
            dx = hm[y * width + min(width - 1, x + 1)] - hm[y * width + max(0, x - 1)]
            dy = hm[min(height - 1, y + 1) * width + x] - hm[max(0, y - 1) * width + x]
            shade = max(0.7, min(1.25, 0.96 + 0.009 * (dy - dx) + (h - 40) * 0.004 + rnd.uniform(-0.06, 0.06)))
            if any(h * HEIGHT_UNIT < points[0][2] and _inside(wx, wy, points) for _, _, points in water):
                base = (54, 98, 132)
            base = marks.get((col, row), base)
            r, g, b = (max(0, min(255, int(c * shade))) for c in base)
            px += bytes((b, g, r))
    return tga_bytes(size, size, bytes(px))


def _inside(x, y, points):
    """Whether a point lies in the polygon (even-odd rule)."""
    result = False
    for (ax, ay, _), (bx, by, _) in zip(points, points[1:] + points[:1]):
        if (ay > y) != (by > y) and x < ax + (y - ay) * (bx - ax) / (by - ay):
            result = not result
    return result


def blend_tile_chunk(cf, width, height, starts, border, rock=None, ground=None):
    """BlendTileData: grass everywhere, a dirt patch around each start, no blends. With rock (the height values) steep
    cells get the rock texture and the cliff flag. ground(x, y) names the texture of gen_ui.TERRAIN elsewhere."""
    classes = []
    first = 0
    for name, side, base, cls in gen_ui.TERRAIN:
        classes.append((first, side * side, side, name))
        first += side * side
    grass, dirt = classes[0], classes[1]
    tiles = []
    cliffs = bytearray(((width + 7) // 8) * height)
    for y in range(height):
        for x in range(width):
            wx, wy = (x - border) * CELL, (y - border) * CELL
            near = any(math.hypot(wx - sx, wy - sy) < 130 for sx, sy in starts)
            f, n, w, _ = dirt if near else next(c for c in classes if c[3] == ground(wx, wy)) if ground else grass
            if rock:
                corners = [rock[min(height - 1, y + j) * width + min(width - 1, x + i)] for i in (0, 1) for j in (0, 1)]
                step = (max(corners) - min(corners)) * HEIGHT_UNIT
                if step > 6.5:
                    f, n, w, _ = classes[2]
                if step > 9.8:      # WorldHeightMap::setCellCliffFlagFromHeights
                    cliffs[y * ((width + 7) // 8) + (x >> 3)] |= 1 << (x & 7)
            base = f + ((x >> 1) % w) + w * ((y >> 1) % w)
            tiles.append((base << 2) + ((y & 1) << 1) + (x & 1))
    cf.begin('BlendTileData', 8)
    cells = width * height
    cf.i32(cells)
    for arr in (tiles, [0] * cells, [0] * cells, [0] * cells):
        for v in arr:
            cf.out += v.to_bytes(2, 'little', signed=True)
    cf.out += cliffs
    cf.i32(first)                                           # numBitmapTiles
    cf.i32(1)                                               # blended tiles: entry 0 only
    cf.i32(1)                                               # cliff infos: entry 0 only
    cf.i32(len(classes))
    for f, n, w, name in classes:
        cf.i32(f)
        cf.i32(n)
        cf.i32(w)
        cf.i32(0)
        cf.ascii(name)
    cf.i32(0)                                               # edge tiles
    cf.i32(0)                                               # edge classes
    cf.end()


def lighting_chunk(cf, time_of_day=1):
    cf.begin('GlobalLighting', 3)
    cf.i32(time_of_day)   # 1 as in the simple maps, 2 afternoon, 4 night
    tods = [((100, 100, 110), (200, 190, 170)), ((120, 120, 120), (230, 220, 200)),
            ((110, 90, 90), (190, 140, 110)), ((50, 50, 80), (70, 70, 110))]
    for amb, dif in tods:
        # terrain[0], objects[0..2], terrain[1], terrain[2]
        for k in range(6):
            a = amb if k in (0, 1) else (0, 0, 0)
            d = dif if k in (0, 1) else (0, 0, 0)
            for v in a:
                cf.f32(v / 255.0)
            for v in d:
                cf.f32(v / 255.0)
            for v in (-0.5, 0.5, -0.8):
                cf.f32(v)
    cf.u32(0xFF404060)   # shadow colour
    cf.end()


# ---------------------------------------------------------------------------------------------
# Scripts (PlayerScriptsList inside SidesList)

class Call:
    def __init__(self, name, params=(), kind=0):
        self.name = name
        self.params = list(params)   # (type, string) with type per Parameter::ParameterType
        self.kind = kind


P_INT = 0
P_REAL = 1
P_TEAM = 3
P_COUNTER = 4
P_SCRIPT = 2
P_WAYPOINT = 7
P_SIDE = 11
P_OBJECT_TYPE = 15
P_COORD3D = 16
P_BOOLEAN = 8
P_DIALOG = 21
P_MUSIC = 22

SOUND = False  # --sound: the shell map plays music and speech (gen_sound.py)
P_UPGRADE = 32

# Scripts of the civilian side (a skirmish keeps only that side of the map's own) that move the camera and wait for it (generate.py --kameraskripte): the camera
# calls run after the logic tick, but the condition "camera movement finished" must see a move started in the
# same tick. Each finished move gives the civilian player skill points (part of the logic CRC, money is not),
# so the CRC shows when the condition became true.
CAMERA_SCRIPTS = False
MULTIPLAYER_SCRIPTS = False     # write MultiplayerScripts.scb (generate.py --mehrspielerskript)


def write_call(cf, chunk, version, call):
    cf.begin(chunk, version)
    cf.i32(call.kind)
    cf.name_key(call.name)
    cf.i32(len(call.params))
    for param in call.params:
        ptype = param[0]
        cf.i32(ptype)
        if ptype == P_COORD3D:      # three reals instead of int, real and string (Parameter::ReadParameter)
            for v in param[1]:
                cf.f32(v)
            continue
        cf.i32(param[2] if len(param) > 2 else 0)
        cf.f32(param[3] if len(param) > 3 else 0.0)
        cf.ascii(param[1])
    cf.end()


def write_script(cf, name, conditions, actions, subroutine=False, one_shot=False):
    cf.begin('Script', 2)
    for text in (name, '', '', ''):
        cf.ascii(text)
    cf.boolean(True)          # active
    cf.boolean(one_shot)
    cf.boolean(True)
    cf.boolean(True)
    cf.boolean(True)          # easy, normal, hard
    cf.boolean(subroutine)
    cf.i32(0)                 # delay
    if conditions:
        cf.begin('OrCondition', 1)
        for c in conditions:
            write_call(cf, 'Condition', 4, c)
        cf.end()
    for a in actions:
        write_call(cf, 'ScriptAction', 2, a)
    cf.end()


def side_scripts(cf, side, hunt_delay=0):
    """The scripts of one skirmish side: production condition and the team's first order. With hunt_delay
    (frames) the hunting teams are only built once the timer HuntDelay, started at the beginning, has run out."""
    cf.begin('ScriptList', 1)
    write_script(cf, '%sProduceAlways' % side, [Call('CONDITION_TRUE')], [])
    if hunt_delay:
        write_script(cf, '%sStartHuntDelay' % side, [Call('CONDITION_TRUE')],
                     [Call('SET_TIMER', [(P_COUNTER, 'HuntDelay'), (P_INT, '', hunt_delay)])], one_shot=True)
        write_script(cf, '%sProduceHunters' % side, [Call('TIMER_EXPIRED', [(P_COUNTER, 'HuntDelay')])], [])
    if gen_logic.SUPERWEAPON:
        # like the EA skirmish scripts: order the superweapon again and again (a priority build of the AI)
        write_script(cf, '%sBuildSuperweapon' % side, [Call('CONDITION_TRUE')],
                     [Call('SKIRMISH_BUILD_BUILDING', [(P_OBJECT_TYPE, '%sSuperweapon' % side)])])
    if gen_logic.VARIETY and gen_logic.TOWER_SCRIPT:
        # towers again and again (MaxSimultaneousOfType ends it at five), as with the superweapon
        write_script(cf, '%sBuildTowers' % side, [Call('CONDITION_TRUE')],
                     [Call('SKIRMISH_BUILD_BUILDING', [(P_OBJECT_TYPE, '%sTower' % side)])])
    # Barracks and factory are part of the build list with InitiallyBuilt = Yes (AIData.ini): the AI places
    # them at the start, so no script has to order them.
    # a script without a condition never runs its actions
    if gen_logic.RICH:
        write_script(cf, '%sTeamBoard' % side, [Call('CONDITION_TRUE')],
                     [Call('TEAM_EXECUTE_SEQUENTIAL_SCRIPT', [(P_TEAM, '<This Team>'), (P_SCRIPT, '%sBoardAndHunt' % side)])], subroutine=True)
        write_script(cf, '%sBoardAndHunt' % side, [Call('CONDITION_TRUE')],
                     [Call('TEAM_LOAD_TRANSPORTS', [(P_TEAM, '<This Team>')]), Call('TEAM_HUNT', [(P_TEAM, '<This Team>')])], subroutine=True)
        write_script(cf, '%sTeamGarrison' % side, [Call('CONDITION_TRUE')],
                     [Call('TEAM_GARRISON_NEAREST_BUILDING', [(P_TEAM, '<This Team>')])], subroutine=True)
        write_script(cf, '%sResearch' % side, [Call('CONDITION_TRUE')],
                     [Call('AI_PLAYER_BUILD_UPGRADE', [(P_SIDE, '<This Player>'), (P_UPGRADE, 'Upgrade_TestArmor')])])
    write_script(cf, '%sTeamHunt' % side, [Call('CONDITION_TRUE')], [Call('TEAM_HUNT', [(P_TEAM, '<This Team>')])], subroutine=True)
    cf.end()


def camera_scripts(cf):
    """Civilian side: two camera moves, each followed by skill points once the move has finished."""
    def move(waypoint, seconds):
        return Call('MOVE_CAMERA_TO', [(P_WAYPOINT, waypoint), (P_REAL, '', 0, seconds), (P_REAL, '', 0, 0.0),
                                       (P_REAL, '', 0, 0.0), (P_REAL, '', 0, 0.0)])

    def points(amount):
        return Call('PLAYER_ADD_SKILLPOINTS', [(P_SIDE, 'PlyrCivilian'), (P_INT, '', amount)])
    finished = [Call('CAMERA_MOVEMENT_FINISHED')]
    cf.begin('ScriptList', 1)
    write_script(cf, 'CamStart', [Call('CONDITION_TRUE')], [move('Player_1_Start', 2.0)], one_shot=True)
    write_script(cf, 'CamFirst', finished, [points(10), move('Player_2_Start', 1.5)], one_shot=True)
    write_script(cf, 'CamSecond', finished, [points(20)], one_shot=True)
    cf.end()


def multiplayer_scripts():
    """Bytes of Data/Scripts/MultiplayerScripts.scb: one script that the game adds to the neutral side as soon as two
    parties play (in the EA data the rules of victory and defeat)."""
    cf = ChunkFile()
    cf.begin('PlayerScriptsList', 5)
    cf.begin('ScriptList', 1)
    write_script(cf, 'MultiplayerRules', [Call('CONDITION_TRUE')], [], one_shot=True)
    cf.end()
    cf.end()
    return cf.file_bytes()


def skirmish_map(name='TestSkirmish', starts=((320.0, 320.0), (680.0, 680.0)), piles=None, playable=100, hunt_delay=0,
                 rocks=True, scenery=(), time_of_day=1, snow=False, terrain=None, ground=None, water=(), props=(),
                 wall=None, mountains=False):
    """Bytes of Maps/<name>/<name>.map and the values for MapCache.ini. piles(sx, sy) gives the supply piles of a
    start position (default: two piles 150 units away, towards the middle of the map); playable is the edge
    length of the playable area in height map cells; hunt_delay see side_scripts; scenery: further objects as
    (x, y, angle, name, road flags); time_of_day and snow choose the night and snow models. terrain(x, y) replaces the
    hills by a height function (world units), ground names its textures (blend_tile_chunk); water lists (name, river start
    or None, points) of the water areas and props (x, y, object name) further neutral objects; wall: width of the gap in a wall of blocks through the middle of the map (0 = closed wall);
    mountains: mountain_heights."""
    border = 8
    centre = playable * CELL / 2
    width = height = playable + 2 * border
    starts = list(starts)
    cf = ChunkFile()

    cf.begin('HeightMapData', 4)
    cf.i32(width)
    cf.i32(height)
    cf.i32(border)
    cf.i32(1)
    cf.i32(playable)
    cf.i32(playable)
    if terrain:
        hm = bytes(max(0, min(255, int(round(terrain((x - border) * CELL, (y - border) * CELL) / HEIGHT_UNIT))))
                   for y in range(height) for x in range(width))
    else:
        hm = mountain_heights(width, height, border, starts, 7) if mountains else heights(
            width, height, border, starts + ([(centre, centre)] if scenery else []), 7, 26 if scenery else 22)
    cf.i32(len(hm))
    cf.out += hm
    cf.end()

    blend_tile_chunk(cf, width, height, starts, border, hm if mountains else None, ground)

    cf.begin('WorldInfo', 1)
    cf.dict([('mapName', 'MAP:%s' % name), ('weather', 1 if snow or SNOWY else 0)])
    cf.end()

    # Sides: the neutral player and one skirmish template per side of the game (the engine copies
    # scripts and teams of the side whose template matches the slot's).
    cf.begin('SidesList', 3)
    # The neutral player, the civilian (SidesList keeps a FactionCivilian side when it removes the skirmish
    # templates from the active list; without one the last skirmish template stays as a live player) and
    # one skirmish template per side of the game.
    sides = [[('playerName', ''), ('playerIsHuman', True), ('playerDisplayName', ('u', 'Neutral')),
              ('playerFaction', ''), ('playerAllies', ''), ('playerEnemies', '')],
             [('playerName', 'PlyrCivilian'), ('playerIsHuman', False), ('playerDisplayName', ('u', 'Civilian')),
              ('playerFaction', 'FactionCivilian'), ('playerAllies', ''), ('playerEnemies', '')]]
    for side, tmpl, disp, colour in gen_logic.SIDES:
        sides.append([('playerName', 'Skirmish%s' % side), ('playerIsHuman', False),
                      ('playerDisplayName', ('u', 'Skirmish %s' % disp)), ('playerFaction', tmpl),
                      ('playerAllies', ''), ('playerEnemies', '')])
    cf.i32(len(sides))
    for d in sides:
        cf.dict(d)
        cf.i32(0)                 # no build list; AIData.ini has the skirmish build lists
    teams = [[('teamName', 'team'), ('teamOwner', ''), ('teamIsSingleton', True)],
             [('teamName', 'teamPlyrCivilian'), ('teamOwner', 'PlyrCivilian'), ('teamIsSingleton', True)]]
    for side, tmpl, disp, colour in gen_logic.SIDES:
        owner = 'Skirmish%s' % side
        teams.append([('teamName', 'team%s' % owner), ('teamOwner', owner), ('teamIsSingleton', True)])
        # The collector team orders a truck at the headquarters: the AI's own truck order waits for a unit
        # made there and takes the first one, which then works the supply piles.
        kinds = [('Riflemen', 'Rifleman', 3, 4, 2, True), ('Tanks', 'Tank', 2, 3, 3, True), ('Miners', 'Collector', 1, 1, 9, False)]
        if gen_logic.VARIETY:
            kinds += [('Flyers', 'Flyer', 2, 3, 4, True), ('Shades', 'Shade', 2, 3, 2, True)]
        if gen_logic.RICH:
            kinds += [('Rocketeers', 'Rocketeer', 2, 3, 2, True), ('Scouts', 'Scout', 1, 2, 2, True), ('Guns', 'Artillery', 1, 2, 3, True),
                      ('Carriers', 'Transport', 1, 1, 2, True), ('Guards', 'Rifleman', 2, 3, 5, False)]
        for tname, unit, lo, hi, prio, hunt in kinds:
            t = [('teamName', 'Team%s%s' % (side, tname)), ('teamOwner', owner), ('teamIsSingleton', False),
                 ('teamMaxInstances', 3 if tname == 'Guards' else 6),
                 ('teamUnitType1', '%s%s' % (side, unit)), ('teamUnitMinCount1', lo), ('teamUnitMaxCount1', hi),
                 ('teamProductionCondition', ('%sProduceHunters' if hunt and hunt_delay else '%sProduceAlways') % side)]
            if tname == 'Carriers':     # a transport with passengers: they board, then all hunt
                t += [('teamUnitType2', '%sRifleman' % side), ('teamUnitMinCount2', 3), ('teamUnitMaxCount2', 4)]
            if hunt:
                t.append(('teamOnCreateScript', '%s%s' % (side, 'TeamBoard' if tname == 'Carriers' else 'TeamHunt')))
            if tname == 'Guards':       # occupy the nearest house or bunker
                t.append(('teamOnCreateScript', '%sTeamGarrison' % side))
            t += [('teamProductionPriority', prio), ('teamAutoReinforce', False)]
            teams.append(t)
    cf.i32(len(teams))
    for t in teams:
        cf.dict(t)
    cf.begin('PlayerScriptsList', 5)
    for d in sides:
        name = dict(d)['playerName']
        if name.startswith('Skirmish'):
            side_scripts(cf, name[len('Skirmish'):], hunt_delay)
        elif name == 'PlyrCivilian' and CAMERA_SCRIPTS:
            camera_scripts(cf)
        else:
            cf.begin('ScriptList', 1)
            cf.end()
    cf.end()
    cf.end()

    # Objects: waypoints, supply piles near each start, some rocks
    cf.begin('ObjectsList', 3)

    def obj(x, y, name, props, z=0.0, angle=0.0, flags=0):
        cf.begin('Object', 3)
        cf.f32(x)
        cf.f32(y)
        cf.f32(z)
        cf.f32(angle)
        cf.i32(flags)
        cf.ascii(name)
        cf.dict(props)
        cf.end()

    wid = 1
    for i, (sx, sy) in enumerate(starts):
        obj(sx, sy, '*Waypoints/Waypoint', [('waypointID', wid), ('waypointName', 'Player_%d_Start' % (i + 1))])
        wid += 1
    obj(centre, centre, '*Waypoints/Waypoint', [('waypointID', wid), ('waypointName', 'InitialCameraPosition')])
    wid += 1
    for sx, sy in starts:
        if piles:
            spots = piles(sx, sy)
        else:
            dx = 1 if sx < centre else -1
            spots = [(sx + dx * ox, sy + dx * oy) for ox, oy in ((150, 20), (20, 150))]
        for px, py in spots:
            obj(px, py, 'TestSupplyPile', [('originalOwner', 'team'), ('objectInitialHealth', 100)])
    rnd = random.Random(3)
    for k in range(int(14 * (playable / 100) ** 2) if rocks else 0):
        x, y = rnd.uniform(centre - playable * 2.5, centre + playable * 2.5), rnd.uniform(centre - playable * 2.5, centre + playable * 2.5)
        if all(math.hypot(x - sx, y - sy) > 160 for sx, sy in starts):
            obj(x, y, 'TestRock', [('originalOwner', 'team')])
    if wall is not None:
        # blocks 16 units wide, overlapping, from edge to edge at x = centre
        y = 4.0
        while y < playable * CELL:
            if abs(y - centre) >= wall / 2.0 + 8.0 or wall == 0:
                obj(centre, y, 'TestBlock', [('originalOwner', 'team')])
            y += 12.0
    for x, y, angle, thing, flags in scenery:
        obj(x, y, thing, [] if flags else [('originalOwner', 'team'), ('objectInitialHealth', 100)], angle=angle, flags=flags)
    for x, y, prop in props:
        obj(x, y, prop, [('originalOwner', 'team')])
    # A map light (static scene light of the terrain prelighting): z < 0 puts it the given height above
    # the terrain (W3DTerrainVisual).
    obj(centre + 60.0, centre - 30.0, '*Lights/Light', [('lightHeightAboveTerrain', 25.0), ('lightAmbientColor', 0x201008),
                                         ('lightDiffuseColor', 0xC06020), ('lightInnerRadius', 40.0),
                                         ('lightOuterRadius', 160.0)], z=-1.0)
    cf.end()

    cf.begin('PolygonTriggers', 4)
    cf.i32(len(water))
    for k, (area, river_start, points) in enumerate(water):
        cf.ascii(area)
        cf.ascii('')                                        # layer
        cf.i32(k + 1)
        cf.boolean(True)                                    # water
        cf.boolean(river_start is not None)
        cf.i32(river_start or 0)
        cf.i32(len(points))
        for point in points:
            for v in point:
                cf.i32(int(round(v)))
    cf.end()

    lighting_chunk(cf, time_of_day)

    cf.begin('WaypointsList', 1)
    cf.i32(0)
    cf.end()

    data = cf.file_bytes()
    return data, {'starts': starts, 'extent': (0.0, 0.0, playable * CELL, playable * CELL),
                  'preview': preview_tga(width, height, border, starts, hm, scenery, water)}


def versus_map():
    """Maps/TestVersus: two start positions 220 units apart, so that each base is in view of the other; for fights
    between two players at the slow pace of the Wine runs. The supply piles lie above and below each base, away
    from the other one."""
    return skirmish_map('TestVersus', ((390.0, 500.0), (610.0, 500.0)), lambda sx, sy: [(sx, sy + 150), (sx, sy - 150)])


def scene_map():
    """Maps/TestSzene: open flat field without supply piles and rocks for the exercise scenes (tools/ki/ki_szene.py,
    tools/wine/szenen): the two starts lie 600 units apart, the units come from the scene file (-sceneFile)."""
    return skirmish_map('TestSzene', ((200.0, 500.0), (800.0, 500.0)), lambda sx, sy: [], rocks=False)


def gap_map():
    """Maps/TestGap: like TestSzene with a wall between the starts and a gap of 60 units in its middle."""
    return skirmish_map('TestGap', ((200.0, 500.0), (800.0, 500.0)), lambda sx, sy: [], rocks=False, wall=60.0)


def wall_map():
    """Maps/TestWall: like TestGap with a closed wall, so that no ground path leads to the other side."""
    return skirmish_map('TestWall', ((200.0, 500.0), (800.0, 500.0)), lambda sx, sy: [], rocks=False, wall=0)


def pass_map():
    """Maps/TestPass: like TestLang with a wall between the starts and a gap of 60 units in its middle."""
    return skirmish_map('TestPass', ((300.0, 1200.0), (2100.0, 1200.0)), lambda sx, sy: [], playable=240, rocks=False, wall=60.0)


def long_map():
    """Maps/TestLang: like TestSzene with the two starts 1800 units apart, for scenes with a long way (marsch)."""
    return skirmish_map('TestLang', ((300.0, 1200.0), (2100.0, 1200.0)), lambda sx, sy: [], playable=240, rocks=False)


def mountain_map():
    """Maps/TestBerge: 160 x 160 cells with a mountain range between the two starts (mountain_heights), for pictures of
    the rock layer, the rock mantle and shadows on slopes."""
    return skirmish_map('TestBerge', ((300.0, 300.0), (1300.0, 1300.0)), playable=160, rocks=False, mountains=True)


ROAD_START, ROAD_END = 2, 4     # flags of the two points of a road segment


def town(centre):
    """The scenery of the town maps around the middle: crossing streets, houses, a depot, lamps, trees, wrecks."""
    out = []

    def road(x0, y0, x1, y1):
        out.append((centre + x0, centre + y0, 0.0, 'TestRoad', ROAD_START))
        out.append((centre + x1, centre + y1, 0.0, 'TestRoad', ROAD_END))
    put = lambda x, y, name, turn=0.0: out.append((centre + x, centre + y, math.radians(turn), name, 0))
    road(-210, 0, 0, 0)
    road(0, 0, 210, 0)
    road(0, -190, 0, 0)
    road(0, 0, 0, 190)
    for x, y, name, turn in ((-42, 40, 'TestFlats', -90), (46, 42, 'TestShop', 180), (-44, -40, 'TestShop', 0), (44, -42, 'TestFlats', 90),
                             (-98, 38, 'TestHouse', -90), (100, 38, 'TestHouse', -90), (-98, -38, 'TestHouse', 90), (102, -40, 'TestHouse', 90),
                             (-40, 96, 'TestHouse', 0), (42, 98, 'TestHouse', 180), (-42, -98, 'TestHouse', 0), (44, -100, 'TestSilo', 90),
                             (-150, 44, 'TestWaterTower', 0), (150, -46, 'TestSilo', 0), (146, 40, 'TestCrates', 20), (-146, -36, 'TestCrates', 70),
                             (24, 14, 'TestWreck', 30), (-120, -6, 'TestWreck', 170), (6, 120, 'TestWreck', 80)):
        put(x, y, name, turn)
    for k in range(-4, 5):
        if k:
            put(46 * k, 20, 'TestLamp', -90)
            put(-20, 42 * k, 'TestLamp', 0)
    for k in range(5):
        put(-128 + 20 * k, 62, 'TestFencePanel', 90)
        put(80 + 20 * k, -66, 'TestFencePanel', 90)
    rnd = random.Random(17)
    placed = []
    while len(placed) < 90:
        x, y = rnd.uniform(-230, 230), rnd.uniform(-220, 220)
        near = min(abs(x), abs(y)) < 30 or any(math.hypot(x - a, y - b) < 13 for a, b in placed)
        if near or any(math.hypot(centre + x - o[0], centre + y - o[1]) < 28 for o in out if o[3] in ('TestHouse', 'TestShop', 'TestFlats', 'TestSilo')):
            continue
        placed.append((x, y))
        put(x, y, ('TestTreeA', 'TestTreeB', 'TestTreeC', 'TestBush')[len(placed) % 4], rnd.uniform(0, 360))
    return out


def town_map(name='TestTown', time_of_day=2, snow=False):
    """Maps/TestTown, TestTownNight, TestTownSnow: two starts in opposite corners and a town with streets, trees and
    houses to garrison in the middle; the same map by day, at night and in snow, for the variants of the models."""
    return skirmish_map(name, ((250.0, 250.0), (950.0, 950.0)), None, 120, rocks=False, scenery=town(600.0), time_of_day=time_of_day, snow=snow)


def wide_map():
    """Maps/TestWeit: eight start positions on a ring in a map of 2400 x 2400 units, neighbours about 690 units
    apart and opposite ones 1800, for up to eight AIs (-skirmishAI with eight places). The script teams only
    start hunting after six minutes, so that the command layer of the new AI gathers and launches its own
    attacks before the game is decided. Starts 1 and 2 lie
    opposite each other, as do 3 and 4, 5 and 6, 7 and 8. The supply piles lie beside each base, towards the middle."""
    playable = 240
    centre = playable * CELL / 2
    radius = 900.0
    starts = [(centre + radius * math.cos(math.pi / 2 - k * math.pi / 4), centre + radius * math.sin(math.pi / 2 - k * math.pi / 4))
              for k in (0, 4, 2, 6, 1, 5, 3, 7)]

    def piles(sx, sy):
        ux, uy = centre - sx, centre - sy
        n = math.hypot(ux, uy)
        ux, uy = ux / n, uy / n
        out = []
        for a in (0.7, -0.7):
            c, s = math.cos(a), math.sin(a)
            out.append((sx + 150 * (ux * c - uy * s), sy + 150 * (ux * s + uy * c)))
        return out
    return skirmish_map('TestWeit', starts, piles, playable, hunt_delay=6 * 60 * 30)


def shell_scenery():
    """The base behind the main menu around (0, 0), seen from the south: (x, y, turn in degrees, object, owned by the side)."""
    side = gen_logic.SIDES[1][0]
    own = lambda part: side + part
    out = [(-70, 70, 180, own('Headquarters'), 1), (40, 96, 180, own('Factory'), 1), (-150, 40, 200, own('Barracks'), 1), (-20, 150, 180, own('PowerPlant'), 1)]
    if gen_logic.RICH:
        out += [(-150, 120, 190, own('Lab'), 1), (-64, -34, 250, own('Bunker'), 1), (-10, 10, 235, own('Transport'), 1), (40, 26, 225, own('Artillery'), 1),
                (-120, -40, 260, own('Scout'), 1), (-88, -52, 262, own('Rocketeer'), 1), (-20, -40, 250, own('Rocketeer'), 1)]
    out += [(-36, -14, 245, own('Tank'), 1), (6, -26, 240, own('Tank'), 1), (76, 40, 215, own('Tank'), 1), (-100, 10, 260, own('Tank'), 1),
            (-52, -58, 250, own('Rifleman'), 1), (-42, -64, 262, own('Rifleman'), 1), (-34, -54, 240, own('Rifleman'), 1)]
    if gen_logic.RICH:
        out += [(100, 100, 20, 'TestCrates', 0), (92, 78, 70, 'TestCrates', 0), (-190, 90, 0, 'TestWaterTower', 0), (110, 0, 40, 'TestWreck', 0),
                (-14, 58, 180, 'TestLamp', 0), (-116, 68, 180, 'TestLamp', 0), (84, 66, 180, 'TestLamp', 0)]
        out += [(-170 + 20 * k, 186, 90, 'TestFencePanel', 0) for k in range(14)]
        rnd = random.Random(23)
        kinds = ('TestTreeA', 'TestTreeB', 'TestTreeC', 'TestBush')
        while len(out) < 110:
            x, y = rnd.uniform(-330, 330), rnd.uniform(-190, 380)
            if y < 206 and abs(x) < 215 and y > -78 or any(math.hypot(x - o[0], y - o[1]) < 16 for o in out):
                continue
            out.append((x, y, rnd.uniform(0, 360), kinds[len(out) % 4], 0))
    else:
        out += [(120, 20, 0, 'TestRock', 0), (-200, -30, 40, 'TestRock', 0), (60, -70, 0, 'TestRock', 0)]
    return out


WATER_LEVEL = 20       # sea of TestWasser
LAKE_LEVEL = 24        # its lake

# Middle line of the river of TestWasser from the lake to the sea: x, y, water height
WATER_RIVER = [(178.0, 560.0, 24), (200.0, 600.0, 23), (236.0, 630.0, 22), (280.0, 645.0, 21), (330.0, 650.0, 20)]
WATER_RIVER_HALF_WIDTH = 16.0


def _smooth(lo, hi, v):
    t = max(0.0, min(1.0, (v - lo) / (hi - lo)))
    return t * t * (3 - 2 * t)


def water_height(x, y):
    """Ground of TestWasser: land with two flat bases in the west, a beach falling to a sea that is open to the
    north and south, a cliff in the east, a lake in the land and a river from it to the sea."""
    beach = 350.0 + 22.0 * math.sin(y / 95.0) + 9.0 * math.sin(y / 37.0 + 1.0)
    h = WATER_LEVEL + (beach - x) * 0.09                    # beach and sea bed
    h = max(h, 11.0 + 1.2 * math.sin(x / 33.0) * math.cos(y / 41.0))
    h = min(h, 26.0 + 2.0 * math.sin(x / 60.0) * math.cos(y / 50.0) * _smooth(26.0, 30.0, h))
    cliff = 790.0 + 28.0 * math.sin(y / 70.0) + 10.0 * math.sin(y / 23.0)
    rise = _smooth(cliff, cliff + 22.0, x) * _smooth(180.0, 260.0, y) * _smooth(860.0, 780.0, y)
    h += (62.0 - h) * rise
    lake = math.hypot(x - 170.0, (y - 500.0) * 0.9)
    h += (LAKE_LEVEL - 6.0 - h) * _smooth(75.0, 40.0, lake)
    for (ax, ay, az), (bx, by, bz) in zip(WATER_RIVER, WATER_RIVER[1:]):
        dx, dy = bx - ax, by - ay
        t = max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
        d = math.hypot(x - ax - t * dx, y - ay - t * dy)
        bed = az + t * (bz - az) - 3.0
        h = min(h, bed + (h - bed) * _smooth(WATER_RIVER_HALF_WIDTH * 0.5, WATER_RIVER_HALF_WIDTH * 1.4, d))
    return h


def water_ground(x, y):
    """Texture of TestWasser: sand up to a little above the water, rock on the cliff, else grass."""
    h = water_height(x, y)
    slope = math.hypot(water_height(x + 5.0, y) - water_height(x - 5.0, y),
                       water_height(x, y + 5.0) - water_height(x, y - 5.0)) / 10.0
    if slope > 0.6:
        return 'TestRock'
    inland = min(math.hypot(x - ax, y - ay) - 95.0 * (k == 0) for k, (ax, ay, _) in
                 enumerate([(170.0, 500.0, 0)] + WATER_RIVER)) < 40.0
    level = LAKE_LEVEL + 1.0 if inland else WATER_LEVEL + 3.2
    return 'TestSand' if h < level + 0.8 * math.sin(x / 19.0) * math.cos(y / 23.0) else 'TestGrass'


def night_water_map():
    """Maps/TestWasserNacht: TestWasser at night with fires on the water and its shores, for their glint."""
    return water_map('TestWasserNacht', True, [(470.0, 470.0, 'TestFireOrange'), (372.0, 676.0, 'TestFireOrange'),
                     (420.0, 640.0, 'TestFireBlue'), (205.0, 545.0, 'TestFireOrange'), (300.0, 622.0, 'TestFireOrange'),
                     (745.0, 590.0, 'TestFireBlue'), (246.0, 648.0, 'TestFireBlue')])


def water_map(name='TestWasser', night=False, fires=()):
    """Maps/TestWasser: beach, open sea, cliff, lake and river for the water shaders. Buildings and rocks stand in
    the water and at the shore as casters of shadows and as obstacles."""
    left, right = [], []
    n = len(WATER_RIVER)
    for k, (x, y, z) in enumerate(WATER_RIVER):
        ax, ay, _ = WATER_RIVER[max(0, k - 1)]
        bx, by, _ = WATER_RIVER[min(n - 1, k + 1)]
        length = math.hypot(bx - ax, by - ay)
        nx, ny = -(by - ay) / length * WATER_RIVER_HALF_WIDTH, (bx - ax) / length * WATER_RIVER_HALF_WIDTH
        left.append((x + nx, y + ny, z))
        right.append((x - nx, y - ny, z))
    # The ring runs up one bank and down the other. The river starts between two neighboring points, one on each bank; the
    # game walks from there to both sides and draws nothing when the start is the last point.
    river = right[::-1] + left
    lake = [(170.0 + 85.0 * math.cos(a), 500.0 + 95.0 * math.sin(a), LAKE_LEVEL)
            for a in (k * math.pi / 8 for k in range(16))]
    sea = [(300, -80, WATER_LEVEL), (1080, -80, WATER_LEVEL), (1080, 1080, WATER_LEVEL), (300, 1080, WATER_LEVEL)]
    alpha = gen_logic.SIDES[0][0]
    props = [(470.0, 470.0, alpha + 'PowerPlant'), (760.0, 560.0, 'TestRock'), (735.0, 520.0, 'TestRock'),
             (375.0, 330.0, 'TestRock'), (352.0, 560.0, 'TestRock'), (322.0, 420.0, alpha + 'Barracks'),
             (560.0, 640.0, alpha + 'Factory'),
             (232.0, 672.0, alpha + 'Barracks'), (290.0, 622.0, 'TestRock'), (205.0, 632.0, 'TestRock')]   # at the river
    return skirmish_map(name, ((150.0, 160.0), (150.0, 850.0)), lambda sx, sy: [], rocks=False,
                        terrain=water_height, ground=water_ground, water=[('Sea', None, sea), ('Lake', None, lake), ('River', n - 1, river)],
                        props=props + list(fires), time_of_day=4 if night else 1)


def shell_map():
    """The map behind the main menu: a small base, nobody plays."""
    border = 8
    playable = 100
    width = height = playable + 2 * border
    middle = playable * CELL / 2
    red, green, blue = gen_logic.SIDES[1][3]
    cf = ChunkFile()
    cf.begin('HeightMapData', 4)
    cf.i32(width)
    cf.i32(height)
    cf.i32(border)
    cf.i32(1)
    cf.i32(playable)
    cf.i32(playable)
    hm = heights(width, height, border, [(middle, middle)], 11, 34)
    cf.i32(len(hm))
    cf.out += hm
    cf.end()
    blend_tile_chunk(cf, width, height, [(middle - 40, middle + 60)], border)
    cf.begin('WorldInfo', 1)
    cf.dict([('mapName', 'MAP:TestShell'), ('weather', int(SNOWY))])
    cf.end()
    cf.begin('SidesList', 3)
    cf.i32(3)
    # the owner of the base is civilian in the colour of the second side: the computer player of a real side would go on building
    for name, human, disp, faction, colour in (('', True, 'Neutral', '', []), ('PlyrCivilian', False, 'Civilian', 'FactionCivilian', []),
                                               ('PlyrShell', False, 'Shell', 'FactionCivilian', [('playerColor', (red << 16) | (green << 8) | blue)])):
        cf.dict([('playerName', name), ('playerIsHuman', human), ('playerDisplayName', ('u', disp)), ('playerFaction', faction),
                 ('playerAllies', ''), ('playerEnemies', '')] + colour)
        cf.i32(0)
    cf.i32(3)
    for owner in ('', 'PlyrCivilian', 'PlyrShell'):
        cf.dict([('teamName', 'team' + owner), ('teamOwner', owner), ('teamIsSingleton', True)])
    cf.begin('PlayerScriptsList', 5)
    for owner in ('', 'PlyrCivilian', 'PlyrShell'):
        cf.begin('ScriptList', 1)
        if SOUND and owner == 'PlyrCivilian':
            write_script(cf, 'ShellMusic', [Call('CONDITION_TRUE')],
                         [Call('MUSIC_SET_TRACK', [(P_MUSIC, 'TestTrack'), (P_BOOLEAN, '', 0), (P_BOOLEAN, '', 0)]),
                          Call('SPEECH_PLAY', [(P_DIALOG, 'TestSpeech'), (P_BOOLEAN, '', 1)])], one_shot=True)
        cf.end()
    cf.end()
    cf.end()
    cf.begin('ObjectsList', 3)
    things = [(0.0, 0.0, 0.0, '*Waypoints/Waypoint', [('waypointID', 1), ('waypointName', 'InitialCameraPosition')])]
    things += [(x, y, math.radians(turn), name, [('originalOwner', 'teamPlyrShell' if owned else 'team'), ('objectInitialHealth', 100)])
               for x, y, turn, name, owned in shell_scenery()]
    for x, y, angle, name, props in things:
        cf.begin('Object', 3)
        cf.f32(middle + x)
        cf.f32(middle + y)
        cf.f32(0.0)
        cf.f32(angle)
        cf.i32(0)
        cf.ascii(name)
        cf.dict(props)
        cf.end()
    cf.end()
    cf.begin('PolygonTriggers', 4)
    cf.i32(0)
    cf.end()
    lighting_chunk(cf, 2)
    cf.begin('WaypointsList', 1)
    cf.i32(0)
    cf.end()
    return cf.file_bytes(), {'extent': (0.0, 0.0, playable * CELL, playable * CELL)}


def map_cache_entry(rel_path, data, info, tag, players):
    """One MapCache block for Maps/MapCache.ini (the key is the lower case path with backslashes)."""
    lines = ['MapCache %s' % rel_path.lower().replace('/', '\\'),
             '  fileSize = %d' % len(data),
             '  fileCRC = %d' % Crc.of(data),
             '  timestampLo = 0', '  timestampHi = 0',
             '  isOfficial = no', '  isMultiplayer = %s' % ('yes' if players >= 2 else 'no'),
             '  numPlayers = %d' % players,
             '  extentMin = X:%.2f Y:%.2f Z:%.2f' % (info['extent'][0], info['extent'][1], 0.0),
             '  extentMax = X:%.2f Y:%.2f Z:%.2f' % (info['extent'][2], info['extent'][3], 100.0),
             '  nameLookupTag = %s' % tag]
    for i, (x, y) in enumerate(info.get('starts', [])):
        lines.append('  Player_%d_Start = X:%.2f Y:%.2f Z:0.00' % (i + 1, x, y))
    lines.append('END\n')
    return '\n'.join(lines)
