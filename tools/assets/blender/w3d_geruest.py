# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# W3D skeleton of the nature models from our own recipe: writes a W3D file
# entirely anew from our own geometry (vertices, normals, triangles, UV) and fixes every other value according to its
# meaning in the engine source (Code/Renderer/WW3D2: w3d_file.h, meshmdlio.cpp, meshgeometry.cpp,
# w3d_util.cpp, htree.cpp, hlod.cpp, texture.cpp). Nothing is read from EA files; the only interface to EA's
# data are the names that the INIs expect (model name = mesh or container name, bone AFLAME01).
#
#   python w3d_geruest.py zeigen <file.w3d>            all values of the file with the rule by which they are set
#
# As a module: `geometrie`(daten) reads only the geometry of a W3D file; `requisit`(...) and `baum`(...) write anew;
# `soll`(...) checks a file against the rebuild from its own geometry (natur_bauen.py `pruefen`).
import math
import struct
import sys

# ------------------------------------------------------------------------------------------------
# Abschnittskennungen (w3d_file.h, enum W3D_CHUNK_*)
# ------------------------------------------------------------------------------------------------
MESH, VERTICES, VERTEX_NORMALS, MESH_HEADER3, TRIANGLES, VERTEX_SHADE_INDICES = 0x0000, 0x0002, 0x0003, 0x001F, 0x0020, 0x0022
MATERIAL_INFO, SHADERS, VERTEX_MATERIALS, VERTEX_MATERIAL, VERTEX_MATERIAL_NAME, VERTEX_MATERIAL_INFO = \
    0x0028, 0x0029, 0x002A, 0x002B, 0x002C, 0x002D
TEXTURES, TEXTURE, TEXTURE_NAME, MATERIAL_PASS, VERTEX_MATERIAL_IDS, SHADER_IDS = 0x0030, 0x0031, 0x0032, 0x0038, 0x0039, 0x003A
TEXTURE_STAGE, TEXTURE_IDS, STAGE_TEXCOORDS = 0x0048, 0x0049, 0x004A
HIERARCHY, HIERARCHY_HEADER, PIVOTS = 0x0100, 0x0101, 0x0102
HLOD, HLOD_HEADER, HLOD_LOD_ARRAY, HLOD_SUB_OBJECT_ARRAY_HEADER, HLOD_SUB_OBJECT = 0x0700, 0x0701, 0x0702, 0x0703, 0x0704
UNTER = {MESH, VERTEX_MATERIALS, VERTEX_MATERIAL, TEXTURES, TEXTURE, MATERIAL_PASS, TEXTURE_STAGE, HIERARCHY, HLOD,
         HLOD_LOD_ARRAY}
NAME_LEN = 16                                         # W3D_NAME_LEN


def version(haupt, neben):
    return (haupt << 16) | neben                      # W3D_MAKE_VERSION


# ------------------------------------------------------------------------------------------------
# Recipe: every value with a reason
# ------------------------------------------------------------------------------------------------
# Netzkopf (W3dMeshHeader3Struct)
MESH_VERSION = version(4, 2)          # W3D_CURRENT_MESH_VERSION; from 4.1 meshmdlio.cpp reads the geometry type from the attributes
MESH_FLAG_NONE = 0x00000000           # geometry type NORMAL (0): no skin, not aligned to the camera; not hidden;
                                      # no collision bits (collision comes in the game from the INI geometry, not from the
                                      # mesh); no PRELIT_* (the engine computes light per vertex from the normals)
MESH_FLAG_TWO_SIDED = 0x00002000      # W3D_MESH_FLAG_TWO_SIDED -> MeshGeometryClass::TWO_SIDED: without back-face culling.
                                      # Only the tree: its cards and branch layers are simple faces that are seen from
                                      # both sides. Rocks and drum are closed bodies, where culling saves
                                      # half the pixels.
# W3D_MESH_FLAG_CAST_SHADOW (0x8000) stays off: the tree's shadow comes from the tree buffer (DoShadow) or
# the shadow map.
SORT_LEVEL = 0                        # SORT_LEVEL_NONE: opaque or alpha test writes depth, needs no sorting
PRELIT_VERSION = 0                    # no lightmap tool involved
VERTEX_CHANNELS = 0x1 | 0x2           # W3D_VERTEX_CHANNEL_LOCATION | _NORMAL; UV are in the material pass
FACE_CHANNELS = 0x1                   # W3D_FACE_CHANNEL_FACE (W3dTriStruct)
SURFACE_TYPE_DEFAULT = 13             # W3D_SURFACE_TYPES: ends up only in collision results (aabtree.cpp,
                                      # meshgeometry.cpp), the game reads it nowhere; DEFAULT is the neutral value
                                      # (this is how BaseHeightMap reports the terrain too)

# Vertex material (W3dVertexMaterialStruct): values of W3d_Vertex_Material_Reset, the default setting of the engine
VM_ATTRIBUTE = 0x00000000             # W3DVERTMAT_STAGE0_MAPPING_UV (texture by UV), no depth cueing, no
                                      # ARGB_EMISSIVE_ONLY, no COPY_SPECULAR_TO_DIFFUSE
VM_AMBIENT = (255, 255, 255)          # ambient light acts fully: the texture carries the colour
VM_DIFFUSE = (255, 255, 255)          # directional light acts fully (texture x light)
VM_SPECULAR = (0, 0, 0)               # matt natural surfaces (stone, bark, needles, old paint): no specular highlight
VM_EMISSIVE = (0, 0, 0)               # does not glow itself
VM_SHININESS = 1.0                    # default of the engine; without a specular colour without effect (ffp.vs.hlsl: specular x m_specular)
VM_OPACITY = 1.0                      # opaque; see-through at the tree only via the alpha test
VM_TRANSLUCENCY = 0.0                 # no translucency

# Shader (W3dShaderStruct, 16 bytes): W3d_Shader_Reset, plus texture on; the tree additionally with alpha test.
# Obsolete fields (ColorMask, FogFunc, ShaderPreset) and the filler byte are not read by W3dUtilityClass::Convert_Shader --
# they stay 0 as in W3d_Shader_Reset. PostDetail* is set by Convert_Shader from the detail fields, the file values
# are ignored; 0 = DISABLE.
DEPTHCOMPARE_PASS_LEQUAL = 3          # depth test as everywhere in the scene
DEPTHMASK_WRITE_ENABLE = 1            # writes depth (opaque or alpha test)
DESTBLENDFUNC_ZERO = 0                # no blending: the target is replaced
PRIGRADIENT_MODULATE = 1              # texture x light per vertex
SECGRADIENT_DISABLE = 0               # no additional gloss
SRCBLENDFUNC_ONE = 1                  # source unchanged
TEXTURING_ENABLE = 1                  # Textur an
DETAILFUNC_DISABLE = 0                # no second texture stage
ALPHATEST_DISABLE, ALPHATEST_ENABLE = 0, 1   # tree: cards with hard alpha (the image cuts the contour)


def shader(alphatest):
    return bytes([DEPTHCOMPARE_PASS_LEQUAL, DEPTHMASK_WRITE_ENABLE, 0, DESTBLENDFUNC_ZERO, 0, PRIGRADIENT_MODULATE,
                  SECGRADIENT_DISABLE, SRCBLENDFUNC_ONE, TEXTURING_ENABLE, DETAILFUNC_DISABLE, DETAILFUNC_DISABLE, 0,
                  ALPHATEST_ENABLE if alphatest else ALPHATEST_DISABLE, DETAILFUNC_DISABLE, DETAILFUNC_DISABLE, 0])


# Texture: no W3D_CHUNK_TEXTURE_INFO -- without it texture.cpp (Load_Texture) loads with all mip levels as a colour texture,
# exactly the desired behaviour; the DDS brings its mip chain itself.

# Hierarchy and HLOD (the tree only; Generals draws it through W3DModelDraw and needs the bone AFLAME01)
HTREE_VERSION = version(4, 1)         # W3D_CURRENT_HTREE_VERSION (no pre-3.0 root compensation in htree.cpp)
HLOD_VERSION = version(1, 0)          # W3D_CURRENT_HLOD_VERSION
WURZEL = 'ROOTTRANSFORM'              # name that htree.cpp itself gives the root; root = foot point of the tree
NO_MAX_SCREEN_SIZE = 3.4028234663852886e38   # WWMATH_FLOAT_MAX: a single LOD level, always the highest
BAUM_NETZ = 'BAUM'                    # own mesh name: W3DTreeBuffer takes the first sub-object, W3DModelDraw
                                      # does not address the mesh by name
FEUER_KNOCHEN = 'AFLAME01'            # interface: ParticleSysBone = AFlame01 ... in the INIs (fire, embers)
ASTSCHICHT_NZ = 0.5                   # triangles with |n_z| > 0.5 count as a horizontal branch layer (fire point)


def name16(s):
    b = s.upper().encode('ascii')
    if len(b) >= NAME_LEN:
        raise ValueError('Name too long for W3D (max. 15 characters): %s' % s)
    return b + b'\0' * (NAME_LEN - len(b))


# ------------------------------------------------------------------------------------------------
# Reading (geometry only)
# ------------------------------------------------------------------------------------------------
def abschnitte(daten):
    p = 0
    while p + 8 <= len(daten):
        typ, groesse = struct.unpack('<II', daten[p:p + 8])
        n = groesse & 0x7FFFFFFF
        yield typ, daten[p + 8:p + 8 + n]
        p += 8 + n


def text(b):
    return b.split(b'\0', 1)[0].decode('latin-1')


def geometrie(daten):
    """Per mesh {name, `ecken`, `normalen`, `dreiecke`, uv, `textur`} in model coordinates (mesh vertices plus offset of the bone
    the mesh hangs on). Everything else in the file is skipped."""
    knochen, unter = {}, {}
    for typ, b in abschnitte(daten):
        if typ == HIERARCHY:
            for t2, x in abschnitte(b):
                if t2 == PIVOTS:
                    for i in range(len(x) // 60):
                        s = x[60 * i:60 * i + 60]
                        knochen[i] = struct.unpack('<3f', s[20:32])
        elif typ == HLOD:
            for t2, x in abschnitte(b):
                if t2 == HLOD_LOD_ARRAY:
                    for t3, y in abschnitte(x):
                        if t3 == HLOD_SUB_OBJECT:
                            unter[text(y[4:36]).split('.')[-1]] = struct.unpack('<I', y[:4])[0]
    out = []
    for typ, b in abschnitte(daten):
        if typ != MESH:
            continue
        g = {'textur': None, 'uv': []}
        for t2, x in abschnitte(b):
            if t2 == MESH_HEADER3:
                g['name'] = text(x[8:24])
            elif t2 == VERTICES:
                g['ecken'] = [struct.unpack('<3f', x[12 * i:12 * i + 12]) for i in range(len(x) // 12)]
            elif t2 == VERTEX_NORMALS:
                g['normalen'] = [struct.unpack('<3f', x[12 * i:12 * i + 12]) for i in range(len(x) // 12)]
            elif t2 == TRIANGLES:
                g['dreiecke'] = [struct.unpack('<3I', x[32 * i:32 * i + 12]) for i in range(len(x) // 32)]
            elif t2 == TEXTURES:
                for _, tx in abschnitte(x):
                    for t3, y in abschnitte(tx):
                        if t3 == TEXTURE_NAME:
                            g['textur'] = text(y)
            elif t2 == MATERIAL_PASS:
                for t3, y in abschnitte(x):
                    if t3 == TEXTURE_STAGE:
                        for t4, z in abschnitte(y):
                            if t4 == STAGE_TEXCOORDS:
                                g['uv'] = [struct.unpack('<2f', z[8 * i:8 * i + 8]) for i in range(len(z) // 8)]
        v = knochen.get(unter.get(g['name']), (0.0, 0.0, 0.0))
        g['ecken'] = [(p[0] + v[0], p[1] + v[1], p[2] + v[2]) for p in g['ecken']]
        out.append(g)
    return out


# ------------------------------------------------------------------------------------------------
# Computing
# ------------------------------------------------------------------------------------------------
def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _kreuz(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _punkt(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def ebene(p0, p1, p2):
    """Face normal (winding of the vertices) and distance: meshgeometry.cpp reads Normal and Dist as the plane n.x = Dist."""
    n = _kreuz(_sub(p1, p0), _sub(p2, p0))
    flaeche2 = math.sqrt(_punkt(n, n))
    n = tuple(c / flaeche2 for c in n) if flaeche2 > 0 else (0.0, 0.0, 1.0)
    return n, _punkt(n, p0), flaeche2 / 2


def huelle(ecken):
    """Axis-aligned box and sphere: centre of the box, radius = largest distance of a vertex (contains all vertices; the
    engine takes both from the header for visibility and selection)."""
    mn = tuple(min(p[i] for p in ecken) for i in range(3))
    mx = tuple(max(p[i] for p in ecken) for i in range(3))
    m = tuple((mn[i] + mx[i]) / 2 for i in range(3))
    r = max(math.sqrt(_punkt(_sub(p, m), _sub(p, m))) for p in ecken)
    return mn, mx, m, r


def feuerpunkt(ecken, dreiecke):
    """Fire point of the tree: area-weighted centroid of the horizontal branch layers (|n_z| > ASTSCHICHT_NZ) --
    that is where the mass of the crown sits, which burns. Vertical outline cards and trunk do not count."""
    s, w = [0.0, 0.0, 0.0], 0.0
    for a, b, c in dreiecke:
        n, _, f = ebene(ecken[a], ecken[b], ecken[c])
        if abs(n[2]) > ASTSCHICHT_NZ:
            for i in range(3):
                s[i] += f * (ecken[a][i] + ecken[b][i] + ecken[c][i]) / 3
            w += f
    if w == 0:
        raise ValueError('Tree without horizontal branch layers -- fire point cannot be determined')
    return tuple(c / w for c in s)


# ------------------------------------------------------------------------------------------------
# Writing
# ------------------------------------------------------------------------------------------------
def abschnitt(typ, inhalt):
    if isinstance(inhalt, list):
        inhalt = b''.join(inhalt)
        return struct.pack('<II', typ, len(inhalt) | 0x80000000) + inhalt
    return struct.pack('<II', typ, len(inhalt)) + inhalt


def netz(name, container, g, beidseitig, alphatest):
    ecken, normalen, dreiecke, uv = g['ecken'], g['normalen'], g['dreiecke'], g['uv']
    if not (len(ecken) == len(normalen) == len(uv)):
        raise ValueError('%s: %d vertices, %d normals, %d UV' % (name, len(ecken), len(normalen), len(uv)))
    mn, mx, m, r = huelle(ecken)
    kopf = struct.pack('<II', MESH_VERSION, MESH_FLAG_TWO_SIDED if beidseitig else MESH_FLAG_NONE)
    kopf += name16(name) + (name16(container) if container else b'\0' * NAME_LEN)
    kopf += struct.pack('<IIIIiII', len(dreiecke), len(ecken), 1, 0, SORT_LEVEL, PRELIT_VERSION, 0)
    kopf += struct.pack('<II', VERTEX_CHANNELS, FACE_CHANNELS)
    kopf += struct.pack('<3f3f3ff', *mn, *mx, *m, r)
    dr = b''
    for a, b, c in dreiecke:
        n, d, _ = ebene(ecken[a], ecken[b], ecken[c])
        dr += struct.pack('<3II3ff', a, b, c, SURFACE_TYPE_DEFAULT, *n, d)
    vm_info = struct.pack('<I', VM_ATTRIBUTE) + b''.join(bytes(list(f) + [0]) for f in
                                                          (VM_AMBIENT, VM_DIFFUSE, VM_SPECULAR, VM_EMISSIVE))
    vm_info += struct.pack('<3f', VM_SHININESS, VM_OPACITY, VM_TRANSLUCENCY)
    # the vertex material is named like the texture (without extension); the name has no effect in the engine
    vm_name = g['textur'].rsplit('.', 1)[0].encode('ascii') + b'\0'
    teile = [
        abschnitt(MESH_HEADER3, kopf),
        abschnitt(VERTICES, b''.join(struct.pack('<3f', *p) for p in ecken)),
        abschnitt(VERTEX_NORMALS, b''.join(struct.pack('<3f', *n) for n in normalen)),
        abschnitt(TRIANGLES, dr),
        # every vertex is lit with its own normal (the normals at seams are already averaged)
        abschnitt(VERTEX_SHADE_INDICES, struct.pack('<%dI' % len(ecken), *range(len(ecken)))),
        abschnitt(MATERIAL_INFO, struct.pack('<IIII', 1, 1, 1, 1)),   # one pass, one material, one shader, one texture
        abschnitt(VERTEX_MATERIALS, [abschnitt(VERTEX_MATERIAL, [abschnitt(VERTEX_MATERIAL_NAME, vm_name),
                                                                 abschnitt(VERTEX_MATERIAL_INFO, vm_info)])]),
        abschnitt(SHADERS, shader(alphatest)),
        abschnitt(TEXTURES, [abschnitt(TEXTURE, [abschnitt(TEXTURE_NAME, g['textur'].encode('ascii') + b'\0')])]),
        # pass 0: material 0, shader 0, stage 0 with texture 0 and one UV per vertex (index 0 = the same for all vertices)
        abschnitt(MATERIAL_PASS, [abschnitt(VERTEX_MATERIAL_IDS, struct.pack('<I', 0)),
                                  abschnitt(SHADER_IDS, struct.pack('<I', 0)),
                                  abschnitt(TEXTURE_STAGE, [abschnitt(TEXTURE_IDS, struct.pack('<I', 0)),
                                                            abschnitt(STAGE_TEXCOORDS,
                                                                      b''.join(struct.pack('<2f', *t) for t in uv))])]),
    ]
    return abschnitt(MESH, teile)


def pivot(name, eltern, lage):
    # htree.cpp does not read Euler angles, the rotation comes from the quaternion: no rotation (0, 0, 0, 1)
    return name16(name) + struct.pack('<i3f3f4f', eltern, *lage, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0)


def f32(werte):
    """Round to float32 as they stand in the file: derived values (hull, planes, bones) compute with exactly
    these numbers, so that a rebuild from the file gives the same bytes."""
    return [struct.unpack('<%df' % len(w), struct.pack('<%df' % len(w), *w)) for w in werte]


def _geo(g, textur):
    return dict(g, textur=textur, ecken=f32(g['ecken']), normalen=f32(g['normalen']), uv=f32(g['uv']),
                dreiecke=[tuple(int(i) for i in d) for d in g['dreiecke']])


def requisit(modell, g, textur):
    """Rock or drum: one mesh under the model name, without hierarchy (W3DModelDraw finds the model through the
    mesh name), opaque, single-sided."""
    g = _geo(g, textur)
    return netz(modell, '', g, beidseitig=False, alphatest=False)


def baum(modell, g, textur):
    """Tree: hierarchy and HLOD under the model name with one mesh (W3DTreeBuffer demands exactly one simple mesh
    as sub-object 0 and takes over its bone offset) and the fire bone. Mesh and root lie at the foot point
    (0, 0, 0): the vertices are in model coordinates, the offset is 0."""
    g = _geo(g, textur)
    f = feuerpunkt(g['ecken'], g['dreiecke'])
    knochen = [(WURZEL, -1, (0.0, 0.0, 0.0)), (BAUM_NETZ, 0, (0.0, 0.0, 0.0)), (FEUER_KNOCHEN, 0, f)]
    hier = abschnitt(HIERARCHY, [
        abschnitt(HIERARCHY_HEADER, struct.pack('<I', HTREE_VERSION) + name16(modell) +
                  struct.pack('<I3f', len(knochen), 0.0, 0.0, 0.0)),
        abschnitt(PIVOTS, b''.join(pivot(*k) for k in knochen)),
    ])
    voll = ('%s.%s' % (modell, BAUM_NETZ)).upper().encode('ascii')
    hlod = abschnitt(HLOD, [
        abschnitt(HLOD_HEADER, struct.pack('<II', HLOD_VERSION, 1) + name16(modell) + name16(modell)),
        abschnitt(HLOD_LOD_ARRAY, [abschnitt(HLOD_SUB_OBJECT_ARRAY_HEADER, struct.pack('<If', 1, NO_MAX_SCREEN_SIZE)),
                                   abschnitt(HLOD_SUB_OBJECT, struct.pack('<I', 1) + voll +
                                             b'\0' * (2 * NAME_LEN - len(voll)))]),
    ])
    return hier + netz(BAUM_NETZ, modell, g, beidseitig=True, alphatest=True) + hlod


def neu_bauen(daten, modell, art):
    """Rebuild from the geometry of an existing file (the texture keeps its name)."""
    gs = geometrie(daten)
    if len(gs) != 1:
        raise ValueError('%s: %d meshes, expected 1' % (modell, len(gs)))
    return (baum if art == 'baum' else requisit)(modell, gs[0], gs[0]['textur'])


def soll(daten, modell, art, textur):
    """Checks a file against the recipe: it must be byte-identical to the rebuild from its own geometry (names,
    head, shader, material, bones and hull by rule) and name the expected texture. List of the deviations."""
    fehler = []
    gs = geometrie(daten)
    if len(gs) != 1:
        return ['%d meshes instead of 1' % len(gs)]
    if gs[0]['textur'] != textur:
        fehler.append('texture %s instead of %s' % (gs[0]['textur'], textur))
    erwartet = neu_bauen(daten, modell, art)
    if erwartet != daten:
        a, b = zeilen(daten), zeilen(erwartet)
        for x, y in zip(a, b):
            if x != y:
                fehler.append('is %s | should be %s' % (x, y))
        if len(a) != len(b):
            fehler.append('%d lines instead of %d' % (len(a), len(b)))
        if not fehler:
            fehler.append('bytes differ (geometry or order)')
    return fehler


def zeilen(daten):
    """Readable version of all skeleton values (without the geometry itself)."""
    z = []

    def netz_z(b):
        for t2, x in abschnitte(b):
            if t2 == MESH_HEADER3:
                v, a = struct.unpack('<II', x[:8])
                z.append('mesh %s container %r version %X attributes 0x%08X' % (text(x[8:24]), text(x[24:40]), v, a))
                z.append('  numbers %s channels %s' % (struct.unpack('<IIIIiII', x[40:68]), struct.unpack('<II', x[68:76])))
                z.append('  hull %s' % ' '.join('%.4f' % c for c in struct.unpack('<10f', x[76:116])))
            elif t2 == TRIANGLES:
                z.append('  triangles %d surfaces %s' % (len(x) // 32, sorted({struct.unpack('<I', x[32 * i + 12:32 * i + 16])[0]
                                                                                for i in range(len(x) // 32)})))
            elif t2 == VERTEX_SHADE_INDICES:
                idx = struct.unpack('<%dI' % (len(x) // 4), x)
                z.append('  shading %s' % ('per vertex' if list(idx) == list(range(len(idx))) else 'shared'))
            elif t2 == MATERIAL_INFO:
                z.append('  Materialinfo %s' % (struct.unpack('<IIII', x),))
            elif t2 == VERTEX_MATERIALS:
                for _, vm in abschnitte(x):
                    for t3, y in abschnitte(vm):
                        if t3 == VERTEX_MATERIAL_NAME:
                            z.append('  Vertexmaterial %s' % text(y))
                        elif t3 == VERTEX_MATERIAL_INFO:
                            z.append('    attributes 0x%08X colours %s gloss %.3f opacity %.3f translucency %.3f'
                                     % ((struct.unpack('<I', y[:4])[0], y[4:20].hex()) + struct.unpack('<3f', y[20:32])))
                        else:
                            z.append('    section 0x%04X' % t3)
            elif t2 == SHADERS:
                z.append('  Shader %s' % x.hex())
            elif t2 == TEXTURES:
                for _, tx in abschnitte(x):
                    for t3, y in abschnitte(tx):
                        z.append('  Textur %s' % text(y) if t3 == TEXTURE_NAME else '  Texturabschnitt 0x%04X' % t3)
            elif t2 in (VERTICES, VERTEX_NORMALS, MATERIAL_PASS):
                z.append('  section 0x%04X %d bytes' % (t2, len(x)))
            else:
                z.append('  foreign section 0x%04X' % t2)

    for typ, b in abschnitte(daten):
        if typ == MESH:
            netz_z(b)
        elif typ == HIERARCHY:
            for t2, x in abschnitte(b):
                if t2 == HIERARCHY_HEADER:
                    z.append('hierarchy %s version %X nodes %d centre %s' % (
                        text(x[4:20]), struct.unpack('<I', x[:4])[0], struct.unpack('<I', x[20:24])[0],
                        struct.unpack('<3f', x[24:36])))
                elif t2 == PIVOTS:
                    for i in range(len(x) // 60):
                        s = x[60 * i:60 * i + 60]
                        z.append('  bone %-14s parent %2d position %s euler %s rotation %s' % (
                            text(s[:16]), struct.unpack('<i', s[16:20])[0],
                            ' '.join('%.4f' % c for c in struct.unpack('<3f', s[20:32])),
                            ' '.join('%.1f' % c for c in struct.unpack('<3f', s[32:44])),
                            ' '.join('%.1f' % c for c in struct.unpack('<4f', s[44:60]))))
                else:
                    z.append('  foreign section 0x%04X' % t2)
        elif typ == HLOD:
            for t2, x in abschnitte(b):
                if t2 == HLOD_HEADER:
                    z.append('HLOD %s hierarchy %s version %X levels %d' % (
                        text(x[8:24]), text(x[24:40]), *struct.unpack('<II', x[:8])))
                elif t2 == HLOD_LOD_ARRAY:
                    for t3, y in abschnitte(x):
                        if t3 == HLOD_SUB_OBJECT_ARRAY_HEADER:
                            z.append('  level models %d up to image size %g' % struct.unpack('<If', y))
                        elif t3 == HLOD_SUB_OBJECT:
                            z.append('  sub-object bone %d %s' % (struct.unpack('<I', y[:4])[0], text(y[4:36])))
                else:
                    z.append('  foreign section 0x%04X' % t2)
        else:
            z.append('foreign section 0x%04X' % typ)
    return z


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'zeigen':
        print('\n'.join(zeilen(open(sys.argv[2], 'rb').read())))
    else:
        sys.exit(__doc__ or 'Usage: python w3d_geruest.py zeigen <file.w3d>')
