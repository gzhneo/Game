#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# File system: build VfsDump natively and check it on the example folder (beispiel.py) against
# the hand-derived expected lists of the old precedence rule.
#
#   tools/dateisystem/pruefen.sh [work folder]
#
# For the comparison with the game (Wine or Windows) repeat the same calls as below with
# -dumpFileIndex in the game; the lists must be equal.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
WORK="${1:-${TMPDIR:-/tmp}/cnc-filesystem}"
# The folder is emptied: never one that holds the current folder, the repository, the home or the temp folder.
for keep in "$PWD" "$ROOT" "$HOME" "${TMPDIR:-/tmp}"; do
	case "$(realpath -m "$keep")/" in "$(realpath -m "$WORK")"/*) echo "$WORK contains $keep and is not emptied"; exit 2 ;; esac
done
rm -rf "$WORK" && mkdir -p "$WORK"

g++ -std=c++20 -O1 -Wall -Wextra -I "$ROOT/Code/GameEngine" -I "$ROOT/Code/Core/EngineCore" -o "$WORK/VfsDump" \
	"$ROOT/Code/Tools/Diagnostics/VfsDump/main.cpp" "$ROOT/Code/Core/EngineCore/Engine/BigArchive.cpp" \
	"$ROOT/Code/Core/EngineCore/Engine/Vfs.cpp" "$ROOT/Code/Core/EngineCore/Engine/ZipArchive.cpp" -lz \
	|| { echo "VfsDump does not compile"; exit 1; }
python3 "$HERE/beispiel.py" "$WORK" || exit 1

fehler=0
fall() {	# fall <name> <expected> <VfsDump switches ...>
	local name="$1" soll="$2"
	shift 2
	"$WORK/VfsDump" "$WORK/spiel" "$@" > "$WORK/$name.ist" 2> "$WORK/$name.err"
	printf "%b" "$soll" > "$WORK/$name.soll"
	if ! diff -u "$WORK/$name.soll" "$WORK/$name.ist" > "$WORK/$name.diff"; then
		echo "Difference in case $name:"; cat "$WORK/$name.diff"; fehler=1
	fi
}

T='\t'
# Zero Hour, HD, mod folder: mod above the package, in it its own package on top, then the later archive
# (also .zip), loose files of the mod with their path above all its archives; Data\INI\INIZH.big deleted
fall zh_hd_mod "art/textures/gzhtest_h.dds${T}Texturstufen\\\\Paket\\\\gzh_a.big\nart/textures/gzhtest_t.dds${T}M:\\\\mod\\\\Texturstufen\\\\Paket\\\\mt.big\ngzhtest/a.txt${T}INIZH.big\ngzhtest/b.txt${T}M:\\\\mod\\\\m.big\ngzhtest/g.txt${T}ZH_Generals\\\\INI.big\ngzhtest/l.txt${T}M:\\\\mod\\\\GzhTest\\\\l.txt\ngzhtest/n1.txt${T}A1.big\ngzhtest/n2.txt${T}a\\\\b.big\ngzhtest/nur.txt${T}M:\\\\mod\\\\GzhTest\\\\nur.txt\ngzhtest/z.txt${T}M:\\\\mod\\\\z.zip\ntexturpaket.txt${T}M:\\\\mod\\\\Texturstufen\\\\Paket\\\\mt.big\n" \
	--zh --tier hd --mod "$WORK/mod=M:\\mod"
# Zero Hour, SD, mod as a single ZIP: above the base archives
fall zh_sd_zip "gzhtest/a.txt${T}INIZH.big\ngzhtest/b.txt${T}M:\\\\single.zip\ngzhtest/e.txt${T}M:\\\\single.zip\ngzhtest/g.txt${T}ZH_Generals\\\\INI.big\ngzhtest/n1.txt${T}A1.big\ngzhtest/n2.txt${T}a\\\\b.big\n" \
	--zh --tier sd --mod "$WORK/single.zip=M:\\single.zip"
# Generals, UHD, without a mod: in the package the later archive on top, Data\INI\INIZH.big before INIZH.big
fall gen_uhd "art/textures/gzhtest_h.dds${T}Texturstufen\\\\Paket\\\\gzh_a.big\nart/textures/gzhtest_t.dds${T}Texturstufen\\\\Paket\\\\gzh_b.big\ngzhtest/a.txt${T}Data\\\\INI\\\\INIZH.big\ngzhtest/b.txt${T}INIZH.big\ngzhtest/g.txt${T}ZH_Generals\\\\INI.big\ngzhtest/n1.txt${T}A1.big\ngzhtest/n2.txt${T}a\\\\b.big\ntexturpaket.txt${T}Texturstufen\\\\Paket\\\\gzh_b.big\n" \
	--tier uhd
# SD: no package
fall sd "gzhtest/a.txt${T}Data\\\\INI\\\\INIZH.big\ngzhtest/b.txt${T}INIZH.big\ngzhtest/g.txt${T}ZH_Generals\\\\INI.big\ngzhtest/n1.txt${T}A1.big\ngzhtest/n2.txt${T}a\\\\b.big\n" \
	--tier sd

# HD without a package of the game: SD only, the mod's package stays closed too
mv "$WORK/spiel/Texturstufen/Paket" "$WORK/Paket.weg"
fall zh_hd_ohne_paket "art/textures/gzhtest_t.dds${T}M:\\\\mod\\\\m.big\ngzhtest/a.txt${T}INIZH.big\ngzhtest/b.txt${T}M:\\\\mod\\\\m.big\ngzhtest/g.txt${T}ZH_Generals\\\\INI.big\ngzhtest/l.txt${T}M:\\\\mod\\\\GzhTest\\\\l.txt\ngzhtest/n1.txt${T}A1.big\ngzhtest/n2.txt${T}a\\\\b.big\ngzhtest/nur.txt${T}M:\\\\mod\\\\GzhTest\\\\nur.txt\ngzhtest/z.txt${T}M:\\\\mod\\\\z.zip\n" \
	--zh --tier hd --mod "$WORK/mod=M:\\mod"
mv "$WORK/Paket.weg" "$WORK/spiel/Texturstufen/Paket"

grep -q "bad.big rejected" "$WORK/gen_uhd.err" || { echo "rejected package archive not reported"; fehler=1; }
grep -q "nomanifest.big left out (no manifest)" "$WORK/gen_uhd.err" || { echo "package archive without manifest not reported"; fehler=1; }
grep -q "no texture package: tier SD" "$WORK/zh_hd_ohne_paket.err" || { echo "missing package not reported"; fehler=1; }
grep -q "Broken.big not used" "$WORK/sd.err" || { echo "damaged archive not reported"; fehler=1; }
grep -q "Broken.zip not used" "$WORK/zh_hd_mod.err" || { echo "damaged ZIP not reported"; fehler=1; }
[ $fehler = 0 ] && echo "5 cases like the precedence rule, the mod ranks and the texture package"
exit $fehler
