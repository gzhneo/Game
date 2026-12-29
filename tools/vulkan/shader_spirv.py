#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Translate shaders to SPIR-V and check them (Vulkan backend).

Translates every shader variant that the D3D11 backend builds at run time with DXC to SPIR-V
(Vulkan 1.3) and checks the result with spirv-val and the binding numbers (range per
register class). The variant catalogue below reproduces the macros with which the backend
calls `Compile_FFP_Shader`; every file from Data/Shaders/sm4 that does not occur there is translated
once without macros.

DXC: under Windows dxc.exe (vcpkg directx-dxc, variable DIRECTX_DXC_TOOL), under Linux the same
dxc.exe from the NuGet package Microsoft.Direct3D.DXC under Wine (the session start hook puts it into
/opt/dxc-<version>). Searched in this order: --dxc, environment variable DXC, /opt/dxc-*/dxc.exe,
dxc or dxc.exe in the search path.

Bindings as at run time (vulkandxc.cpp, vulkanspirv.h): constant buffers (b) keep their number,
textures (t) lie from 16 (t16 at 49), samplers (s) from 32, everything in set 0; the device layer puts every
stage into its own set on loading. The constant buffers keep the D3D layout (-fvk-use-dx-layout), so that the
C++ mirrors in rendercb.h hold for both APIs; SV_Position.w in the pixel shader as under Direct3D
(-fvk-use-dx-position-w). Language level HLSL 2018 (-HV 2018) as with
d3dcompiler_47: from HLSL 2021 ?: and && on vectors are no longer allowed component-wise
(post.ps.hlsl, terraintess.hs.hlsl); a rewrite with lerp or select would change under D3D11
the last bits of the image.

Usage:
    python3 tools/vulkan/shader_spirv.py                 all variants, output in a temp folder
    python3 tools/vulkan/shader_spirv.py --out FOLDER    keep SPIR-V files (for modulpruefung)
    python3 tools/vulkan/shader_spirv.py --liste         print only the catalogue
    python3 tools/vulkan/shader_spirv.py --nur ffp.vs    only variants whose name contains the text
    python3 tools/vulkan/shader_spirv.py --bindungen     additionally the occupied binding numbers

Return value: 0 = everything translated and valid, 1 = at least one variant not,
2 = tool missing or usage error.
"""

import argparse
import concurrent.futures
import glob
import os
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SHADER_DIR = os.path.join(ROOT, "Data", "Shaders", "sm4")
TOOL_DIR = os.path.dirname(os.path.abspath(__file__))

# Variants that are not game shaders: file -> (source folder, shader profile, extra DXC switches).
# Everything not listed here comes from SHADER_DIR with profile <stage>_6_0. Ray queries need
# shader model 6.5 and the SPIR-V extension; the other switches stay the same as for the game.
EIGENE_VARIANTEN = {
    "rayquery_probe.ps.hlsl": (TOOL_DIR, "ps_6_5", ("-fspv-extension=SPV_KHR_ray_query",)),
    "rayquery_probe.vs.hlsl": (TOOL_DIR, None, ()),
}

# Files that only make sense with their macro: the "every other file once" rule leaves them out and the catalogue
# lists their variants explicitly (at the end, so the numbers of the other variants stay the same).
NUR_MIT_MAKROS = {"rtselftest.ps.hlsl", "rockrays.ps.hlsl"}

# Binding shifts per register class, see the module text.
ZEITLIMIT = 300		# seconds per call; a hanging Wine must not hold the gate up
SHIFT_T = 16
SHIFT_S = 32
SHIFT_U = 48


def _stage(name):
    for suffix, stage in ((".vs.hlsl", "vs"), (".ps.hlsl", "ps"), (".hs.hlsl", "hs"), (".ds.hlsl", "ds")):
        if name.endswith(suffix):
            return stage
    return None


def katalog():
    """List of (file, macros) -- macros as a tuple of (name, value), as the backend sets them."""
    v = []

    def add(datei, *makros):
        v.append((datei, tuple(makros)))

    # Uber vertex shader: RenderCore::Get_FFP_Vertex_Shader (bits: normal, diffuse, specular,
    # texture coordinate sets 0..4, instanced, pixel light) and the tessellation input RenderCore::Tt_Vertex_Shader.
    for light in (False, True):
        for instanced in (False, True):
            for bits in range(8):
                if light and not bits & 1:
                    continue  # PIXEL_LIGHT only with a normal (RenderCore::Prepare_Draw)
                for tc in range(5):
                    m = []
                    if instanced:
                        m.append(("INSTANCED", "1"))
                    if light:
                        m.append(("PIXEL_LIGHT", "1"))
                    if bits & 1:
                        m.append(("HAS_NORMAL", "1"))
                    if bits & 2:
                        m.append(("HAS_DIFFUSE", "1"))
                    if bits & 4:
                        m.append(("HAS_SPECULAR", "1"))
                    m.append(("NUM_TEXCOORDS", str(tc)))
                    add("ffp.vs.hlsl", *m)
    for bits in range(8):
        for tc in range(5):
            m = []
            if bits & 1:
                m.append(("HAS_NORMAL", "1"))
            if bits & 2:
                m.append(("HAS_DIFFUSE", "1"))
            if bits & 4:
                m.append(("HAS_SPECULAR", "1"))
            m.append(("NUM_TEXCOORDS", str(tc)))
            m.append(("TERRAIN_TESS", "1"))
            add("ffp.vs.hlsl", *m)

    # Uber pixel shader, its soft particle variant (Get_FFP_Soft_Pixel_Shader) and the alpha-to-coverage variant.
    add("ffp.ps.hlsl")
    add("ffp.ps.hlsl", ("SOFT_PARTICLES", "1"))
    add("ffp.ps.hlsl", ("ALPHA_COVERAGE", "1"))  # Get_FFP_Coverage_Pixel_Shader
    add("ffp.ps.hlsl", ("PIXEL_LIGHT", "1"))  # Get_FFP_Light_Pixel_Shader
    add("ffp.ps.hlsl", ("PIXEL_LIGHT", "1"), ("ALPHA_COVERAGE", "1"))
    add("ffp.ps.hlsl", ("PIXEL_LIGHT", "1"), ("SNOW_COVER", "1"))
    add("ffp.ps.hlsl", ("PIXEL_LIGHT", "1"), ("ALPHA_COVERAGE", "1"), ("SNOW_COVER", "1"))

    # Shadow map vertex shader: RenderCore::Sh_Vertex_Shader, variants 0..11.
    for instanced in (False, True):
        for base in range(5 if instanced else 7):
            m = []
            if base == 5:
                m.append(("SHADOW_TREES", "1"))
            elif base == 6:
                m.append(("SHADOW_SKIN", "1"))
            elif base >= 1:
                m.append(("SHADOW_UV", str(base - 1)))
            if instanced:
                m.append(("SHADOW_INSTANCED", "1"))
            add("shadow.vs.hlsl", *m)

    # Post processing: RenderCore::Fx_Post_Shader (variants 1..127; the heat bit alone is heat.ps).
    post_bits = (("DO_FXAA", 1), ("DO_CAS", 2), ("DO_GRADE", 4), ("DO_HAZE", 8), ("DO_LIGHTS", 32), ("DO_DEBAND", 64))
    for variant in range(1, 128):
        if variant == 16:
            add("heat.ps.hlsl", ("HEAT_PASS", "1"))
            continue
        add("post.ps.hlsl", *[(name, "1") for name, bit in post_bits if variant & bit])
    add("post.ps.hlsl", ("DO_GAMMA", "1"))  # Fx_Gamma_Shader
    add("shockwave.ps.hlsl")

    # Bloom chain and heat mask (Fx_Glow_Shader), SSAO passes, upscale filters.
    for index in range(4):
        add("bloom.ps.hlsl", ("BLOOM_PASS", str(index)))
    add("heat.ps.hlsl", ("HEAT_PASS", "0"))
    for p in range(3):
        add("ssao.ps.hlsl", ("SSAO_PASS", str(p)))
    for p in range(2):
        add("gtao.ps.hlsl", ("GTAO_PASS", str(p)))
    for p in range(4):
        add("taa.ps.hlsl", ("TAA_PASS", str(p)))
    # Light pass on the opaque scene (Lt_Ensure_Shaders); lights.vs.hlsl comes with the plain files.
    for p in range(2):
        add("lights.ps.hlsl", ("LIGHT_PASS", str(p)))
    for f in range(4):
        add("upscale.ps.hlsl", ("UPSCALE_FILTER", str(f)))
    # Shadow mask and the atmosphere after the occlusion (Sh_Ensure_Resources).
    add("shadowmask.ps.hlsl")
    add("shorewash.ps.hlsl")
    add("shadowmask.ps.hlsl", ("ATMOSPHERE", "1"))
    # Scene conversion with the alpha target of a scene target without alpha (Fx_Convert_Scene).
    add("sceneconvert.ps.hlsl", ("SCENE_ALPHA", "1"))
    add("sceneconvert.ps.hlsl", ("TONEMAP", "1"))
    add("sceneconvert.ps.hlsl", ("TONEMAP", "1"), ("SCENE_ALPHA", "1"))

    # Terrain pixel shaders loaded by the game keep their source for the detail, rock and relief
    # variants (Td_Pixel_Shader, Tr_Pixel_Shader, Tn_Pixel_Shader, Tb_Pixel_Shader; Td_Is_Terrain_Shader names them).
    for datei in ("terrain.ps.hlsl", "terrainnoise.ps.hlsl", "terrainnoise2.ps.hlsl", "roadnoise2.ps.hlsl"):
        add(datei)
        add(datei, ("TERRAIN_DETAIL", "1"))
        add(datei, ("TERRAIN_ROCK", "1"))
        add(datei, ("TERRAIN_ROCK", "1"), ("TERRAIN_DETAIL", "1"))
        for detail in (False, True):
            for rock in (False, True):
                m = [("TERRAIN_NORMAL", "1")]
                if detail:
                    m.append(("TERRAIN_DETAIL", "1"))
                if rock:
                    m.append(("TERRAIN_ROCK", "1"))
                add(datei, *m)
        # Terrain light per pixel with every combination of the other layers (Tb_Pixel_Shader).
        for k in range(8):
            m = [("TERRAIN_LIGHT", "1")]
            if k & 1:
                m.append(("TERRAIN_DETAIL", "1"))
            if k & 2:
                m.append(("TERRAIN_ROCK", "1"))
            if k & 4:
                m.append(("TERRAIN_NORMAL", "1"))
            add(datei, *m)
            # The rock mantle takes the same permutations with the rock layer (Tm_Select); no road shader.
            if k & 2 and datei != "roadnoise2.ps.hlsl":
                add(datei, *m, ("TERRAIN_MANTLE", "1"))
                # ... with ray traced light, and the ground around it (Tb_Select).
                add(datei, *m, ("TERRAIN_MANTLE", "1"), ("MANTLE_LIGHT", "1"))
                add(datei, *m, ("TERRAIN_FOOT", "1"))

    # Every other file once without macros (game shaders by name, full screen, particles, shadows,
    # tessellation stages).
    genannt = {d for d, _ in v}
    for pfad in sorted(glob.glob(os.path.join(SHADER_DIR, "*.hlsl"))):
        name = os.path.basename(pfad)
        if name not in genannt and name not in NUR_MIT_MAKROS and _stage(name):
            add(name)

    # Probe shaders of tools/vulkan (ray query), translated like the game shaders.
    for name in EIGENE_VARIANTEN:
        add(name)

    # Ray query self-test of the render core (Rt_Self_Test); the macro makes the backend compile it as ps_6_5.
    for picture in ("1", "2", "3"):
        add("rtselftest.ps.hlsl", ("RAYQUERY_SELFTEST", picture))

    # Shadow mask with ray traced shadows of rigid casters (Sh_Apply); ps_6_5 like every ray query variant.
    add("shadowmask.ps.hlsl", ("SHADOW_RAYQUERY", "1"))

    # The same with several rays per pixel into a target of its own, and the pass that averages and applies it.
    add("shadowmask.ps.hlsl", ("SHADOW_RAYQUERY", "2"))
    add("shadowmask.ps.hlsl", ("SHADOW_BLUR", "1"))
    # Ray traced light of the rock mantle.
    add("rockrays.ps.hlsl", ("ROCK_RAYQUERY", "1"))
    add("rockrays.ps.hlsl", ("ROCK_BLUR", "1"))

    # The masks with the cloud field (Cf_Ensure_Masks) and the ground mist (Gm_Ensure_Shaders).
    add("shadowmask.ps.hlsl", ("CLOUDS", "1"))
    add("shadowmask.ps.hlsl", ("CLOUDS", "1"), ("SHADOW_RAYQUERY", "1"))
    add("shadowmask.ps.hlsl", ("CLOUDS", "1"), ("SHADOW_RAYQUERY", "2"))
    add("atmosphere.ps.hlsl", ("ATMO_PASS", "0"))
    add("atmosphere.ps.hlsl", ("ATMO_PASS", "0"), ("ATMO_RAYQUERY", "1"))
    add("atmosphere.ps.hlsl", ("ATMO_PASS", "1"))

    # Ray traced sky light (Sl_Ensure_Resources).
    for n in range(3):
        add("skylight.ps.hlsl", ("SKY_PASS", str(n)))

    # Light pass with ray traced shadows of the lights, and the pass that averages them (Lt_Ensure_Ray_Shaders).
    add("lights.ps.hlsl", ("LIGHT_PASS", "0"), ("LIGHT_RAYQUERY", "1"))
    add("lights.ps.hlsl", ("LIGHT_PASS", "1"), ("LIGHT_BLUR", "1"))
    # Water with the sun's shadow (Sr_Pixel_Shader), from the maps alone and with rays.
    for datei in ("realwater.ps.hlsl", "riverwater2.ps.hlsl"):
        add(datei, ("SCENE_SHADOW", "1"))
        add(datei, ("SCENE_SHADOW", "1"), ("SHADOW_RAYQUERY", "2"))
        # Ray traced reflections (Set_Ray_Reflections), alone and with ray traced shadows.
        add(datei, ("SCENE_SHADOW", "1"), ("REFLECTION_RAYQUERY", "1"))
        add(datei, ("SCENE_SHADOW", "1"), ("SHADOW_RAYQUERY", "2"), ("REFLECTION_RAYQUERY", "1"))
    for edge in ("512", "256", "128", "64", "32", "16"):
        add("thumbnail.ps.hlsl", ("THUMBNAIL_EDGE", edge))

    # Smoke and dust with rays to the sun from the vertex shader (Pa_Ensure_Ray_Shader), vs_6_5.
    add("particles.vs.hlsl", ("PARTICLE_RAYQUERY", "1"))

    # Dedupe while keeping the order (the post variants with the heat bit repeat others).
    seen = set()
    result = []
    for datei, makros in v:
        key = (datei, tuple(sorted(makros)))
        if key not in seen:
            seen.add(key)
            result.append((datei, makros))
    return result


def variant_name(datei, makros):
    if not makros:
        return datei
    return datei + " [" + " ".join(n if val == "1" else "%s=%s" % (n, val) for n, val in makros) + "]"


def finde_dxc(explizit):
    """(command as a list, needs_wine) or None."""
    kandidaten = []
    if explizit:
        kandidaten.append(explizit)
    if os.environ.get("DXC"):
        kandidaten.append(os.environ["DXC"])
    kandidaten += sorted(glob.glob("/opt/dxc-*/dxc.exe"), reverse=True)
    for name in ("dxc", "dxc.exe"):
        p = shutil.which(name)
        if p:
            kandidaten.append(p)
    for k in kandidaten:
        if not os.path.isfile(k):
            continue
        if k.lower().endswith(".exe") and os.name != "nt":
            wine = shutil.which("wine64") or ("/usr/lib/wine/wine64" if os.path.exists("/usr/lib/wine/wine64") else None)
            if not wine:
                return None
            return [wine, k], True
        return [k], False
    return None


def _host_path(pfad, wine):
    """Absolute path as the compiler sees it (Wine maps / to drive Z:)."""
    if not wine:
        return pfad
    return "Z:" + pfad.replace("/", "\\")


def quellordner(datei):
    return EIGENE_VARIANTEN[datei][0] if datei in EIGENE_VARIANTEN else SHADER_DIR


def ist_rayquery_makro(name):
    """Same rule as the Vulkan backend (Vulkan_Is_Ray_Query_Macro): starts with RAYQUERY or ends with _RAYQUERY."""
    return name.startswith("RAYQUERY") or name.endswith("_RAYQUERY")


def _rayquery(datei, makros):
    return _stage(datei) in ("ps", "vs") and any(ist_rayquery_makro(n) for n, _ in makros)


def profil(datei, makros=()):
    eigen = EIGENE_VARIANTEN.get(datei)
    if eigen and eigen[1]:
        return eigen[1]
    return _stage(datei) + ("_6_5" if _rayquery(datei, makros) else "_6_0")


def uebersetze(dxc, wine, datei, makros, ziel):
    zusatz = list(EIGENE_VARIANTEN[datei][2]) if datei in EIGENE_VARIANTEN else []
    if datei not in EIGENE_VARIANTEN and _rayquery(datei, makros):
        zusatz += ["-fspv-extension=SPV_KHR_ray_query", "-fspv-extension=SPV_KHR_physical_storage_buffer"]
    args = list(dxc) + [
        "-nologo", "-spirv", "-T", profil(datei, makros), "-E", "main",
        "-fspv-target-env=vulkan1.3", "-fvk-use-dx-layout", "-fvk-use-dx-position-w", "-HV", "2018",
        "-fvk-b-shift", "0", "all", "-fvk-t-shift", str(SHIFT_T), "all",
        "-fvk-s-shift", str(SHIFT_S), "all", "-fvk-u-shift", str(SHIFT_U), "all",
        "-I", ".",
    ] + zusatz
    for name, wert in makros:
        args += ["-D", "%s=%s" % (name, wert)]
    args += ["-Fo", _host_path(ziel, wine), datei]
    env = dict(os.environ)
    if wine:
        env.setdefault("WINEDEBUG", "-all")
        # Wine 9.0 aborts when TMPDIR is set, whatever its value.
        env.pop("TMPDIR", None)
    try:
        r = subprocess.run(args, cwd=quellordner(datei), capture_output=True, text=True, errors="replace", env=env, timeout=ZEITLIMIT)
    except subprocess.TimeoutExpired:
        return False, "no result after %d s" % ZEITLIMIT
    text = (r.stdout + r.stderr).strip()
    if r.returncode != 0 or not os.path.isfile(ziel):
        return False, text
    return True, text


def validiere(spirv_val, ziel):
    try:
        r = subprocess.run([spirv_val, "--target-env", "vulkan1.3", ziel], capture_output=True, text=True, errors="replace", timeout=ZEITLIMIT)
    except subprocess.TimeoutExpired:
        return False, "no result after %d s" % ZEITLIMIT
    return r.returncode == 0, (r.stdout + r.stderr).strip()


# SPIR-V opcodes and decorations used by the binding check.
_OP_TYPE_IMAGE, _OP_TYPE_SAMPLER, _OP_TYPE_SAMPLED_IMAGE, _OP_TYPE_ARRAY = 25, 26, 27, 28
_OP_TYPE_STRUCT, _OP_TYPE_POINTER, _OP_VARIABLE, _OP_DECORATE = 30, 32, 59, 71
_OP_TYPE_ACCELERATION_STRUCTURE = 5341
_DEC_BINDING, _DEC_SET = 33, 34
SLOT_TLAS = SHIFT_U  # the top-level acceleration structure of the ray query shaders
_KLASSEN = (("b", 0, SHIFT_T), ("t", SHIFT_T, SHIFT_S), ("s", SHIFT_S, SHIFT_U), ("a", SLOT_TLAS, SLOT_TLAS + 1),
            ("t", SLOT_TLAS + 1, SLOT_TLAS + 2))  # t16 (BIND_T16 in slots.hlsli)


def bindungen(pfad):
    """List of (class, set, binding) of the resources of a SPIR-V module; class b, t, s, a (acceleration structure) or ?."""
    with open(pfad, "rb") as f:
        data = f.read()
    words = [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data) - 3, 4)]
    if len(words) < 5 or words[0] != 0x07230203:
        raise ValueError("no SPIR-V")
    typ, zeiger, variablen, binding, satz = {}, {}, [], {}, {}
    i = 5
    while i < len(words):
        op, n = words[i] & 0xFFFF, words[i] >> 16
        if n == 0:
            raise ValueError("broken command")
        w = words[i:i + n]
        if op in (_OP_TYPE_IMAGE, _OP_TYPE_SAMPLED_IMAGE):
            typ[w[1]] = "t"
        elif op == _OP_TYPE_SAMPLER:
            typ[w[1]] = "s"
        elif op == _OP_TYPE_ACCELERATION_STRUCTURE:
            typ[w[1]] = "a"
        elif op == _OP_TYPE_STRUCT:
            typ[w[1]] = "b"
        elif op == _OP_TYPE_ARRAY:
            typ[w[1]] = ("array", w[2])
        elif op == _OP_TYPE_POINTER:
            zeiger[w[1]] = w[3]
        elif op == _OP_VARIABLE:
            variablen.append((w[2], w[1]))
        elif op == _OP_DECORATE and len(w) >= 4:
            if w[2] == _DEC_BINDING:
                binding[w[1]] = w[3]
            elif w[2] == _DEC_SET:
                satz[w[1]] = w[3]
        i += n
    result = []
    for var, ptr in variablen:
        if var not in binding:
            continue
        t = typ.get(zeiger.get(ptr))
        while isinstance(t, tuple):
            t = typ.get(t[1])
        result.append((t or "?", satz.get(var, 0), binding[var]))
    return result


def pruefe_bindungen(pfad):
    """Error text if a resource lies outside the range of its class, otherwise None."""
    for klasse, satz, nummer in bindungen(pfad):
        bereich = [(lo, hi) for k, lo, hi in _KLASSEN if k == klasse]
        if not any(lo <= nummer < hi for lo, hi in bereich) or satz != 0:
            return "resource %s in set %d, binding %d outside its range" % (klasse, satz, nummer)
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--dxc", help="path to dxc or dxc.exe")
    ap.add_argument("--out", help="folder for the SPIR-V files (otherwise temporary)")
    ap.add_argument("--liste", action="store_true", help="print only the variant catalogue")
    ap.add_argument("--nur", help="only variants whose name contains this text")
    ap.add_argument("-j", type=int, default=max(1, min(8, (os.cpu_count() or 2))), help="parallel translations")
    ap.add_argument("--ohne-val", action="store_true", help="skip spirv-val")
    ap.add_argument("--bindungen", action="store_true", help="print occupied binding numbers per class")
    a = ap.parse_args()

    varianten = katalog()
    if a.nur:
        varianten = [(d, m) for d, m in varianten if a.nur in variant_name(d, m)]
    if a.liste:
        for i, (d, m) in enumerate(varianten):
            print("%3d %s" % (i, variant_name(d, m)))
        print("%d variants from %d files" % (len(varianten), len({d for d, _ in varianten})))
        return 0

    found = finde_dxc(a.dxc)
    if not found:
        print("DXC not found (--dxc, DXC, /opt/dxc-*/dxc.exe, dxc in the search path)", file=sys.stderr)
        return 2
    dxc, wine = found
    spirv_val = None if a.ohne_val else shutil.which("spirv-val")
    if not a.ohne_val and not spirv_val:
        print("spirv-val not found (package spirv-tools); --ohne-val skips the check", file=sys.stderr)
        return 2

    out = a.out or tempfile.mkdtemp(prefix="spirv-")
    os.makedirs(out, exist_ok=True)
    start = time.time()

    def job(i_variante):
        i, (datei, makros) = i_variante
        ziel = os.path.join(out, "%03d_%s.spv" % (i, datei[:-5].replace(".", "_")))
        if os.path.exists(ziel):
            os.remove(ziel)
        ok, text = uebersetze(dxc, wine, datei, makros, ziel)
        if not ok:
            return i, "does not translate", text
        if spirv_val:
            ok, vtext = validiere(spirv_val, ziel)
            if not ok:
                return i, "spirv-val", vtext
        btext = pruefe_bindungen(ziel)
        if btext:
            return i, "Bindungen", btext
        belegt[i] = bindungen(ziel)
        warnung = "warning:" in text
        return i, None, text if warnung else ""

    if wine:
        # One call alone first: it creates the Wine prefix if there is none; parallel calls into a prefix that is
        # still being set up fail.
        env = dict(os.environ)
        env.setdefault("WINEDEBUG", "-all")
        env.pop("TMPDIR", None)
        subprocess.run(dxc + ["--version"], capture_output=True, env=env, timeout=ZEITLIMIT)

    fehler = []
    warnungen = {}
    belegt = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.j) as pool:
        for i, art, text in pool.map(job, enumerate(varianten)):
            datei, makros = varianten[i]
            if art:
                fehler.append((variant_name(datei, makros), art, text))
            elif text:
                for zeile in text.splitlines():
                    if "warning:" in zeile:
                        key = zeile.split(": warning:", 1)[-1].strip()
                        ort = zeile.split(": warning:", 1)[0]
                        warnungen.setdefault((ort, key), 0)
                        warnungen[(ort, key)] += 1

    dauer = time.time() - start
    if a.out:
        with open(os.path.join(out, "katalog.txt"), "w", encoding="ascii", errors="replace") as f:
            for i, (d, m) in enumerate(varianten):
                f.write("%03d %s\n" % (i, variant_name(d, m)))
    else:
        shutil.rmtree(out, ignore_errors=True)

    for (ort, text), n in sorted(warnungen.items()):
        print("   warning (%dx) %s: %s" % (n, ort, text))
    for name, art, text in fehler:
        print("   ERROR %s (%s)" % (name, art))
        for zeile in text.splitlines()[:6]:
            print("      " + zeile)
    if a.bindungen:
        for klasse, name in (("b", "constant buffers"), ("t", "textures"), ("s", "samplers")):
            nummern = sorted({nr for res in belegt.values() for k, _, nr in res if k == klasse})
            print("   %s: %s" % (name, " ".join(str(n) for n in nummern) or "-"))
    dateien = len({d for d, _ in varianten})
    if fehler:
        print("%d of %d variants (%d files) not in order, %.0f s" % (len(fehler), len(varianten), dateien, dauer))
        return 1
    print("%d variants from %d files to SPIR-V (Vulkan 1.3)%s, %d warning places, %.0f s" % (
        len(varianten), dateien, ", spirv-val without findings" if spirv_val else "", len(warnungen), dauer))
    print("Bindings per class within their range (b from 0, t from %d, s from %d, set 0)" % (SHIFT_T, SHIFT_S))
    return 0


if __name__ == "__main__":
    sys.exit(main())
