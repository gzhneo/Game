# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Game logic INI files of the test data set: two invented sides, their buildings and units.

All names and numbers are made up for this data set. Field and keyword names are the ones the INI
parsers of the engine define; the values are small and simple. Each side has the same set of
objects: headquarters with supply dock, power plant, barracks, factory, laboratory (upgrade), bunker (garrison); dozer,
collector, rifleman, rocketeer, tank, scout car, artillery, transport. The draw modules and effects of the detailed
models come from gen_draw; disable_rich() goes back to one box model per object and the first eight objects.
"""
import gen_draw
import gen_sound

SIDES = [
    # side name (Object "Side" value), template name, display name, colour (r, g, b)
    ('TestAlpha', 'FactionTestAlpha', 'Alpha', (60, 110, 200)),
    ('TestBravo', 'FactionTestBravo', 'Bravo', (200, 80, 60)),
]

# Detailed models (gen_models) and the objects of RICH_PARTS; generate.py --simple switches them off. SIMPLE_PARTS keep the
# single box or photo model although the rest is detailed (--polyhaven, --rund, --teamfarbe).
RICH = True
SIMPLE_PARTS = set()
RICH_PARTS = {
    'Rocketeer': [(0, 0, 5, 3, 3, 10), (0, 0, 11, 3, 3, 3)],
    'Scout': [(0, 0, 3, 13, 7, 5)],
    'Artillery': [(0, 0, 3, 20, 11, 6), (4, 0, 8, 20, 2, 2)],
    'Transport': [(0, 0, 4, 20, 8, 7)],
    'Laboratory': [(0, 0, 8, 40, 34, 16)],
    'Bunker': [(0, 0, 4, 26, 20, 9)],
}
RICH_UNITS = ('Rocketeer', 'Scout', 'Artillery', 'Transport')
RICH_BUILDINGS = ('Laboratory', 'Bunker')
UNITS = ('Dozer', 'Collector', 'Rifleman', 'Tank', 'Flyer', 'Flak', 'Shade', 'Seeker', 'Jet', 'Copter', 'Worker')


def disable_rich():
    global RICH
    RICH = False
    for part in RICH_PARTS:
        del MODEL_PARTS[part]


def rich(part):
    """Whether an object of this kind has a detailed model."""
    return RICH and part not in SIMPLE_PARTS


# With SUPERWEAPON (generate.py --superwaffe) each side gets a superweapon building without a power
# (FS_SUPERWEAPON, limited by the superweapon option) and two places for it in its build list; for tests
# of the AI with limited superweapons. Off by default, so the usual data set stays the same.
SUPERWEAPON = False
STRIKE = False             # generate.py --schlag: the superweapon building has a power that hits a spot (reload 60 s)
SUPERWEAPON_ENERGY = -2    # generate.py --grossverbraucher: more than a power plant gives (8)
SUPERWEAPON_PARTS = [(0, 0, 10, 30, 30, 20), (0, 0, 26, 8, 8, 12)]

# object TestBlock for the wall maps (generate.py --walls)
WALLS = False


def enable_superweapon():
    global SUPERWEAPON
    SUPERWEAPON = True
    MODEL_PARTS['Superweapon'] = SUPERWEAPON_PARTS


# With REBUILD (generate.py --wiederaufbau) each side has an outpost in its build list (built at the start,
# automatic, three rebuilds) that falls down by itself after a minute, for tests of the rebuild of the
# classic AI.
REBUILD = False


def enable_rebuild():
    global REBUILD
    REBUILD = True
    MODEL_PARTS['Outpost'] = [(0, 0, 5, 14, 14, 10)]


# With REBUILD_HOLE (generate.py --wiederaufbau-loch) the outpost leaves a rebuild hole when it falls down, as GLA
# buildings do: the hole sends a worker of its own after a few seconds, which rebuilds the outpost.
REBUILD_HOLE = False


def enable_rebuild_hole():
    global REBUILD_HOLE
    enable_rebuild()
    REBUILD_HOLE = True
    MODEL_PARTS['Hole'] = [(0, 0, 1, 16, 16, 2)]
    MODEL_PARTS['Worker'] = [(0, 0, 3, 12, 8, 6), (0, 0, 8, 6, 6, 4)]


# With VARIETY (generate.py --gegnerarten) each side also gets an armed tower (base defence), an aircraft,
# an anti-air vehicle, an infantry unit with innate stealth and a radar that detects stealth; the script
# teams field them. For tests of the enemy model of the new AI. Off by default.
VARIETY = False
TOWER_SCRIPT = True     # with VARIETY: build list and script order the towers
BEACONS = False         # a beacon object per side (BeaconName of the player template)
VARIETY_PARTS = {
    'Tower': [(0, 0, 10, 14, 14, 20), (0, 0, 24, 8, 8, 8)],
    'Flyer': [(0, 0, 3, 18, 6, 5), (0, 0, 7, 4, 22, 1)],
    'Flak': [(0, 0, 3, 18, 11, 6), (0, 0, 9, 6, 6, 6)],
    'Shade': [(0, 0, 5, 3, 3, 10), (0, 0, 11, 3, 3, 3)],
    'Radar': [(0, 0, 6, 24, 24, 12), (0, 0, 16, 4, 4, 8)],
    'Seeker': [(0, 0, 3, 14, 9, 5), (0, 0, 8, 2, 2, 6)],
}
VARIETY_UNITS = ('Flyer', 'Flak', 'Shade', 'Seeker')
VARIETY_BUILDINGS = ('Tower', 'Radar')


def enable_variety():
    global VARIETY
    VARIETY = True
    MODEL_PARTS.update(VARIETY_PARTS)


# With AIRFIELD (generate.py --flugfeld, includes the variety) each side also gets an airfield with four parking places
# a helicopter, and a jet that reloads there and also hits air. The jet needs no runway: it starts and lands on the spot.
AIRFIELD = False


# With SCIENCES (generate.py --generalspunkte) two sciences can be bought in two orders (SkillSet1, SkillSet2):
# an area strike and a repair, both fired by the headquarters.
SCIENCES = False
BATTLE_PLANS = False       # generate.py --schlachtplan: the headquarters offers the three battle plans


def enable_airfield():
    global AIRFIELD, VARIETY_UNITS, VARIETY_BUILDINGS
    AIRFIELD = True
    VARIETY_PARTS['Jet'] = [(0, 0, 3, 22, 5, 5), (-3, 0, 4, 8, 20, 1)]
    VARIETY_PARTS['Airfield'] = [(0, 0, 3, 60, 60, 6), (-20, 0, 12, 14, 40, 14)]
    VARIETY_PARTS['Copter'] = [(0, 0, 3, 16, 5, 5), (0, 0, 9, 20, 20, 1)]
    VARIETY_UNITS += ('Jet', 'Copter')
    VARIETY_BUILDINGS += ('Airfield',)
    enable_variety()


# Model names of the generated W3D files: name -> (parts, size class)
def model_name(side, part):
    # W3D mesh and container names hold 16 bytes: a long name is cut and the asset is not found
    short = {'Headquarters': 'HQ', 'PowerPlant': 'Power'}.get(part, part)
    return 'T%s_%s' % (side[4], short)


# With SUSPENSION (generate.py --suspension) the vehicles have bones: treads and wheels that move, a turret that looks
# around, a barrel with recoil, and a body that pitches and rolls. Each side also starts with a tank.
SUSPENSION = False
# With ATTACHED (generate.py --attached, on top of SUSPENSION) effects hang on the moving vehicles: particle systems at
# bones, a rotating light, and a laser instead of the cannon shot.
ATTACHED = False
_WHEEL = [(0, 0, 0, 5, 2, 5)]
_TREADS = [('TREADSL', 0, [(0, 6, 2, 20, 2, 4)]), ('TREADSR', 0, [(0, -6, 2, 20, 2, 4)])]
# part -> (bones as in gen_util.model_w3d, meshes: name, bone index, boxes relative to the bone)
BONE_MODELS = {
    'Dozer': ([('ROOT', -1, (0, 0, 0))],
              [('BODY', 0, [(0, 0, 4, 16, 10, 5), (-2, 0, 9, 8, 8, 4), (9, 0, 4, 3, 14, 7)])] + _TREADS),
    'Collector': ([('ROOT', -1, (0, 0, 0)), ('TIREFL', 0, (7, 5, 2.5)), ('TIREFR', 0, (7, -5, 2.5)),
                   ('TIRERL', 0, (-7, 5, 2.5)), ('TIRERR', 0, (-7, -5, 2.5))],
                  [('BODY', 0, [(0, 0, 5, 18, 8, 5), (-5, 0, 10, 8, 8, 6), (6, 0, 8, 6, 8, 4)])]
                  + [('WHEEL%d' % i, i, _WHEEL) for i in range(1, 5)]),
    'Tank': ([('ROOT', -1, (0, 0, 0)), ('TURRET', 0, (0, 0, 7)), ('BARREL01', 1, (5, 0, 2))],
             [('BODY', 0, [(0, 0, 4, 20, 11, 6)]), ('DOME', 1, [(0, 0, 2, 10, 8, 4)]),
              ('GUN', 2, [(5, 0, 0, 12, 2, 2)])] + _TREADS),
}


# Object parts: id, model boxes (cx, cy, cz, sx, sy, sz); z up, lowest point at 0
MODEL_PARTS = {
    'Headquarters': [(0, 0, 8, 56, 56, 16), (0, 0, 22, 28, 28, 12), (0, 0, 32, 8, 8, 8)],
    'PowerPlant': [(0, 0, 8, 34, 34, 16), (0, 0, 22, 14, 14, 12)],
    'Barracks': [(0, 0, 7, 44, 30, 14), (0, 0, 17, 36, 22, 6)],
    'Factory': [(0, 0, 9, 52, 40, 18), (10, 0, 21, 20, 24, 6)],
    'Dozer': [(0, 0, 3, 16, 10, 6), (-2, 0, 8, 8, 8, 4), (5, 0, 4, 3, 12, 8)],
    'Collector': [(0, 0, 3, 18, 9, 6), (-5, 0, 8, 8, 8, 6), (6, 0, 5, 6, 9, 4)],
    'Rifleman': [(0, 0, 5, 3, 3, 10), (0, 0, 11, 3, 3, 3)],
    'Tank': [(0, 0, 3, 20, 12, 6), (0, 0, 8, 10, 8, 4), (9, 0, 8, 12, 2, 2)],
    'SupplyPile': [(0, 0, 6, 26, 26, 12), (0, 0, 15, 14, 14, 6)],
}
MODEL_PARTS.update(RICH_PARTS)
# Boat for the wakes on TestWasser; only scene files place it (tools/wine/szenen)
BOAT_PARTS = [(-2, 0, 1, 20, 7, 3), (10, 0, 1, 4, 3.5, 3), (-5, 0, 4.5, 7, 4.5, 4), (4, 0, 3.2, 4, 3, 1.6), (7, 0, 3.4, 4, 1, 1)]


def header(name):
    return '; %s -- test data set of tools/wine/testdaten (own values, no EA content)\n\n' % name


def game_data():
    lines = [header('GameData'), 'GameData']
    add = lambda *a: lines.extend('  ' + x for x in a)
    add('Windowed = Yes', 'XResolution = 800', 'YResolution = 600',
        'UseTrees = Yes', 'UseFPSLimit = Yes', 'FramesPerSecondLimit = 30', 'MaxShellScreens = 8',
        'UseCloudMap = No', 'UseLightMap = No', 'BilinearTerrainTex = Yes', 'TrilinearTerrainTex = No',
        'MultiPassTerrain = Yes', 'AdjustCliffTextures = No', 'Use3WayTerrainBlends = 0',
        'StretchTerrain = No', 'UseHalfHeightMap = No', 'DrawEntireTerrain = No',
        'RightMouseAlwaysScrolls = No', 'UseWaterPlane = Yes', 'UseCloudPlane = No',
        'UseShadowDecals = No', 'UseBehindBuildingMarker = No',
        'ShowSoftWaterEdge = Yes', 'DownwindAngle = -0.785',
        'CameraPitch = 37.5', 'CameraYaw = 0.0', 'CameraHeight = 0.0', 'MaxCameraHeight = 310.0',
        'MinCameraHeight = 100.0', 'TerrainHeightAtEdgeOfMap = 0.0',
        'UnitDamagedThreshold = 0.5', 'UnitReallyDamagedThreshold = 0.1',
        'GroundStiffness = 0.5', 'StructureStiffness = 0.5', 'Gravity = -1.0',
        'StealthFriendlyOpacity = 50%', 'DefaultOcclusionDelay = 3000',
        'PartitionCellSize = 40.0', 'HistoricDamageLimit = 4000', 'MaxTerrainTracks = 100',
        'TimeOfDay = AFTERNOON', 'Weather = NORMAL', 'MakeTrackMarks = %s' % ('Yes' if RICH or TRACK_MARKS else 'No'), 'HideGarrisonFlags = No',
        'ForceModelsToFollowTimeOfDay = Yes', 'ForceModelsToFollowWeather = Yes',
        'NumberGlobalLights = 1')
    for tod, amb, dif in (('Morning', (110, 110, 120), (190, 180, 160)), ('Afternoon', (120, 120, 120), (220, 210, 190)),
                          ('Evening', (110, 90, 90), (180, 130, 100)), ('Night', (50, 50, 80), (70, 70, 110))):
        for kind in ('TerrainLighting', 'TerrainObjectsLighting'):
            add('%s%sAmbient = R:%d G:%d B:%d' % (kind, tod, *amb),
                '%s%sDiffuse = R:%d G:%d B:%d' % (kind, tod, *dif),
                '%s%sLightPos = X:-0.5 Y:0.5 Z:-0.8' % (kind, tod))
        add('InfantryLight%sScale = 1.5' % tod)
    add('MaxTranslucentObjects = 512', 'OccludedColorLuminanceScale = 0.5',
        'MaxRoadSegments = 500', 'MaxRoadVertex = 3000', 'MaxRoadIndex = 5000', 'MaxRoadTypes = 8',
        'ValuePerSupplyBox = 100', 'ParticleScale = 1.0', 'MaxParticleCount = 2500',
        'MaxFieldParticleCount = 30',
        'BuildSpeed = 1.0', 'MinDistFromEdgeOfMapForBuild = 20.0', 'SupplyBuildBorder = 20.0',
        'AllowedHeightVariationForBuilding = 10.0', 'MinLowEnergyProductionSpeed = 0.5',
        'MaxLowEnergyProductionSpeed = 0.9', 'LowEnergyPenaltyModifier = 0.5', 'MultipleFactory = 0.85',
        'RefundPercent = 50%', 'CommandCenterHealRange = 300.0', 'CommandCenterHealAmount = 0.5',
        'StandardMinefieldDensity = 0.01', 'StandardMinefieldDistance = 40.0',
        'MaxLineBuildObjects = 50', 'MaxTunnelCapacity = 10',
        'HorizontalScrollSpeedFactor = 1.0', 'VerticalScrollSpeedFactor = 1.0',
        'ScrollAmountCutoff = 10.0', 'CameraAdjustSpeed = 0.1', 'EnforceMaxCameraHeight = Yes',
        'KeyboardScrollSpeedFactor = 0.5', 'KeyboardDefaultScrollSpeedFactor = 0.5',
        'KeyboardCameraRotateSpeed = 0.1',
        'DefaultStructureRubbleHeight = 8.0', 'SellPercentage = 50%',
        'ShellMapName = Maps\\TestShell\\TestShell.map', 'ShellMapOn = Yes', 'MoveHintName = TestMoveHint', 'PlayIntro = %s' % ('Yes' if SOUND else 'No'),
        'DefaultStartingCash = %d' % (9000 if RICH else 5000),
        'ShroudColor = R:0 G:0 B:0', 'ClearAlpha = 255', 'FogAlpha = 127', 'ShroudAlpha = 0',
        'PowerBarBase = 7', 'PowerBarIntervals = 3.0', 'PowerBarYellowRange = 5',
        'UnlookPersistDuration = 100', 'GroupSelectMinSelectSize = 5', 'MaxUnitSelectSounds = 8',
        'CameraAudibleRadius = 500.0', 'MaxShakeIntensity = 10.0', 'MaxShakeRange = 150.0',
        'MaxShellScreens = 8')
    if BATTLE_PLANS:
        add('WeaponBonus = BATTLEPLAN_BOMBARDMENT DAMAGE 120%', 'WeaponBonus = BATTLEPLAN_SEARCHANDDESTROY RANGE 120%')
    lines.append('End\n')
    return '\n'.join(lines)


SOUND = False  # --sound: sounds at weapons and headquarters, the audio and video INI files (gen_sound.py)


def weapons():
    out = [header('Weapon')]
    fire = {'TestRifle': 'FX_TestGunFire', 'TestCannon': 'FX_TestMuzzleLight' if ATTACHED else 'FX_TestCannonFire'} if RICH else {}
    for name, dmg, rng, delay, dtype in (('TestRifle', 14, 100, 500, 'SMALL_ARMS'), ('TestCannon', 60, 140, 1000, 'ARMOR_PIERCING')) + (
            (('TestLightGun', 8, 120, 250, 'SMALL_ARMS'),) if RICH else ()):
        out.append('''Weapon %(n)s
  PrimaryDamage = %(d)d.0
  PrimaryDamageRadius = 0.0
  AttackRange = %(r)d.0
  DamageType = %(t)s
  DeathType = NORMAL
  WeaponSpeed = 999999.0
  DelayBetweenShots = %(dl)d
  ClipSize = 0
  ClipReloadTime = 0
  AcceptableAimDelta = 30
  FireFX = %(fx)s
%(l)s%(s)sEnd
''' % dict(n=name, d=dmg, r=rng, dl=delay, t=dtype, fx=fire.get(name, 'FX_TestGunFire' if RICH else 'FX_TestMuzzleLight'),
           l='  LaserName = TestLaserBeam\n  LaserBoneName = BARREL01\n' if ATTACHED and name == 'TestCannon' else '',
           s='  FireSound = TestShot\n' if SOUND else ''))
    if RICH:
        out.append(rich_weapons())
    if VARIETY:
        # tower (turns on the spot, so any aim is fine), aircraft gun, anti-air gun (air targets only)
        beam = '  AcceptableAimDelta = 15\n  LaserName = TestLaserBeam\n  LaserBoneName = MUZZLE\n'
        guns = (('TestTowerGun', 40, 160, 800, '  AcceptableAimDelta = 15\n'), ('TestTowerBeam', 40, 160, 800, beam)) if rich('Tower') else (
            ('TestTowerGun', 40, 160, 800, '  AcceptableAimDelta = 180\n'),)
        for name, dmg, rng, delay, extra in guns + (
                                                    ('TestRotorGun', 18, 110, 500, '  AcceptableAimDelta = 30\n'),
                                                    ('TestFlak', 35, 200, 500, '  AcceptableAimDelta = 30\n  AntiAirborneVehicle = Yes\n  AntiGround = No\n')):
            out.append('''Weapon %s
  PrimaryDamage = %d.0
  PrimaryDamageRadius = 0.0
  AttackRange = %d.0
  DamageType = ARMOR_PIERCING
  DeathType = NORMAL
  WeaponSpeed = 999999.0
  DelayBetweenShots = %d
  ClipSize = 0
  ClipReloadTime = 0
%s  FireFX = %s
End
''' % (name, dmg, rng, delay, extra, 'FX_TestMuzzleLight' if not RICH else 'FX_TestLaserFire' if name == 'TestTowerBeam' else
                'FX_TestCannonFire' if name == 'TestTowerGun' else 'FX_TestGunFire'))
    if AIRFIELD:
        out.append('''Weapon TestJetMissile
  PrimaryDamage = 120.0
  PrimaryDamageRadius = 0.0
  AttackRange = 200.0
  DamageType = EXPLOSION
  DeathType = EXPLODED
  WeaponSpeed = 999999.0
  DelayBetweenShots = 300
  ClipSize = 4
  ClipReloadTime = 4000
  AutoReloadsClip = RETURN_TO_BASE
  AntiAirborneVehicle = Yes
  AntiGround = Yes
  AcceptableAimDelta = 30
  FireFX = FX_TestMuzzleLight
End
''')
    for name, damage in (('Strike', 400),) * STRIKE + (('Barrage', 120),) * SCIENCES:
        out.append('''Weapon Test%s
  PrimaryDamage = %d.0
  PrimaryDamageRadius = 120.0
  RadiusDamageAffects = ALLIES ENEMIES NEUTRALS
  AttackRange = 99999.0
  DamageType = EXPLOSION
  DeathType = EXPLODED
  WeaponSpeed = 999999.0
  DelayBetweenShots = 1000
End
''' % (name, damage))
    # the boat hits without damage: a light and a scorch mark on the water around its target
    out.append('''Weapon TestBoatGun
  PrimaryDamage = 1.0
  PrimaryDamageRadius = 0.0
  AttackRange = 160.0
  DamageType = EXPLOSION
  DeathType = EXPLODED
  WeaponSpeed = 150.0
  ProjectileObject = TestShell
  DelayBetweenShots = 1500
  ClipSize = 0
  ClipReloadTime = 0
  AcceptableAimDelta = 180
  AntiAirborneVehicle = Yes
  AntiGround = Yes
  ProjectileDetonationFX = FX_TestShellHit
End
''')
    # looked up by the AI at start
    for name, dmg in (('VehicleCrashesIntoBuildingWeapon', 100), ('VehicleCrashesIntoNonBuildingWeapon', 50)):
        out.append('''Weapon %s
  PrimaryDamage = %d.0
  PrimaryDamageRadius = 5.0
  AttackRange = 1.0
  DamageType = CRUSH
  DeathType = CRUSHED
  WeaponSpeed = 999999.0
  DelayBetweenShots = 1000
End
''' % (name, dmg))
    return '\n'.join(out)


def rich_weapons():
    """Weapons with projectiles: a missile per side that follows its target, and a howitzer shell on a high arc."""
    out = []
    for side in 'AB':
        out.append('''Weapon TestRocket%s
  PrimaryDamage = 55.0
  PrimaryDamageRadius = 5.0
  AttackRange = 150.0
  MinimumAttackRange = 20.0
  DamageType = EXPLOSION
  DeathType = EXPLODED
  WeaponSpeed = 260.0
  ProjectileObject = TestMissile%s
  ProjectileExhaust = TestMissileTrail
  ProjectileDetonationFX = FX_TestImpact
  RadiusDamageAffects = ENEMIES NEUTRALS
  ProjectileCollidesWith = STRUCTURES
  AntiAirborneVehicle = Yes
  AntiGround = Yes
  DelayBetweenShots = 1500
  ClipSize = 0
  ClipReloadTime = 0
  AcceptableAimDelta = 20
  FireFX = FX_TestMissileFire
End
''' % (side, side))
    out.append('''Weapon TestHowitzer
  PrimaryDamage = 90.0
  PrimaryDamageRadius = 12.0
  SecondaryDamage = 35.0
  SecondaryDamageRadius = 28.0
  AttackRange = 260.0
  MinimumAttackRange = 80.0
  ScatterRadius = 10.0
  DamageType = EXPLOSION
  DeathType = EXPLODED
  WeaponSpeed = 220.0
  ProjectileObject = TestArtilleryShell
  ProjectileDetonationFX = FX_TestBlast
  RadiusDamageAffects = ENEMIES NEUTRALS
  ProjectileCollidesWith = STRUCTURES
  DelayBetweenShots = 3000
  ClipSize = 0
  ClipReloadTime = 0
  AcceptableAimDelta = 5
  MinTargetPitch = 0
  MaxTargetPitch = 70
  FireFX = FX_TestHowitzerFire
End
''')
    return '\n'.join(out)


def armor():
    return header('Armor') + '''Armor DefaultArmor
  Armor = DEFAULT 100%
End

Armor TestStructureArmor
  Armor = DEFAULT 100%
  Armor = SMALL_ARMS 60%
End

Armor TestUnitArmor
  Armor = DEFAULT 100%
  Armor = SMALL_ARMS 70%
End
'''


def locomotor():
    # body motion: pitching when it accelerates, rolling in curves, bouncing at speed
    body = '''  AccelerationPitchLimit = 8
  DecelerationPitchLimit = 8
  BounceAmount = 60
  PitchStiffness = 0.1
  RollStiffness = 0.1
  PitchDamping = 0.9
  RollDamping = 0.9
  ForwardAccelerationPitchFactor = 0.6
  LateralAccelerationRollFactor = 0.4
''' if SUSPENSION else ''
    wheels = '''  HasSuspension = Yes
  FrontWheelTurnAngle = 25
  MaximumWheelExtension = -1.0
  MaximumWheelCompression = 1.0
''' if SUSPENSION else ''
    return header('Locomotor') + '''Locomotor TestBoatLocomotor
  Surfaces = WATER
  Speed = 40
  SpeedDamaged = 40
  TurnRate = 40
  Acceleration = 30
  Braking = 30
  MinTurnSpeed = 5
  ZAxisBehavior = SEA_LEVEL
  Appearance = HOVER
  AllowAirborneMotiveForce = Yes
End

Locomotor TestInfantryLocomotor
  Surfaces = GROUND
  Speed = 60
  SpeedDamaged = 20
  TurnRate = 240
  Acceleration = 100
  Braking = 100
  MinTurnSpeed = 0
  ZAxisBehavior = NO_Z_MOTIVE_FORCE
  Appearance = TWO_LEGS
  StickToGround = Yes
End

Locomotor TestVehicleLocomotor
  Surfaces = GROUND
  Speed = 80
  SpeedDamaged = 25
  TurnRate = 120
  Acceleration = 60
  Braking = 80
  MinTurnSpeed = 5
  ZAxisBehavior = NO_Z_MOTIVE_FORCE
  Appearance = TREADS
  StickToGround = Yes
''' + body + '''End

Locomotor TestTruckLocomotor
  Surfaces = GROUND
  Speed = 100
  SpeedDamaged = 30
  TurnRate = 120
  Acceleration = 60
  Braking = 80
  MinTurnSpeed = 5
  ZAxisBehavior = NO_Z_MOTIVE_FORCE
  Appearance = FOUR_WHEELS
  StickToGround = Yes
''' + body + wheels + '''End
''' + ('''
Locomotor TestFlyerLocomotor
  Surfaces = AIR
  Speed = 120
  SpeedDamaged = 60
  TurnRate = 180
  Acceleration = 80
  Lift = 120
  LiftDamaged = 60
  Braking = 80
  MinTurnSpeed = 0
  PreferredHeight = 60
  PreferredHeightDamping = 0.5
  ZAxisBehavior = SURFACE_RELATIVE_HEIGHT
  Appearance = HOVER
  AllowAirborneMotiveForce = Yes
End
''' if VARIETY else '') + ('''
Locomotor TestJetLocomotor
  Surfaces = AIR
  Speed = 180
  SpeedDamaged = 180
  MinSpeed = 60
  TurnRate = 180
  Acceleration = 180
  Lift = 180
  LiftDamaged = 180
  Braking = 50
  MinTurnSpeed = 60
  PreferredHeight = 100
  AirborneTargetingHeight = 30
  PreferredHeightDamping = 0.7
  ZAxisBehavior = SURFACE_RELATIVE_HEIGHT
  Appearance = WINGS
  AllowAirborneMotiveForce = Yes
End

Locomotor TestCopterLocomotor
  Surfaces = AIR
  Speed = 100
  SpeedDamaged = 100
  TurnRate = 180
  Acceleration = 80
  Lift = 120
  LiftDamaged = 120
  Braking = 80
  MinTurnSpeed = 0
  PreferredHeight = 60
  PreferredHeightDamping = 0.5
  AirborneTargetingHeight = 30
  ZAxisBehavior = SURFACE_RELATIVE_HEIGHT
  Appearance = HOVER
  AllowAirborneMotiveForce = Yes
End
''' if AIRFIELD else '') + ('''
Locomotor TestMissileLocomotor
  Surfaces = AIR
  Speed = 260
  MinSpeed = 120
  Acceleration = 500
  TurnRate = 540
  MaxThrustAngle = 60
  Braking = 0
  AllowAirborneMotiveForce = Yes
  ZAxisBehavior = NO_Z_MOTIVE_FORCE
  Appearance = THRUST
End
''' if RICH else '')


def upgrades_sciences():
    return header('Upgrade') + '''Upgrade DefaultUpgrade
  Type = PLAYER
  BuildTime = 1.0
  BuildCost = 0
End

Upgrade Upgrade_TestArmor
  Type = PLAYER
  BuildTime = 10.0
  BuildCost = 300
  DisplayName = UPGRADE:TestArmor
  ButtonImage = Icon_Generic
End

Upgrade Upgrade_TestRadar
  Type = OBJECT
  BuildTime = 0.0
  BuildCost = 0
  DisplayName = UPGRADE:TestRadar
End
'''


def science():
    return header('Science') + '''Science SCIENCE_TestRank1
  PrerequisiteSciences = None
  SciencePurchasePointCost = 0
  IsGrantable = No
End
''' + (''.join('''
Science SCIENCE_Test%s
  PrerequisiteSciences = SCIENCE_TestRank1
  SciencePurchasePointCost = 1
  IsGrantable = Yes
End
''' % n for n in ('Barrage', 'Repair')) if SCIENCES else '')


def rank():
    out = [header('Rank')]
    points = [0, 100, 300, 600, 1000]
    for i, p in enumerate(points, 1):
        out.append('Rank %d\n  RankName = RANK:%d\n  SkillPointsNeeded = %d\n  SciencePurchasePointsGranted = %d\nEnd\n' % (i, i, p, 0 if i == 1 else 1))
    return '\n'.join(out)


def special_power():
    return header('SpecialPower') + '''SpecialPower DefaultSpecialPower
  Enum = SPECIAL_DAISY_CUTTER
  ReloadTime = 60000
  PublicTimer = No
End
''' + ('''
SpecialPower TestStrikePower
  Enum = SPECIAL_SCUD_STORM
  ReloadTime = 60000
  PublicTimer = No
  RadiusCursorRadius = 120
End
''' if STRIKE else '') + ('''
SpecialPower TestBattlePlanPower
  Enum = SPECIAL_CHANGE_BATTLE_PLANS
  ReloadTime = 30000
  PublicTimer = No
End
''' if BATTLE_PLANS else '') + (''.join('''
SpecialPower Test%sPower
  Enum = %s
  ReloadTime = %d
  RequiredScience = SCIENCE_Test%s
  PublicTimer = No
  RadiusCursorRadius = 120
End
''' % (n, e, r, n) for n, e, r in (('Barrage', 'SPECIAL_ARTILLERY_BARRAGE', 120000), ('Repair', 'SPECIAL_REPAIR_VEHICLES', 60000))) if SCIENCES else '')


MP_COLORS = [('Blue', (60, 110, 200)), ('Red', (200, 80, 60)), ('Green', (60, 170, 80)), ('Yellow', (220, 200, 60)),
             ('Orange', (230, 130, 40)), ('Purple', (150, 70, 170)), ('Cyan', (60, 190, 200)), ('Grey', (150, 150, 150))]


def multiplayer():
    colors = MP_COLORS
    out = [header('MultiplayerSettings'), '''MultiplayerSettings
  StartCountdownTimer = 5
  MaxBeaconsPerPlayer = 3
  UseShroud = No
  ShowRandomPlayerTemplate = Yes
  ShowRandomStartPos = Yes
  ShowRandomColor = Yes
End
''']
    for name, (r, g, b) in colors:
        out.append('MultiplayerColor Color%s\n  TooltipName = COLOR:%s\n  RGBColor = R:%d G:%d B:%d\n  RGBNightColor = R:%d G:%d B:%d\nEnd\n'
                   % (name, name, r, g, b, r // 2, g // 2, b // 2))
    out.append('MultiplayerStartingMoneyChoice\n  Value = %d\n  Default = Yes\nEnd\n' % (9000 if RICH else 5000))
    return '\n'.join(out)


def player_templates():
    out = [header('PlayerTemplate')]
    for side, tmpl, disp, colour in SIDES:
        out.append('''PlayerTemplate %(t)s
  Side = %(s)s
  BaseSide = %(s)s
  PlayableSide = Yes
  DisplayName = SIDE:%(s)s
  StartMoney = 0
  PreferredColor = R:%(r)d G:%(g)d B:%(b)d
  StartingBuilding = %(s)sHeadquarters
  StartingUnit0 = %(s)sDozer
  StartingUnit1 = %(s)sCollector
  StartingUnit2 = %(s)sRifleman
  IntrinsicSciences = SCIENCE_TestRank1
  IntrinsicSciencePurchasePoints = %(points)d
  LoadScreenImage = TestLoadScreen
  ScoreScreenImage = TestLoadScreen
  SideIconImage = Icon_Side_%(s)s
  EnabledImage = Icon_Side_%(s)s
  HeadWaterMark = Icon_Side_%(s)s
  FlagWaterMark = Icon_Side_%(s)s
  ArmyTooltip = TOOLTIP:%(s)s
  Features = FEATURES:%(s)s
  SpecialPowerShortcutCommandSet = %(s)sShortcutCommandSet
  SpecialPowerShortcutWinName = GenPowersShortcutBar.wnd
  SpecialPowerShortcutButtonCount = 10
%(beacon)s%(tank)sEnd
''' % dict(tank='  StartingUnit3 = %sTank\n' % side if SUSPENSION else '', t=tmpl, s=side, points=2 if SCIENCES else 0, r=colour[0], g=colour[1], b=colour[2], beacon='  BeaconName = %sBeacon\n' % side if BEACONS else ''))
    out.append('''PlayerTemplate FactionObserver
  Side = Observer
  BaseSide = Observer
  PlayableSide = No
  DisplayName = SIDE:Observer
  IsObserver = Yes
  StartMoney = 0
  PreferredColor = R:255 G:255 B:255
End

PlayerTemplate FactionCivilian
  Side = Civilian
  BaseSide = Civilian
  PlayableSide = No
  DisplayName = SIDE:Civilian
  StartMoney = 0
  PreferredColor = R:180 G:180 B:180
End
''')
    return '\n'.join(out)


def superweapon_build_list(side):
    out = ''
    # the bunker stands from the start: a team ordered into the nearest building does not wait for one under construction
    for part, x, y in (('Laboratory', -90, -20), ('Bunker', 0, -95)) if RICH else ():
        out += '''    Structure %(s)s%(p)s
      Name = %(s)s%(p)s
      Location = X:%(x)d Y:%(y)d
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = %(b)s
      AutomaticallyBuild = Yes
    End
''' % dict(s=side, p=part, x=x, y=y, b='Yes' if part == 'Bunker' else 'No')
    if REBUILD:
        out += '''    Structure %(s)sOutpost
      Name = %(s)sOutpost
      Location = X:60 Y:-90
      Rebuilds = 3
      Angle = 0
      InitiallyBuilt = Yes
      AutomaticallyBuild = Yes
    End
''' % dict(s=side)
    if VARIETY and TOWER_SCRIPT:
        # five tower places around the base; the script SKIRMISH_BUILD_BUILDING builds them
        for k, (x, y) in enumerate(((140, 0), (0, 140), (-140, 0), (0, -140), (100, 100))):
            out += '''    Structure %(s)sTower
      Name = %(s)sTower%(k)d
      Location = X:%(x)d Y:%(y)d
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = No
      AutomaticallyBuild = Yes
    End
''' % dict(s=side, k=k + 1, x=x, y=y)
    if not SUPERWEAPON:
        return out
    for k, (x, y) in enumerate(((-70, -90), (90, -90))):
        out += '''    Structure %(s)sSuperweapon
      Name = %(s)sSuperweapon%(k)d
      Location = X:%(x)d Y:%(y)d
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = No
      AutomaticallyBuild = Yes
    End
''' % dict(s=side, k=k + 1, x=x, y=y)
    return out


def ai_data():
    out = [header('AIData'), '''AIData
  StructureSeconds = 1.0
  TeamSeconds = 2.0
  Wealthy = 5000
  Poor = 1500
  ForceIdleMSEC = 1000
  StructuresWealthyRate = 1.5
  TeamsWealthyRate = 1.5
  StructuresPoorRate = 0.6
  TeamsPoorRate = 0.6
  TeamResourcesToStart = 0.1
  GuardInnerModifierAI = 1.1
  GuardOuterModifierAI = 1.333
  GuardInnerModifierHuman = 1.8
  GuardOuterModifierHuman = 2.2
  GuardChaseUnitsDuration = 10000
  GuardEnemyScanRate = 500
  GuardEnemyReturnScanRate = 1000
  SkirmishGroupFudgeDistance = 20.0
  RepulsedDistance = 100.0
  EnableRepulsors = No
  AlertRangeModifier = 0.5
  AggressiveRangeModifier = 1.5
  ForceSkirmishAI = Yes
  RotateSkirmishBases = No
  AttackUsesLineOfSight = No
  AttackIgnoreInsignificantBuildings = No
  AttackPriorityDistanceModifier = 100.0
  MaxRecruitRadius = 500.0
  SkirmishBaseDefenseExtraDistance = 100.0
  WallHeight = 0.0
  MinInfantryForGroup = 3
  MinVehiclesForGroup = 3
  MinDistanceForGroup = 100.0
  DistanceRequiresGroup = 200.0
  MinClumpDensity = 0.5
  InfantryPathfindDiameter = 6
  VehiclePathfindDiameter = 6
  RebuildDelayTimeSeconds = 10
  SupplyCenterSafeRadius = 250.0
  AIDozerBoredRadiusModifier = 2.0
  AICrushesInfantry = No
  MaxRetaliationDistance = 210.0
  RetaliationFriendsRadius = 120.0
''']
    for side, tmpl, disp, colour in SIDES:
        out.append('''  SideInfo %(s)s
    ResourceGatherersEasy = 1
    ResourceGatherersNormal = 1
    ResourceGatherersHard = 2
    BaseDefenseStructure1 = %(s)s%(d)s
%(k)s  End
''' % dict(s=side, d='Tower' if VARIETY else 'Barracks', k='''    SkillSet1
      Science SCIENCE_TestRepair
      Science SCIENCE_TestBarrage
    End
    SkillSet2
      Science SCIENCE_TestBarrage
      Science SCIENCE_TestRepair
    End
''' if SCIENCES else ''))
    for side, tmpl, disp, colour in SIDES:
        # The first entry must be the command center (positions of the others are relative to it).
        out.append('''  SkirmishBuildList %(s)s
    Structure %(s)sHeadquarters
      Name = %(s)sHeadquarters
      Location = X:0 Y:0
      Rebuilds = 0
      Angle = 0
      InitiallyBuilt = Yes
      AutomaticallyBuild = No
    End
    Structure %(s)sPowerPlant
      Name = %(s)sPowerPlant
      Location = X:90 Y:20
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = Yes
      AutomaticallyBuild = Yes
    End
    Structure %(s)sBarracks
      Name = %(s)sBarracks
      Location = X:20 Y:100
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = Yes
      AutomaticallyBuild = Yes
    End
    Structure %(s)sFactory
      Name = %(s)sFactory
      Location = X:-90 Y:60
      Rebuilds = 1
      Angle = 0
      InitiallyBuilt = Yes
      AutomaticallyBuild = Yes
    End
%(sw)s  End
''' % dict(s=side, sw=superweapon_build_list(side)))
    out.append('End\n')
    return '\n'.join(out)


def crate():
    return header('CrateData') + '''CrateData TestMoneyCrate
  CreationChance = 0.0
  KilledByType = None
End
'''


def damage_fx():
    return header('DamageFX') + 'DamageFX TestStructureDamageFX\nEnd\n\nDamageFX TestUnitDamageFX\nEnd\n'


def beacon_smoke():
    # BeaconClientUpdate looks up BeaconSmoke<player colour RRGGBB>, falling back to BeaconSmokeFFFFFF
    out = []
    for rgb in [c for _, c in MP_COLORS] + [(255, 255, 255)]:
        out.append('''ParticleSystem BeaconSmoke%02X%02X%02X
  Priority = ALWAYS_RENDER
  IsOneShot = No
  Shader = ALPHA
  Type = PARTICLE
  ParticleName = testsmoke.tga
  Lifetime = 30.00 30.00
  SystemLifetime = 0
  Size = 4.00 4.00
  Alpha1 = 0.80 0.80 0
  Alpha2 = 0.00 0.00 30
  Color1 = R:%d G:%d B:%d 0
  BurstDelay = 10.00 10.00
  BurstCount = 1.00 1.00
  DriftVelocity = X:0.00 Y:0.00 Z:1.00
  VelocityType = SPHERICAL
  VelSpherical = 0.00 0.00
  VolumeType = POINT
End
''' % (rgb[0], rgb[1], rgb[2], rgb[0], rgb[1], rgb[2]))
    return '\n'.join(out)


# --partikel: the structures emit the kinds of particle systems that no shot starts (more_particles)
PARTICLES = False
STRUCTURE_PARTICLES = {'Headquarters': ('TestStreak', 'TestHeat'), 'PowerPlant': ('TestWind',),
                       'Barracks': ('TestVolume', 'TestAlphaTest'), 'Factory': ('TestMultiply', 'TestGlow', 'TestCrowd')}


def particle_system(name, shader, kind, texture, at, *lines):
    """A system that runs on without end; at: the emitter relative to its model or bone."""
    return '''ParticleSystem %s
  Priority = ALWAYS_RENDER
  IsOneShot = No
  Shader = %s
  Type = %s
  ParticleName = %s
  SystemLifetime = 0
  VelocityDamping = 1.00 1.00
  SizeRateDamping = 1.00 1.00
  AngularDamping = 1.00 1.00
  VolumeType = LINE
  VolLineStart = X:%.2f Y:%.2f Z:%.2f
  VolLineEnd = X:%.2f Y:%.2f Z:%.2f
%s
End
''' % ((name, shader, kind, texture) + at + at + ('\n'.join('  ' + line for line in lines),))


def attached_particles():
    """A glow of short-lived particles, a streak from the emitter backwards and free smoke, all at a vehicle's bones."""
    here = (0.0, 0.0, 0.0)
    return '\n' + '\n'.join((
        particle_system('TestFlare', 'ADDITIVE', 'PARTICLE', 'testsmoke.tga', here,
                        'Lifetime = 3.00 3.00', 'Size = 6.00 6.00', 'Alpha1 = 1.00 1.00 0', 'Color1 = R:255 G:220 B:120 0',
                        'BurstDelay = 0.00 0.00', 'BurstCount = 1.00 1.00', 'VelocityType = NONE'),
        particle_system('TestContrail', 'ALPHA', 'STREAK', 'testsmoke.tga', here,
                        'Lifetime = 40.00 40.00', 'Size = 1.50 1.50', 'Alpha1 = 1.00 1.00 0', 'Alpha2 = 0.00 0.00 40',
                        'Color1 = R:80 G:160 B:255 0', 'BurstDelay = 0.00 0.00', 'BurstCount = 1.00 1.00', 'VelocityType = NONE'),
        particle_system('TestExhaust', 'ALPHA', 'PARTICLE', 'testsmoke.tga', here,
                        'Lifetime = 30.00 30.00', 'Size = 2.00 2.00', 'SizeRate = 0.10 0.10', 'Alpha1 = 0.80 0.80 0', 'Alpha2 = 0.00 0.00 30',
                        'Color1 = R:80 G:80 B:80 0', 'BurstDelay = 1.00 1.00', 'BurstCount = 1.00 1.00',
                        'DriftVelocity = X:0.00 Y:0.00 Z:0.20', 'VelocityType = NONE')))


def laser_beam():
    return '''Object TestLaserBeam
  KindOf = IMMOBILE
  Draw = W3DLaserDraw ModuleTag_Draw
    NumBeams = 2
    InnerBeamWidth = 0.8
    InnerColor = R:255 G:255 B:255 A:250
    OuterBeamWidth = 2.5
    OuterColor = R:255 G:0 B:0 A:150
    Texture = exlaser.tga
    ScrollRate = -1.0
    Tile = Yes
    TilingScalar = 0.25
  End
  ClientUpdate = LaserUpdate ModuleTag_Laser
    MuzzleParticleSystem = TestFlare
    TargetParticleSystem = TestFlare
  End
  Body = InactiveBody ModuleTag_Body
  End
  Behavior = DeletionUpdate ModuleTag_Deletion
    MinLifetime = 900
    MaxLifetime = 900
  End
End
'''


def more_particles():
    """A streak longer than one chunk of the streak renderer (129 points), heat haze (texture name SMUD...), volume,
    additive, multiplied and alpha tested particles, smoke that moves by drift and wind only, and a system of some 900
    turning particles from a hollow box. All run on without end, from a point beside or above the structure."""
    system = particle_system
    return '\n' + '\n'.join((
        system('TestStreak', 'ALPHA', 'STREAK', 'testsmoke.tga', (-40.0, -40.0, 30.0),
               'Lifetime = 200.00 200.00', 'Size = 3.00 3.00', 'SizeRate = 0.02 0.02', 'Gravity = 0.004',
               'Alpha1 = 1.00 1.00 0', 'Alpha2 = 0.70 0.70 200', 'Color1 = R:255 G:40 B:40 0', 'Color2 = R:40 G:255 B:40 100',
               'Color3 = R:40 G:40 B:255 200', 'BurstDelay = 0.00 0.00', 'BurstCount = 1.00 1.00', 'VelocityType = ORTHO',
               'VelOrthoX = 0.60 0.60', 'VelOrthoY = -0.20 -0.20', 'VelOrthoZ = 0.40 0.40'),
        system('TestHeat', 'ALPHA', 'PARTICLE', 'SMUDGE.tga', (0.0, -32.0, 8.0),
               'Lifetime = 60.00 60.00', 'Size = 20.00 20.00', 'Alpha1 = 1.00 1.00 0', 'Alpha2 = 1.00 1.00 60',
               'Color1 = R:255 G:255 B:255 0', 'BurstDelay = 6.00 6.00', 'BurstCount = 1.00 1.00',
               'DriftVelocity = X:0.00 Y:0.00 Z:0.50', 'VelocityType = SPHERICAL', 'VelSpherical = 0.10 0.30'),
        system('TestWind', 'ALPHA', 'PARTICLE', 'testsmoke.tga', (0.0, 0.0, 30.0),
               'Lifetime = 90.00 90.00', 'Size = 5.00 5.00', 'Alpha1 = 0.80 0.80 0', 'Alpha2 = 0.00 0.00 90',
               'Color1 = R:90 G:200 B:90 0', 'BurstDelay = 3.00 3.00', 'BurstCount = 1.00 1.00',
               'DriftVelocity = X:0.40 Y:0.00 Z:0.40', 'VelocityType = NONE', 'WindMotion = Circular',
               'WindAngleChangeMin = 0.05', 'WindAngleChangeMax = 0.05'),
        system('TestVolume', 'ALPHA', 'VOLUME_PARTICLE', 'testsmoke.tga', (0.0, 30.0, 25.0),
               'Lifetime = 60.00 60.00', 'Size = 12.00 12.00', 'Alpha1 = 0.30 0.30 0', 'Alpha2 = 0.00 0.00 60',
               'Color1 = R:200 G:200 B:120 0', 'BurstDelay = 8.00 8.00', 'BurstCount = 1.00 1.00',
               'VelocityType = SPHERICAL', 'VelSpherical = 0.20 0.40'),
        system('TestAlphaTest', 'ALPHA_TEST', 'PARTICLE', 'testsmoke.tga', (0.0, -30.0, 20.0),
               'Lifetime = 60.00 60.00', 'Size = 4.00 6.00', 'Alpha1 = 1.00 1.00 0', 'Color1 = R:200 G:150 B:100 0',
               'BurstDelay = 4.00 4.00', 'BurstCount = 1.00 1.00', 'Gravity = 0.02', 'VelocityType = SPHERICAL',
               'VelSpherical = 0.30 0.60'),
        system('TestMultiply', 'MULTIPLY', 'PARTICLE', 'testring.tga', (15.0, -35.0, 12.0),
               'Lifetime = 60.00 60.00', 'Size = 10.00 10.00', 'Alpha1 = 1.00 1.00 0', 'Color1 = R:250 G:120 B:120 0',
               'Color2 = R:255 G:255 B:255 60', 'BurstDelay = 20.00 20.00', 'BurstCount = 1.00 1.00',
               'VelocityType = SPHERICAL', 'VelSpherical = 0.20 0.40'),
        system('TestGlow', 'ADDITIVE', 'PARTICLE', 'testring.tga', (-10.0, -45.0, 10.0),
               'Lifetime = 40.00 40.00', 'Size = 6.00 6.00', 'Alpha1 = 1.00 1.00 0', 'Color1 = R:255 G:140 B:40 0',
               'Color2 = R:0 G:0 B:0 40', 'BurstDelay = 5.00 5.00', 'BurstCount = 1.00 1.00',
               'VelocityType = SPHERICAL', 'VelSpherical = 0.20 0.40'),
        system('TestCrowd', 'ALPHA', 'PARTICLE', 'testsmoke.tga', (0.0, 0.0, 0.0),
               'Lifetime = 90.00 90.00', 'Size = 2.00 2.00', 'SizeRate = 0.02 0.02', 'AngleZ = 0.00 6.28',
               'AngularRateZ = -0.05 0.05', 'Alpha1 = 0.90 0.90 0', 'Alpha2 = 0.20 0.20 90',
               'Color1 = R:240 G:240 B:80 0', 'Color2 = R:200 G:60 B:200 90', 'BurstDelay = 0.00 0.00',
               'BurstCount = 10.00 10.00', 'DriftVelocity = X:0.00 Y:0.00 Z:0.60', 'VelocityType = NONE',
               'VolumeType = BOX', 'VolBoxHalfSize = X:25.00 Y:25.00 Z:5.00', 'IsHollow = Yes')))


# Fires without end (TestWasserNacht): name of the object and of its particle system -> color
FIRES = {'TestFireOrange': (255, 150, 50), 'TestFireBlue': (70, 130, 255)}


def fires():
    return '\n' + '\n'.join(
        particle_system(name, 'ADDITIVE', 'PARTICLE', 'testglow.tga', (0.0, 0.0, 14.0),
                        'Lifetime = 24.00 24.00', 'Size = 14.00 18.00', 'Alpha1 = 0.80 0.80 0', 'Alpha2 = 0.00 0.00 24',
                        'Color1 = R:%d G:%d B:%d 0' % color, 'BurstDelay = 2.00 2.00', 'BurstCount = 1.00 1.00',
                        'DriftVelocity = X:0.00 Y:0.00 Z:0.40', 'VelocityType = SPHERICAL', 'VelSpherical = 0.05 0.15')
        for name, color in FIRES.items())


def particle_systems():
    # Smoke: translucent camera facing particles (sorted, rotating); ring: additive, lying on the ground.
    return header('ParticleSystem') + (beacon_smoke() + '\n' if BEACONS else '') + '''ParticleSystem TestMuzzleSmoke
  Priority = WEAPON_EXPLOSION
  IsOneShot = No
  Shader = ALPHA
  Type = PARTICLE
  ParticleName = testsmoke.tga
  AngleZ = 0.00 6.28
  AngularRateZ = -0.05 0.05
  AngularDamping = 1.00 1.00
  VelocityDamping = 0.98 0.98
  Gravity = 0.00
  Lifetime = 40.00 70.00
  SystemLifetime = 6
  Size = 3.00 5.00
  StartSizeRate = 0.00 0.00
  SizeRate = 0.15 0.30
  SizeRateDamping = 1.00 1.00
  Alpha1 = 0.00 0.00 0
  Alpha2 = 0.60 0.80 6
  Alpha3 = 0.00 0.00 70
  Color1 = R:220 G:220 B:220 0
  Color2 = R:120 G:120 B:120 60
  ColorScale = 0.00 0.00
  BurstDelay = 1.00 1.00
  BurstCount = 2.00 3.00
  InitialDelay = 0.00 0.00
  DriftVelocity = X:0.00 Y:0.00 Z:0.30
  VelocityType = SPHERICAL
  VelSpherical = 0.20 0.50
  VolumeType = POINT
  IsHollow = No
  IsGroundAligned = No
  IsEmitAboveGroundOnly = No
  IsParticleUpTowardsEmitter = No
End

ParticleSystem TestGroundRing
  Priority = WEAPON_EXPLOSION
  IsOneShot = No
  Shader = ADDITIVE
  Type = PARTICLE
  ParticleName = testring.tga
  AngleZ = 0.00 6.28
  AngularRateZ = 0.02 0.04
  AngularDamping = 1.00 1.00
  VelocityDamping = 1.00 1.00
  Gravity = 0.00
  Lifetime = 25.00 25.00
  SystemLifetime = 1
  Size = 4.00 4.00
  StartSizeRate = 0.00 0.00
  SizeRate = 0.60 0.60
  SizeRateDamping = 1.00 1.00
  Alpha1 = 1.00 1.00 0
  Alpha2 = 0.00 0.00 25
  Color1 = R:255 G:180 B:90 0
  Color2 = R:60 G:30 B:10 25
  ColorScale = 0.00 0.00
  BurstDelay = 1.00 1.00
  BurstCount = 1.00 1.00
  InitialDelay = 0.00 0.00
  DriftVelocity = X:0.00 Y:0.00 Z:0.00
  VelocityType = NONE
  VolumeType = POINT
  IsHollow = No
  IsGroundAligned = Yes
  IsEmitAboveGroundOnly = No
  IsParticleUpTowardsEmitter = No
End
''' + (more_particles() if PARTICLES else '') + (attached_particles() if ATTACHED else '') + (gen_draw.particle_systems() if RICH else '') + fires()


def fx_ocl():
    # Muzzle flash as a dynamic light (W3DDynamicLight): lights the terrain around every shot.
    fx = header('FXList') + '''FXList FX_TestNone
End

FXList FX_TestShellHit
  LightPulse
    Color = R:255 G:200 B:120
    Radius = 50
    IncreaseTime = 0
    DecreaseTime = 500
  End
  TerrainScorch
    Type = RANDOM
    Radius = 14
  End
End

FXList FX_TestMuzzleLight
  LightPulse
    Color = R:255 G:170 B:80
    Radius = 60
    IncreaseTime = 0
    DecreaseTime = 900
  End
  ParticleSystem
    Name = TestMuzzleSmoke
  End
  ParticleSystem
    Name = TestGroundRing
  End
End
'''
    if RICH:
        fx += gen_draw.fx_lists()
    return fx, header('ObjectCreationList') + 'ObjectCreationList OCL_TestNone\nEnd\n\n' + (gen_draw.ocl_lists() if RICH else '') + (
        ''.join('ObjectCreationList OCL_Test%s\n  FireWeapon\n    Weapon = Test%s\n  End\nEnd\n' % (n, n)
                for n in ('Strike',) * STRIKE + ('Barrage',) * SCIENCES))


TRACK_MARKS = False   # track marks also of the box models (generate.py --tracks)


def _draw(model):
    emitters = ''
    if PARTICLES:
        emitters = ''.join('      ParticleSysBone = NONE %s\n' % name for part, names in STRUCTURE_PARTICLES.items()
                           for name in names if model in [model_name(side[0], part) for side in SIDES])
    module, bones, anim = 'W3DModelDraw', '', ''
    if SUSPENSION:
        part = {model_name(side[0], p): p for side in SIDES for p in BONE_MODELS}.get(model)
        if part == 'Collector':
            module = 'W3DTruckDraw'
            bones = ('    LeftFrontTireBone = TIREFL\n    RightFrontTireBone = TIREFR\n    LeftRearTireBone = TIRERL\n'
                     '    RightRearTireBone = TIRERR\n    TireRotationMultiplier = 0.4\n')
        elif part:
            module = 'W3DTankDraw'
            bones = '    TreadAnimationRate = 3.0\n    TreadDriveSpeedFraction = 0.3\n    TreadPivotSpeedFraction = 0.6\n'
        if ATTACHED and part == 'Collector':
            # the two ways a system follows its model: placed once, or put to its bone again with every tick
            module = 'W3DPoliceCarDraw'
            emitters += '      ParticleSysBone = TIREFL TestFlare\n      ParticleSysBone = TIRERR TestContrail\n'
        elif ATTACHED and part == 'Tank':
            bones += '    ParticlesAttachedToAnimatedBones = Yes\n'
            emitters += '      ParticleSysBone = BARREL01 TestFlare\n      ParticleSysBone = TURRET TestContrail\n'
        elif ATTACHED and part:
            emitters += '      ParticleSysBone = NONE TestExhaust\n'
        if part == 'Tank':
            bones += '    InitialRecoilSpeed = 60.0\n    MaxRecoilDistance = 3.0\n    RecoilSettleSpeed = 6.0\n'
            anim += '      Turret = TURRET\n      WeaponRecoilBone = PRIMARY BARREL\n      WeaponFireFXBone = PRIMARY BARREL\n'
    if TRACK_MARKS and model in [model_name(side[0], p) for side in SIDES for p in ('Collector', 'Tank', 'Dozer')]:
        bones += '    TrackMarks = testtrack.tga\n'
    return '''  Draw = %s ModuleTag_Draw
    OkToChangeModelColor = Yes
%s    DefaultConditionState
      Model = %s
%s%s    End
  End
''' % (module, bones, model, anim, emitters)


def rich_draw(side, part):
    """Draw modules of an object with a detailed model."""
    g = gen_draw.gen_models
    model = model_name(side, part)
    if part in g.BUILDINGS:
        return gen_draw.building(model, g.BUILDINGS[part][1], emitters=STRUCTURE_PARTICLES.get(part, ()) if PARTICLES else ())
    if part in g.VEHICLES:
        return gen_draw.vehicle(model, g.VEHICLES[part][1])
    if part in g.SOLDIERS:
        return gen_draw.soldier(model)
    return gen_draw.plain(model, True)


TURRETS = {     # part -> (turn rate, pitch rate, weapon can be raised, idle scan)
    'Tank': (90, 45, True, True), 'Scout': (180, 90, True, True), 'Artillery': (40, 30, True, False), 'Transport': (120, 60, True, True),
    'Flak': (150, 90, True, False), 'Seeker': (120, 0, False, True), 'Tower': (120, 60, True, True)}


def _turret(part):
    turn, pitch, raises, scan = TURRETS[part]
    return ('    Turret\n      TurretTurnRate = %d\n      ControlledWeaponSlots = PRIMARY\n%s%s    End\n') % (
        turn, '      AllowsPitch = Yes\n      TurretPitchRate = %d\n      MinPhysicalPitch = -10\n%s' % (pitch, '      FirePitch = 55\n' if part == 'Artillery' else '') if raises else '',
        '      MinIdleScanAngle = 10\n      MaxIdleScanAngle = 60\n      MinIdleScanInterval = 2000\n      MaxIdleScanInterval = 6000\n      RecenterTime = 5000\n' if scan else '')


def _death(kind, keep=False):
    """What happens to an object with a detailed model when it dies: soldiers fall and sink, structures burn as rubble for
    a while, vehicles burst."""
    if 'INFANTRY' in kind:
        return ('  Behavior = SlowDeathBehavior ModuleTag_Die\n    SinkDelay = 3000\n    SinkRate = 1.5\n    DestructionDelay = 6000\n  End\n')
    if 'STRUCTURE' in kind and not keep:
        return ('  Behavior = SlowDeathBehavior ModuleTag_Die\n    SinkDelay = 6000\n    SinkRate = 3.0\n    DestructionDelay = 9000\n'
                '    FX = INITIAL FX_TestStructureDeath\n    OCL = INITIAL OCL_TestStructureDebris\n  End\n')
    return ('  Behavior = FXListDie ModuleTag_DieFX\n    DeathFX = FX_TestVehicleDeath\n  End\n'
            '  Behavior = CreateObjectDie ModuleTag_DieDebris\n    CreationList = OCL_TestVehicleDebris\n  End\n'
            '  Behavior = DestroyDie ModuleTag_Die\n  End\n')


def _geom_box(major, minor, height):
    return '''  Geometry = BOX
  GeometryMajorRadius = %.1f
  GeometryMinorRadius = %.1f
  GeometryHeight = %.1f
  GeometryIsSmall = No
''' % (major, minor, height)


def _thing(name, side, lines, model, hp, kind, behaviors='', geom='', armor='TestStructureArmor', weapon=None, locomotor=None,
           draw=None, die=None):
    """One Object block; lines: plain header fields."""
    part = name[len(side):] if side and name.startswith(side) else name
    detailed = rich(part) and (part in MODEL_PARTS or part in ('Hole',)) and model != 'TestRock'
    if detailed and part in TURRETS:
        behaviors = behaviors.replace('AIUpdateInterface ModuleTag_AI\n', 'AIUpdateInterface ModuleTag_AI\n' + _turret(part), 1)
    out = ['Object %s' % name]
    out += ['  ' + l for l in lines]
    if RICH and 'INFANTRY' in kind:
        out.append('  TransportSlotCount = 1')      # 0, the default, cannot be carried
    if RICH and part == 'Tank':
        out.append('  CrusherLevel = 2')           # ToppleUpdate asks for more than 1
    out.append('  KindOf = %s' % kind)
    # every object needs a weapon set the engine can find, an empty one for unarmed things
    out.append('  WeaponSet\n    Conditions = None\n%s  End' % ('    Weapon = PRIMARY %s\n' % weapon if weapon else ''))
    out.append('  ArmorSet\n    Conditions = None\n    Armor = %s\n    DamageFX = %s\n  End' % (armor, 'TestStructureDamageFX' if 'STRUCTURE' in kind else 'TestUnitDamageFX'))
    body = 'StructureBody' if 'STRUCTURE' in kind else 'ActiveBody'
    out.append('  Body = %s ModuleTag_Body\n    MaxHealth = %d.0\n    InitialHealth = %d.0\n  End' % (body, hp, hp))
    out.append((draw or (rich_draw(side, part) if detailed else _draw(model))).rstrip('\n'))
    if behaviors:
        out.append(behaviors.rstrip('\n'))
    out.append((die if die is not None else _death(kind, part in ('Outpost', 'Hole')) if detailed else '  Behavior = DestroyDie ModuleTag_Die\n  End').rstrip('\n'))
    if RICH and 'INFANTRY' in kind:
        out.append('  Behavior = SquishCollide ModuleTag_Squish\n  End')
    if RICH:
        out.append('  Shadow = SHADOW_VOLUME')
    if locomotor:
        out.append('  Locomotor = SET_NORMAL %s' % locomotor)
    out.append(geom.rstrip('\n'))
    out.append('End\n')
    return '\n'.join(out)


def _production(exit_at, rally, queue=5, gate=False):
    return ('  Behavior = ProductionUpdate ModuleTag_Production\n    MaxQueueEntries = %d\n' + ('    NumDoorAnimations = 1\n    DoorOpeningTime = 1000\n    DoorWaitOpenTime = 2500\n'
                                                                                                '    DoorCloseTime = 1000\n    ConstructionCompleteDuration = 1500\n' if gate else '') + '  End\n'
            '  Behavior = DefaultProductionExitUpdate ModuleTag_Exit\n    UnitCreatePoint = X:%.1f Y:0.0 Z:0.0\n'
            '    NaturalRallyPoint = X:%.1f Y:0.0 Z:0.0\n  End\n') % (queue, exit_at, rally)


def objects():
    out = [header('Object')]
    if ATTACHED and not RICH:
        out.append(laser_beam())
    for side, tmpl, disp, colour in SIDES:
        s = side
        # the second side is a little sturdier, so that a match has a winner
        edge = 8 if side == SIDES[1][0] else 1
        common = lambda label, cost, time, vis, extra=(): [
            'DisplayName = OBJECT:%s%s' % (s, label), 'Side = %s' % s, 'BuildCost = %d' % cost,
            'BuildTime = %d.0' % time, 'VisionRange = %d.0' % vis, 'ShroudClearingRange = %d.0' % vis,
            'SelectPortrait = Cameo_%s' % model_name(s, label), 'ButtonImage = Cameo_%s' % model_name(s, label)] + list(extra)
        pre = lambda obj: ['Prerequisites\n    Object = %s%s\n  End' % (s, obj)]
        out.append(_thing('%sHeadquarters' % s, s, common('Headquarters', 1000, 20, 300,
                          ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE', 'CommandSet = %sHeadquartersCommandSet' % s]
                          + (['SoundAmbient = TestHum'] if SOUND else [])),
                          model_name(s, 'Headquarters'), 600,
                          'STRUCTURE SELECTABLE IMMOBILE COMMANDCENTER SCORE MP_COUNT_FOR_VICTORY FS_FACTORY FS_SUPPLY_CENTER CAPTURABLE',
                          _production(45, 80) +
                          ('  Behavior = SpecialPowerCreate ModuleTag_PowerCreate\n  End\n' if SCIENCES or BATTLE_PLANS else '') +
                          ('  Behavior = SpecialAbility ModuleTag_Plans\n    SpecialPowerTemplate = TestBattlePlanPower\n  End\n'
                           '  Behavior = BattlePlanUpdate ModuleTag_PlanUpdate\n    SpecialPowerTemplate = TestBattlePlanPower\n'
                           '    BombardmentPlanAnimationTime = 3000\n    HoldTheLinePlanAnimationTime = 3000\n'
                           '    SearchAndDestroyPlanAnimationTime = 3000\n    TransitionIdleTime = 0\n    BattlePlanChangeParalyzeTime = 5000\n'
                           '    HoldTheLinePlanArmorDamageScalar = 0.9\n    SearchAndDestroyPlanSightRangeScalar = 1.2\n'
                           '    ValidMemberKindOf = INFANTRY VEHICLE\n    InvalidMemberKindOf = DOZER HARVESTER\n  End\n' if BATTLE_PLANS else '') +
                          (''.join(
                              '  Behavior = OCLSpecialPower ModuleTag_%s\n    SpecialPowerTemplate = Test%sPower\n    OCL = %s\n'
                              '    CreateLocation = CREATE_AT_LOCATION\n  End\n' % (n, n, o)
                              for n, o in (('Barrage', 'OCL_TestBarrage'), ('Repair', 'OCL_TestNone'))) if SCIENCES else '') +
                          # the headquarters brings the radar of the control bar
                          '  Behavior = GrantUpgradeCreate ModuleTag_GrantRadar\n    UpgradeToGrant = Upgrade_TestRadar\n    ExemptStatus = UNDER_CONSTRUCTION\n  End\n'
                          '  Behavior = RadarUpgrade ModuleTag_RadarUpgrade\n    TriggeredBy = Upgrade_TestRadar\n    DisableProof = Yes\n  End\n'
                          '  Behavior = SupplyCenterCreate ModuleTag_SupplyCreate\n  End\n'
                          '  Behavior = SupplyCenterDockUpdate ModuleTag_Dock\n    NumberApproachPositions = 5\n  End\n',
                          _geom_box(30, 30, 20)))
        out.append(_thing('%sPowerPlant' % s, s, common('PowerPlant', 300, 4, 150,
                          ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE', 'EnergyProduction = 8'] + pre('Headquarters')),
                          model_name(s, 'PowerPlant'), 200,
                          'STRUCTURE SELECTABLE IMMOBILE FS_POWER SCORE MP_COUNT_FOR_VICTORY CAPTURABLE', '', _geom_box(17, 17, 16)))
        out.append(_thing('%sBarracks' % s, s, common('Barracks', 400, 4, 200,
                          ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE', 'EnergyProduction = -2', 'CommandSet = %sBarracksCommandSet' % s] + pre('Headquarters')),
                          model_name(s, 'Barracks'), 250,
                          'STRUCTURE SELECTABLE IMMOBILE FS_BARRACKS SCORE MP_COUNT_FOR_VICTORY CAPTURABLE',
                          _production(30, 60), _geom_box(22, 15, 14)))
        out.append(_thing('%sFactory' % s, s, common('Factory', 600, 5, 200,
                          ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE', 'EnergyProduction = -3', 'CommandSet = %sFactoryCommandSet' % s] + pre('PowerPlant')),
                          model_name(s, 'Factory'), 300,
                          'STRUCTURE SELECTABLE IMMOBILE FS_WARFACTORY SCORE MP_COUNT_FOR_VICTORY CAPTURABLE',
                          _production(36, 70, gate=rich('Factory')), _geom_box(26, 20, 18)))
        if REBUILD:
            out.append(_thing('%sOutpost' % s, s, common('Outpost', 200, 3, 150,
                              ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE'] + pre('Headquarters')),
                              model_name(s, 'Outpost'), 200, 'STRUCTURE SELECTABLE IMMOBILE SCORE',
                              '  Behavior = LifetimeUpdate ModuleTag_Lifetime\n    MinLifetime = 60000\n    MaxLifetime = 60000\n  End\n'
                              + ('  Behavior = RebuildHoleExposeDie ModuleTag_HoleDie\n    HoleName = %sHole\n    HoleMaxHealth = 100.0\n  End\n' % s
                                 if REBUILD_HOLE else ''),
                              _geom_box(10, 10, 10)))
        if REBUILD_HOLE:
            out.append(_thing('%sHole' % s, s, ['DisplayName = OBJECT:%sHole' % s, 'Side = %s' % s, 'EditorSorting = STRUCTURE',
                              'VisionRange = 100.0', 'ShroudClearingRange = 100.0', 'RadarPriority = STRUCTURE'],
                              model_name(s, 'Hole'), 100, 'STRUCTURE SELECTABLE IMMOBILE REBUILD_HOLE',
                              '  Behavior = RebuildHoleBehavior ModuleTag_Hole\n    WorkerObjectName = %sWorker\n'
                              '    WorkerRespawnDelay = 5000\n    HoleHealthRegen%%PerSecond = 10%%\n  End\n' % s,
                              _geom_box(10, 10, 2)))
            out.append(_thing('%sWorker' % s, s, common('Worker', 0, 1, 100, ['RadarPriority = UNIT', 'EditorSorting = VEHICLE']),
                              model_name(s, 'Worker'), 150, 'SELECTABLE VEHICLE DOZER',
                              '  Behavior = DozerAIUpdate ModuleTag_AI\n    RepairHealthPercentPerSecond = 2%\n    BoredTime = 5000\n    BoredRange = 150.0\n  End\n'
                              '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 20.0\n  End\n',
                              _geom_box(8, 5, 6), 'TestUnitArmor', None, 'TestVehicleLocomotor'))
        if SUPERWEAPON:
            out.append(_thing('%sSuperweapon' % s, s, common('Superweapon', 1500, 8, 200,
                              ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE',
                               'EnergyProduction = %d' % SUPERWEAPON_ENERGY, 'MaxSimultaneousOfType = DeterminedBySuperweaponRestriction'] + pre('Factory')),
                              model_name(s, 'Superweapon'), 500,
                              'STRUCTURE SELECTABLE IMMOBILE FS_SUPERWEAPON SCORE MP_COUNT_FOR_VICTORY CAPTURABLE',
                              ('  Behavior = SpecialPowerCreate ModuleTag_PowerCreate\n  End\n'
                               '  Behavior = OCLSpecialPower ModuleTag_Strike\n    SpecialPowerTemplate = TestStrikePower\n    OCL = OCL_TestStrike\n'
                               '    CreateLocation = CREATE_AT_LOCATION\n  End\n') if STRIKE else '', _geom_box(15, 15, 20)))
        out.append(_thing('%sDozer' % s, s, common('Dozer', 150, 2, 120,
                          ['RadarPriority = UNIT', 'EditorSorting = VEHICLE', 'CommandSet = %sDozerCommandSet' % s] + pre('Headquarters')),
                          model_name(s, 'Dozer'), 250, 'SELECTABLE VEHICLE DOZER SCORE',
                          '  Behavior = DozerAIUpdate ModuleTag_AI\n    RepairHealthPercentPerSecond = 2%\n    BoredTime = 5000\n    BoredRange = 150.0\n  End\n'
                          '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 40.0\n  End\n',
                          _geom_box(11, 6, 8), 'TestUnitArmor', None, 'TestVehicleLocomotor'))
        out.append(_thing('%sCollector' % s, s, common('Collector', 200, 2, 120,
                          ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Headquarters')),
                          model_name(s, 'Collector'), 200, 'SELECTABLE VEHICLE HARVESTER SCORE',
                          '  Behavior = SupplyTruckAIUpdate ModuleTag_AI\n    MaxBoxes = 3\n    SupplyCenterActionDelay = 1000\n'
                          '    SupplyWarehouseActionDelay = 500\n    SupplyWarehouseScanDistance = 300.0\n  End\n'
                          '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 40.0\n  End\n',
                          _geom_box(11, 6, 8), 'TestUnitArmor', None, 'TestTruckLocomotor'))
        out.append(_thing('%sRifleman' % s, s, common('Rifleman', 100, 2, 150,
                          ['RadarPriority = UNIT', 'EditorSorting = INFANTRY'] + pre('Barracks')),
                          model_name(s, 'Rifleman'), 100 * edge, 'SELECTABLE INFANTRY CAN_ATTACK SCORE',
                          '  Behavior = AIUpdateInterface ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n  End\n'
                          '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 5.0\n  End\n',
                          '  Geometry = CYLINDER\n  GeometryMajorRadius = 3.0\n  GeometryHeight = 10.0\n  GeometryIsSmall = Yes\n',
                          'TestUnitArmor', 'TestRifle', 'TestInfantryLocomotor'))
        out.append(_thing('%sTank' % s, s, common('Tank', 350, 3, 180,
                          ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Factory')),
                          model_name(s, 'Tank'), 400 * edge, 'SELECTABLE VEHICLE CAN_ATTACK SCORE',
                          '  Behavior = AIUpdateInterface ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n' +
                          ('    Turret\n      TurretTurnRate = 60\n      ControlledWeaponSlots = PRIMARY\n      MinIdleScanAngle = 40\n'
                           '      MaxIdleScanAngle = 120\n      MinIdleScanInterval = 200\n      MaxIdleScanInterval = 400\n    End\n'
                           if SUSPENSION else '') +
                          '  End\n  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 60.0\n  End\n' +
                          ('  Behavior = MaxHealthUpgrade ModuleTag_ArmorHealth\n    TriggeredBy = Upgrade_TestArmor\n    AddMaxHealth = 100.0\n'
                           '    ChangeType = ADD_CURRENT_HEALTH_TOO\n  End\n' + ('  Behavior = SubObjectsUpgrade ModuleTag_ArmorPlates\n    TriggeredBy = Upgrade_TestArmor\n'
                           '    ShowSubObjects = ARMOR01 ARMOR02\n  End\n' if rich('Tank') else '') if RICH else ''),
                          _geom_box(11, 6, 8), 'TestUnitArmor', 'TestCannon', 'TestVehicleLocomotor'))
        if RICH:
            out.append(rich_objects(s, common, pre))
        if VARIETY:
            ai = '  Behavior = AIUpdateInterface ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n  End\n'
            out.append(_thing('%sTower' % s, s, common('Tower', 500, 4, 220,
                              ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE',
                               'MaxSimultaneousOfType = 5'] + pre('Barracks')),
                              model_name(s, 'Tower'), 400, 'STRUCTURE SELECTABLE IMMOBILE FS_BASE_DEFENSE CAN_ATTACK SCORE',
                              ai, _geom_box(8, 8, 20), 'TestStructureArmor', 'TestTowerBeam' if rich('Tower') and s == SIDES[1][0] else 'TestTowerGun'))
            out.append(_thing('%sRadar' % s, s, common('Radar', 400, 4, 220,
                              ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE',
                               'EnergyProduction = -1'] + pre('Barracks')),
                              model_name(s, 'Radar'), 300, 'STRUCTURE SELECTABLE IMMOBILE SCORE',
                              '  Behavior = StealthDetectorUpdate ModuleTag_Detector\n    DetectionRate = 500\n    DetectionRange = 300.0\n  End\n',
                              _geom_box(13, 13, 14)))
            out.append(_thing('%sFlyer' % s, s, common('Flyer', 400, 4, 200,
                              ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Factory')),
                              model_name(s, 'Flyer'), 220, 'SELECTABLE VEHICLE AIRCRAFT CAN_ATTACK SCORE',
                              ai + '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 20.0\n  End\n',
                              _geom_box(10, 4, 6), 'TestUnitArmor', 'TestRotorGun', 'TestFlyerLocomotor'))
            out.append(_thing('%sFlak' % s, s, common('Flak', 300, 3, 200,
                              ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Factory')),
                              model_name(s, 'Flak'), 250, 'SELECTABLE VEHICLE CAN_ATTACK SCORE',
                              ai + '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 50.0\n  End\n',
                              _geom_box(10, 6, 8), 'TestUnitArmor', 'TestFlak', 'TestVehicleLocomotor'))
            out.append(_thing('%sSeeker' % s, s, common('Seeker', 250, 3, 200,
                              ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Factory')),
                              model_name(s, 'Seeker'), 200, 'SELECTABLE VEHICLE CAN_ATTACK SCORE',
                              ai + '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 30.0\n  End\n'
                              '  Behavior = StealthDetectorUpdate ModuleTag_Detector\n    DetectionRate = 500\n    DetectionRange = 200.0\n  End\n',
                              _geom_box(8, 5, 6), 'TestUnitArmor', 'TestRifle', 'TestVehicleLocomotor'))
            out.append(_thing('%sShade' % s, s, common('Shade', 150, 3, 150,
                              ['RadarPriority = UNIT', 'EditorSorting = INFANTRY'] + pre('Barracks')),
                              model_name(s, 'Shade'), 90, 'SELECTABLE INFANTRY CAN_ATTACK SCORE',
                              ai + '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 5.0\n  End\n'
                              '  Behavior = StealthUpdate ModuleTag_Stealth\n    StealthDelay = 2500\n    StealthForbiddenConditions = ATTACKING\n'
                              '    InnateStealth = Yes\n  End\n',
                              '  Geometry = CYLINDER\n  GeometryMajorRadius = 3.0\n  GeometryHeight = 10.0\n  GeometryIsSmall = Yes\n',
                              'TestUnitArmor', 'TestRifle', 'TestInfantryLocomotor'))
        if AIRFIELD:
            out.append(_thing('%sAirfield' % s, s, common('Airfield', 1000, 8, 200,
                              ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE',
                               'EnergyProduction = -1', 'CommandSet = %sAirfieldCommandSet' % s] + pre('Factory')),
                              model_name(s, 'Airfield'), 500, 'STRUCTURE SELECTABLE IMMOBILE FS_AIRFIELD SCORE MP_COUNT_FOR_VICTORY CAPTURABLE',
                              '  Behavior = ProductionUpdate ModuleTag_Production\n    MaxQueueEntries = 5\n  End\n'
                              '  Behavior = ParkingPlaceBehavior ModuleTag_Parking\n    HealAmountPerSecond = 20\n    NumRows = 2\n    NumCols = 2\n'
                              '    ApproachHeight = 50\n    HasRunways = Yes\n    ParkInHangars = No\n  End\n',
                              _geom_box(30, 30, 6)))
            out.append(_thing('%sJet' % s, s, common('Jet', 800, 5, 200,
                              ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Airfield')),
                              model_name(s, 'Jet'), 180, 'SELECTABLE VEHICLE AIRCRAFT CAN_ATTACK SCORE',
                              '  Behavior = JetAIUpdate ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = No\n    TakeoffPause = 500\n    MinHeight = 5\n'
                              '    NeedsRunway = No\n    KeepsParkingSpaceWhenAirborne = Yes\n    TakeoffDistForMaxLift = 0%\n    ReturnToBaseIdleTime = 3000\n  End\n'
                              '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 20.0\n  End\n',
                              '  Locomotor = SET_TAXIING TestVehicleLocomotor\n' + _geom_box(11, 4, 5), 'TestUnitArmor', 'TestJetMissile', 'TestJetLocomotor'))
            out.append(_thing('%sCopter' % s, s, common('Copter', 700, 5, 200,
                              ['RadarPriority = UNIT', 'EditorSorting = VEHICLE'] + pre('Airfield')),
                              model_name(s, 'Copter'), 220, 'SELECTABLE VEHICLE AIRCRAFT PRODUCED_AT_HELIPAD CAN_ATTACK SCORE',
                              '  Behavior = JetAIUpdate ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n    TakeoffPause = 500\n    MinHeight = 5\n'
                              '    NeedsRunway = No\n    KeepsParkingSpaceWhenAirborne = No\n  End\n'
                              '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 20.0\n  End\n',
                              '  Locomotor = SET_TAXIING TestCopterLocomotor\n' + _geom_box(10, 4, 6), 'TestUnitArmor', 'TestRotorGun', 'TestCopterLocomotor'))
    out.append(_thing('TestSupplyPile', '', ['DisplayName = OBJECT:TestSupplyPile', 'EditorSorting = STRUCTURE', 'VisionRange = 50.0'],
                      'TestSupplyPile', 100, 'STRUCTURE IMMOBILE SUPPLY_SOURCE SUPPLY_SOURCE_ON_PREVIEW',
                      '  Behavior = SupplyWarehouseCreate ModuleTag_Create\n  End\n'
                      '  Behavior = SupplyWarehouseDockUpdate ModuleTag_Dock\n    NumberApproachPositions = 3\n'
                      '    StartingBoxes = 60\n    DeleteWhenEmpty = No\n  End\n', _geom_box(13, 13, 15),
                      draw=gen_draw.plain('TestSupplyPile', module='W3DSupplyDraw', more='    SupplyBonePrefix = SUPPLY\n') if rich('SupplyPile') else None,
                      die='  Behavior = DestroyDie ModuleTag_Die\n  End\n'))
    out.append(_thing('TestRock', '', ['DisplayName = OBJECT:TestRock', 'EditorSorting = SHRUBBERY'], 'TestRock', 100,
                      'IMMOBILE OBSTACLE', '', _geom_box(8, 8, 12)))
    out.append('Object RallyPointMarker\n  EditorSorting = MISC_MAN_MADE\n  KindOf = NO_COLLIDE IMMOBILE DRAWABLE_ONLY\n%sEnd\n'
               % _draw('TestRallyMarker'))
    # CreateDebris makes real objects of this template: they need a body (the CRC reads it), physics to fly,
    # a lifetime (the creation list sets it) and something that removes them
    out.append('Object GenericDebris\n  EditorSorting = MISC_MAN_MADE\n  KindOf = NO_COLLIDE\n'
               '  Draw = W3DDebrisDraw ModuleTag_Draw\n  End\n  Body = InactiveBody ModuleTag_Body\n  End\n'
               '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 5.0\n  End\n'
               '  Behavior = LifetimeUpdate ModuleTag_Lifetime\n    MinLifetime = 2000\n    MaxLifetime = 4000\n  End\n'
               '  Behavior = DestroyDie ModuleTag_Die\n  End\n'
               '  Geometry = SPHERE\n  GeometryMajorRadius = 1.0\n  GeometryIsSmall = Yes\nEnd\n')
    out.append(_thing('TestBoat', '', ['DisplayName = OBJECT:TestBoat', 'EditorSorting = VEHICLE', 'VisionRange = 300.0', 'ShroudClearingRange = 300.0'],
                      'TestBoat', 5000, 'SELECTABLE VEHICLE BOAT CAN_ATTACK SCORE',
                      '  Behavior = AIUpdateInterface ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n  End\n'
                      '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 50.0\n  End\n',
                      _geom_box(12, 3.5, 6), 'TestUnitArmor', 'TestBoatGun', 'TestBoatLocomotor'))
    # a tree of the tree buffer (wind, one texture for all trees) and a wire fence with holes
    out.append(_thing('TestTree', '', ['DisplayName = OBJECT:TestTree', 'EditorSorting = SHRUBBERY'], 'TestTree', 100,
                      'SHRUBBERY IMMOBILE NO_COLLIDE', '', _geom_box(2, 2, 30))
               .replace(_draw('TestTree').rstrip('\n'), '  Draw = W3DTreeDraw ModuleTag_Draw\n    ModelName = TestTree\n'
                        '    TextureName = testtree.tga\n    DoShadow = Yes\n  End'))
    out.append(_thing('TestFence', '', ['DisplayName = OBJECT:TestFence', 'EditorSorting = MISC_MAN_MADE'], 'TestFence', 100,
                      'IMMOBILE NO_COLLIDE', '', _geom_box(1, 24, 12)))
    # the shell of the boat: flies an arc and goes off where it lands
    out.append('Object TestShell\n  EditorSorting = SYSTEM\n  KindOf = PROJECTILE\n  VisionRange = 0.0\n%s'
               '  Body = ActiveBody ModuleTag_Body\n    MaxHealth = 100.0\n    InitialHealth = 100.0\n  End\n'
               '  Behavior = DestroyDie ModuleTag_Die\n  End\n'
               '  Behavior = DumbProjectileBehavior ModuleTag_Flight\n    FirstHeight = 12\n    SecondHeight = 12\n'
               '    FirstPercentIndent = 30%%\n    SecondPercentIndent = 70%%\n  End\n'
               '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = 1.0\n  End\n'
               '  Geometry = SPHERE\n  GeometryMajorRadius = 1.0\n  GeometryIsSmall = Yes\nEnd\n' % _draw('TestDebris'))
    if WALLS:
        # only structures block ground paths
        out.append(_thing('TestBlock', '', ['DisplayName = OBJECT:TestRock', 'EditorSorting = STRUCTURE'], 'TestRock', 100000,
                          'IMMOBILE STRUCTURE', '', _geom_box(8, 8, 12)))
    for name in FIRES:
        out.append('Object %s\n  EditorSorting = MISC_MAN_MADE\n  KindOf = NO_COLLIDE IMMOBILE\n%s'
                   '  Body = InactiveBody ModuleTag_Body\n  End\nEnd\n'
                   % (name, _draw('TestDebris').replace('    End\n', '      ParticleSysBone = NONE %s\n    End\n' % name)))
    if RICH:
        out += [gen_draw.effect_objects(laser_beam() if ATTACHED else None), civil_objects()]
    if BEACONS:
        # like the EA beacons: an inactive body (effectively dead, not attackable) and the client update
        # that shows or hides it
        for side, tmpl, disp, colour in SIDES:
            out.append('Object %(s)sBeacon\n  DisplayName = OBJECT:%(s)sBeacon\n  Side = %(s)s\n  EditorSorting = SYSTEM\n'
                       '  KindOf = IMMOBILE SELECTABLE UNATTACKABLE NO_COLLIDE\n  RadarPriority = NOT_ON_RADAR\n'
                       '  WeaponSet\n    Conditions = None\n  End\n'
                       '  ArmorSet\n    Conditions = None\n    Armor = TestStructureArmor\n    DamageFX = TestStructureDamageFX\n  End\n'
                       '  Body = InactiveBody ModuleTag_Body\n  End\n%(d)s'
                       '  ClientUpdate = BeaconClientUpdate ModuleTag_Beacon\n  End\n'
                       '  Geometry = CYLINDER\n  GeometryMajorRadius = 4.0\n  GeometryHeight = 10.0\n  GeometryIsSmall = Yes\nEnd\n'
                       % dict(s=side, d=_draw(model_name(side, 'Rifleman'))))
    return '\n'.join(out)


def rich_objects(s, common, pre):
    """Laboratory, bunker, rocketeer, scout car, artillery and transport of a side."""
    letter = s[4]
    ai = '  Behavior = AIUpdateInterface ModuleTag_AI\n    AutoAcquireEnemiesWhenIdle = Yes\n  End\n'
    physics = lambda mass: '  Behavior = PhysicsBehavior ModuleTag_Physics\n    Mass = %.1f\n  End\n' % mass
    structure = ['EditorSorting = STRUCTURE', 'BuildCompletion = PLACED_BY_PLAYER', 'RadarPriority = STRUCTURE']
    unit = lambda sorting, *more: ['RadarPriority = UNIT', 'EditorSorting = ' + sorting] + list(more)
    return '\n'.join((
        _thing('%sLaboratory' % s, s, common('Laboratory', 500, 5, 200, structure + ['EnergyProduction = -2', 'CommandSet = %sLaboratoryCommandSet' % s] + pre('Factory')),
               model_name(s, 'Laboratory'), 300, 'STRUCTURE SELECTABLE IMMOBILE FS_TECHNOLOGY SCORE MP_COUNT_FOR_VICTORY CAPTURABLE',
               '  Behavior = ProductionUpdate ModuleTag_Production\n    MaxQueueEntries = 3\n  End\n', _geom_box(20, 17, 16)),
        _thing('%sBunker' % s, s, common('Bunker', 300, 4, 220, structure + ['CommandSet = TestBunkerCommandSet'] + pre('Barracks')),
               model_name(s, 'Bunker'), 500, 'STRUCTURE SELECTABLE IMMOBILE FS_BASE_DEFENSE GARRISONABLE_UNTIL_DESTROYED SCORE CAPTURABLE',
               '  Behavior = GarrisonContain ModuleTag_Contain\n    ContainMax = 5\n    AllowInsideKindOf = INFANTRY\n    DamagePercentToUnits = 50%\n'
               '    ImmuneToClearBuildingAttacks = No\n    IsEnclosingContainer = Yes\n  End\n', _geom_box(13, 10, 9)),
        _thing('%sRocketeer' % s, s, common('Rocketeer', 200, 3, 170, unit('INFANTRY') + pre('Barracks')),
               model_name(s, 'Rocketeer'), 100, 'SELECTABLE INFANTRY CAN_ATTACK SCORE', ai + physics(5),
               '  Geometry = CYLINDER\n  GeometryMajorRadius = 3.0\n  GeometryHeight = 10.0\n  GeometryIsSmall = Yes\n',
               'TestUnitArmor', 'TestRocket' + letter, 'TestInfantryLocomotor'),
        _thing('%sScout' % s, s, common('Scout', 200, 2, 240, unit('VEHICLE') + pre('Factory')),
               model_name(s, 'Scout'), 180, 'SELECTABLE VEHICLE CAN_ATTACK SCORE', ai + physics(20), _geom_box(7, 4, 6),
               'TestUnitArmor', 'TestLightGun', 'TestTruckLocomotor'),
        _thing('%sArtillery' % s, s, common('Artillery', 600, 5, 200, unit('VEHICLE') + pre('Laboratory')),
               model_name(s, 'Artillery'), 220, 'SELECTABLE VEHICLE CAN_ATTACK SCORE', ai + physics(60), _geom_box(11, 6, 8),
               'TestUnitArmor', 'TestHowitzer', 'TestVehicleLocomotor'),
        _thing('%sTransport' % s, s, common('Transport', 300, 3, 180, unit('VEHICLE', 'CommandSet = TestTransportCommandSet') + pre('Factory')),
               model_name(s, 'Transport'), 320, 'SELECTABLE VEHICLE CAN_ATTACK TRANSPORT SCORE',
               ai + physics(50) + '  Behavior = TransportContain ModuleTag_Contain\n    Slots = 5\n    ScatterNearbyOnExit = Yes\n'
               '    HealthRegen%PerSec = 5\n    DamagePercentToUnits = 20%\n    AllowInsideKindOf = INFANTRY\n    ExitBone = EXITSTART01\n'
               '    ExitDelay = 250\n    NumberOfExitPaths = 1\n    PassengersAllowedToFire = No\n  End\n', _geom_box(11, 5, 7),
               'TestUnitArmor', 'TestLightGun', 'TestTruckLocomotor')))


def civil_objects():
    """Neutral objects: houses to garrison that collapse, a fuel depot, street furniture that topples, trees, wrecks."""
    out = []
    collapse = ('  Behavior = StructureCollapseUpdate ModuleTag_Die\n    MinCollapseDelay = 300\n    MaxCollapseDelay = 900\n    MinBurstDelay = 200\n'
                '    MaxBurstDelay = 500\n    CollapseDamping = 0.8\n    MaxShudder = 0.6\n    BigBurstFrequency = 2\n'
                '    FXList = INITIAL FX_TestStructureDeath\n    FXList = BURST FX_TestDust\n    FXList = FINAL FX_TestDust\n    OCL = INITIAL OCL_TestStructureDebris\n  End\n')
    g = gen_draw.gen_models
    for name, hp, box, slots in (('TestHouse', 300, (12, 9, 14), 5), ('TestShop', 400, (13, 11, 14), 6), ('TestFlats', 700, (14, 11, 33), 8),
                                 ('TestSilo', 200, (11, 7, 14), 0), ('TestWaterTower', 150, (5, 5, 28), 0)):
        garrison = ('  Behavior = GarrisonContain ModuleTag_Contain\n    ContainMax = %d\n    AllowInsideKindOf = INFANTRY\n    DamagePercentToUnits = 100%%\n'
                    '    IsEnclosingContainer = Yes\n  End\n' % slots) if slots else ''
        lines = ['DisplayName = OBJECT:' + name, 'EditorSorting = STRUCTURE', 'VisionRange = 100.0', 'RadarPriority = STRUCTURE'] + (
            ['CommandSet = TestBunkerCommandSet'] if slots else [])
        kind = 'STRUCTURE SELECTABLE IMMOBILE' + (' GARRISONABLE_UNTIL_DESTROYED' if slots else '')
        out.append(_thing(name, '', lines, name, hp, kind, garrison, _geom_box(*box), draw=gen_draw.building(gen_draw.civil_model(name), collapse=True), die=collapse))
    burst = ('  Behavior = FXListDie ModuleTag_DieFX\n    DeathFX = FX_TestDust\n  End\n  Behavior = CreateObjectDie ModuleTag_DieDebris\n'
             '    CreationList = OCL_TestCratesDebris\n  End\n  Behavior = DestroyDie ModuleTag_Die\n  End\n')
    topple = ('  Behavior = ToppleUpdate ModuleTag_Topple\n    ToppleFX = FX_TestDust\n    BounceFX = FX_TestDust\n    KillWhenStartToppling = No\n'
              '    KillWhenFinishedToppling = Yes\n  End\n')
    for name, hp, box, behaviour, draw in (
            ('TestLamp', 20, (1, 1, 13), topple, gen_draw.building(gen_draw.civil_model('TestLamp'))),
            ('TestFencePanel', 20, (0.6, 10, 6), topple, gen_draw.plain('TestFencePanel')), ('TestCrates', 40, (5, 3, 7), '', gen_draw.plain('TestCrates')),
            ('TestWreck', 100, (6, 3, 5), '', gen_draw.plain('TestWreck', more='').replace('      Model = TestWreck\n', '      Model = TestWreck\n      ParticleSysBone = SMOKE01 TestDamageSmoke\n'))):
        out.append(_thing(name, '', ['DisplayName = OBJECT:' + name, 'EditorSorting = MISC_MAN_MADE', 'CrusherLevel = 0', 'CrushableLevel = 0'], name, hp, 'IMMOBILE OBSTACLE',
                          behaviour, _geom_box(*box), draw=draw, die=burst))
    for name, (texture, kind, seed) in g.TREES.items():
        out.append('Object %s\n  DisplayName = OBJECT:%s\n  EditorSorting = SHRUBBERY\n  KindOf = SHRUBBERY IMMOBILE OPTIMIZED_TREE\n%s'
                   '  Geometry = CYLINDER\n  GeometryMajorRadius = 2.0\n  GeometryHeight = 20.0\n  GeometryIsSmall = Yes\nEnd\n' % (name, name, gen_draw.tree(name, texture)))
    return '\n'.join(out)


SILENT_EVENTS = ('BeaconPlaced', 'BeaconPlacementFailed', 'GUIBlip', 'GUIBoarderFadeIn', 'GUIButtonsFadeIn', 'GUIClick', 'GUIClickDisabled', 'GUICommandBarClick',
                 'GUIComboBoxClick', 'GUICommunicatorIncoming', 'GUILogoMouseOver', 'GUILogoSelect', 'GUIMessageReceived',
                 'GUIScoreScreenPictures', 'GUIScoreScreenTick', 'GUITransitionFade', 'GUITypeText', 'MilitarySubtitlesTyping',
                 'NoCanDoSound', 'PlaceBuilding', 'RadarEvent', 'RallyPointSet', 'UnableToSetRallyPoint')


def default_object():
    return header('Default Object') + '''Object DefaultThingTemplate
  Scale = 1.0
  VisionRange = 100.0
  ShroudClearingRange = 100.0
  RadarPriority = NOT_ON_RADAR
  WeaponSet
    Conditions = None
  End
  ArmorSet
    Conditions = None
    Armor = DefaultArmor
    DamageFX = TestUnitDamageFX
  End
End
'''


def command_buttons():
    out = [header('CommandButton')]

    def btn(name, command, **kw):
        lines = ['CommandButton %s' % name, '  Command = %s' % command]
        for k, v in kw.items():
            lines.append('  %s = %s' % (k, v))
        lines.append('End\n')
        out.append('\n'.join(lines))

    for side, tmpl, disp, colour in SIDES:
        s = side
        for unit in ('Dozer', 'Collector', 'Rifleman', 'Tank') + (RICH_UNITS if RICH else ()) + (VARIETY_UNITS if VARIETY else ()):
            btn('Command_Build%s%s' % (s, unit), 'UNIT_BUILD', Object='%s%s' % (s, unit),
                TextLabel='OBJECT:%s%s' % (s, unit), ButtonImage='Cameo_' + model_name(s, unit), ButtonBorderType='BUILD',
                DescriptLabel='TOOLTIP:Unit')
        for bld in ('PowerPlant', 'Barracks', 'Factory') + (RICH_BUILDINGS if RICH else ()) + (('Superweapon',) if SUPERWEAPON else ()) + (VARIETY_BUILDINGS if VARIETY else ()) + (('Outpost',) if REBUILD else ()):
            btn('Command_Construct%s%s' % (s, bld), 'DOZER_CONSTRUCT', Object='%s%s' % (s, bld),
                TextLabel='OBJECT:%s%s' % (s, bld), ButtonImage='Cameo_' + model_name(s, bld), ButtonBorderType='BUILD',
                DescriptLabel='TOOLTIP:Structure')
    if RICH:
        btn('Command_UpgradeTestArmor', 'PLAYER_UPGRADE', Upgrade='Upgrade_TestArmor', TextLabel='UPGRADE:TestArmor', ButtonImage='Icon_Generic',
            ButtonBorderType='UPGRADE', DescriptLabel='TOOLTIP:Structure')
    btn('Command_CancelConstruction', 'DOZER_CONSTRUCT_CANCEL', TextLabel='GUI:Cancel', ButtonImage='Icon_Cancel', ButtonBorderType='SYSTEM')
    btn('Command_CancelUnitCreate', 'CANCEL_UNIT_BUILD', TextLabel='GUI:Cancel', ButtonImage='Icon_Cancel', ButtonBorderType='SYSTEM')
    btn('Command_CancelUpgradeCreate', 'CANCEL_UPGRADE', TextLabel='GUI:Cancel', ButtonImage='Icon_Cancel', ButtonBorderType='SYSTEM')
    btn('Command_Stop', 'STOP', TextLabel='GUI:Stop', ButtonImage='Icon_Stop', ButtonBorderType='ACTION')
    btn('Command_AttackMove', 'ATTACK_MOVE', TextLabel='GUI:AttackMove', ButtonImage='Icon_AttackMove', ButtonBorderType='ACTION')
    btn('Command_Sell', 'SELL', TextLabel='GUI:Sell', ButtonImage='Icon_Sell', ButtonBorderType='SYSTEM')
    btn('Command_SetRallyPoint', 'SET_RALLY_POINT', TextLabel='GUI:SetRallyPoint', ButtonImage='Icon_Rally', ButtonBorderType='SYSTEM')
    btn('Command_Evacuate', 'EVACUATE', TextLabel='GUI:Evacuate', ButtonImage='Icon_Exit', ButtonBorderType='SYSTEM')
    btn('Command_TransportExit', 'EXIT_CONTAINER', TextLabel='GUI:Exit', ButtonImage='Icon_Exit', ButtonBorderType='SYSTEM')
    btn('Command_StructureExit', 'EXIT_CONTAINER', TextLabel='GUI:Exit', ButtonImage='Icon_Exit', ButtonBorderType='SYSTEM')
    btn('Command_PlaceBeacon', 'PLACE_BEACON', TextLabel='GUI:Beacon', ButtonImage='Icon_Beacon', ButtonBorderType='SYSTEM')
    for name in ('Communicator', 'Options', 'IdleWorker', 'Beacon', 'GeneralsExperience', 'UpDown', 'BriefingHistory'):
        btn('NonCommand_%s' % name, 'NONE', TextLabel='GUI:%s' % name, ButtonImage='Icon_Generic', ButtonBorderType='SYSTEM')
    for side, tmpl, disp, colour in SIDES:
        for idx in range(1, 13):
            btn('Command_Shortcut%s%d' % (side, idx), 'SELECT_ALL_UNITS_OF_TYPE', Object='%sHeadquarters' % side,
                TextLabel='GUI:UpDown', ButtonImage='Icon_Generic', ButtonBorderType='SYSTEM')
    return '\n'.join(out)


def command_sets():
    out = [header('CommandSet')]
    if RICH:
        for name, exit_button, slots in (('TestTransport', 'Command_TransportExit', 5), ('TestBunker', 'Command_StructureExit', 8)):
            out.append('CommandSet %sCommandSet\n%s  12 = Command_Evacuate\n  14 = Command_Stop\nEnd\n' % (
                name, ''.join('  %d = %s\n' % (k + 1, exit_button) for k in range(slots))))
    for side, tmpl, disp, colour in SIDES:
        s = side
        out.append('CommandSet %sHeadquartersCommandSet\n  1 = Command_Build%sDozer\n  2 = Command_Build%sCollector\n  3 = Command_Build%sRifleman\n  13 = Command_SetRallyPoint\n  14 = Command_Sell\nEnd\n' % (s, s, s, s))
        if RICH:
            out.append('CommandSet %sLaboratoryCommandSet\n  1 = Command_UpgradeTestArmor\n  14 = Command_Sell\nEnd\n' % s)
        shade = '  2 = Command_Build%sShade\n' % s if VARIETY else ''
        air = '  2 = Command_Build%sFlyer\n  3 = Command_Build%sFlak\n  4 = Command_Build%sSeeker\n' % (s, s, s) if VARIETY else ''
        if RICH:
            shade += '  3 = Command_Build%sRocketeer\n' % s
            air += '  5 = Command_Build%sScout\n  6 = Command_Build%sArtillery\n  7 = Command_Build%sTransport\n' % (s, s, s)
        out.append('CommandSet %sBarracksCommandSet\n  1 = Command_Build%sRifleman\n%s  13 = Command_SetRallyPoint\n  14 = Command_Sell\nEnd\n' % (s, s, shade))
        out.append('CommandSet %sFactoryCommandSet\n  1 = Command_Build%sTank\n%s  13 = Command_SetRallyPoint\n  14 = Command_Sell\nEnd\n' % (s, s, air))
        extra = '  4 = Command_Construct%sSuperweapon\n' % s if SUPERWEAPON else ''
        if VARIETY:
            extra += '  5 = Command_Construct%sTower\n  6 = Command_Construct%sRadar\n' % (s, s)
        if AIRFIELD:
            extra += '  8 = Command_Construct%sAirfield\n' % s
            out.append('CommandSet %sAirfieldCommandSet\n  1 = Command_Build%sJet\n  2 = Command_Build%sCopter\n  14 = Command_Sell\nEnd\n' % (s, s, s))
        if RICH:
            extra += '  9 = Command_Construct%sLaboratory\n  10 = Command_Construct%sBunker\n' % (s, s)
        if REBUILD:
            extra += '  7 = Command_Construct%sOutpost\n' % s
        out.append('CommandSet %sDozerCommandSet\n  1 = Command_Construct%sPowerPlant\n  2 = Command_Construct%sBarracks\n  3 = Command_Construct%sFactory\n%s  14 = Command_Stop\nEnd\n' % (s, s, s, s, extra))
        shortcut_lines = ''.join('  %d = Command_Shortcut%s%d\n' % (idx, s, idx) for idx in range(1, 13))
        out.append('CommandSet %sShortcutCommandSet\n%sEnd\n' % (s, shortcut_lines))
    return '\n'.join(out)


def strings():
    """Data/generals.str: labels for the fixed texts of the data set (own wording)."""
    rows = [
        ('GUI:Command&ConquerGenerals', 'Test Data Game'),
        ('GUI:PlayerObserver', 'Observer'),
        ('GUI:Cancel', 'Cancel'), ('GUI:Stop', 'Stop'), ('GUI:AttackMove', 'Attack Move'), ('GUI:Sell', 'Sell'),
        ('GUI:SetRallyPoint', 'Rally Point'), ('GUI:Evacuate', 'Evacuate'), ('GUI:Exit', 'Exit'),
        ('GUI:Beacon', 'Beacon'), ('GUI:Communicator', 'Communicator'), ('GUI:Options', 'Options'),
        ('GUI:IdleWorker', 'Idle Builder'), ('GUI:GeneralsExperience', 'Ranks'), ('GUI:UpDown', 'Toggle'),
        ('GUI:BriefingHistory', 'History'),
        ('TOOLTIP:Unit', 'A unit.'), ('TOOLTIP:Structure', 'A structure.'),
        ('SIDE:Observer', 'Observer'), ('SIDE:Civilian', 'Civilian'),
        ('UPGRADE:TestArmor', 'Armor Upgrade'), ('UPGRADE:TestRadar', 'Radar'),
        ('COLOR:Blue', 'Blue'), ('COLOR:Red', 'Red'), ('COLOR:Green', 'Green'), ('COLOR:Yellow', 'Yellow'),
        ('COLOR:Orange', 'Orange'), ('COLOR:Purple', 'Purple'), ('COLOR:Cyan', 'Cyan'), ('COLOR:Grey', 'Grey'),
        ('OBJECT:TestSupplyPile', 'Supply Pile'), ('OBJECT:TestRock', 'Rock'), ('OBJECT:TestBoat', 'Boat'), ('OBJECT:TestTree', 'Tree'), ('OBJECT:TestFence', 'Wire Fence'),
        ('OBJECT:TestHouse', 'House'), ('OBJECT:TestShop', 'Shop'), ('OBJECT:TestFlats', 'Block of Flats'), ('OBJECT:TestSilo', 'Fuel Depot'),
        ('OBJECT:TestWaterTower', 'Water Tower'), ('OBJECT:TestLamp', 'Street Lamp'), ('OBJECT:TestFencePanel', 'Fence'), ('OBJECT:TestCrates', 'Crates'),
        ('OBJECT:TestWreck', 'Car Wreck'), ('OBJECT:TestTreeA', 'Tree'), ('OBJECT:TestTreeB', 'Conifer'), ('OBJECT:TestTreeC', 'Autumn Tree'),
        ('OBJECT:TestBush', 'Bush'),
        ('MAP:TestTown', 'Test Town'), ('MAP:TestTownNight', 'Test Town Night'), ('MAP:TestTownSnow', 'Test Town Snow'),
        ('MAP:TestSkirmish', 'Test Skirmish'), ('MAP:TestVersus', 'Test Versus'), ('MAP:TestWasser', 'Test Water'), ('MAP:TestWasserNacht', 'Test Water Night'), ('MAP:TestWeit', 'Test Wide'), ('MAP:TestSzene', 'Test Scene'), ('MAP:TestLang', 'Test Long'), ('MAP:TestBerge', 'Test Mountains'), ('MAP:TestShell', 'Test Shell'),
        ('GUI:Closed', 'Closed'), ('GUI:Open', 'Open'), ('GUI:EasyAI', 'Easy AI'), ('GUI:MediumAI', 'Medium AI'),
        ('GUI:HardAI', 'Hard AI'), ('CONTROLBAR:UnderConstructionDesc', 'Under construction'),
        ('0', '0'), ('Test data', 'Test data'), ('Exit', 'Exit'), ('Options', 'Options'), ('Skirmish', 'Skirmish'),
        ('Multiplayer', 'Multiplayer'), ('SinglePlayer', 'Single Player'), ('GUI:ControlBarMoneyDisplay', '$%d'),
        ('SCIENCE:GeneralName', 'General'), ('LABEL:FORMATION', 'Formation'),
        ('CONTROLBAR:ObsPlayerLabel', '%ls (%ls)'), ('Team:AI', 'AI'),
    ]
    for i in range(10):
        rows.append(('NUMBER:%d' % i, '%d' % i))
    import gen_ui
    rows += sorted(gen_ui.command_labels().items())
    # labels the engine builds at run time (OptionsMenu, KeyboardOptionsMenu, ControlBar)
    for i, text in enumerate(('Off', '2x', '4x', '8x', '16x')):
        rows.append(('GUI:AntiAliasing%d' % i, text))
    for cat in ('CONTROL', 'INFORMATION', 'INTERFACE', 'SELECTION', 'TAUNT', 'TEAM', 'MISC', 'DEBUG'):
        rows.append(('GUI:%s' % cat, cat.capitalize()))
    for i in range(1, 9):
        rows.append(('SCIENCE:Rank%d' % i, 'Rank %d' % i))
    # Team:0 is a player without team (team number -1)
    rows.append(('Team:0', 'No Team'))
    for i in range(1, 9):
        rows.append(('Team:%d' % i, 'Team %d' % i))
    for i in range(1, 6):
        rows.append(('RANK:%d' % i, 'Rank %d' % i))
    for side, tmpl, disp, colour in SIDES:
        rows.append(('SIDE:%s' % side, disp))
        rows.append(('TOOLTIP:%s' % side, 'The %s side.' % disp))
        rows.append(('FEATURES:%s' % side, 'Simple units, simple buildings.'))
        for part in ('Headquarters', 'PowerPlant', 'Barracks', 'Factory', 'Dozer', 'Collector', 'Rifleman', 'Tank') + (RICH_UNITS + RICH_BUILDINGS if RICH else ()) + (('Superweapon',) if SUPERWEAPON else ()) + ((VARIETY_UNITS + VARIETY_BUILDINGS) if VARIETY else ()) + (('Outpost',) if REBUILD else ()) + (('Hole', 'Worker') if REBUILD_HOLE else ()):
            rows.append(('OBJECT:%s%s' % (side, part), '%s %s' % (disp, part)))
    # the engine compares labels without case: GUI:TEAM (category) and GUI:Team (window label) are one label
    have = {label.lower() for label, text in rows}
    for label, text in sorted(_ui_labels().items()):
        if label.lower() not in have:
            have.add(label.lower())
            rows.append((label, text))
    out = ['// Test data set of tools/wine/testdaten: own texts, no EA content\n']
    for label, text in rows:
        out.append('%s\n"%s"\nEND\n' % (label, text))
    return '\n'.join(out)


# labels the engine formats with arguments: the text keeps matching placeholders
FORMAT_TEXTS = {
    'CONTROLBAR:OCLTimerDesc': '%d:%02d', 'CONTROLBAR:OCLTimerDescWithPadding': '%d:%02d',
    'GUI:BookmarkXSet': 'Bookmark %d set', 'GUI:TooManyPlayers': 'This map allows only %d players.',
    'SCIENCE:Rank': 'Rank %d', 'TOOLTIP:Cost': 'Cost: $%d', 'TOOLTIP:ScienceCost': 'Cost: %d points',
    'TOOLTIP:StartPositionN': 'Start position %d', 'TOOLTIP:SupplyWarehouse': 'Supplies left: %d',
    'Network:PlayerLeftGame': '%ls left the game.', 'MapTransfer:CurrentFile': '%ls', 'MapTransfer:Timeout': '%d:%02d',
    'GUI:PlayerNoMap': '%ls does not have the map %ls.', 'LAN:NeedMorePlayers': 'At least %d players are needed.',
    'LAN:TooManyPlayers': 'This map allows only %d players.', 'GUI:ChallengeWinText': '%ls is defeated.',
    'GUI:ChallengeLossText': '%ls wins.', 'GUI:StartingMoneyFormat': '$%d',
    'GUI:AddCash': '+$%d', 'GUI:LoseCash': '-$%d', 'GUI:BeaconPlaced': '%ls placed a beacon.',
    'GUI:ErrorLoadingGame': 'Could not load %ls.', 'GUI:ErrorSavingGame': 'Could not save %ls.',
    'GUI:LocalPlayerNoMap': 'You do not have the map %ls.',
    'GUI:LocalPlayerNoMapWillTransfer': 'You do not have the map %ls; it will be transferred.',
    'GUI:PlayerNoMapWillTransfer': '%ls does not have the map %ls; it will be transferred.',
    'GUI:RallyPointSet': 'Rally point set for %ls.', 'INI:MissingDisplayName': '%s',
    'LAN:GameStartTimerPlural': 'The game starts in %d seconds.', 'LAN:GameStartTimerSingular': 'The game starts in %d second.',
    'LAN:PlayerDropped': '%ls was dropped.', 'GUI:PlayerHasBeenDefeated': '%ls has been defeated.',
}
# hand-written wording; every other label gets its words from the label name
UI_TEXTS = {
    'GUI:QuitPopupTitle': 'Leave Game', 'GUI:QuitPopupMessage': 'Do you really want to leave the game?',
    'GUI:InternetDisconnectionMenuBody1': 'A player is not responding. Wait or drop the player.',
    'GUI:LoadReplay': 'Load / Replays', 'GUI:CopyToDesktop': 'Copy to Desktop',
    'GUI:SkirmishGameSetup': 'Skirmish Setup', 'GUI:SaveLoad': 'Save / Load', 'GUI:OK': 'OK',
    'GUI:ReturnToGame': 'Return to Game', 'GUI:ExitToMenu': 'Exit to Main Menu', 'GUI:GameMenu': 'Game Menu',
    'GUI:LimitSuperweapons': 'Limit superweapons', 'GUI:SystemMaps': 'Built-in maps', 'GUI:UserMaps': 'My maps',
    'GUI:CheckAlternateMouse': 'Alternate mouse setup', 'GUI:CheckDoubleClickAttackMove': 'Double click attack move',
    'GUI:Retaliation': 'Units retaliate', 'GUI:CheckLanguageFilter': 'Language filter', 'GUI:CheckSendDelay': 'Send delay',
    'GUI:CheckBoxSaveCamera': 'Save camera in replays', 'GUI:CheckBoxUseCamera': 'Use replay camera',
    'GUI:CheckBoxDrawAnchor': 'Show scroll anchor', 'GUI:CheckBoxMoveAnchor': 'Move scroll anchor',
    'GUI:Check2DShadows': 'Shadow decals', 'GUI:Check3DShadows': 'Shadow volumes',
    'GUI:CheckBehindBuilding': 'Units behind buildings', 'GUI:CheckCloudShadows': 'Cloud shadows',
    'GUI:CheckExtraAnimations': 'Extra animations', 'GUI:CheckGroundLighting': 'Ground lighting',
    'GUI:CheckHeatEffects': 'Heat effects', 'GUI:CheckNoDynamicLOD': 'Fixed detail level',
    'GUI:CheckShowProps': 'Show props', 'GUI:CheckSmoothWater': 'Smooth water', 'GUI:CheckUnlockFPS': 'Unlock frame rate',
    'GUI:OverwriteSave': 'Overwrite this save?', 'GUI:LoadSave': 'Load this save?', 'GUI:DeleteSave': 'Delete this save?',
    'GUI:SaveDescription': 'Description', 'GUI:NULL': '', 'GUI:EACopyright': 'Test data, no EA content',
    'GUI:Command&ConquerGenerals': 'Test Data Game', 'GUI:???': 'Random',
}


def _words(label):
    """Readable words from a label name: "GUI:StartingCash" -> "Starting Cash"."""
    import re
    name = label.split(':', 1)[-1].replace('_', ' ')
    name = re.sub(r'(?<=[a-z])(?=[A-Z0-9])|(?<=[0-9])(?=[A-Za-z])|(?<=[A-Z])(?=[A-Z][a-z])', ' ', name)
    return name.strip() or label


def _ui_labels():
    """label -> text for every label the interface code fetches by a fixed name and every TEXT of the
    window layouts; read from the engine sources and gen_wnd, so new menus get texts automatically."""
    import os
    import re
    import gen_wnd
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..', 'Code'))
    labels = set()
    for sub in ('GameEngine', 'Platform'):
        for base, _dirs, files in os.walk(os.path.join(root, *sub.split('/'))):
            for name in sorted(files):
                if name.endswith('.cpp'):
                    with open(os.path.join(base, name), encoding='latin-1') as f:
                        text = re.sub(r'//[^\n]*', '', f.read())
                    # TheGameText->fetch("...") and TheInGameUI->message("...") (fetches the label itself)
                    labels |= set(re.findall(r'(?:fetch|InGameUI->message)\(\s*"([A-Za-z0-9_:&?]+)"', text))
    for text in gen_wnd.window_files().values():
        labels |= {t for t in re.findall(r'TEXT = "([^"]+)"', text) if ':' in t}
    # the game loads the project's own texts (ProjectData/Text); a label defined here as well would hide them
    with open(os.path.join(root, '..', 'Data', 'Text', 'english.str'), encoding='latin-1') as f:
        labels -= set(re.findall(r'(?m)^([A-Za-z0-9_:&?]+)\s*\n"', f.read()))
    out = {}
    for label in labels:
        out[label] = FORMAT_TEXTS.get(label) or UI_TEXTS.get(label) or _words(label)
    out.update({k: v for k, v in FORMAT_TEXTS.items()})
    return out


def logic_files():
    """rel path -> text of all INI files of the game logic (loaded by the harness check, too)."""
    fx, ocl = fx_ocl()
    files = {
        'Data/INI/Default/Object.ini': default_object(),
        'Data/INI/Object/TestObjects.ini': objects(),
        'Data/INI/Weapon.ini': weapons(),
        'Data/INI/Armor.ini': armor(),
        'Data/INI/Locomotor.ini': locomotor(),
        'Data/INI/Upgrade.ini': upgrades_sciences(),
        'Data/INI/Science.ini': science(),
        'Data/INI/Rank.ini': rank(),
        'Data/INI/SpecialPower.ini': special_power(),
        'Data/INI/PlayerTemplate.ini': player_templates(),
        'Data/INI/AIData.ini': ai_data(),
        'Data/INI/Crate.ini': crate(),
        'Data/INI/DamageFX.ini': damage_fx(),
        'Data/INI/FXList.ini': fx,
        'Data/INI/ParticleSystem.ini': particle_systems(),
        'Data/INI/ObjectCreationList.ini': ocl,
    }
    if BEACONS or RICH:
        # sounds the code asks for by name (clicks, notices, menus); an entry without sound files is enough
        files['Data/INI/SoundEffects.ini'] = header('SoundEffects') + ''.join(
            'AudioEvent %s\n  Volume = 0\n  Type = ui player\nEnd\n\n' % n for n in SILENT_EVENTS
            if not (SOUND and n == 'GUIClick'))
    if SOUND:
        notices = files.get('Data/INI/SoundEffects.ini', header('SoundEffects'))
        files['Data/INI/SoundEffects.ini'] = notices + gen_sound.sound_effects()
        files['Data/INI/Music.ini'] = header('Music') + gen_sound.music()
        files['Data/INI/Speech.ini'] = header('Speech') + gen_sound.speech()
        files['Data/INI/Video.ini'] = header('Video') + gen_sound.video()
    return files
