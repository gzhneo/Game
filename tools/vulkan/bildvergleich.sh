#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Pixel-identical proof under Wine: compare several image series (tools/vulkan/bildserie_wine.sh) with
# profiles that together touch every render path of the backend against a reference.
#
# Usage:  tools/vulkan/bildvergleich.sh referenz <data folder> <work dir>     create reference images (state before)
#          tools/vulkan/bildvergleich.sh pruefen  <data folder> <work dir>     new series, comparison with tolerance 0
#          tools/vulkan/bildvergleich.sh vulkan   <data folder> <work dir>     series with -vulkan against the (D3D11) reference,
#                                                                           default tolerance of compare_shots.py
#          further switches after the work dir apply to all profiles
#          vulkan also runs the profile rt (profile all with ray traced shadows) and compares it with the profile all of the
#          same run: only the shadows may differ, and only at their edges; the profile rtcpu does the same with the CPU paths;
#          the profile rtsoft (rays into the cone of the sun, RT_RAYS, default 4) is made twice (must be pixel-identical) and
#          compared with the soft shadow map of the same run; the profiles rtwater and rttrees (ray traced reflections on
#          the water, with trees and fences) are made twice (must be pixel-identical) and must differ from water and watertrees
# With GZH_NATIVE=<CMake build folder> the series come from the native build, which only has Vulkan: referenz and
# pruefen compare native before/after, vulkan compares against whatever reference lies in the work dir (for example
# one made under Wine).
# Work dir: <work dir>/referenz/<profile>, <work dir>/neu/<profile>, <work dir>/vulkan/<profile>. CNC_WINE_DIR as with
# tools/wine/run_game.sh.
# Exit code 0: all images of all profiles pixel-identical or within the tolerance (or reference completely created).
# Two renderers do not rasterise edges bit-identically; the Vulkan tolerance (PSNR >= 40 dB, at most 0.1 % pixels with a
# channel deviation above 8) catches single pixels, not missing or wrongly coloured areas.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
. "$ROOT/tools/wine/game_env.sh"
ART="${1:?Usage: bildvergleich.sh referenz|pruefen <data folder> <work dir> [switches ...]}"
DATEN="${2:?data folder missing}"
ABLAGE="${3:?work dir missing}"
shift 3
TOLERANZ=(--threshold 0 --max-diff-ratio 0 --min-psnr 0)
case "$ART" in
	referenz) ZIEL="$ABLAGE/referenz" ;;
	pruefen) ZIEL="$ABLAGE/neu" ;;
	vulkan) ZIEL="$ABLAGE/vulkan"; TOLERANZ=(); set -- -vulkan "$@" ;;
	*) echo "referenz, pruefen or vulkan"; exit 2 ;;
esac
mkdir -p "$ZIEL" || exit 2

# Profile: name and switches. Together: without effects; all effects with shadow map, bloom, heat, haze, lights and the
# terrain layers with tessellation; multisampling; internal resolution with upscaling; the CPU paths for skinning,
# particles and meshes without instancing; the rock mantle on the test map with mountains;
# the water of the map TestWasser (surf, shadows, rivers, lake) in the poses
# of tests/render/paths/testwasser.txt; its night map TestWasserNacht (glint of fires) in those of testwassernacht.txt;
# wakes and rings with the scene tools/wine/szenen/testwasser_boats.txt; watertrees: trees and fences at the water,
# with the scene tools/wine/szenen/testwasser_trees.txt.
ALL_EFFECTS="all,shadowmap,shadowterrain,bloom,heat,haze,lights,particlelight,particleground,terraindetail,terrainrock,terrainnormal,terraintess,rocktess"
WATER_PATH="-cameraPath $(gzh_game_path "$ROOT/tests/render/paths/testwasser.txt")"
NIGHT_PATH="-cameraPath $(gzh_game_path "$ROOT/tests/render/paths/testwassernacht.txt")"
BOATS_PATH="-cameraPath $(gzh_game_path "$ROOT/tests/render/paths/testwasser_boats.txt") -sceneFile $(gzh_game_path "$ROOT/tools/wine/szenen/testwasser_boats.txt")"
TREES_PATH="-cameraPath $(gzh_game_path "$ROOT/tests/render/paths/testwasser_trees.txt") -sceneFile $(gzh_game_path "$ROOT/tools/wine/szenen/testwasser_trees.txt")"
PROFILE=(
	"none|-effects none"
	"all|-effects $ALL_EFFECTS"
	"msaa|-effects fxaa,sharpen,softparticles,ssao,colorgrade,shadowmap,bloom,msaa=4"
	"scaled|-effects all,shadowmap -renderScale 0.75 -renderScaleFilter bicubic"
	"mantle|-skirmish TestBerge -effects terraindetail,terrainrock,terrainlight,shadowmap,ssao,rockmantle"
	"cpu|-effects all -cpuSkinning -cpuParticles -noMeshInstancing"
	"water|-effects $ALL_EFFECTS -waterQuality 2 $WATER_PATH"
	"nightwater|-effects $ALL_EFFECTS -waterQuality 2 $NIGHT_PATH"
	"waterboats|-effects $ALL_EFFECTS -waterQuality 2 $BOATS_PATH"
	"watertrees|-effects $ALL_EFFECTS -waterQuality 2 $TREES_PATH"
)
# Map of a profile: water has its own, and an image in every pose.
series() { # <profile> <image folder> <switches ...>
	local name="$1"; shift
	case "$name" in
		water*) BILD_KARTE=TestWasser BILD_FRAMES=270 BILD_ABSTAND=30 "$HERE/bildserie_wine.sh" "$DATEN" "$@" ;;
		nightwater) BILD_KARTE=TestWasserNacht BILD_FRAMES=150 BILD_ABSTAND=30 "$HERE/bildserie_wine.sh" "$DATEN" "$@" ;;
		*) "$HERE/bildserie_wine.sh" "$DATEN" "$@" ;;
	esac
}
fails=0
for p in "${PROFILE[@]}"; do
	name="${p%%|*}"
	# shellcheck disable=SC2206
	switches=(${p#*|})
	if ! series "$name" "$ZIEL/$name" "${switches[@]}" "$@" > "$ZIEL.$name.log" 2>&1; then
		echo "ERROR $name: run failed ($ZIEL.$name.log)"; fails=$((fails + 1)); continue
	fi
	if [ "$ART" != referenz ]; then
		if python3 "$ROOT/tools/render/compare_shots.py" "$ABLAGE/referenz/$name" "$ZIEL/$name" "${TOLERANZ[@]}" \
			> "$ZIEL.$name.vergleich" 2>&1; then
			if [ "$ART" = pruefen ]; then echo "OK     $name: $(ls "$ZIEL/$name"/*.bmp | wc -l) images pixel-identical"
			else echo "OK     $name: $(ls "$ZIEL/$name"/*.bmp | wc -l) images within tolerance"; grep "PSNR" "$ZIEL.$name.vergleich" | head -4; fi
		else
			echo "ERROR $name: images differ ($ZIEL.$name.vergleich)"; grep -v "^OK" "$ZIEL.$name.vergleich" | head -4
			fails=$((fails + 1))
		fi
	else
		echo "OK     $name: $(ls "$ZIEL/$name"/*.bmp | wc -l) Referenzbilder"
	fi
done
# Profile rt (only with -vulkan): the profile all plus ray traced shadows, against the profile all of this run. The rigid
# casters leave the shadow map and are traced; both give the same shadow up to its edge (map filtering against a hard
# ray) and the offset of the ray origin. A missing or doubled shadow is an area, which the tolerance does not allow.
RT_TOLERANZ=(--max-diff-ratio "${RT_MAX_DIFF_RATIO:-0.01}" --min-psnr "${RT_MIN_PSNR:-40}")
TOLERANZ_NULL=(--threshold 0 --max-diff-ratio 0 --min-psnr 0)
if [ "$ART" = vulkan ]; then
	if ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/rt" -effects "$ALL_EFFECTS,rtshadows" "$@" > "$ZIEL.rt.log" 2>&1; then
		echo "ERROR rt: run failed ($ZIEL.rt.log)"; fails=$((fails + 1))
	elif python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/all" "$ZIEL/rt" "${RT_TOLERANZ[@]}" > "$ZIEL.rt.vergleich" 2>&1; then
		echo "OK     rt: $(ls "$ZIEL/rt"/*.bmp | wc -l) images against the profile all within the tolerance"; grep "PSNR" "$ZIEL.rt.vergleich" | head -4
	else
		echo "ERROR rt: images differ from the profile all ($ZIEL.rt.vergleich)"; grep -v "^OK" "$ZIEL.rt.vergleich" | head -4
		fails=$((fails + 1))
	fi
	# Profile rtcpu: the same with the CPU paths (skins, particles, meshes without instancing), whose geometry sits in
	# dynamic buffers and is traced per frame; compared with the profile all of this run with the same switches.
	CPU_PFADE=(-cpuSkinning -cpuParticles -noMeshInstancing)
	if ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/allcpu" -effects "$ALL_EFFECTS" "${CPU_PFADE[@]}" "$@" > "$ZIEL.allcpu.log" 2>&1 ||
	   ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/rtcpu" -effects "$ALL_EFFECTS,rtshadows" "${CPU_PFADE[@]}" "$@" > "$ZIEL.rtcpu.log" 2>&1; then
		echo "ERROR rtcpu: run failed ($ZIEL.allcpu.log, $ZIEL.rtcpu.log)"; fails=$((fails + 1))
	elif python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/allcpu" "$ZIEL/rtcpu" "${RT_TOLERANZ[@]}" > "$ZIEL.rtcpu.vergleich" 2>&1; then
		echo "OK     rtcpu: $(ls "$ZIEL/rtcpu"/*.bmp | wc -l) images against the profile all with the CPU paths within the tolerance"; grep "PSNR" "$ZIEL.rtcpu.vergleich" | head -4
	else
		echo "ERROR rtcpu: images differ from the profile all with the CPU paths ($ZIEL.rtcpu.vergleich)"; grep -v "^OK" "$ZIEL.rtcpu.vergleich" | head -4
		fails=$((fails + 1))
	fi
	# Profiles rtwater and rttrees: the water with ray traced reflections, the latter with trees and fences. The images
	# have nothing to be compared with but a second series, which must be the same; and they must differ from the
	# profile without rays, else no ray hit anything.
	for spec in "rtwater|water|$WATER_PATH" "rttrees|watertrees|$TREES_PATH"; do
		IFS='|' read -r rt plain path <<< "$spec"
		# shellcheck disable=SC2086
		if ! series water "$ZIEL/$rt" -effects "$ALL_EFFECTS,rtreflections" -waterQuality 2 $path "$@" > "$ZIEL.$rt.log" 2>&1 ||
		   ! series water "$ZIEL/${rt}2" -effects "$ALL_EFFECTS,rtreflections" -waterQuality 2 $path "$@" > "$ZIEL.${rt}2.log" 2>&1; then
			echo "ERROR $rt: run failed ($ZIEL.$rt.log, $ZIEL.${rt}2.log)"; fails=$((fails + 1))
		elif ! python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/$rt" "$ZIEL/${rt}2" "${TOLERANZ_NULL[@]}" > "$ZIEL.$rt.vergleich" 2>&1; then
			echo "ERROR $rt: two runs differ ($ZIEL.$rt.vergleich)"; grep -v "^OK" "$ZIEL.$rt.vergleich" | head -4
			fails=$((fails + 1))
		elif python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/$plain" "$ZIEL/$rt" > "$ZIEL.$rt.vergleich" 2>&1; then
			echo "ERROR $rt: no reflection in any image ($ZIEL.$rt.vergleich)"; fails=$((fails + 1))
		else
			echo "OK     $rt: two runs of $(ls "$ZIEL/$rt"/*.bmp | wc -l) images pixel-identical, with reflections"
		fi
	done
	# Profile rtsoft: several rays per pixel into the cone of the sun and the blur, against the profile allsoft (the soft
	# shadow map) of this run. Both have soft edges of the same width; what differs is their shape and the noise the rays
	# leave. The series is made twice: the same input must give the same images (the turn of the rays comes from the pixel
	# position, not from a counter). On the bright ground of the test maps that noise crosses the threshold in more
	# pixels than the hard edge does, hence the wider limit; a missing shadow would still be several times that area.
	RT_RAYS="${RT_RAYS:-4}"
	RT_SOFT_TOLERANZ=(--max-diff-ratio "${RT_SOFT_MAX_DIFF_RATIO:-0.02}" --min-psnr "${RT_MIN_PSNR:-40}")
	if ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/allsoft" -effects "$ALL_EFFECTS,softshadows" "$@" > "$ZIEL.allsoft.log" 2>&1 ||
	   ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/rtsoft" -effects "$ALL_EFFECTS,softshadows,rtshadows=$RT_RAYS" "$@" > "$ZIEL.rtsoft.log" 2>&1 ||
	   ! "$HERE/bildserie_wine.sh" "$DATEN" "$ZIEL/rtsoft2" -effects "$ALL_EFFECTS,softshadows,rtshadows=$RT_RAYS" "$@" > "$ZIEL.rtsoft2.log" 2>&1; then
		echo "ERROR rtsoft: run failed ($ZIEL.allsoft.log, $ZIEL.rtsoft.log, $ZIEL.rtsoft2.log)"; fails=$((fails + 1))
	else
		if python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/rtsoft" "$ZIEL/rtsoft2" "${TOLERANZ_NULL[@]}" > "$ZIEL.rtsoft2.vergleich" 2>&1; then
			echo "OK     rtsoft: two runs of $(ls "$ZIEL/rtsoft"/*.bmp | wc -l) images pixel-identical"
		else
			echo "ERROR rtsoft: two runs differ ($ZIEL.rtsoft2.vergleich)"; grep -v "^OK" "$ZIEL.rtsoft2.vergleich" | head -4
			fails=$((fails + 1))
		fi
		if python3 "$ROOT/tools/render/compare_shots.py" "$ZIEL/allsoft" "$ZIEL/rtsoft" "${RT_SOFT_TOLERANZ[@]}" > "$ZIEL.rtsoft.vergleich" 2>&1; then
			echo "OK     rtsoft: images against the profile allsoft within the tolerance"; grep "PSNR" "$ZIEL.rtsoft.vergleich" | head -4
		else
			echo "ERROR rtsoft: images differ from the profile allsoft ($ZIEL.rtsoft.vergleich)"; grep -v "^OK" "$ZIEL.rtsoft.vergleich" | head -4
			fails=$((fails + 1))
		fi
	fi
fi
[ "$fails" = 0 ]
