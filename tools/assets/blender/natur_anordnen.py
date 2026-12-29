# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Placement of the scan parts in the model by our own rule: per object reads the rule
# "anordnung" from the job and the natural size of the scan parts (hull in the glTF, metres), computes centre and angle per
# part and writes them back as fixed numbers ("lage") into natur_objekte.json. Without Blender, reads no EA file.
#
#   python natur_anordnen.py [<object>...]
#
# Rules ("anordnung"):
#   massstab     game units per metre of the scan (game scale 6.5 units/m times a design factor)
#   art          "haufen": largest part in the middle, the others by size at the golden angle (137.5 degrees) as close
#                as the overlap allows; "reihe": by size from the middle outwards alternately
#                along the x axis, slightly offset across (scree tongue); "einzeln": one part in the middle
#   ueberlappung share by which the substitute circles (area of the footprint) of neighbouring parts may overlap
#   startwinkel  direction of the second part or angle of the single part (degrees)
# Angle per part: main axis tangential to the heap (direction + 90 degrees), alternately turned by 25 degrees so that the
# stones do not look lined up. Finally the footprint is centred around the origin (foot point).
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
import pfade  # noqa: E402

HIER = os.path.dirname(os.path.abspath(__file__))
AUFTRAG = os.path.join(HIER, 'natur_objekte.json')
GOLDEN = 137.508


def teile_groesse(gltf_pfad):
    """{part name: (length, width, height) in metres}: hull of the positions times node scaling; glTF is y-up."""
    g = json.load(open(gltf_pfad, encoding='utf-8'))
    out = {}
    for n in g['nodes']:
        if 'mesh' not in n:
            continue
        acc = g['accessors'][g['meshes'][n['mesh']]['primitives'][0]['attributes']['POSITION']]
        sk = n.get('scale', [1, 1, 1])
        dx, dy, dz = [(b - a) * f for a, b, f in zip(acc['min'], acc['max'], sk)]
        out[n['name']] = (max(dx, dz), min(dx, dz), dy)
    return out


def anordnen(groessen, regel):
    """groessen: [(L, W, H)] in game units, order of the job. Returns [(x, y, angle)]."""
    ue = float(regel.get('ueberlappung', 0.2))
    start = float(regel.get('startwinkel', 0))
    r = [0.5 * math.sqrt(l * b) for l, b, _ in groessen]
    folge = sorted(range(len(r)), key=lambda i: -r[i])
    lage = {}
    art = regel['art']
    if art == 'einzeln':
        lage[folge[0]] = (0.0, 0.0, start)
    elif art == 'haufen':
        lage[folge[0]] = (0.0, 0.0, start + 90)
        for k, i in enumerate(folge[1:], 1):
            a = math.radians(start + (k - 1) * GOLDEN)
            d = 0.0
            while any(math.hypot(d * math.cos(a) - lage[j][0], d * math.sin(a) - lage[j][1]) < (r[i] + r[j]) * (1 - ue)
                      for j in lage):
                d += 0.05
            lage[i] = (d * math.cos(a), d * math.sin(a), math.degrees(a) + 90 + (25 if k % 2 else -25))
    elif art == 'reihe':
        rechts = links = 0.0
        for k, i in enumerate(folge):
            if k == 0:
                x = 0.0
                rechts, links = r[i], -r[i]
            elif k % 2:
                x = rechts + r[i] * (1 - 2 * ue)
                rechts = x + r[i]
            else:
                x = links - r[i] * (1 - 2 * ue)
                links = x - r[i]
            y = (0.35 if k % 2 else -0.35) * r[i] if k else 0.0
            lage[i] = (x, y, start + (25 if k % 2 else -25) * (k % 3))
    else:
        raise SystemExit('unknown arrangement: %s' % art)
    # centre the footprint (substitute circles) around the origin
    x0 = min(lage[i][0] - r[i] for i in lage); x1 = max(lage[i][0] + r[i] for i in lage)
    y0 = min(lage[i][1] - r[i] for i in lage); y1 = max(lage[i][1] + r[i] for i in lage)
    mx, my = (x0 + x1) / 2, (y0 + y1) / 2
    return [(lage[i][0] - mx, lage[i][1] - my, ((lage[i][2] + 180) % 360) - 180) for i in range(len(r))], (x1 - x0, y1 - y0)


def fmt(x, ind=0):
    pad = '  ' * ind
    flach = json.dumps(x, ensure_ascii=False, separators=(', ', ': '))
    if len(flach) + len(pad) <= 118 or not isinstance(x, (dict, list)):
        return flach
    if isinstance(x, dict):
        return '{\n' + ',\n'.join('%s  %s: %s' % (pad, json.dumps(k, ensure_ascii=False), fmt(v, ind + 1))
                                  for k, v in x.items()) + '\n' + pad + '}'
    return '[\n' + ',\n'.join('%s  %s' % (pad, fmt(v, ind + 1)) for v in x) + '\n' + pad + ']'


def main(objekte):
    d = json.load(open(AUFTRAG, encoding='utf-8'))
    modelle = pfade.unter_werkzeuge(d['vorgaben']['modelle'])
    for name, o in d['objekte'].items():
        if 'anordnung' not in o or (objekte and name not in objekte):
            continue
        regel = o['anordnung']
        s = float(regel['massstab'])
        groesse = teile_groesse(os.path.join(modelle, o['quelle']))
        gs = [tuple(c * s for c in groesse[z['quelle']]) for z in o['zuordnung']]
        lagen, flaeche = anordnen(gs, regel)
        for z, (x, y, w), g in zip(o['zuordnung'], lagen, gs):
            z['lage'] = {'mitte': [round(x, 2), round(y, 2)], 'winkel': round(w), 'massstab': s}
            print('%-11s %-26s L %5.1f W %5.1f H %5.1f  centre %6.1f %6.1f  angle %4.0f' % (
                name, z['quelle'], g[0], g[1], g[2], x, y, w))
        print('%-11s footprint %.1f x %.1f units' % (name, *flaeche))
    open(AUFTRAG, 'w', encoding='utf-8', newline='').write(fmt(d).replace('\n', '\r\n') + '\r\n')


if __name__ == '__main__':
    main(sys.argv[1:])
