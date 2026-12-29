# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Draw modules and effects for the models of gen_models: which file, animation, bone and sub-object an object shows in
which state.

A model state is looked up by the conditions of an object; when two states fit equally well the engine complains (debug
build). So every combination of the conditions used here is listed, as a state or as an alias of one.
"""
import itertools

import gen_models
from gen_w3d import hierarchy_chunk

WEATHER = ('', 'NIGHT', 'SNOW', 'NIGHT SNOW')
BODY = ('', 'DAMAGED', 'REALLYDAMAGED')
CONSTRUCTION = ('AWAITING_CONSTRUCTION', 'PARTIALLY_CONSTRUCTED')

_files = {}


def files():
    """name -> bytes of every W3D file of the rich models, built once."""
    if _files:
        return _files
    g = gen_models
    for side in 'AB':
        for k, (part, (builder, scaffold, rubble)) in enumerate(g.BUILDINGS.items()):
            _files.update(g.building_files(model(side, part), builder, rubble, 80 + k))
        _files[model(side, 'Hole')] = g.hole(model(side, 'Hole'), g.Look(side)).w3d()
        for part, (builder, kind) in g.VEHICLES.items():
            name = model(side, part)
            for suffix, body in (('', 0), ('D', 1)):
                m = builder(name + suffix, g.Look(side, body))
                _files[name + suffix] = m.w3d()
                tracks = g.turning_tracks(m)
                if tracks:
                    _files[name[:12] + 'L' + suffix] = g.animation_w3d(name[:12] + 'L' + suffix, m.name, m.index, g.LOOP, tracks)
                if 'BLADE01' in m.index:
                    _files[name[:12] + 'B' + suffix] = g.blade_animation(m, name[:12] + 'B' + suffix)
        for part in g.SOLDIERS:
            _files[model(side, part)] = g.soldier(model(side, part), g.Look(side), part).w3d()
        _files['TM_Missile' + side] = g.missile('TM_Missile' + side, side).w3d()
    rig = g.soldier_rig('x')
    _files[g.SKELETON] = hierarchy_chunk(g.SKELETON, rig.bones)
    _files.update(g.soldier_animations())
    for k, (name, builder) in enumerate(g.CIVIL.items()):
        _files.update(g.building_files(civil_model(name), builder, g.CIVIL_RUBBLE.get(name), 60 + k))
    for name, (texture, kind, seed) in g.TREES.items():
        _files[name] = g.tree(name, texture, kind, seed).w3d()
    for size, box in g.SCAFFOLDS.items():
        _files['TM_Scaffold' + size] = g.scaffold('TM_Scaffold' + size, box).w3d()
    for m in (g.garrison_flag('TM_GarFlag'), g.shell('TM_Shell'), g.garrison_flash('TM_GarFlash'), g.fence_piece('TestFencePanel'), g.crates('TestCrates'), g.car_wreck('TestWreck'),
              g.supply_pile('TestSupplyPile'), g.rock('TestRock', 31), g.rally_marker('TestRallyMarker'), g.debris('TestDebris', 0),
              g.debris('TM_Debris2', 1), g.debris('TM_Debris3', 2), g.ring_marker('TestMoveHint', (60, 220, 60), 3.0),
              g.ring_marker('Locater01', (60, 220, 60)), g.ring_marker('Locater02', (220, 200, 60), 6.0)):
        _files[m.name] = m.w3d()
        if m.name == 'TM_GarFlag':
            _files['TM_GarFlagL'] = g.animation_w3d('TM_GarFlagL', m.name, m.index, g.LOOP, g.flag_tracks(g.LOOP))
    return _files


def model(side, part):
    """Side letter and part -> model name (15 characters at most)."""
    return 'T%s_%s' % (side, {'Headquarters': 'HQ', 'PowerPlant': 'Power'}.get(part, part))


def civil_model(name):
    return 'TC_' + name[4:][:9]


def _states(rows, first='ConditionState = NONE', indent='    '):
    """rows: (conditions, body lines) -> condition states; rows with equal lines become aliases of one state. The empty
    set of conditions is the first state."""
    groups = {}
    for conditions, lines in rows:
        groups.setdefault(tuple(lines), []).append(' '.join(sorted(conditions.split())))
    out = []
    for lines, conditions in sorted(groups.items(), key=lambda g: '' not in g[1]):
        conditions = list(dict.fromkeys(conditions))
        if '' in conditions:
            conditions.remove('')
            out.append(indent + first)
        else:
            out.append(indent + 'ConditionState = ' + conditions.pop(0))
        out += [indent + '  ' + line for line in lines] + [indent + 'End']
        out += [indent + 'AliasConditionState = ' + c for c in conditions]
    return '\n'.join(out) + '\n'


def _bones(name, suffix=''):
    """Bone names inside a model file (cheap test on the bytes of the hierarchy)."""
    data = files().get(name + suffix, b'')
    return lambda bone: bone.encode('ascii') + b'\0' in data


def _loop(name, suffix):
    """Lines of the looping animation of a building or vehicle in a state (own one, or the one of the intact model)."""
    for a, owner in ((name[:12] + 'L' + suffix, name + suffix), (name[:12] + 'L', name)):
        if a in files() and (a.endswith(suffix) and suffix or suffix in ('', 'N', 'S')):
            return ['Animation = %s.%s' % (owner, a), 'AnimationMode = LOOP', 'Flags = MAINTAIN_FRAME_ACROSS_STATES']
    return []


def building(name, scaffold=None, collapse=False, emitters=()):
    """Draw modules of a building: damage, night, snow, construction (rises behind a scaffold), gate, rubble."""
    data = files()
    door = name[:12] + 'O' in data
    rows = []

    def look(suffix):
        has = _bones(name, suffix)
        lines = ['Model = %s' % (name + suffix)]
        smoke = [('SMOKE01', 'TestDamageSmoke'), ('FIRE01', 'TestDamageFire'), ('PLUME01', 'TestPlume'), ('PLUME02', 'TestPlume')]
        lines += ['ParticleSysBone = %s %s' % (b, p) for b, p in smoke if has(b)]
        if has('TURRET01'):
            lines += ['Turret = TURRET01', 'TurretPitch = TURRETEL01', 'WeaponRecoilBone = PRIMARY BARREL' if has('BARREL01') else '',
                      'WeaponMuzzleFlash = PRIMARY MUZZLEFX', 'WeaponFireFXBone = PRIMARY MUZZLE', 'WeaponLaunchBone = PRIMARY MUZZLE']
        lines += ['ParticleSysBone = NONE %s' % p for p in emitters]
        return [line for line in lines if line]

    def suffix_of(body, weather):
        return 'DE'[body - 1] if body else 'N' if 'NIGHT' in weather else 'S' if weather else ''

    for body, weather in itertools.product(range(3), WEATHER):
        s = suffix_of(body, weather)
        conditions = '%s %s' % (BODY[body], weather)
        rows.append((conditions, look(s) + _loop(name, s)))
        if door:
            anim = name[:12] + 'O' + s if name[:12] + 'O' + s in data else name[:12] + 'O'
            owner = name + s if anim.endswith('O' + s) and s else name
            for phase, mode, flags in (('OPENING', 'ONCE', 'START_FRAME_FIRST'), ('WAITING_OPEN', 'MANUAL', 'START_FRAME_LAST'),
                                       ('WAITING_TO_CLOSE', 'MANUAL', 'START_FRAME_LAST'), ('CLOSING', 'ONCE_BACKWARDS', 'START_FRAME_LAST')):
                rows.append(('%s DOOR_1_%s' % (conditions, phase),
                             look(s) + ['Animation = %s.%s' % (owner, anim), 'AnimationMode = ' + mode, 'Flags = ' + flags]))
        if scaffold:
            s = suffix_of(0, weather)
            rows += [('%s %s' % (conditions, c), ['Model = %s' % (name + s), 'Flags = ADJUST_HEIGHT_BY_CONSTRUCTION_PERCENT']) for c in CONSTRUCTION]
        if name + 'R' in data:
            rubble = 'RUBBLE' if not collapse else 'POST_COLLAPSE'
            rows.append(('%s %s' % (conditions, rubble), ['Model = %sR' % name, 'ParticleSysBone = SMOKE01 TestDamageSmoke', 'ParticleSysBone = FIRE01 TestDamageFire']))
            if collapse:
                rows.append(('%s RUBBLE' % conditions, look('E')))
    out = '  Draw = W3DModelDraw ModuleTag_Draw\n    OkToChangeModelColor = Yes\n'
    if _bones(name)('BARREL01'):
        out += '    InitialRecoilSpeed = 60\n    MaxRecoilDistance = 2.0\n    RecoilSettleSpeed = 6\n'
    out += _states(rows) + '  End\n'
    if scaffold:
        out += '  Draw = W3DModelDraw ModuleTag_DrawScaffold\n' + _states(
            [('', ['Model = NONE'])] + [(c, ['Model = TM_Scaffold' + scaffold]) for c in CONSTRUCTION]) + '  End\n'
    if _bones(name)('FIREPOINT01'):
        out += '  Draw = W3DModelDraw ModuleTag_DrawFlag\n    OkToChangeModelColor = Yes\n' + _states(
            [('', ['Model = NONE']), ('GARRISONED', ['Model = TM_GarFlag', 'Animation = TM_GarFlag.TM_GarFlagL', 'AnimationMode = LOOP'])]) + '  End\n'
    return out


TIRES = {4: (('LeftFront', 'TIREFL'), ('RightFront', 'TIREFR'), ('LeftRear', 'TIRERL'), ('RightRear', 'TIRERR')),
         6: (('LeftFront', 'TIREFL'), ('RightFront', 'TIREFR'), ('MidLeftFront', 'TIREML'), ('MidRightFront', 'TIREMR'),
             ('LeftRear', 'TIRERL'), ('RightRear', 'TIRERR')),
         8: (('LeftFront', 'TIRE1L'), ('RightFront', 'TIRE1R'), ('MidLeftFront', 'TIRE2L'), ('MidRightFront', 'TIRE2R'),
             ('MidLeftRear', 'TIRE3L'), ('MidRightRear', 'TIRE3R'), ('LeftRear', 'TIRE4L'), ('RightRear', 'TIRE4R'))}


def vehicle(name, kind):
    """Draw module of a vehicle or aircraft: treads or wheels, turret, recoil, muzzle flash, damage, load, afterburner."""
    has = _bones(name)
    base = []
    if has('TURRET01'):
        base += ['Turret = TURRET01'] + ['TurretPitch = TURRETEL01'] * has('TURRETEL01')
    if has('MUZZLE01'):
        base += ['WeaponRecoilBone = PRIMARY BARREL'] * has('BARREL01')
        base += ['WeaponMuzzleFlash = PRIMARY MUZZLEFX', 'WeaponFireFXBone = PRIMARY MUZZLE', 'WeaponLaunchBone = PRIMARY MUZZLE']
    extra = {'': []}
    if has('LOAD01'):
        base.append('HideSubObject = LOAD01 LOAD02 LOAD03')
        extra['CARRYING'] = ['ShowSubObject = LOAD01 LOAD02 LOAD03']
    if has('BURNER01'):
        base.append('HideSubObject = AFTERBURN01 AFTERBURN02')
        extra['JETAFTERBURNER'] = ['ShowSubObject = AFTERBURN01 AFTERBURN02']
    if 'Tank' in name:
        base.append('HideSubObject = ARMOR01 ARMOR02')
    if has('BLADE01'):
        extra['ACTIVELY_CONSTRUCTING'] = None
    rows = []
    for body, (condition, more) in itertools.product(('', 'DAMAGED', 'REALLYDAMAGED', 'RUBBLE'), extra.items()):
        s = 'D' if body else ''
        lines = ['Model = %s' % (name + s)] + base
        if more is None:
            lines += ['Animation = %s.%s' % (name + s, name[:12] + 'B' + s), 'AnimationMode = LOOP']
        else:
            lines += more + (_loop(name, s) if not s or name[:12] + 'L' + s in files() else [])
        if body:
            lines.append('ParticleSysBone = SMOKE01 TestDamageSmoke')
        if body in ('REALLYDAMAGED', 'RUBBLE'):
            lines.append('ParticleSysBone = SMOKE01 TestDamageFire')
        rows.append(('%s %s' % (body, condition), lines))
    head = {'treads': 'W3DTankDraw', 'wheels': 'W3DTruckDraw', 'plain': 'W3DModelDraw'}[kind]
    out = '  Draw = %s ModuleTag_Draw\n    OkToChangeModelColor = Yes\n' % head
    if has('BARREL01'):
        big = 'Tank' in name or 'Artillery' in name
        out += '    InitialRecoilSpeed = %d\n    MaxRecoilDistance = %.1f\n    RecoilSettleSpeed = %d\n' % ((90, 3.0, 8) if big else (30, 0.8, 10))
    if kind == 'treads':
        out += '    TrackMarks = tmtrack.tga\n    TreadAnimationRate = 2.0\n    TreadDriveSpeedFraction = 0.3\n    TreadPivotSpeedFraction = 0.6\n'
        out += '    TreadDebrisLeft = TestTreadDust\n    TreadDebrisRight = TestTreadDust\n'
    if kind == 'wheels':
        wheels = 8 if has('TIRE1L') else 6 if has('TIREML') else 4
        out += '    TrackMarks = tmtrack.tga\n    Dust = TestTreadDust\n    DirtSpray = TestTreadDust\n    PowerslideSpray = TestTreadDust\n'
        out += ''.join('    %sTireBone = %s\n' % t for t in TIRES[wheels]) + '    TireRotationMultiplier = 0.2\n    PowerslideRotationAddition = 0.0\n'
        if has('CAB01'):
            out += '    CabBone = CAB01\n    CabRotationMultiplier = 0.4\n    RotationDamping = 0.2\n'
    return out + _states(rows, 'DefaultConditionState') + '  End\n'


def soldier(name):
    """Draw module of a soldier: stands and looks around, walks, aims, fires, walks while aiming, dies; between standing
    and aiming a transition raises the weapon."""
    base = ['Model = ' + name, 'WeaponMuzzleFlash = PRIMARY MUZZLEFX', 'WeaponFireFXBone = PRIMARY MUZZLE', 'WeaponLaunchBone = PRIMARY MUZZLE']
    anim = lambda a, mode, *more: base + ['Animation = %s.%s' % (gen_models.SKELETON, a), 'AnimationMode = ' + mode] + list(more)
    stand = base + ['IdleAnimation = %s.TM_SolStand 0 3' % gen_models.SKELETON, 'IdleAnimation = %s.TM_SolIdle' % gen_models.SKELETON,
                    'AnimationMode = ONCE', 'TransitionKey = TRANS_Stand']
    aim = anim('TM_SolAim', 'LOOP', 'TransitionKey = TRANS_Aim')
    rows = [('', stand)]
    for bits in itertools.product((0, 1), repeat=4):
        moving, attacking, firing, dying = bits
        if not any(bits):
            continue
        conditions = ' '.join(c for c, b in zip(('MOVING', 'ATTACKING', 'FIRING_A', 'DYING'), bits) if b)
        rows.append((conditions, anim('TM_SolDie', 'ONCE') if dying else
                     anim('TM_SolWalk', 'LOOP') if moving and not (attacking or firing) else
                     anim('TM_SolAimWalk', 'LOOP') if moving else aim))
    out = '  Draw = W3DModelDraw ModuleTag_Draw\n    OkToChangeModelColor = Yes\n' + _states(rows, 'DefaultConditionState')
    for a, b, mode in (('Stand', 'Aim', 'ONCE'), ('Aim', 'Stand', 'ONCE_BACKWARDS')):
        out += '    TransitionState = TRANS_%s TRANS_%s\n' % (a, b)
        out += ''.join('      %s\n' % line for line in ['Model = ' + name, 'Animation = %s.TM_SolRaise' % gen_models.SKELETON, 'AnimationMode = ' + mode] +
                       (['Flags = START_FRAME_LAST'] if b == 'Stand' else [])) + '    End\n'
    return out + '  End\n'


def plain(name, colour=False, module='W3DModelDraw', more=''):
    return '  Draw = %s ModuleTag_Draw\n%s%s    DefaultConditionState\n      Model = %s\n    End\n  End\n' % (
        module, '    OkToChangeModelColor = Yes\n' if colour else '', more, name)


def tree(name, texture):
    return ('  Draw = W3DTreeDraw ModuleTag_Draw\n    ModelName = %s\n    TextureName = %s\n    MoveOutwardTime = 300\n    MoveInwardTime = 1500\n'
            '    MoveOutwardDistanceFactor = 1.0\n    DarkeningFactor = 0.0\n    DoTopple = Yes\n    KillWhenFinishedToppling = Yes\n'
            '    SinkDistance = 20\n    SinkTime = 4000\n    DoShadow = Yes\n    ToppleFX = FX_TestDust\n    BounceFX = FX_TestDust\n  End\n') % (name, texture)


# ---------------------------------------------------------------------------------------------
# Effects

def _system(name, shader, texture, lifetime, system, size, rate, alpha, colours, burst, count, velocity, drift=(0, 0, 0), priority='WEAPON_EXPLOSION', more=()):
    c = ['Color%d = R:%d G:%d B:%d %d' % (k + 1, r, g, b, f) for k, (r, g, b, f) in enumerate(colours)]
    a = ['Alpha%d = %.2f %.2f %d' % (k + 1, lo, hi, f) for k, (lo, hi, f) in enumerate(alpha)]
    lines = ['Priority = ' + priority, 'IsOneShot = No', 'Shader = ' + shader, 'Type = PARTICLE', 'ParticleName = ' + texture, 'AngleZ = 0.00 6.28',
             'AngularRateZ = -0.04 0.04', 'AngularDamping = 0.99 0.99', 'VelocityDamping = 0.96 0.98', 'Lifetime = %.2f %.2f' % lifetime, 'SystemLifetime = %d' % system,
             'Size = %.2f %.2f' % size, 'SizeRate = %.2f %.2f' % rate, 'SizeRateDamping = 0.98 0.98'] + a + c + [
             'BurstDelay = %.2f %.2f' % burst, 'BurstCount = %.2f %.2f' % count, 'DriftVelocity = X:%.2f Y:%.2f Z:%.2f' % drift,
             'VelocityType = SPHERICAL', 'VelSpherical = %.2f %.2f' % velocity, 'VolumeType = POINT'] + list(more)
    return 'ParticleSystem %s\n%sEnd\n' % (name, ''.join('  %s\n' % line for line in lines))


def particle_systems():
    fire = [(255, 220, 130, 0), (240, 120, 40, 12), (60, 20, 8, 30)]
    return '\n' + '\n'.join((
        _system('TestFireball', 'ADDITIVE', 'tmglow.tga', (18, 32), 3, (5, 9), (0.8, 1.4), [(1, 1, 0), (0, 0, 32)], fire, (1, 1), (5, 7), (0.6, 1.8), (0, 0, 0.3)),
        _system('TestBlastSmoke', 'ALPHA', 'testsmoke.tga', (50, 90), 6, (8, 12), (0.4, 0.7), [(0, 0, 0), (0.7, 0.9, 8), (0, 0, 90)],
                [(90, 80, 70, 0), (40, 38, 36, 60)], (1, 1), (2, 4), (0.4, 1.2), (0, 0, 0.5)),
        _system('TestSparks', 'ADDITIVE', 'tmglow.tga', (20, 40), 2, (0.8, 1.4), (-0.02, -0.01), [(1, 1, 0), (0, 0, 40)],
                [(255, 230, 160, 0), (255, 140, 40, 30)], (1, 1), (8, 12), (1.2, 2.6), more=['Gravity = 0.08']),
        _system('TestDustCloud', 'ALPHA', 'testsmoke.tga', (60, 110), 20, (12, 22), (0.4, 0.8), [(0, 0, 0), (0.5, 0.7, 12), (0, 0, 110)],
                [(190, 170, 140, 0), (150, 140, 120, 80)], (1, 1), (2, 3), (0.8, 2.2), (0, 0, 0.2)),
        _system('TestDamageSmoke', 'ALPHA', 'testsmoke.tga', (60, 90), 0, (4, 6), (0.10, 0.18), [(0, 0, 0), (0.5, 0.7, 12), (0, 0, 90)],
                [(60, 56, 54, 0), (30, 30, 32, 60)], (5, 7), (1, 1), (0.05, 0.15), (0.1, 0.05, 0.5), 'CONSTANT'),
        _system('TestDamageFire', 'ADDITIVE', 'tmglow.tga', (14, 24), 0, (4, 6), (0.02, 0.05), [(0.8, 1, 0), (0, 0, 24)], fire, (2, 3), (1, 2), (0.05, 0.2), (0, 0, 0.35), 'CONSTANT'),
        _system('TestPlume', 'ALPHA', 'testsmoke.tga', (90, 130), 0, (4, 5), (0.10, 0.16), [(0, 0, 0), (0.35, 0.5, 20), (0, 0, 130)],
                [(225, 225, 228, 0), (190, 190, 195, 100)], (6, 9), (1, 1), (0.02, 0.08), (0.15, 0.1, 0.45), 'CONSTANT'),
        _system('TestTreadDust', 'ALPHA', 'testsmoke.tga', (18, 30), 0, (2, 3), (0.12, 0.2), [(0, 0, 0), (0.35, 0.5, 5), (0, 0, 30)],
                [(180, 160, 130, 0)], (3, 5), (1, 1), (0.1, 0.4), (0, 0, 0.12), 'DUST_TRAIL'),
        _system('TestMissileTrail', 'ALPHA', 'testsmoke.tga', (30, 50), 0, (1.6, 2.2), (0.08, 0.14), [(0.8, 0.9, 0), (0, 0, 50)],
                [(235, 235, 235, 0), (170, 170, 170, 40)], (0, 0), (1, 1), (0.02, 0.08), (0, 0, 0.05), 'WEAPON_TRAIL')))


def fx_lists():
    """Effects of weapons, deaths and collapses: tracers, light, shaking view, scorch marks, particles."""
    light = lambda r, g, b, radius, ms: '  LightPulse\n    Color = R:%d G:%d B:%d\n    Radius = %d\n    IncreaseTime = 0\n    DecreaseTime = %d\n  End\n' % (r, g, b, radius, ms)
    part = lambda name, more='': '  ParticleSystem\n    Name = %s\n%s  End\n' % (name, more)
    tracer = lambda width, length, p: ('  Tracer\n    DecayAt = 1.0\n    Length = %d\n    Width = %.1f\n    Color = R:255 G:220 B:140\n    Speed = 900\n'
                                       '    Probability = %.1f\n  End\n') % (length, width, p)
    scorch = lambda r: '  TerrainScorch\n    Type = RANDOM\n    Radius = %d\n  End\n' % r
    shake = lambda kind: '  ViewShake\n    Type = %s\n  End\n' % kind
    lists = {
        'FX_TestGunFire': tracer(0.6, 22, 0.6) + light(255, 200, 120, 30, 200),
        'FX_TestCannonFire': light(255, 180, 90, 60, 500) + part('TestMuzzleSmoke') + part('TestGroundRing') + tracer(1.0, 30, 1.0),
        'FX_TestHowitzerFire': light(255, 180, 90, 90, 700) + part('TestMuzzleSmoke') + part('TestBlastSmoke') + part('TestGroundRing') + shake('SUBTLE'),
        'FX_TestMissileFire': light(255, 200, 140, 40, 300) + part('TestMuzzleSmoke'),
        'FX_TestLaserFire': light(120, 180, 255, 60, 400) + part('TestSparks'),
        'FX_TestImpact': part('TestFireball') + part('TestSparks') + light(255, 170, 80, 50, 400) + scorch(8),
        'FX_TestBlast': part('TestFireball', '    Count = 3\n    Radius = 4 10 UNIFORM\n') + part('TestBlastSmoke') + part('TestSparks') + part('TestGroundRing') +
        light(255, 170, 80, 110, 900) + scorch(18) + shake('NORMAL'),
        'FX_TestVehicleDeath': part('TestFireball') + part('TestBlastSmoke') + part('TestSparks') + light(255, 170, 80, 70, 700) + scorch(12) + shake('SUBTLE'),
        'FX_TestStructureDeath': part('TestFireball', '    Count = 5\n    Radius = 5 22 UNIFORM\n    Height = 2 14 UNIFORM\n') +
        part('TestDustCloud', '    Count = 3\n    Radius = 4 20 UNIFORM\n') + part('TestSparks') + light(255, 170, 80, 160, 1500) + scorch(30) + shake('STRONG'),
        'FX_TestDust': part('TestDustCloud'),
    }
    return ''.join('\nFXList %s\n%sEnd\n' % item for item in lists.items())


def ocl_lists():
    debris = lambda models, count, mass, lo, hi: ('  CreateDebris\n    ModelNames = %s\n    Mass = %.1f\n    Count = %d\n    Disposition = SEND_IT_FLYING\n'
                                                  '    DispositionIntensity = %d\n    MinLifetime = 2000\n    MaxLifetime = 4000\n    Shadow = SHADOW_VOLUME\n  End\n') % (
                                                      ' '.join(models), mass, count, lo + hi)
    return ''.join('ObjectCreationList %s\n%sEnd\n\n' % item for item in (
        ('OCL_TestVehicleDebris', debris(('TestDebris', 'TM_Debris2', 'TM_Debris3'), 4, 5.0, 3, 5)),
        ('OCL_TestStructureDebris', debris(('TestDebris', 'TM_Debris3'), 9, 8.0, 4, 8)),
        ('OCL_TestCratesDebris', debris(('TestDebris',), 3, 3.0, 2, 3))))


def effect_objects(laser=None):
    """Objects the effects create by name: tracer, flash of a garrison, laser beam (laser: another TestLaserBeam), missile,
    howitzer shell."""
    out = ['''Object GenericTracer
  EditorSorting = SYSTEM
  KindOf = NO_COLLIDE IMMOBILE DRAWABLE_ONLY
  Draw = W3DTracerDraw ModuleTag_Draw
  End
End

Object GarrisonGun
  EditorSorting = SYSTEM
  KindOf = NO_COLLIDE IMMOBILE DRAWABLE_ONLY
  Draw = W3DModelDraw ModuleTag_Draw
    DefaultConditionState
      Model = NONE
    End
    ConditionState = FIRING_A
      Model = TM_GarFlash
    End
  End
End

''', laser or '''Object TestLaserBeam
  EditorSorting = SYSTEM
  KindOf = IMMOBILE
  Body = ActiveBody ModuleTag_Body
    MaxHealth = 1.0
    InitialHealth = 1.0
  End
  Draw = W3DLaserDraw ModuleTag_Draw
    NumBeams = 3
    InnerBeamWidth = 0.6
    OuterBeamWidth = 3.0
    InnerColor = R:255 G:255 B:255 A:250
    OuterColor = R:60 G:120 B:255 A:150
    MaxIntensityLifetime = 100
    FadeLifetime = 200
    Texture = exlaser.tga
    Segments = 1
  End
  ClientUpdate = LaserUpdate ModuleTag_Laser
  End
  Behavior = DeletionUpdate ModuleTag_Deletion
    MinLifetime = 300
    MaxLifetime = 300
  End
  Geometry = CYLINDER
  GeometryMajorRadius = 1.0
  GeometryHeight = 1.0
  GeometryIsSmall = Yes
End
''']
    shot = '''Object %(name)s
  EditorSorting = SYSTEM
  KindOf = PROJECTILE
  VisionRange = 0.0
  ShroudClearingRange = 0.0
  ArmorSet
    Conditions = None
    Armor = DefaultArmor
    DamageFX = TestUnitDamageFX
  End
  Body = ActiveBody ModuleTag_Body
    MaxHealth = 100.0
    InitialHealth = 100.0
  End
%(draw)s%(behaviour)s  Behavior = PhysicsBehavior ModuleTag_Physics
    Mass = 1.0
  End
  Behavior = DestroyDie ModuleTag_Die
  End
%(extra)s  Shadow = SHADOW_VOLUME
  Geometry = CYLINDER
  GeometryMajorRadius = 1.0
  GeometryMinorRadius = 1.0
  GeometryHeight = 1.0
  GeometryIsSmall = Yes
End
'''
    for side in 'AB':
        out.append(shot % dict(name='TestMissile' + side, draw=plain('TM_Missile' + side), extra='  Locomotor = SET_NORMAL TestMissileLocomotor\n',
                               behaviour='  Behavior = MissileAIUpdate ModuleTag_AI\n    TryToFollowTarget = Yes\n    FuelLifetime = 4000\n    InitialVelocity = 120\n'
                               '    IgnitionDelay = 0\n    DistanceToTravelBeforeTurning = 10\n    DistanceToTargetForLock = 10\n    DetonateOnNoFuel = Yes\n  End\n'))
    out.append(shot % dict(name='TestArtilleryShell', draw=plain('TM_Shell'), extra='',
                           behaviour='  Behavior = DumbProjectileBehavior ModuleTag_Projectile\n    DetonateCallsKill = No\n    FirstHeight = 60\n    SecondHeight = 60\n'
                           '    FirstPercentIndent = 30%\n    SecondPercentIndent = 70%\n    OrientToFlightPath = Yes\n  End\n'))
    return '\n'.join(out)
