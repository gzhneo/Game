# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Generate textures for the water:
#   python tools/assets/wasser_texturen.py [--roh <GZH_WERKZEUGE>\cc0\hdri] [--ziel Data/Textures/Wasser] [--vorschau <folder>]
#   python tools/assets/wasser_texturen.py [--roh <GZH_WERKZEUGE>\cc0\hdri] [--ziel Data/Textures/Wasser] [--vorschau <ordner>]
#
# 1. wellen.dds (256x256, full mip chain): two tileable wave fields, procedurally from a sea state spectrum
#    (Phillips spectrum with wind direction, random phases with a fixed seed) computed by FFT. Integer
#    wave numbers, hence seamless. What is stored is the slope (dh/dx, dh/dy), not the normal: averaged in the
#    mip levels it stays correct (smoother in the distance). R,G = layer A (wind waves), B,A = layer B (ripples).
# 2. schaum.dds (256x256): R = foam pattern (cell noise and 1/f noise, tileable, uniformly distributed), G =
#    large-scale variation (tileable 1/f noise, against visible tiling of the waves), B = second foam
#    pattern (finer), A = 255.
# 3. himmel_<time of day>.dds (256x256, upper hemisphere stereographic, full mip chain): environment map for the
#    reflection from one CC0 HDRI each from Poly Haven (list HDRIS below, origin in ASSET_CREDITS.md). The sun
#    is clipped (the shader computes the sun gloss from the light direction of the map), the image rotated so that the
#    sun is in the direction +x (the shader rotates it to the light direction of the map), normalised to a mean sky brightness of 1
#    between 10 and 70 degrees height and stored as gamma 2.2 with factor 0.5 (mean ~ 0.5, headroom up to 2).
#    Below the horizon: horizon colour (the reflection never looks there).
#
# 4. wind.dds (256x256): large-scale fields for gusts, wave mixing, ripple patches and colour (round 3,
#    after reference photos: real water is patchy, not uniformly moved).
#
# All outputs are DDS with 32 bit A8R8G8B8 (BGRA in memory) and a full mip chain -- read by
# W3DWater.cpp (loadWaterTexture). The result is fixed (seed), a second run produces the same files.
import argparse
import json
import os
import sys
import struct
import urllib.request

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import pfade  # noqa: E402

WURZEL = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
API = 'https://api.polyhaven.com'
KOPF = {'User-Agent': 'cnc-generals-modernization (single request)'}

# time of day of the game -> Poly Haven HDRI (CC0) and height in degrees from which the image is free sky
HDRIS = {
    'morgen': ('citrus_orchard_road_puresky', 4.0),
    # the user suggestion was sundowner_overlook: there terrace and a bare tree reach up to about 40 degrees height, they
    # would stand as a dark spot in the reflection. Instead a sky with clouds.
    'tag': ('kloofendal_48d_partly_cloudy_puresky', 4.0),
    'abend': ('belfast_sunset_puresky', 4.0),
    'nacht': ('kloppenheim_02_puresky', 4.0),
}


# --- DDS -----------------------------------------------------------------------------------------------------------

def mip_kette(bild, wrap_u=True):
    """Box reduction down to 1x1. `bild`: float32 HxWxC in 0..1 (or slopes), mean over 2x2."""
    stufen = [bild]
    while bild.shape[0] > 1 or bild.shape[1] > 1:
        h, w = bild.shape[:2]
        if h > 1:
            bild = 0.5 * (bild[0::2] + bild[1::2])
        if w > 1:
            bild = 0.5 * (bild[:, 0::2] + bild[:, 1::2])
        stufen.append(bild)
    return stufen


def schreibe_dds(pfad, stufen_bgra):
    """stufen_bgra: list of uint8 fields HxWx4 in the order B,G,R,A (A8R8G8B8)."""
    h, w = stufen_bgra[0].shape[:2]
    flags = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000		# CAPS HEIGHT WIDTH PITCH PIXELFORMAT MIPMAPCOUNT
    kopf = struct.pack('<4sIIIIIII', b'DDS ', 124, flags, h, w, w * 4, 0, len(stufen_bgra))
    kopf += b'\0' * 44
    kopf += struct.pack('<II4sIIIII', 32, 0x41, b'\0\0\0\0', 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    kopf += struct.pack('<IIIII', 0x1000 | 0x8 | 0x400000, 0, 0, 0, 0)
    assert len(kopf) == 128
    with open(pfad, 'wb') as f:
        f.write(kopf)
        for s in stufen_bgra:
            f.write(np.ascontiguousarray(s, dtype=np.uint8).tobytes())


def zu_bgra(rgba):
    q = np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8)
    return q[..., [2, 1, 0, 3]]


# --- Wellen --------------------------------------------------------------------------------------------------------

def wellenfeld(n, rng, wind_deg, peak_lambda, klein_lambda, streuung):
    """Tileable height field from a Phillips spectrum; returns slope (sx, sy) per texel in height/tile width."""
    k = np.fft.fftfreq(n, 1.0 / n)							# integer wave numbers per tile
    kx, ky = np.meshgrid(k, k)
    kl = np.hypot(kx, ky)
    kl[0, 0] = 1.0
    w = np.array([np.cos(np.radians(wind_deg)), np.sin(np.radians(wind_deg))])
    kpeak = n / peak_lambda
    cosw = (kx * w[0] + ky * w[1]) / kl
    richtung = streuung + (1.0 - streuung) * cosw ** 2			# some sea state also across the wind
    spektrum = np.exp(-(kpeak / kl) ** 2) / kl ** 4 * richtung
    spektrum *= np.exp(-(kl / (n / klein_lambda)) ** 2)			# damp the smallest waves (mip 0 without flicker)
    spektrum[0, 0] = 0.0
    amp = np.sqrt(spektrum) * (rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)))
    sx = np.real(np.fft.ifft2(1j * 2 * np.pi * kx * amp))
    sy = np.real(np.fft.ifft2(1j * 2 * np.pi * ky * amp))
    s = np.sqrt(np.mean(sx ** 2 + sy ** 2))
    return sx / s, sy / s									# unit: mean slope 1


def rauschen_1f(n, rng, beta, kmin, kmax):
    """Tileable noise with power spectrum 1/k^beta between kmin and kmax (wave number per tile), 0..1."""
    k = np.fft.fftfreq(n, 1.0 / n)
    kx, ky = np.meshgrid(k, k)
    kl = np.hypot(kx, ky)
    maske = (kl >= kmin) & (kl <= kmax)
    kl[0, 0] = 1.0
    amp = np.where(maske, kl ** (-beta / 2.0), 0.0)
    f = np.real(np.fft.ifft2(amp * (rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)))))
    f = (f - f.mean()) / (f.std() + 1e-9)
    return np.clip(0.5 + 0.18 * f, 0.0, 1.0)


def zellrauschen(n, rng, zellen):
    """Tileable cell noise (Worley): F2 - F1 of the distances to random points, yields foam lines."""
    punkte = (np.arange(zellen)[:, None] + rng.random((zellen, 2)) * 0.0)
    gx, gy = np.meshgrid(np.arange(zellen), np.arange(zellen))
    px = (gx + rng.random((zellen, zellen))) / zellen
    py = (gy + rng.random((zellen, zellen))) / zellen
    px, py = px.ravel(), py.ravel()
    del punkte
    u = (np.arange(n) + 0.5) / n
    uu, vv = np.meshgrid(u, u)
    f1 = np.full((n, n), 9.0)
    f2 = np.full((n, n), 9.0)
    for i in range(px.size):
        dx = np.abs(uu - px[i]); dx = np.minimum(dx, 1.0 - dx)
        dy = np.abs(vv - py[i]); dy = np.minimum(dy, 1.0 - dy)
        d = np.hypot(dx, dy)
        f2 = np.where(d < f1, f1, np.minimum(f2, d))
        f1 = np.minimum(f1, d)
    return (f2 - f1) * zellen


def zellrauschen_f1(n, rng, zellen):
    """Tileable cell noise: distance to the nearest random point (F1), 0 at the point, about 1 at the cell edge."""
    gx, gy = np.meshgrid(np.arange(zellen), np.arange(zellen))
    px = ((gx + rng.random((zellen, zellen))) / zellen).ravel()
    py = ((gy + rng.random((zellen, zellen))) / zellen).ravel()
    u = (np.arange(n) + 0.5) / n
    uu, vv = np.meshgrid(u, u)
    f1 = np.full((n, n), 9.0)
    for i in range(px.size):
        dx = np.abs(uu - px[i]); dx = np.minimum(dx, 1.0 - dx)
        dy = np.abs(vv - py[i]); dy = np.minimum(dy, 1.0 - dy)
        f1 = np.minimum(f1, np.hypot(dx, dy))
    return np.clip(f1 * zellen / 0.75, 0.0, 1.0)


def gleichverteilt(feld):
    """Map values to their rank (0..1 uniformly distributed)."""
    flach = feld.ravel()
    rang = np.empty(flach.size)
    rang[np.argsort(flach, kind='stable')] = (np.arange(flach.size) + 0.5) / flach.size
    return rang.reshape(feld.shape)


def wellen_und_schaum(ziel, vorschau):
    n = 256
    rng = np.random.default_rng(61)
    ax, ay = wellenfeld(n, rng, 30.0, 40.0, 3.0, 0.15)		# layer A: wind waves, peak at 1/40 of the tile
    bx, by = wellenfeld(n, rng, 110.0, 14.0, 2.0, 0.35)		# layer B: ripples, other direction
    skala = 3.0													# +-3 standard deviations to 0..1
    rgba = np.stack([ax, ay, bx, by], axis=-1) / (2.0 * skala) + 0.5
    rgba = np.clip(rgba, 0.0, 1.0).astype(np.float32)
    schreibe_dds(os.path.join(ziel, 'wellen.dds'), [zu_bgra(s) for s in mip_kette(rgba)])

    # foam: bubbly cells (1 - F1 of the cell noise, soft) times 1/f noise, then brought to uniform distribution
    # (rank). The shader compares with a threshold: the foam share is then equal to the desired density, even
    # when the mip levels average the pattern in the distance.
    z1 = zellrauschen_f1(n, rng, 7)
    z2 = zellrauschen_f1(n, rng, 17)
    schaum1 = gleichverteilt((1.0 - z1) * 0.55 + rauschen_1f(n, rng, 1.6, 2, 48) * 0.9)
    schaum2 = gleichverteilt((1.0 - z2) * 0.5 + rauschen_1f(n, rng, 1.3, 6, 96) * 0.9)
    variation = rauschen_1f(n, rng, 3.0, 1, 12)
    rgba = np.stack([schaum1, variation, schaum2, np.ones((n, n))], axis=-1).astype(np.float32)
    schreibe_dds(os.path.join(ziel, 'schaum.dds'), [zu_bgra(s) for s in mip_kette(rgba)])
    if vorschau:
        from PIL import Image
        wl = np.clip((np.stack([ax, ay, np.zeros_like(ax)], -1) / 6 + 0.5) * 255, 0, 255).astype(np.uint8)
        Image.fromarray(wl).save(os.path.join(vorschau, 'wellen_a.png'))
        wl = np.clip((np.stack([bx, by, np.zeros_like(bx)], -1) / 6 + 0.5) * 255, 0, 255).astype(np.uint8)
        Image.fromarray(wl).save(os.path.join(vorschau, 'wellen_b.png'))
        Image.fromarray((schaum1 * 255).astype(np.uint8)).save(os.path.join(vorschau, 'schaum1.png'))
        Image.fromarray((schaum2 * 255).astype(np.uint8)).save(os.path.join(vorschau, 'schaum2.png'))
        Image.fromarray((variation * 255).astype(np.uint8)).save(os.path.join(vorschau, 'variation.png'))


def rauschen_gestreckt(n, rng, beta, kmin, kmax, wind_deg, streckung):
    """Like rauschen_1f, but stretched along the wind direction (gust fields are elongated), normalised to mean 0,
    standard deviation 1."""
    k = np.fft.fftfreq(n, 1.0 / n)
    kx, ky = np.meshgrid(k, k)
    c, s_ = np.cos(np.radians(wind_deg)), np.sin(np.radians(wind_deg))
    k_laengs = kx * c + ky * s_
    k_quer = -kx * s_ + ky * c
    kl = np.hypot(k_laengs * streckung, k_quer)
    maske = (np.hypot(kx, ky) >= kmin) & (kl <= kmax)
    kl[0, 0] = 1.0
    amp = np.where(maske, kl ** (-beta / 2.0), 0.0)
    f = np.real(np.fft.ifft2(amp * (rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)))))
    return (f - f.mean()) / (f.std() + 1e-9)


def wind(ziel, vorschau):
    """wind.dds (256x256, round 3 after reference photos): R gust fields (elongated in wind direction 30 degrees, coarse),
    G mix of the wave layers (direction and scale, very coarse), B fine ripple patches ("cat's paws"),
    A colour variation (turbidity, coarse). Own seed, does not change the other textures."""
    n = 256
    rng = np.random.default_rng(62)
    boeen = rauschen_gestreckt(n, rng, 2.6, 2, 24, 30.0, 2.5)
    mischung = rauschen_gestreckt(n, rng, 3.2, 1, 8, 30.0, 1.0)
    flecken = rauschen_gestreckt(n, rng, 1.6, 10, 70, 30.0, 1.8)
    farbe = rauschen_gestreckt(n, rng, 3.0, 1, 10, 0.0, 1.0)
    kanal = lambda f, k: np.clip(0.5 + k * f, 0.0, 1.0)
    rgba = np.stack([kanal(boeen, 0.22), kanal(mischung, 0.25), kanal(flecken, 0.2), kanal(farbe, 0.2)], axis=-1).astype(np.float32)
    schreibe_dds(os.path.join(ziel, 'wind.dds'), [zu_bgra(t) for t in mip_kette(rgba)])
    if vorschau:
        from PIL import Image
        Image.fromarray((rgba[..., :3] * 255).astype(np.uint8)).save(os.path.join(vorschau, 'wind.png'))


# --- Himmel --------------------------------------------------------------------------------------------------------

def hole(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=KOPF), timeout=600) as r:
        return r.read()


def hdri_laden(asset, roh):
    ordner = os.path.join(roh, asset)
    os.makedirs(ordner, exist_ok=True)
    datei = os.path.join(ordner, asset + '_1k.hdr')
    if not os.path.exists(datei):
        info = json.loads(hole('%s/info/%s' % (API, asset)))
        dateien = json.loads(hole('%s/files/%s' % (API, asset)))
        e = dateien['hdri']['1k']['hdr']
        daten = hole(e['url'])
        with open(datei, 'wb') as f:
            f.write(daten)
        info['_datei'] = e['url']
        json.dump(info, open(os.path.join(ordner, 'info.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
        print('geladen', asset, len(daten))
    return datei


def lies_hdr(pfad):
    """Radiance-RGBE (.hdr) mit neuer Lauflaengenkodierung -> float32 HxWx3 (linear)."""
    daten = open(pfad, 'rb').read()
    p = 0
    while True:
        e = daten.index(b'\n', p)
        zeile = daten[p:e]
        p = e + 1
        if zeile.startswith(b'-Y') or zeile.startswith(b'+Y'):
            teile = zeile.split()
            h, w = int(teile[1]), int(teile[3])
            break
    bild = np.zeros((h, w, 4), np.uint8)
    for y in range(h):
        if daten[p] == 2 and daten[p + 1] == 2 and ((daten[p + 2] << 8) | daten[p + 3]) == w:
            p += 4
            for c in range(4):
                x = 0
                while x < w:
                    z = daten[p]; p += 1
                    if z > 128:
                        z -= 128
                        bild[y, x:x + z, c] = daten[p]; p += 1
                    else:
                        bild[y, x:x + z, c] = np.frombuffer(daten, np.uint8, z, p); p += z
                    x += z
        else:
            bild[y] = np.frombuffer(daten, np.uint8, w * 4, p).reshape(w, 4); p += w * 4
    e = bild[..., 3].astype(np.int32)
    f = np.where(e > 0, np.ldexp(1.0, e - 136), 0.0)
    return (bild[..., :3].astype(np.float64) * f[..., None]).astype(np.float32)


def lum(c):
    return 0.2126 * c[..., 0] + 0.7152 * c[..., 1] + 0.0722 * c[..., 2]


def himmel(asset, klar_ab, roh, ziel, name, vorschau):
    hdr = lies_hdr(hdri_laden(asset, roh))
    h, w = hdr.shape[:2]
    # average to 512x256 (noise of the night images gone), then continue as below
    hdr = hdr.reshape(256, h // 256, 512, w // 512, 3).mean(axis=(1, 3))
    h, w = hdr.shape[:2]
    hoehe = 90.0 - (np.arange(h) + 0.5) / h * 180.0			# degrees above the horizon per row
    L = lum(hdr)
    # sun: brightest point above the horizon
    y0, x0 = np.unravel_index(np.argmax(np.where(hoehe[:, None] > 0, L, 0)), L.shape)
    sonne_u = (x0 + 0.5) / w
    band = (hoehe > 10) & (hoehe < 70)
    mittel = L[band].mean()
    median = np.median(L[band])
    # clip sun and sun halo (hue stays): at most 2.5 times the median
    grenze = 2.5 * median
    faktor = np.minimum(1.0, grenze / np.maximum(L, 1e-9))
    hdr = hdr * faktor[..., None]
    L = lum(hdr)
    mittel = L[band].mean()
    hdr = hdr / mittel
    # Below the height klar_ab (terrain, trees, stretched horizon of the Pure Sky images) the row at klar_ab,
    # softly averaged across (an eighth of the width, all round): the reflection almost never looks there, but then should
    # show no stripe and no tree silhouette.
    zeile = hdr[np.argmin(np.abs(hoehe - klar_ab))]
    breite = w // 8
    kern = np.ones(breite) / breite
    glatt = np.stack([np.convolve(np.concatenate([zeile[-breite:, c], zeile[:, c], zeile[:breite, c]]), kern, 'same')[breite:-breite]
                      for c in range(3)], axis=-1)
    hdr[hoehe < klar_ab] = glatt
    # rotate the sun to u = 0 (direction +x)
    hdr = np.roll(hdr, -int(round(sonne_u * w)), axis=1)
    # upper hemisphere stereographic to 256x256 (centre = zenith, edge = horizon): the shader needs no
    # trigonometric functions for it (uv = R.xy / (1 + R.z) * 0.5 + 0.5), unlike with the distance-preserving map.
    n = 256
    x = (np.arange(n) + 0.5) / n * 2.0 - 1.0
    X, Y = np.meshgrid(x, x)
    r2 = np.minimum(X * X + Y * Y, 1.0)
    dx, dy, dz = 2.0 * X / (1.0 + r2), 2.0 * Y / (1.0 + r2), (1.0 - r2) / (1.0 + r2)
    az = np.mod(np.arctan2(dy, dx), 2.0 * np.pi)
    el = np.degrees(np.arcsin(np.clip(dz, -1.0, 1.0)))
    fu = az / (2.0 * np.pi) * w - 0.5
    fv = (90.0 - el) / 180.0 * h - 0.5
    u0 = np.floor(fu).astype(int); v0 = np.clip(np.floor(fv).astype(int), 0, h - 2)
    au = (fu - u0)[..., None]; av = np.clip(fv - v0, 0.0, 1.0)[..., None]
    u0 %= w; u1 = (u0 + 1) % w
    halb = (hdr[v0, u0] * (1 - au) + hdr[v0, u1] * au) * (1 - av) + (hdr[v0 + 1, u0] * (1 - au) + hdr[v0 + 1, u1] * au) * av
    ldr = np.clip(np.power(np.maximum(halb, 0.0), 1.0 / 2.2) * 0.5, 0.0, 1.0)
    rgba = np.concatenate([ldr, np.ones(ldr.shape[:2] + (1,))], axis=-1).astype(np.float32)
    schreibe_dds(os.path.join(ziel, 'himmel_%s.dds' % name), [zu_bgra(s) for s in mip_kette(rgba)])
    print('himmel_%s: %s, sun at u=%.3f height %.1f degrees, sky mean %.4g (median %.4g), max after clipping %.2f' % (
        name, asset, sonne_u, hoehe[y0], mittel, median, float(ldr.max())))
    if vorschau:
        from PIL import Image
        Image.fromarray((ldr * 255).astype(np.uint8)).save(os.path.join(vorschau, 'himmel_%s.png' % name))


def main():
    ap = argparse.ArgumentParser()
    vorgabe = pfade.werkzeuge('cc0', 'hdri', pflicht=False)
    ap.add_argument('--roh', default=vorgabe, required=vorgabe is None)
    ap.add_argument('--ziel', default=os.path.join(WURZEL, 'Data', 'Textures', 'Wasser'))
    ap.add_argument('--vorschau')
    a = ap.parse_args()
    os.makedirs(a.ziel, exist_ok=True)
    if a.vorschau:
        os.makedirs(a.vorschau, exist_ok=True)
    wellen_und_schaum(a.ziel, a.vorschau)
    wind(a.ziel, a.vorschau)
    for name, (asset, klar_ab) in HDRIS.items():
        himmel(asset, klar_ab, a.roh, a.ziel, name, a.vorschau)


if __name__ == '__main__':
    main()
