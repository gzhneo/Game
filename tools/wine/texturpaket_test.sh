#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Texture package under Wine: the game loads the same textures from a package at the size of the chosen level.
#
# Usage:  tools/wine/texturpaket_test.sh [--frames N]
#   Work folder of the build: CNC_WINE_DIR (default ${TMPDIR:-/tmp}/cnc-wine), build with tools/wine/build_game.sh;
#   GZH_NATIVE=<CMake build folder> tests the native Linux game instead.
#
# Flow: test data as an archive (tools/wine/testdaten/generate.py --big), from it a UHD level with textures enlarged
# fourfold and the water texture as DXT1 DDS (texturpaket_stufe.py), from it the package
# (tools/assets/build_texture_package.py). Then six short skirmish runs with -logTextureStats: without package,
# with package in -textureQuality sd, hd and uhd, uhd with a mod that replaces the water texture at original size, and
# the textures of the package with manifest as free content (ProjectData\Inhalt) without the game's package, i.e. in SD.
# Checked: line TEXTUREPACK with the requested level in HD and UHD; SD loads the originals (line TEXTURETIER SD,
# as many texels as without package), HD more, UHD still more, a DXT texture from the package in HD; the terrain atlas in SD as without package, in HD and UHD with
# tiles of factor 2 or 4 (line TERRAINATLAS_HD); with a mod the line TEXTUREPACK replaced 1 and fewer texels
# than UHD without a mod (the mod's file is not treated by the package's dimensions); the free content in SD with
# its manifest as many texels as the originals; every run ends with 0.
# Return value 0 = passed.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$HERE/game_env.sh"
OUT="$(gzh_work_dir)"
FRAMES=120
while [ $# -gt 0 ]; do
	case "$1" in
		--frames) FRAMES="$2"; shift ;;
		-h|--help) sed -n 2,17p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "unbekannte Option $1"; exit 2 ;;
	esac
	shift
done
DATA="$OUT/testdata-paket"
rm -rf "$DATA" && mkdir -p "$DATA"
# with a team colour texture (ZHCA): it goes into the package like any other texture, the engine tints it in the shader
python3 "$HERE/testdaten/generate.py" "$DATA" --big TestDataZH.big --teamfarbe > /dev/null || { echo "Generator failed"; exit 1; }
python3 "$HERE/texturpaket_stufe.py" "$DATA" --mod "$DATA/modtest" || exit 1
python3 "$ROOT/tools/assets/build_texture_package.py" --dir "$DATA" > "$DATA/paket_bau.txt" || { cat "$DATA/paket_bau.txt"; echo "package not built"; exit 1; }
cat "$DATA/paket_bau.txt"
# the team colour texture is in the package (ZHCD would stay out)
python3 - "$DATA/Texturstufen/Paket" <<'PY' || { echo "ERROR: team colour texture not in the package"; exit 1; }
import glob, os, struct, sys
names = []
for big in glob.glob(os.path.join(sys.argv[1], '*.big')):
    data = open(big, 'rb').read()
    pos = 16
    for _ in range(struct.unpack('>I', data[8:12])[0]):
        end = data.index(b'\0', pos + 8)
        names.append(data[pos + 8:end].decode('ascii').lower())
        pos = end + 1
ok = any(n.endswith('zhca_testunit.tga') for n in names)
print('Teamfarbe im Paket:', 'ja' if ok else 'nein')
sys.exit(0 if ok else 1)
PY
# The level folder UHD stays: it is only input of the tool, the engine does not read it (TextureTiers.cpp).

lauf() {
	local name=$1; shift
	rm -f "$DATA/run_$name.log"
	"$HERE/run_game.sh" --zeit 900 "$DATA" -skirmish TestSkirmish -skirmishAI 2 -skirmishSeed 4 -maxFrames "$FRAMES" \
		-logTextureStats 30 -crcLog "run_$name.log" "$@" > "$DATA/wine_$name.txt" 2>&1
	local rc=$?
	echo "$name: return code $rc"
	return $rc
}
# largest value of a field over all TEXSTATS lines (in the game, not at the teardown at the end)
feld() { grep -a "^TEXSTATS" "$DATA/run_$1.log" | sed -E "s/.* $2 ([0-9.]+).*/\1/" | sort -g | tail -1; }
# tile factor of the terrain atlas (1 without line TERRAINATLAS_HD)
atlas() { local f; f=$(grep -a -m1 "^TERRAINATLAS_HD scale" "$DATA/run_$1.log" | awk '{print $3}'); echo "${f:-1}"; }

fehler=0
mv "$DATA/Texturstufen/Paket" "$DATA/Paket.weg"
lauf ohne || fehler=$((fehler + 1))
mv "$DATA/Paket.weg" "$DATA/Texturstufen/Paket"
for stufe in sd hd uhd; do
	lauf "$stufe" -textureQuality "$stufe" || fehler=$((fehler + 1))
done
lauf mod -textureQuality uhd -mod "$(gzh_game_path "$DATA/modtest")" || fehler=$((fehler + 1))
# free content: the files of the package loose under ProjectData\Inhalt\TestFrei (a separate ProjectData folder with
# links to the build instead of the link that run_game.sh creates), the game's package aside
[ -L "$DATA/ProjectData" ] && rm -f "$DATA/ProjectData"
mkdir -p "$DATA/ProjectData"
for n in "$(gzh_build_data "$OUT")/ProjectData/"*; do
	[ "$(basename "$n")" = Inhalt ] && continue	# the free content of a CMake build must not receive these files
	[ -e "$DATA/ProjectData/$(basename "$n")" ] || ln -s "$n" "$DATA/ProjectData/$(basename "$n")"
done
python3 - "$DATA/Texturstufen/Paket" "$DATA/ProjectData/Inhalt/TestFrei" <<'PY' || fehler=$((fehler + 1))
import glob, os, struct, sys
quelle, ziel = sys.argv[1:3]
n = 0
for big in sorted(glob.glob(os.path.join(quelle, '*.big'))):
    data = open(big, 'rb').read()
    count = struct.unpack('>I', data[8:12])[0]
    pos = 16
    for _ in range(count):
        off, size = struct.unpack('>II', data[pos:pos + 8])
        end = data.index(b'\0', pos + 8)
        name = data[pos + 8:end].decode('ascii').replace('\\', '/')
        pos = end + 1
        pfad = os.path.join(ziel, name)
        os.makedirs(os.path.dirname(pfad) or ziel, exist_ok=True)
        open(pfad, 'wb').write(data[off:off + size])
        n += 1
print(f'free content: {n} files to {ziel}')
PY
mv "$DATA/Texturstufen/Paket" "$DATA/Paket.weg"
lauf frei || fehler=$((fehler + 1))
mv "$DATA/Paket.weg" "$DATA/Texturstufen/Paket"
rm -rf "$DATA/ProjectData/Inhalt"
grep -aq "^FREE CONTENT .*TestFrei.* tier SD manifest [1-9]" "$DATA/run_frei.log" \
	|| { echo "ERROR free: free content loaded without manifest"; fehler=$((fehler + 1)); }

for name in ohne sd hd uhd mod frei; do
	printf '%-5s %s | %s\n' "$name" "$(grep -a -m1 '^TEXTUREPACK\|^TEXTURETIER' "$DATA/run_$name.log" 2>/dev/null)" \
		"$(grep -a '^TEXSTATS' "$DATA/run_$name.log" 2>/dev/null | tail -1)"
done
for stufe in hd uhd; do
	want=$(echo "$stufe" | tr a-z A-Z)
	grep -aq "^TEXTUREPACK $want " "$DATA/run_$stufe.log" || { echo "ERROR $stufe: no line TEXTUREPACK $want"; fehler=$((fehler + 1)); }
done
# SD shows the originals, the package stays unloaded
grep -aq "^TEXTURETIER SD " "$DATA/run_sd.log" || { echo "ERROR sd: no line TEXTURETIER SD"; fehler=$((fehler + 1)); }
grep -aq "^TEXTUREPACK replaced 0 " "$DATA/run_uhd.log" || { echo "ERROR uhd: no line TEXTUREPACK replaced 0"; fehler=$((fehler + 1)); }
grep -aq "^TEXTUREPACK replaced 1 " "$DATA/run_mod.log" || { echo "ERROR mod: no line TEXTUREPACK replaced 1"; fehler=$((fehler + 1)); }
tmod=$(feld mod mtexel)
echo "Texel mit Mod (UHD): $tmod"
python3 -c "import sys; sys.exit(0 if float('${tmod:-0}') > 0 and float('${tmod:-0}') < float('$(feld uhd mtexel)') else 1)" \
	|| { echo "ERROR mod: not fewer texels than UHD without a mod"; fehler=$((fehler + 1)); }
t0=$(feld ohne mtexel); tsd=$(feld sd mtexel); thd=$(feld hd mtexel); tuhd=$(feld uhd mtexel); tfrei=$(feld frei mtexel)
m0=$(feld ohne mb); msd=$(feld sd mb); dhd=$(feld hd dxt)
a0=$(atlas ohne); asd=$(atlas sd); ahd=$(atlas hd); auhd=$(atlas uhd); afrei=$(atlas frei)
echo "Texels (millions): without package $t0, SD $tsd, HD $thd, UHD $tuhd, free content SD $tfrei; MB without $m0, SD $msd; DXT textures in HD: $dhd"
echo "Tile factor terrain: without $a0, SD $asd, HD $ahd, UHD $auhd, free content $afrei"
python3 - "$t0" "$tsd" "$thd" "$tuhd" "$m0" "$msd" "$dhd" "$a0" "$asd" "$ahd" "$auhd" "$tfrei" "$afrei" <<'EOF' || fehler=$((fehler + 1))
import sys
try:
    t0, tsd, thd, tuhd, m0, msd, dhd, a0, asd, ahd, auhd, tfrei, afrei = (float(x) for x in sys.argv[1:14])
except ValueError:
    print("ERROR: TEXSTATS missing"); sys.exit(1)
ok = abs(tsd - t0) < 0.051 and thd > tsd and tuhd > thd and dhd >= 1
# SD with the originals: as much memory as without package
ok = ok and abs(msd - m0) < 0.051
ok = ok and asd == a0 == 1 and ahd == 2 and auhd == 4
# free content in UHD size with manifest: in SD at original size
ok = ok and abs(tfrei - t0) < 0.051 and afrei == 1
print("Result: " + ("fits" if ok else "ERROR (SD like without package, HD and UHD larger, DDS loaded in HD, terrain 1/2/4, free content in SD like without package)"))
sys.exit(0 if ok else 1)
EOF
[ $fehler -eq 0 ] && echo "Texture package test passed" || echo "Texture package test FAILED ($fehler) -- $DATA"
exit $fehler
