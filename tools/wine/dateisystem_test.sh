#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# File system under Wine: the resolution of the game (Engine::Vfs::Index) against VfsDump, which reproduces the
# precedence rule.
#
# Usage:  tools/wine/dateisystem_test.sh
#   Work folder of the build: CNC_WINE_DIR (default ${TMPDIR:-/tmp}/cnc-wine), build with tools/wine/build_game.sh;
#   GZH_NATIVE=<CMake build folder> tests the native Linux game instead.
#
# Test data from tools/wine/testdaten/generate.py (as an archive), plus the archives from tools/dateisystem/beispiel.py
# (every peculiarity of the precedence rule: sorting, folder with a dot, ZH_Generals, damaged archive, package archives
# with a rejected archive and one without a manifest, old level folder, mod folder with loose files and its own package, ZIP
# and damaged ZIP, mod as a single ZIP), the texture package from a UHD level of the test data
# (texturpaket_stufe.py, build_texture_package.py) and a free content package under ProjectData\Inhalt.
#
# One start per case with -dumpFileIndex; the list must equal that of VfsDump (without free content, which VfsDump
# does not know):
#   sd              without a mod: no package
#   hd_mod          -textureQuality hd, -mod <mod folder> (with its own package)
#   sd_zip          -mod <single.zip>
#   sd_mod          SD with a mod folder: its package stays closed
#   two             -mod <ZIP> -mod <folder>, two_reversed the same the other way round: the folder on top
#   three           UHD, -mod <folder> -mod <ZIP> -mod <folder 2>: folder 2 on top, its package with the rejected archive
#   no_package      -textureQuality hd without a package of the game: SD only, the mod's package stays closed too
#   list            [Mods] Active = mod;absent;single.zip in Settings.ini: exactly this order, "absent" reported
#   list_reversed   the same the other way round (unlike with -mod the archive is then on top)
#   list_cmdline    list in Settings.ini and -mod: only -mod applies
# Plus uhd_package (-textureQuality uhd with texture package, mod folder and free content): package and free content with
# manifest loaded, the files of the free content from ProjectData\Inhalt, its old level folder not read.
# Exit code 0 = passed.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$HERE/game_env.sh"
OUT="$(gzh_work_dir)"
while [ $# -gt 0 ]; do
	case "$1" in
		-h|--help) sed -n 5,26p "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) echo "unbekannte Option $1"; exit 2 ;;
	esac
	shift
done
DATA="$OUT/testdata-filesystem"
BSP="$OUT/filesystem-example"
rm -rf "$DATA" "$BSP" && mkdir -p "$DATA" "$BSP"
python3 "$HERE/testdaten/generate.py" "$DATA" --big TestDataZH.big > /dev/null || { echo "Generator failed"; exit 1; }
python3 "$ROOT/tools/dateisystem/beispiel.py" "$BSP" || exit 1
# package from a UHD level of the test data before the example archives (the tools do not read a damaged archive); the
# level itself is only input of the tool, the game does not read it
python3 "$HERE/texturpaket_stufe.py" "$DATA" > /dev/null || exit 1
python3 "$ROOT/tools/assets/build_texture_package.py" --dir "$DATA" > /dev/null || { echo "package not built"; exit 1; }
cp -r "$BSP/spiel/." "$DATA/"
# free content: ProjectData as a folder of its own with links to the build and a test package under Inhalt with
# manifest; one file new, one above the package (gzhtest_h.dds from Texturstufen\Paket\gzh_a.big), one in the manifest,
# plus an old level folder that is not read
mkdir -p "$DATA/ProjectData"
for n in "$(gzh_build_data "$OUT")/ProjectData/"*; do
	[ "$(basename "$n")" = Inhalt ] || ln -s "$n" "$DATA/ProjectData/$(basename "$n")"
done
FREI="$DATA/ProjectData/Inhalt/TestFrei"
mkdir -p "$FREI/Art/Textures" "$FREI/Texturstufen/UHD/Art/Textures"
printf 'frei' > "$FREI/Art/Textures/gzhtest_frei.dds"
printf 'frei' > "$FREI/Art/Textures/gzhtest_h.dds"
printf 'frei' > "$FREI/Art/Textures/gzhtest_u.dds"
printf 'TEXTUREPACK 1 UHD\r\nArt\\Textures\\gzhtest_u.dds 4 4\r\n' > "$FREI/texturpaket.txt"
printf 'alt' > "$FREI/Texturstufen/UHD/Art/Textures/gzhtest_alt.dds"
printf 'Testpaket' > "$FREI/LIESMICH.md"
# second mod folder: a loose file that the other mods have too, and a package of its own with a texture archive and
# an archive with foreign content (rejected)
MOD2="$BSP/mod2"
mkdir -p "$MOD2/GzhTest" "$MOD2/Texturstufen/Paket"
printf 'mod2' > "$MOD2/GzhTest/b.txt"
python3 - "$MOD2/Texturstufen/Paket" <<'PY'
import sys, zipfile
manifest = 'TEXTUREPACK 1 UHD\r\nArt\\Textures\\gzhtest_t.dds 4 4\r\n'
with zipfile.ZipFile(sys.argv[1] + '/m2.zip', 'w') as z:
    z.writestr('texturpaket.txt', manifest)
    z.writestr('Art/Textures/gzhtest_t.dds', 'mod2 paket')
with zipfile.ZipFile(sys.argv[1] + '/schlecht.zip', 'w') as z:
    z.writestr('texturpaket.txt', manifest)
    z.writestr('Art/Textures/gzhtest_h.dds', 'x')
    z.writestr('Data/INI/x.ini', 'x')
PY
WINMOD="$(gzh_game_path "$BSP/mod")"
WINMOD2="$(gzh_game_path "$MOD2")"
WINZIP="$(gzh_game_path "$BSP/single.zip")"

# how the dump of the index begins a path of this machine
DRIVE=Z:
gzh_native && DRIVE=
VFSDUMP="$OUT/VfsDump"
g++ -std=c++20 -O1 -I "$ROOT/Code/Core/EngineCore" -I "$ROOT/Code/GameEngine" -o "$VFSDUMP" \
	"$ROOT/Code/Tools/Diagnostics/VfsDump/main.cpp" "$ROOT/Code/Core/EngineCore/Engine/BigArchive.cpp" \
	"$ROOT/Code/Core/EngineCore/Engine/Vfs.cpp" "$ROOT/Code/Core/EngineCore/Engine/ZipArchive.cpp" -lz \
	|| { echo "VfsDump does not compile"; exit 1; }

fehler=0
start() {	# start <name> <game switches ...>
	local name=$1; shift
	rm -f "$DATA/$name.idx" "$DATA/run_$name.log"
	"$HERE/run_game.sh" --zeit 600 "$DATA" -quitAfter 5 -dumpFileIndex "$name.idx" -crcLog "run_$name.log" "$@" \
		> "$DATA/wine_$name.txt" 2>&1
	local rc=$?
	[ $rc -eq 0 ] || { echo "ERROR $name: return code $rc ($DATA/wine_$name.txt)"; fehler=$((fehler + 1)); }
	[ -s "$DATA/$name.idx" ] || { echo "ERROR $name: index dump missing"; fehler=$((fehler + 1)); return 1; }
}
gegen_vfsdump() {	# gegen_vfsdump <name> <level> <VfsDump switches ...> -- <game switches ...>
	local name=$1 stufe=$2; shift 2
	local vfs=()
	while [ $# -gt 0 ] && [ "$1" != "--" ]; do vfs+=("$1"); shift; done
	shift
	start "$name" -textureQuality "$stufe" -freeContent ea "$@" || return
	"$VFSDUMP" "$DATA" --zh --tier "$stufe" "${vfs[@]}" > "$DATA/$name.vfs" 2> "$DATA/$name.vfs.err"
	local anders
	anders=$(python3 "$ROOT/tools/dateisystem/vergleichen.py" "$DATA/$name.idx" "$DATA/$name.vfs" 2>&1)
	if [ $? -ne 0 ]; then
		echo "ERROR $name: game and VfsDump differ"; echo "$anders" | head -20; fehler=$((fehler + 1))
	else
		echo "$name: $(wc -l < "$DATA/$name.idx") paths like VfsDump"
	fi
}

gegen_vfsdump sd sd -- 
gegen_vfsdump hd_mod hd --mod "$BSP/mod=$WINMOD" -- -mod "$WINMOD"
# damaged ZIP in the mod folder: reported as a problem of the mod (hint in the main menu)
if [ -s "$DATA/hd_mod.idx" ]; then
	grep -aq "^MOD problem mod unreadable 0 Broken.zip: not a ZIP archive" "$DATA/run_hd_mod.log" || { echo "ERROR hd_mod: line MOD problem for Broken.zip missing"; fehler=$((fehler + 1)); }
fi
gegen_vfsdump sd_zip sd --mod "$BSP/single.zip=$WINZIP" -- -mod "$WINZIP"
# the package of a mod only from HD: not in SD
gegen_vfsdump sd_mod sd --mod "$BSP/mod=$WINMOD" -- -mod "$WINMOD"
# two mods, folder and archive: the folder on top, whatever the order
gegen_vfsdump two hd --mod "$BSP/single.zip=$WINZIP" --mod "$BSP/mod=$WINMOD" -- -mod "$WINZIP" -mod "$WINMOD"
gegen_vfsdump two_reversed hd --mod "$BSP/mod=$WINMOD" --mod "$BSP/single.zip=$WINZIP" -- -mod "$WINMOD" -mod "$WINZIP"
# three mods: the one named last on top, with its package
gegen_vfsdump three uhd --mod "$BSP/mod=$WINMOD" --mod "$BSP/single.zip=$WINZIP" --mod "$MOD2=$WINMOD2" \
	-- -mod "$WINMOD" -mod "$WINZIP" -mod "$WINMOD2"
if [ -s "$DATA/three.idx" ]; then
	grep -q "^gzhtest/b.txt	$DRIVE.*mod2.GzhTest.b.txt" "$DATA/three.idx" || { echo "ERROR three: b.txt not from mod2"; fehler=$((fehler + 1)); }
	grep -q "^art/textures/gzhtest_t.dds	$DRIVE.*mod2.Texturstufen.Paket.m2.zip" "$DATA/three.idx" || { echo "ERROR three: gzhtest_t.dds not from the package of the mod"; fehler=$((fehler + 1)); }
	grep -aq "^MOD package UHD .*mod2.* archives 1 rejected 1" "$DATA/run_three.log" || { echo "ERROR three: line MOD package missing"; fehler=$((fehler + 1)); }
fi
# without a package of the game there is only SD
mv "$DATA/Texturstufen/Paket" "$DATA/Paket.weg"
gegen_vfsdump no_package hd --mod "$BSP/mod=$WINMOD" -- -mod "$WINMOD"
if [ -s "$DATA/no_package.idx" ]; then
	grep -aq "^TEXTURETIER SD wanted HD .*package 0 " "$DATA/run_no_package.log" || { echo "ERROR no_package: line TEXTURETIER SD missing"; fehler=$((fehler + 1)); }
	! grep -aq "^MOD package" "$DATA/run_no_package.log" || { echo "ERROR no_package: package of the mod loaded"; fehler=$((fehler + 1)); }
fi
mv "$DATA/Paket.weg" "$DATA/Texturstufen/Paket"
if start uhd_package -textureQuality uhd -mod "$WINMOD"; then
	grep -aq "^TEXTUREPACK UHD " "$DATA/run_uhd_package.log" || { echo "ERROR uhd_package: package not loaded"; fehler=$((fehler + 1)); }
	grep -aq "^FREE CONTENT .*TestFrei.* files 3 tier UHD manifest 1" "$DATA/run_uhd_package.log" \
		|| { echo "ERROR uhd_package: free content not loaded"; fehler=$((fehler + 1)); }
	for p in gzhtest_frei.dds gzhtest_h.dds gzhtest_u.dds; do
		grep -q "^art/textures/$p	ProjectData" "$DATA/uhd_package.idx" || { echo "ERROR uhd_package: $p not from the free content"; fehler=$((fehler + 1)); }
	done
	! grep -q "gzhtest_alt" "$DATA/uhd_package.idx" || { echo "ERROR uhd_package: old level folder read"; fehler=$((fehler + 1)); }
	grep -q "^art/textures/testwater.dds	Texturstufen\\\\Paket" "$DATA/uhd_package.idx" || { echo "ERROR uhd_package: testwater.dds not from the package"; fehler=$((fehler + 1)); }
	echo "uhd_package: $(wc -l < "$DATA/uhd_package.idx") paths, package and free content at their rank"
fi

# active mods from Settings.ini ([Mods] Active, names under <user data>\Mods\, highest first): exactly in this
# order (VfsDump --exact), a missing name is reported and skipped; -mod replaces the list
USERDIR="$(gzh_user_folder "$DATA" "${WINEPREFIX_CNC:-$OUT/wineprefix}")"
# the user's mod folder as the game names it
if gzh_native; then
	USERMODS="$USERDIR/Mods"; SEP=/; FOLDER_END=/
else
	USERMODS="C:\\users\\${WINEUSER_CNC:-$(id -un)}\\Documents\\GZH Neo\\Zero Hour\\Mods"; SEP='\'; FOLDER_END=
fi
rm -rf "$USERDIR/Mods" && mkdir -p "$USERDIR/Mods"
cp -r "$BSP/mod" "$USERDIR/Mods/mod" && cp "$BSP/single.zip" "$USERDIR/Mods/single.zip"
aktive_mods() {	# aktive_mods <list>: set [Mods] Active in Settings.ini (empty: remove the entry)
	python3 - "$USERDIR/Settings.ini" "$1" <<'PY'
import os, re, sys
p, list = sys.argv[1], sys.argv[2]
b = open(p, 'rb').read() if os.path.exists(p) else b''
b = re.sub(rb'(?ims)^\[Mods\][^\[]*', b'', b)
if list:
    b = b.rstrip(b'\r\n') + b'\r\n\r\n[Mods]\r\nActive = ' + list.encode() + b'\r\n'
open(p, 'wb').write(b)
PY
}
aktive_mods "mod;absent;single.zip"
gegen_vfsdump list hd --exact --mod "$BSP/single.zip=$USERMODS${SEP}single.zip" --mod "$BSP/mod=$USERMODS${SEP}mod$FOLDER_END" --
if [ -s "$DATA/list.idx" ]; then
	for z in "MOD active single.zip ready" "MOD active absent missing" "MOD active mod ready" "MOD problem absent missing"; do
		grep -aq "^$z" "$DATA/run_list.log" || { echo "ERROR list: line $z missing"; fehler=$((fehler + 1)); }
	done
fi
aktive_mods "single.zip;mod"
gegen_vfsdump list_reversed hd --exact --mod "$BSP/mod=$USERMODS${SEP}mod$FOLDER_END" --mod "$BSP/single.zip=$USERMODS${SEP}single.zip" --
gegen_vfsdump list_cmdline hd --mod "$BSP/mod=$WINMOD" -- -mod "$WINMOD"
if [ -s "$DATA/list_cmdline.idx" ]; then
	! grep -aq "^MOD active" "$DATA/run_list_cmdline.log" || { echo "ERROR list_cmdline: list read despite -mod"; fehler=$((fehler + 1)); }
fi
aktive_mods ""
rm -rf "$USERDIR/Mods"

[ $fehler -eq 0 ] && echo "File system test passed" || echo "File system test FAILED ($fehler) -- $DATA"
exit $fehler
