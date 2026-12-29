#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Night run of all fuzzers on Linux: each target a fixed time (default one hour), several at once.
#
#   tools/fuzz/nachtlauf.sh [seconds per target, default 3600] [at once, default cores/2]
#   NACHTLAUF_DIR=<folder>   work folder (default /tmp/cnc-nachtlauf); corpus and findings stay there
#   NACHTLAUF_SAAT=<n>       seed of the engine fuzzers (default: date, different sequences every night)
#   NACHTLAUF_TEIL=libfuzzer|engine   only one of the two parts
#
# Part 1: the libFuzzer targets (tools/fuzz/linux/run.sh, clang with ASan and UBSan).
# Part 2: the fuzzers with loaded game logic (tools/fuzz/engine/run.sh, MinGW under Wine), first built once per
# kind, then with a time limit (HARNESS_SECONDS) in separate work folders in parallel.
# At the end the list of findings is in <work dir>/ergebnis.txt; exit code = number of targets with a finding.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
SEK="${1:-3600}"
KERNE="$(nproc)"
PAR="${2:-$(( KERNE > 1 ? KERNE / 2 : 1 ))}"
WORK="${NACHTLAUF_DIR:-${TMPDIR:-/tmp}/cnc-nachtlauf}"
SAAT="${NACHTLAUF_SAAT:-$(date +%Y%m%d)}"
TEIL="${NACHTLAUF_TEIL:-all}"
ENGINE_ARTEN="ini map replay save lan net w3d"
mkdir -p "$WORK"
ERG="$WORK/ergebnis.txt"
: > "$ERG"
fehler=0
echo "Night run $(date '+%Y-%m-%d %H:%M'), $SEK s per target, $PAR at once, seed $SAAT" | tee -a "$ERG"

if [ "$TEIL" = all ] || [ "$TEIL" = libfuzzer ]; then
	echo "== libFuzzer targets" | tee -a "$ERG"
	FUZZ_DIR="$WORK/libfuzzer" FUZZ_PARALLEL="$PAR" "$HERE/linux/run.sh" "$SEK" > "$WORK/libfuzzer.txt" 2>&1
	n=$?
	grep -E '^   (OK|ERROR)|runtime error|SUMMARY|does not build' "$WORK/libfuzzer.txt" | tee -a "$ERG"
	fehler=$((fehler + n))
fi

if [ "$TEIL" = all ] || [ "$TEIL" = engine ]; then
	echo "== Engine-Fuzzer (Wine)" | tee -a "$ERG"
	export ENGINEFUZZ_DIR="$WORK/engine"
	# build (the first call builds the engine, the others only link their harness); 0 inputs
	for art in $ENGINE_ARTEN; do
		if ! "$HERE/engine/run.sh" "$art" 0 1 > "$WORK/bau_$art.txt" 2>&1; then
			echo "   ERROR $art: build or start -- $WORK/bau_$art.txt" | tee -a "$ERG"
			tail -5 "$WORK/bau_$art.txt" | tee -a "$ERG"
			fehler=$((fehler + 1))
		fi
	done
	engine_lauf() {
		local art=$1
		local lauf="$WORK/engine/lauf_$art"
		# own Wine prefix per kind: MapFuzz puts its map in the user folder, the map list of the
		# other fuzzers (LAN, for example) would otherwise read it too
		if WINEPREFIX="$WORK/engine/prefix_$art" ENGINEFUZZ_NOBUILD=1 ENGINEFUZZ_RUN="$lauf" HARNESS_SECONDS="$SEK" \
				"$HERE/engine/run.sh" "$art" 1000000000000 "$SAAT" > "$WORK/engine_$art.txt" 2>&1; then
			echo "   OK   $art: $(grep -m1 -E '^[0-9]+ inputs' "$WORK/engine_$art.txt")" > "$WORK/engine_$art.ergebnis"
		else
			{ echo "   ERROR $art: finding or abort -- $WORK/engine_$art.txt, inputs under $lauf (crash-*, hang-*)"
			  grep -v '^$' "$WORK/engine_$art.txt" | tail -12; } > "$WORK/engine_$art.ergebnis"
		fi
	}
	for art in $ENGINE_ARTEN; do
		exe="${art^}Fuzz"
		[ "$art" = w3d ] && exe=W3DFuzz
		[ -f "$WORK/engine/$exe.exe" ] || continue
		engine_lauf "$art" &
		while [ "$(jobs -rp | wc -l)" -ge "$PAR" ]; do
			wait -n
		done
	done
	wait
	for art in $ENGINE_ARTEN; do
		[ -f "$WORK/engine_$art.ergebnis" ] || continue
		cat "$WORK/engine_$art.ergebnis" | tee -a "$ERG"
		grep -q '^   OK' "$WORK/engine_$art.ergebnis" || fehler=$((fehler + 1))
		rm -f "$WORK/engine_$art.ergebnis"
	done
fi

echo "End $(date '+%Y-%m-%d %H:%M'): $fehler targets with a finding or error" | tee -a "$ERG"
exit $fehler
