#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
# Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Comparison page EA against free water colour from the captures of
wassertextur_aufnahmen.py, with slider, plus brightness per image.

  python tools/render/wassertextur_seite.py [--raw render-out/wassertextur/raw] [--out render-out/wassertextur/seite]

Brightness: mean luminance (0..255, Rec. 709 on the sRGB values) of the whole image without command bar and of the
water area. Water area = pixels that differ between EA and free by more than 8 in a channel, extended by
6 pixels (only there the texture acts). Deviation in percent of EA. Result: <out>/wassertextur_vergleich.html
(images embedded) and <out>/helligkeit.csv. The page is a check report from game images with EA data and stays
local (render-out is not checked in).
"""
import argparse
import base64
import csv
import glob
import html
import io
import json
import os

import numpy as np
from PIL import Image
from scipy.ndimage import binary_dilation

WURZEL = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TITEL = {
    "z-insel": "Sea: Tournament Island (ZH)", "z-shell": "Sea: shell map (ZH)", "z-see": "Lake: Tournament Lake (ZH)",
    "z-fluss": "River: Winding River (ZH)", "g-fluss": "River: Heartland Shield (Generals)",
    "z-winter": "Winter: Bitter Winter (ZH)", "z-whiteout": "Winter: Whiteout (ZH)", "z-oase": "Desert: Golden Oasis (ZH)",
    "z-badlands": "Desert: Barren Badlands (ZH)", "g-nacht": "Night: Silent River (Generals)",
}
LEISTE = 0.76		# share of the image height above the command bar


def lum(a):
    return a[..., 0] * 0.2126 + a[..., 1] * 0.7152 + a[..., 2] * 0.0722


def jpeg(a, breite=1280):
    im = Image.fromarray(a)
    im = im.resize((breite, int(round(breite * im.height / im.width))), Image.LANCZOS)
    b = io.BytesIO()
    im.save(b, "JPEG", quality=88)
    return "data:image/jpeg;base64," + base64.b64encode(b.getvalue()).decode("ascii")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--raw", default=os.path.join(WURZEL, "render-out", "wassertextur", "raw"))
    ap.add_argument("--out", default=os.path.join(WURZEL, "render-out", "wassertextur", "seite"))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    bilder, eintraege, zeilen = {}, [], []
    summe = {}
    for stufe_dir in sorted(glob.glob(os.path.join(a.raw, "ea_q*"))):
        stufe = os.path.basename(stufe_dir)[3:]
        for szene in TITEL:
            for f_ea in sorted(glob.glob(os.path.join(stufe_dir, szene, "shot_*.bmp")))[1::2]:
                f_frei = f_ea.replace(os.sep + "ea_" + stufe + os.sep, os.sep + "frei_" + stufe + os.sep)
                if not os.path.exists(f_frei):
                    continue
                ea = np.asarray(Image.open(f_ea).convert("RGB"))
                fr = np.asarray(Image.open(f_frei).convert("RGB"))
                h = int(ea.shape[0] * LEISTE) if szene != "z-shell" else ea.shape[0]
                ea, fr = ea[:h], fr[:h]
                diff = np.abs(ea.astype(int) - fr.astype(int)).max(-1) > 8
                maske = binary_dilation(diff, iterations=6)
                l_ea, l_fr = lum(ea.astype(float)), lum(fr.astype(float))
                anteil = maske.mean()
                w_ea = l_ea[maske].mean() if anteil > 0 else float("nan")
                w_fr = l_fr[maske].mean() if anteil > 0 else float("nan")
                bild = os.path.basename(f_ea)[5:-4].lstrip("0")
                key = "%s_%s_%s" % (stufe, szene, bild)
                bilder[key + "_ea"] = jpeg(ea)
                bilder[key + "_frei"] = jpeg(fr)
                z = dict(stufe=stufe, szene=szene, bild=bild, wasseranteil=round(100 * anteil, 1),
                         bild_ea=round(l_ea.mean(), 2), bild_frei=round(l_fr.mean(), 2),
                         bild_proz=round(100 * (l_fr.mean() / l_ea.mean() - 1), 2),
                         wasser_ea=round(w_ea, 2), wasser_frei=round(w_fr, 2),
                         wasser_proz=round(100 * (w_fr / w_ea - 1), 2) if anteil > 0 else "")
                zeilen.append(z)
                eintraege.append([key, stufe, szene, bild])
                s = summe.setdefault((stufe, szene), [0, 0.0, 0.0, 0.0, 0.0, 0])
                s[0] += 1; s[1] += l_ea.mean(); s[2] += l_fr.mean()
                if anteil > 0:
                    s[3] += w_ea * anteil; s[4] += w_fr * anteil; s[5] += anteil
    with open(os.path.join(a.out, "helligkeit.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(zeilen[0].keys()), delimiter=";")
        w.writeheader()
        w.writerows(zeilen)
    tab = ["<tr><th>Level</th><th>Scene</th><th>Images</th><th>whole image EA → free</th><th>Water EA → free</th></tr>"]
    for (stufe, szene), s in sorted(summe.items()):
        we = "%.1f → %.1f (%+.1f %%)" % (s[3] / s[5], s[4] / s[5], 100 * (s[4] / s[3] - 1)) if s[5] > 0 else "–"
        tab.append("<tr><td>%s</td><td>%s</td><td>%d</td><td>%.1f → %.1f (%+.2f %%)</td><td>%s</td></tr>" % (
            "High (2)" if stufe == "q2" else "Low (0)", html.escape(TITEL[szene]), s[0], s[1] / s[0], s[2] / s[0],
            100 * (s[2] / s[1] - 1), we))
        print("%s %-12s whole image %+.2f %%, water %s" % (stufe, szene, 100 * (s[2] / s[1] - 1), we.replace("→", "->")))
    seite = SEITE.replace("@BILDER@", json.dumps(bilder)).replace("@LIST@", json.dumps(eintraege)) \
        .replace("@TITEL@", json.dumps(TITEL, ensure_ascii=False)).replace("@TABELLE@", "\n".join(tab))
    with open(os.path.join(a.out, "wassertextur_vergleich.html"), "w", encoding="utf-8") as f:
        f.write(seite)
    print("Seite:", os.path.join(a.out, "wassertextur_vergleich.html"))


SEITE = """<!doctype html><html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Wassertextur Vergleich</title>
<style>
:root{--bg:#f2f3f3;--panel:#fafbfb;--fg:#1f2426;--muted:#5f686c;--line:#d3d8da;--accent:#1f6f7a;--ink:#fff}
@media (prefers-color-scheme:dark){:root:not([data-theme=light]){--bg:#121617;--panel:#1b2022;--fg:#e4eaec;--muted:#98a3a7;--line:#323a3d;--accent:#5fb3bf;--ink:#121617;color-scheme:dark}}
:root[data-theme=dark]{--bg:#121617;--panel:#1b2022;--fg:#e4eaec;--muted:#98a3a7;--line:#323a3d;--accent:#5fb3bf;--ink:#121617;color-scheme:dark}
body{background:var(--bg);color:var(--fg);font:15px/1.5 system-ui,Segoe UI,sans-serif;margin:0;padding:24px 16px}
.w{max-width:1280px;margin:auto;display:grid;gap:14px}h1{margin:0;font-size:1.5rem}p{margin:0;color:var(--muted)}
.row{display:flex;gap:6px;flex-wrap:wrap;align-items:center}
button{font:inherit;color:var(--fg);background:var(--panel);border:1px solid var(--line);border-radius:4px;padding:5px 9px;cursor:pointer}
button[aria-pressed=true]{background:var(--accent);color:var(--ink);border-color:var(--accent)}
.stage{position:relative;overflow:hidden;border:1px solid var(--line);border-radius:4px;background:#000;touch-action:none;user-select:none}
.stage img{display:block;width:100%;height:auto}.stage #il{position:absolute;inset:0}
.tag{position:absolute;top:8px;font:12px monospace;background:rgba(0,0,0,.7);color:#fff;padding:3px 7px;border-radius:3px;pointer-events:none}
.h{position:absolute;top:0;bottom:0;width:2px;background:#fff;box-shadow:0 0 0 1px #0007;pointer-events:none}
input[type=range]{width:100%;accent-color:var(--accent)}
table{border-collapse:collapse;font-size:14px}th,td{border-bottom:1px solid var(--line);padding:4px 14px 4px 0;text-align:left}
</style></head><body><div class="w">
<h1>Water colour: EA against free</h1>
<p>On the left the painted EA tile, on the right the free tile from CC0 photos (<code>-waterTexture free</code>), otherwise the same settings (1080p, HD, water level as chosen). Drag the slider or press the space bar: all EA / all free.</p>
<div class="row" id="levels"></div><div class="row" id="scenes"></div><div class="row" id="images"></div>
<div class="stage" id="st"><img id="ir" alt="free"><img id="il" alt="EA"><span class="tag" style="left:8px">EA</span><span class="tag" style="right:8px">free</span><div class="h" id="h"></div></div>
<input type="range" id="reg" min="0" max="100" value="50" aria-label="Slider">
<p id="wert"></p>
<table>@TABELLE@</table>
<p>Water = area where the images differ (extended by 6 pixels), weighted by area. Whole image without command bar.</p>
</div><script>
const D=@BILDER@, L=@LIST@, T=@TITEL@; const $=i=>document.getElementById(i);
let st=L[0][1], sz=L[0][2], bi=L[0][3];
function buttons(id,values,cur,setv,name){const e=$(id);e.innerHTML="";for(const v of values){const b=document.createElement("button");b.textContent=name(v);b.setAttribute("aria-pressed",String(v==cur));b.onclick=()=>{setv(v);z();};e.append(b);}}
function uniq(a){return [...new Set(a)];}
function z(){const stufen=uniq(L.map(x=>x[1]));buttons("levels",stufen,st,v=>st=v,v=>v=="q2"?"Water level High":"Water level Low");
const szn=uniq(L.filter(x=>x[1]==st).map(x=>x[2]));if(!szn.includes(sz))sz=szn[0];buttons("scenes",szn,sz,v=>sz=v,v=>T[v]);
const bl=L.filter(x=>x[1]==st&&x[2]==sz).map(x=>x[3]);if(!bl.includes(bi))bi=bl[0];buttons("images",bl,bi,v=>bi=v,v=>"Image "+v);
const k=st+"_"+sz+"_"+bi;$("il").src=D[k+"_ea"];$("ir").src=D[k+"_frei"];}
function s(){const p=$("reg").value;$("il").style.clipPath="inset(0 "+(100-p)+"% 0 0)";$("h").style.left=p+"%";}
$("reg").oninput=s;const sg=$("st");function mv(e){const r=sg.getBoundingClientRect();$("reg").value=Math.max(0,Math.min(100,(e.clientX-r.left)/r.width*100));s();}
sg.addEventListener("pointerdown",e=>{sg.setPointerCapture(e.pointerId);mv(e);sg.onpointermove=mv;});sg.addEventListener("pointerup",()=>sg.onpointermove=null);
document.addEventListener("keydown",e=>{if(e.code=="Space"){e.preventDefault();$("reg").value=$("reg").value>50?0:100;s();}});
z();s();
</script></body></html>"""


if __name__ == "__main__":
    main()
