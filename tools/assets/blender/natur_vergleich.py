# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Comparison page EA against CC0 scan for the nature objects -- local, not versioned.
#
#   python tools/assets/blender/natur_vergleich.py <render-out/`cc0-objekte`> <work folder>
#
# Expects <render-out/`cc0-objekte`>/`laeufe`/<run>/{ea,neu}/shot_*.bmp (tools/render/run_render_test.py, EA without and new
# with -mod) and the Blender views in <work folder>/<object>/ansicht/. Writes index.html (switching EA/new with
# button or space bar, side by side, magnifier 2x/4x, brightness slider), bilder/ (JPG) and einzelbilder/ (sections
# per version and side by side).
import html
import json
import os
import sys

from PIL import Image, ImageDraw

WURZEL, ARBEIT = sys.argv[1], sys.argv[2]
VERSIONS = [('ea', 'EA'), ('neu', 'CC0 scan')]
# Round 2 (resolution levels): columns of the level comparisons
ALLE_SPALTEN = [('ea', 'EA SD'), ('neu', 'new round 1 (SD 256²)'), ('neu_sd', 'new SD 256²'), ('ea_hd', 'EA HD'),
                ('neu_hd', 'new HD 1024²'), ('neu_uhd', 'new 2048² (test below HD)')]
# (name, title, text, {column: folder under laeufe/})
STUFEN_LAEUFE = [
    ('st_tl', 'Resolution levels: Tournament Lake (1920x1080)',
     'Path cc0_natur.txt, one own -mod archive per level: SD with -textureQuality sd, HD and the 2048 test with '
     '-textureQuality hd (EA HD level Texturstufen\\HD below it). Main comparison: EA HD against new HD. Pine: SD 256², '
     'HD 1280² (ZHTS2), test 2560² (ZHTS4). Rocks repacked (UV use 0.69 instead of 0.43).',
     {'ea': 'tl_natur/ea', 'neu_sd': 'tl_natur/neu2', 'ea_hd': 'hd_tl_natur/ea', 'neu_hd': 'hd_tl_natur/neu',
      'neu_uhd': 'hd_tl_natur/uhdtest'}),
    ('st_shell', 'Resolution levels: shell map close (1920x1080)',
     'Path cc0_shell.txt; drum SD 128², HD 512², test 1024²; rock group as above.',
     {'ea': 'shell_nah/ea', 'neu_sd': 'shell_nah/neu', 'ea_hd': 'hd_shell_nah/ea', 'neu_hd': 'hd_shell_nah/neu',
      'neu_uhd': 'hd_shell_nah/uhdtest'}),
]

LAEUFE = [
    ('tl_natur', 'Tournament Lake: rocks and pines',
     'Replay e0zh-tournament-lake-3ai-seed2 (Zero Hour x64), path tests/render/paths/cc0_natur.txt: rock group '
     '(Rocks1, Rocks3, RockClusterMedium01) in game view, closer, very close and rotated; pine forest (TreePine, '
     'TreePine2) likewise, finally tilted flatter; second rock group.'),
    ('tl_wind', 'Pines in the wind', 'Images every 4 frames at close zoom: the wind deflects the crowns.'),
    ('tl_start', 'Tournament Lake: default view at the start',
     'Skirmish Tournament Lake (3 AI, seed 1), frames 300 and 900, default camera at the start point.'),
    ('shell', 'Shell map (main menu Zero Hour)',
     'Background map of the main menu (ShellMapMD) with drums (55GallonDrum) and rock groups (RockClusterMedium01).'),
    ('shell_nah', 'Shell map: drums and rocks close', 'Camera path tests/render/paths/cc0_shell.txt over the shell map.'),
    ('wald_spaet', 'Forests later in the game',
     'Replay e0zh-tournament-lake-3ai-seed2, frames 3000 to 12000 every 300 frames over two forests between the '
     'bases (path cc0_wald_spaet.txt) -- fallen pines were searched for; none found.'),
    ('alpine', 'Alpine Assault (Generals): pines and rocks',
     'Generals (GZHNeo.exe), replay e0-alpine-assault-2ai-seed1, path cc0_alpine.txt: pines (in Generals W3DModelDraw, texture from the model) and Rocks1/Rocks3.'),
]

# Single images: (name, run, frame, section x, y, w, h in the 1920x1080 image, description) -- list in einzelbilder.json
EINZEL_DATEI = os.path.join(WURZEL, 'einzelbilder.json')

BLENDER = [
    ('PMRocks01', 'Rocks1 (PMRocks01), Blender', 'pmrocks01'),
    ('PMRocks03', 'Rocks3 (PMRocks03), Blender', 'pmrocks03'),
    ('PMmcluster', 'RockClusterMedium01 (PMmcluster), Blender', 'pmmcluster'),
    ('PMgaldrum', '55GallonDrum (PMgaldrum), Blender', 'pmgaldrum'),
]


def bild(pfad):
    return Image.open(pfad).convert('RGB')


def jpg(quelle, ziel, zuschnitt=None):
    if not os.path.exists(ziel) or os.path.getmtime(ziel) < os.path.getmtime(quelle):
        b = bild(quelle)
        if zuschnitt:
            b = b.crop(zuschnitt)
        b.save(ziel, quality=92)


def main():
    os.makedirs(os.path.join(WURZEL, 'bilder'), exist_ok=True)
    os.makedirs(os.path.join(WURZEL, 'einzelbilder'), exist_ok=True)
    teile = []
    for lauf, titel, text in LAEUFE:
        ordner = {v: os.path.join(WURZEL, 'laeufe', lauf, v) for v, _ in VERSIONS}
        if not all(os.path.isdir(o) for o in ordner.values()):
            continue
        shots = sorted(f for f in os.listdir(ordner['neu']) if f.startswith('shot_') and f.endswith('.bmp'))
        figs = []
        for f in shots:
            stamm = '%s_%s' % (lauf, f[5:11])
            vs = {}
            for v, _ in VERSIONS:
                q = os.path.join(ordner[v], f)
                if os.path.exists(q):
                    jpg(q, os.path.join(WURZEL, 'bilder', '%s_%s.jpg' % (stamm, v)))
                    vs[v] = 'bilder/%s_%s.jpg' % (stamm, v)
            figs.append((stamm, 'Frame %d' % int(f[5:11]), vs))
        teile.append((titel, text, figs))
    for lauf, titel, text, spalten in STUFEN_LAEUFE:
        ordner = {v: os.path.join(WURZEL, 'laeufe', o) for v, o in spalten.items()
                  if os.path.isdir(os.path.join(WURZEL, 'laeufe', o))}
        if 'neu_hd' not in ordner:
            continue
        shots = sorted(f for f in os.listdir(ordner['neu_hd']) if f.startswith('shot_') and f.endswith('.bmp'))
        figs = []
        for f in shots:
            stamm = '%s_%s' % (lauf, f[5:11])
            vs = {}
            for v, o in ordner.items():
                q = os.path.join(o, f)
                if os.path.exists(q):
                    jpg(q, os.path.join(WURZEL, 'bilder', '%s_%s.jpg' % (stamm, v)))
                    vs[v] = 'bilder/%s_%s.jpg' % (stamm, v)
            figs.append((stamm, 'Frame %d' % int(f[5:11]), vs))
        teile.append((titel, text, figs))
    figs = []
    for objekt, unter, praefix in BLENDER:
        for stufe in ('hd', 'uhd'):
            q = os.path.join(ARBEIT, objekt, 'ansicht', '%s_%s_schraeg.png' % (praefix, stufe))
            if os.path.exists(q):
                b = bild(q)
                w = b.size[0] // 2
                jpg(q, os.path.join(WURZEL, 'bilder', 'bl_%s_schraeg_neu_%s.jpg' % (objekt, stufe)),
                    (w, 0, 2 * w, b.size[1]))
        for ansicht in ('schraeg', 'seite', 'rts'):
            q = os.path.join(ARBEIT, objekt, 'ansicht', '%s_%s.png' % (praefix, ansicht))
            if os.path.exists(q):
                b = bild(q)
                w = b.size[0] // 2
                # objekt_ersetzen.py ansicht: EA left, new right in one image
                for v, box in (('ea', (0, 0, w, b.size[1])), ('neu', (w, 0, 2 * w, b.size[1]))):
                    jpg(q, os.path.join(WURZEL, 'bilder', 'bl_%s_%s_%s.jpg' % (objekt, ansicht, v)), box)
                vs = {v: 'bilder/bl_%s_%s_%s.jpg' % (objekt, ansicht, v) for v, _ in VERSIONS}
                vs['neu_sd'] = vs.pop('neu')        # Blender views show the current state (round 2)
                if ansicht == 'schraeg':
                    for stufe in ('hd', 'uhd'):
                        if os.path.exists(os.path.join(WURZEL, 'bilder', 'bl_%s_schraeg_neu_%s.jpg' % (objekt, stufe))):
                            vs['neu_' + stufe] = 'bilder/bl_%s_schraeg_neu_%s.jpg' % (objekt, stufe)
                figs.append(('bl_%s_%s' % (objekt, ansicht), '%s, %s' % (unter, ansicht), vs))
    for ansicht in ('rts', 'seite'):
        vs = {}
        for v, _ in VERSIONS:
            q = os.path.join(ARBEIT, 'PTPine01', 'ansicht', '%s_%s.png' % (v, ansicht))
            if os.path.exists(q):
                jpg(q, os.path.join(WURZEL, 'bilder', 'bl_baum_%s_%s.jpg' % (ansicht, v)))
                vs[v] = 'bilder/bl_baum_%s_%s.jpg' % (ansicht, v)
        if vs:
            figs.append(('bl_baum_%s' % ansicht, 'Pine (PTPine01), Blender/Cycles, %s' % ansicht, vs))
    if figs:
        teile.append(('Models in Blender', 'The exported W3D and the EA original, loaded with the add-on io_mesh_w3d, '
                      'without game lighting (rocks and drum: Workbench with texture colour; pine: Cycles with alpha test '
                      'and sun).', figs))
    einzel = []
    for eintrag in (json.load(open(EINZEL_DATEI, encoding='utf-8')) if os.path.exists(EINZEL_DATEI) else []):
        name, lauf, frame, (x, y, b, h), txt = eintrag[:5]
        # round 2: optional {column: folder under laeufe/} instead of <run>/ea and <run>/neu
        spalten = eintrag[5] if len(eintrag) > 5 else {v: lauf + '/' + v for v, _ in VERSIONS}
        etiketten = dict(ALLE_SPALTEN) if len(eintrag) > 5 else dict(VERSIONS)
        bilder = []
        for v, o in spalten.items():
            etikett = etiketten[v]
            p = os.path.join(WURZEL, 'laeufe', o, 'shot_%06d.bmp' % frame)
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
        einzel.append((name, txt, list(spalten)))
    schreibe_seite(teile, einzel)


SEITE = r'''<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>CC0-Naturobjekte</title>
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
.bildrahmen img { display:block; width:100%; height:auto; filter:brightness(var(--hell, 1)); }
.etikett { position:absolute; top:6px; left:6px; background:#000b; color:#fff; font-size:13px; padding:1px 7px; border-radius:4px; pointer-events:none; }
.lupe { position:absolute; width:320px; height:320px; border:2px solid #fff; border-radius:50%; box-shadow:0 2px 10px #000a;
        pointer-events:none; display:none; background-repeat:no-repeat; filter:brightness(var(--hell, 1)); }
.einzel a { color:var(--ak); }
input[type=range] { width:160px; }
</style></head><body><main>
<h1>CC0 nature objects: EA against Poly Haven scan</h1>
<p class="mu">1920x1080, D3D11 mit fxaa, sharpen, softparticles, colorgrade, ssao,
shadowmap=4096, texture level SD, -gamma 50. EA and new with the same exe and the same replay or seed, new with
<code>-mod &lt;GZH_WERKZEUGE&gt;/cc0/mod</code> (rocks Rocks1/Rocks3/RockClusterMedium01, pine TreePine/TreePine2,
drum 55GallonDrum). The scene is the same image by image; only the models differ.</p>
<div class="leiste">
  __BUTTONS__ <span class="mu">Space: switch</span>
  <button id="bAlle">side by side</button>
  <span class="mu">Lupe:</span><button data-z="0">aus</button><button data-z="2" class="an">2x</button><button data-z="4">4x</button>
  <span class="mu">Brightness:</span><input id="hell" type="range" min="0.6" max="2" step="0.05" value="1"><span id="hellw" class="mu">1.00</span>
</div>
__INHALT__
<h2>Einzelbilder</h2>
<p class="mu">1:1 sections in the folder <code>einzelbilder/</code>: per version (<code>_ea</code>, <code>_neu</code>) and side by side.</p>
<ul class="einzel">__EINZEL__
<li>Wind: <a href="einzelbilder/14_wind_ea.gif">14_wind_ea.gif</a>, <a href="einzelbilder/14_wind_neu.gif">14_wind_neu.gif</a>
-- image sequence every 4 frames (path cc0_baum.txt), the crowns sway in the wind (vertex shader Trees.vs)</li></ul>
</main>
<script>
const VERSIONS = __VERSIONS__;
let version = 'neu_hd', zoom = 2;
function choose(f) {
  version = f;
  document.querySelectorAll('.spalte').forEach(s => s.classList.toggle('gewaehlt', s.dataset.f === f));
  document.querySelectorAll('button[data-f]').forEach(b => b.classList.toggle('an', b.dataset.f === f));
  // figures without this version: show the nearest column
  const ersatz = {neu_hd: ['neu_sd', 'neu'], neu_uhd: ['neu_hd', 'neu_sd', 'neu'], neu_sd: ['neu'], ea_hd: ['ea'], neu: ['neu_sd']};
  document.querySelectorAll('.reihe').forEach(r => {
    if (r.querySelector('.spalte.gewaehlt')) return;
    for (const e of (ersatz[f] || [])) { const s = r.querySelector('.spalte[data-f="' + e + '"]'); if (s) { s.classList.add('gewaehlt'); return; } }
    const s = r.querySelector('.spalte'); if (s) s.classList.add('gewaehlt');
  });
}
document.querySelectorAll('button[data-f]').forEach(b => b.onclick = () => choose(b.dataset.f));
document.getElementById('bAlle').onclick = e => { document.body.classList.toggle('alle'); e.target.classList.toggle('an'); };
document.addEventListener('keydown', e => { if (e.code === 'Space') { e.preventDefault();
  const i = VERSIONS.findIndex(x => x[0] === version); choose(VERSIONS[(i + 1) % VERSIONS.length][0]); } });
document.querySelectorAll('button[data-z]').forEach(b => b.onclick = () => {
  zoom = +b.dataset.z; document.querySelectorAll('button[data-z]').forEach(x => x.classList.toggle('an', x === b)); });
const hell = document.getElementById('hell');
hell.oninput = () => { document.body.style.setProperty('--hell', hell.value);
  document.getElementById('hellw').textContent = (+hell.value).toFixed(2).replace('.', ','); };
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
            for v, etikett in ALLE_SPALTEN:
                if v in vs:
                    spalten.append('<div class="spalte" data-f="%s"><div class="bildrahmen"><img loading="lazy" src="%s">'
                                   '<span class="etikett">%s</span><div class="lupe"></div></div></div>'
                                   % (v, vs[v], html.escape(etikett)))
            out.append('<figure><figcaption>%s</figcaption><div class="reihe">%s</div></figure>'
                       % (html.escape(unter), ''.join(spalten)))
    knoepfe = ''.join('<button data-f="%s">%s</button>' % (v, html.escape(e)) for v, e in ALLE_SPALTEN)
    liste = '\n'.join('<li><a href="einzelbilder/%s_nebeneinander.png">%s</a> (single: %s) -- %s</li>' % (
        n, n, ', '.join('<a href="einzelbilder/%s_%s.png">%s</a>' % (n, v, v) for v in vs), html.escape(t))
        for n, t, vs in einzel)
    seite = (SEITE.replace('__INHALT__', '\n'.join(out)).replace('__EINZEL__', liste)
             .replace('__BUTTONS__', knoepfe).replace('__VERSIONS__', json.dumps(ALLE_SPALTEN)))
    with open(os.path.join(WURZEL, 'index.html'), 'w', encoding='utf-8') as f:
        f.write(seite)
    print('geschrieben', os.path.join(WURZEL, 'index.html'), sum(len(t[2]) for t in teile), 'Vergleiche,',
          len(einzel), 'Einzelbilder')


if __name__ == '__main__':
    main()
