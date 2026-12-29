# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Comparison page for the AI 3D Humvee -- local, not versioned.
# Three versions: EA, pilot 1 (2026-09-26 early), reworked (contrast, rims, team colour, damaged version).
#
#   python tools/assets/blender/humvee_vergleich.py <render-out/humvee-pilot> <work folder>
#
# Expects in <render-out/humvee-pilot> per scene the folders <scene>-ea, <scene>-neu and <scene>-neu2 with shot_*.bmp
# (tools/render/run_render_test.py, paths tests/render/paths/humvee_*.txt) and in the work folder the
# Blender views ansicht/<prefix>_*.png (humvee_bauen.py ansicht). Writes index.html (switching between the
# versions, all side by side, magnifier), bilder/ (JPG) and einzelbilder/ (most important sections per version and
# side by side).
import html
import os
import sys

from PIL import Image, ImageDraw

WURZEL, ARBEIT = sys.argv[1], sys.argv[2]
VERSIONS = [('ea', 'EA'), ('neu', 'Pilot 1'), ('neu2', 'reworked')]

SZENEN = [
    ('frueh', 'Early: two Humvees with MG turret (before the TOW upgrade)',
     'Replay Tournament Lake (3 AI, seed 2), base of Player_2, frames 4600 to 5400: game view, then close with '
     'camera rotation. Path tests/render/paths/humvee_frueh.txt.'),
    ('nah', 'Base: five Humvees with TOW upgrade',
     'Frame 7000 game view (default zoom), 7050/7100 closer, 7150 to 7300 close with camera rotation, 7350/7400 flat '
     'from the side. The TOW attachment (TURRETUP01) is the EA part. Path humvee_nah.txt.'),
    ('fahrt', 'Driving and combat (with damaged vehicles)',
     'Two Humvees drive west and fight around frames 8350 to 8700 (turret turns, rockets, hits). The wreck '
     'from frame 8600 is an EA model of its own (AvHummer_D1, object AmericaVehicleHumveeDeadHull) and stays EA. '
     'Path humvee_fahrt.txt.'),
    ('farben', 'Second team colour',
     'Skirmish Tournament Lake, 3 AI, seed 7: Laser General on two sides in different colours '
     '(Lazr_AmericaVehicleHumvee, same model AVHUMMER). Path humvee_farben.txt.'),
    ('beschaedigt', 'Heavily damaged (AvHummer_D)',
     'Skirmish Tournament Lake, 3 AI, seed 7: a Humvee of the Laser General stands from frame 8480 with 50 of 240 '
     'hit points (state REALLYDAMAGED, model AvHummer_D). Pilot 1 falls back to the EA model here; '
     'reworked is the damaged version from the Meshy model (darker, soot, burnt edges). '
     'Path humvee_beschaedigt.txt.'),
    ('raeder', 'Wheels in motion',
     'Images every 4 frames at close zoom (humvee_raeder.txt) -- the rim wanders from image to image.'),
]

# Single images: (name, scene, frame, section x, y, w, h in the 1920x1080 image, description)
EINZEL = [
    ('01_spielsicht_frueh', 'frueh', 4600, (0, 0, 1920, 820), 'game view, default zoom, MG turret'),
    ('02_nah_oben_teamfarbe', 'frueh', 4800, (450, 300, 700, 460), 'close from above, MG turret, team colour blue'),
    ('03_spielsicht_tow', 'nah', 7000, (0, 0, 1920, 820), 'game view, default zoom, five Humvees with TOW'),
    ('04_nah_oben', 'nah', 7150, (500, 330, 720, 450), 'close, default pitch'),
    ('05_seite', 'nah', 7350, (250, 300, 1250, 420), 'flat from the side'),
    ('06_gefecht', 'fahrt', 8350, (300, 100, 800, 400), 'combat: turret turned, rockets'),
    ('07_gefecht_beschaedigt', 'beschaedigt', 8520, (560, 200, 800, 450), 'combat: heavily damaged (AvHummer_D)'),
    ('08_fahrt', 'fahrt', 7600, (0, 150, 1100, 500), 'convoy on the move'),
    ('09_teamfarbe_gruen', 'farben', 7000, (450, 280, 600, 400), 'team colour green (Laser General, Player_1)'),
    ('10_teamfarbe_blau', 'farben', 7050, (500, 150, 800, 450), 'team colour blue (Laser General, Player_2)'),
]

# Blender close-ups: (stem, description, {version: image prefix in ansicht/})
BLENDER = [('blender_%s' % n, 'Blender, ' + n, {'ea': 'ea_' + n, 'neu': 'export_' + n, 'neu2': 'neu2_' + n})
           for n in ('vorne', 'hinten', 'seite', 'oben', 'rts')]
BLENDER += [('blender_d_%s' % n, 'Blender, damaged, ' + n, {'ea': 'ead_' + n, 'neu2': 'neu2d_' + n})
            for n in ('vorne', 'rts')]
BLENDER += [('feuer_seite', 'Blender with muzzle flash (MUZZLEFX01), side',
             {'ea': 'feuer_ea_seite', 'neu': 'feuer_neu_seite', 'neu2': 'feuer_neu2_seite'})]


def bild(pfad):
    return Image.open(pfad).convert('RGB')


def jpg(quelle, ziel):
    if not os.path.exists(ziel) or os.path.getmtime(ziel) < os.path.getmtime(quelle):
        bild(quelle).save(ziel, quality=92)


def main():
    os.makedirs(os.path.join(WURZEL, 'bilder'), exist_ok=True)
    os.makedirs(os.path.join(WURZEL, 'einzelbilder'), exist_ok=True)
    teile = []
    for szene, titel, text in SZENEN:
        ordner = {v: os.path.join(WURZEL, '%s-%s' % (szene, v)) for v, _ in VERSIONS}
        da = [v for v, _ in VERSIONS if os.path.isdir(ordner[v])]
        if len(da) < 2:
            continue
        basis = ordner[da[-1]]
        shots = sorted(f for f in os.listdir(basis) if f.startswith('shot_') and f.endswith('.bmp'))
        figs = []
        for f in shots:
            stamm = '%s_%s' % (szene, f[5:11])
            vs = {}
            for v in da:
                q = os.path.join(ordner[v], f)
                if os.path.exists(q):
                    jpg(q, os.path.join(WURZEL, 'bilder', '%s_%s.jpg' % (stamm, v)))
                    vs[v] = 'bilder/%s_%s.jpg' % (stamm, v)
            figs.append((stamm, 'Frame %d' % int(f[5:11]), vs))
        teile.append((titel, text, figs))
    figs = []
    for stamm, unter, quellen in BLENDER:
        vs = {}
        for v, praefix in quellen.items():
            q = os.path.join(ARBEIT, 'ansicht', praefix + '.png')
            if os.path.exists(q):
                jpg(q, os.path.join(WURZEL, 'bilder', '%s_%s.jpg' % (stamm, v)))
                vs[v] = 'bilder/%s_%s.jpg' % (stamm, v)
        if len(vs) >= 2:
            figs.append((stamm, unter, vs))
    if figs:
        teile.append(('Close-up in Blender', 'The exported W3D or the EA original, loaded with the add-on io_mesh_w3d '
                      'without game lighting (Workbench, texture colour). Pilot 1 and EA: team colour areas '
                      'appear white; reworked: preview of the team colour in blue, as the engine tints it.',
                      figs))
    einzel = []
    for name, szene, frame, (x, y, b, h), txt in EINZEL:
        bilder = []
        for v, etikett in VERSIONS:
            p = os.path.join(WURZEL, '%s-%s' % (szene, v), 'shot_%06d.bmp' % frame)
            if os.path.exists(p):
                ib = bild(p).crop((x, y, x + b, y + h))
                ib.save(os.path.join(WURZEL, 'einzelbilder', '%s_%s.png' % (name, v)))
                bilder.append((etikett, ib))
        if len(bilder) < 2:
            continue
        nb = Image.new('RGB', (len(bilder) * (b + 12) - 12, h + 34), (20, 20, 20))
        d = ImageDraw.Draw(nb)
        for i, (etikett, ib) in enumerate(bilder):
            nb.paste(ib, (i * (b + 12), 34))
            d.text((i * (b + 12) + 8, 10), etikett + ('  --  ' + txt if i == 0 else ''), fill=(255, 255, 255))
        nb.save(os.path.join(WURZEL, 'einzelbilder', name + '_nebeneinander.png'))
        einzel.append((name, txt, [v for v, _ in VERSIONS
                                   if os.path.exists(os.path.join(WURZEL, 'einzelbilder', '%s_%s.png' % (name, v)))]))
    schreibe_seite(teile, einzel)


SEITE = r'''<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Humvee-Pilot</title>
<style>
:root { --bg:#16181b; --fl:#202328; --tx:#e6e6e6; --mu:#9aa0a6; --ak:#6fb3ff; --li:#33373d; }
@media (prefers-color-scheme: light) { :root { --bg:#f4f4f2; --fl:#fff; --tx:#1c1d1f; --mu:#5f6368; --ak:#1a5fb4; --li:#d5d5d0; } }
* { box-sizing:border-box; }
body { margin:0; background:var(--bg); color:var(--tx); font:15px/1.5 system-ui, "Segoe UI", sans-serif; }
main { max-width:2400px; margin:0 auto; padding:16px; }
h1 { font-size:22px; margin:8px 0 4px; } h2 { font-size:18px; margin:30px 0 6px; border-bottom:1px solid var(--li); padding-bottom:4px; }
.mu { color:var(--mu); }
.leiste { position:sticky; top:0; z-index:5; background:var(--bg); padding:8px 0; display:flex; flex-wrap:wrap; gap:8px; align-items:center; border-bottom:1px solid var(--li); }
button { background:var(--fl); color:var(--tx); border:1px solid var(--li); border-radius:6px; padding:4px 10px; cursor:pointer; font:inherit; font-size:14px; }
button.an { border-color:var(--ak); color:var(--ak); font-weight:600; }
figure { margin:10px 0; background:var(--fl); border:1px solid var(--li); border-radius:6px; padding:6px; }
figcaption { font-size:13px; color:var(--mu); margin:4px 2px; }
.reihe { display:grid; grid-template-columns:1fr; gap:6px; }
body.alle .reihe { grid-template-columns:repeat(auto-fit, minmax(300px, 1fr)); }
body:not(.alle) .spalte { display:none; }
body:not(.alle) .spalte.gewaehlt { display:block; }
.bildrahmen { position:relative; overflow:hidden; cursor:crosshair; }
.bildrahmen img { display:block; width:100%; height:auto; }
.etikett { position:absolute; top:6px; left:6px; background:#000b; color:#fff; font-size:13px; padding:1px 7px; border-radius:4px; pointer-events:none; }
.fehlt { padding:40px; text-align:center; color:var(--mu); border:1px dashed var(--li); }
.lupe { position:absolute; width:320px; height:320px; border:2px solid #fff; border-radius:50%; box-shadow:0 2px 10px #000a;
        pointer-events:none; display:none; background-repeat:no-repeat; }
.einzel a { color:var(--ak); }
</style></head><body><main>
<h1>Humvee pilot: EA, pilot 1 and reworked (AI 3D model, Meshy)</h1>
<p class="mu">1920x1080, D3D11 mit fxaa, sharpen, softparticles, colorgrade, ssao,
shadowmap=4096, texture level SD, -gamma 50. All versions from the same exe and the same replay or seed -- the scene
is the same image by image. Reworked: contrast and edges from the fine model, hue light sand like EA, light
rims, team colour over large areas (bonnet, doors, turret shields), damaged version from the Meshy model.</p>
<div class="leiste">
  __BUTTONS__ <span class="mu">Space: next</span>
  <button id="bAlle">all side by side</button>
  <span class="mu">Magnifier:</span><button data-z="0">off</button><button data-z="2" class="an">2x</button><button data-z="4">4x</button>
</div>
__INHALT__
<h2>Single images</h2>
<p class="mu">1:1 sections in the folder <code>einzelbilder/</code>: per version (<code>_ea</code>, <code>_neu</code> = pilot 1,
<code>_neu2</code> = reworked) and all side by side.</p>
<ul class="einzel">__EINZEL__</ul>
</main>
<script>
const VERSIONS = __VERSIONS__;
let version = VERSIONS[VERSIONS.length - 1][0], zoom = 2;
function choose(f) {
  version = f;
  document.querySelectorAll('.spalte').forEach(s => s.classList.toggle('gewaehlt', s.dataset.f === f));
  document.querySelectorAll('button[data-f]').forEach(b => b.classList.toggle('an', b.dataset.f === f));
}
document.querySelectorAll('button[data-f]').forEach(b => b.onclick = () => choose(b.dataset.f));
document.getElementById('bAlle').onclick = e => { document.body.classList.toggle('alle'); e.target.classList.toggle('an'); };
document.addEventListener('keydown', e => { if (e.code === 'Space') { e.preventDefault();
  const i = VERSIONS.findIndex(x => x[0] === version); choose(VERSIONS[(i + 1) % VERSIONS.length][0]); } });
document.querySelectorAll('button[data-z]').forEach(b => b.onclick = () => {
  zoom = +b.dataset.z; document.querySelectorAll('button[data-z]').forEach(x => x.classList.toggle('an', x === b)); });
document.querySelectorAll('.bildrahmen').forEach(r => {
  const img = r.querySelector('img'), lupe = r.querySelector('.lupe');
  r.addEventListener('mousemove', e => {
    if (!zoom) { lupe.style.display = 'none'; return; }
    const b = r.getBoundingClientRect(), x = e.clientX - b.left, y = e.clientY - b.top;
    lupe.style.display = 'block';
    lupe.style.left = (x - 160) + 'px'; lupe.style.top = (y - 160) + 'px';
    lupe.style.backgroundImage = 'url(' + img.src + ')';
    lupe.style.backgroundSize = (b.width * zoom) + 'px ' + (b.height * zoom) + 'px';
    lupe.style.backgroundPosition = (160 - x * zoom) + 'px ' + (160 - y * zoom) + 'px';
  });
  r.addEventListener('mouseleave', () => lupe.style.display = 'none');
});
choose(version);
</script></body></html>
'''


def schreibe_seite(teile, einzel):
    out = []
    for titel, text, figs in teile:
        out.append('<h2>%s</h2><p class="mu">%s</p>' % (html.escape(titel), html.escape(text)))
        for stamm, unter, vs in figs:
            spalten = []
            for v, etikett in VERSIONS:
                if v in vs:
                    spalten.append('<div class="spalte" data-f="%s"><div class="bildrahmen"><img loading="lazy" src="%s">'
                                   '<span class="etikett">%s</span><div class="lupe"></div></div></div>'
                                   % (v, vs[v], html.escape(etikett)))
                else:
                    spalten.append('<div class="spalte" data-f="%s"><div class="fehlt">%s: not captured</div></div>'
                                   % (v, html.escape(etikett)))
            out.append('<figure><figcaption>%s</figcaption><div class="reihe">%s</div></figure>'
                       % (html.escape(unter), ''.join(spalten)))
    knoepfe = ''.join('<button data-f="%s">%s</button>' % (v, html.escape(e)) for v, e in VERSIONS)
    liste = '\n'.join('<li><a href="einzelbilder/%s_nebeneinander.png">%s</a> (%s) -- %s</li>' % (
        n, n, ', '.join('<a href="einzelbilder/%s_%s.png">%s</a>' % (n, v, dict(VERSIONS)[v]) for v in vs),
        html.escape(t)) for n, t, vs in einzel)
    import json
    seite = (SEITE.replace('__INHALT__', '\n'.join(out)).replace('__EINZEL__', liste)
             .replace('__BUTTONS__', knoepfe).replace('__VERSIONS__', json.dumps(VERSIONS)))
    with open(os.path.join(WURZEL, 'index.html'), 'w', encoding='utf-8') as f:
        f.write(seite)
    print('geschrieben', os.path.join(WURZEL, 'index.html'), sum(len(t[2]) for t in teile), 'Vergleiche,',
          len(einzel), 'Einzelbilder')


if __name__ == '__main__':
    main()
