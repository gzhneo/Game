#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Running acceptance per slice, 64 bit only (x86 removed 2026-09-26).
# Usage: verify_x64.sh [--release] [--lecks]   references: render-out/x64ref-*  (created by make_x64_refs.sh)
# --lecks (2026-09-24, selection since 2026-09-25): additionally the acceptance selection of the leak search (tools/lecksuche)
cd "$(dirname "$0")/../.." || exit 1
# Windows path (pwd -W): Python gets the path in the -c text, where Git Bash converts no /d/...
A="$(pwd -W)/tools/abnahme"
# Waits until no other game runs; before every start, because parallel agents share the machine.
frei1() { python -c "import sys; sys.path.insert(0, r'$A'); from slot import wait_free; wait_free()"; }
# Aborts on a build error: otherwise the old programs would be tested, or become the reference.
abort_on() { [ "$1" = 0 ] || { echo "ABORT: build error, no tests with old programs"; echo VERIFY_X64_DONE; exit 1; }; }
REL=""; LECKS=""
for a in "$@"; do [ "$a" == "--release" ] && REL=1; [ "$a" == "--lecks" ] && LECKS=1; done
C="/c/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
rm -rf render-out/v64-*

echo "##### build-x64 Debug #####"
"$C" --build build-x64 --config Debug 2>&1 | grep -E " error |error LNK" | head -20; rc=${PIPESTATUS[0]}; echo "BUILD_EXIT=$rc"; abort_on $rc
if [ -n "$REL" ]; then
  echo "##### build-x64 Release #####"
  "$C" --build build-x64 --config Release 2>&1 | grep -E " error |error LNK" | head -20; rc=${PIPESTATUS[0]}; echo "RELEASE_EXIT=$rc"; abort_on $rc
fi
echo "##### ctest build-x64 #####"; (cd build-x64 && "$CT" -C Debug -LE assets 2>&1 | tail -2)

G=build-x64/Generals/Code/Main/Debug/GZHNeo.exe; Z=build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe
RR="python tools/render/run_render_test.py"
cmp_out() { grep -E "^OK|^DIFFERS|^ERROR|Exit-Code" | sed 's/, max.*//'; }
# Only Direct3D 11 (D3D9 and --mit-d3d9 are gone); the folders keep the suffix -d3d11.
for b in d3d11; do
  echo "##### Image Generals shell map $b #####"
  frei1; $RR run --exe $G --scene shellmap --frames 300,900 --out render-out/v64-g-shell-$b --reference render-out/x64ref-g-shell-$b --extra -ignoreAsserts -$b 2>&1 | cmp_out
  echo "##### Image Generals Tournament Lake $b #####"
  frei1; $RR run --exe $G --scene skirmish --map "Tournament Lake" --ai 2 --seed 1 --frames 300,900 --out render-out/v64-g-water-$b --reference render-out/x64ref-g-water-$b --extra -ignoreAsserts -$b 2>&1 | cmp_out
  echo "##### Image ZH shell map $b #####"
  frei1; $RR run --exe $Z --scene shellmap --frames 300,900 --out render-out/v64-zh-shell-$b --reference render-out/x64ref-zh-shell-$b --extra -ignoreAsserts -$b 2>&1 | cmp_out
done
# Cutscene ZH USA 1 -- deep, almost horizontal script camera, formerly without terrain (frames 100 to 450)
echo "##### Image ZH cutscene USA 1 d3d11 #####"
frei1; $RR run --exe $Z --scene mission --map 'Maps\md_usa01.map' --frames 100,300,450,600 --out render-out/v64-zh-usa01-d3d11 --reference render-out/x64ref-zh-usa01-d3d11 --extra -ignoreAsserts -d3d11 2>&1 | cmp_out

R="python tools/determinism/runner.py check"
# Debug and release: all x64 reference replays of both games (three per game). Release runs all of them.
echo "##### Replays Generals (all) #####"; frei1; $R --exe $G --all tests/replays/x64 --extra -ignoreAsserts; echo "exit=$?"
echo "##### Replays ZH (all) #####"; frei1; $R --exe $Z --all tests/replays/zh/x64 --extra -ignoreAsserts; echo "exit=$?"
if [ -n "$REL" ]; then
  echo "##### Replays RELEASE Generals (all) #####"; frei1; $R --exe build-x64/Generals/Code/Main/Release/GZHNeo.exe --all tests/replays/x64 --extra -ignoreAsserts; echo "exit=$?"
  echo "##### Replays RELEASE ZH (all) #####"; frei1; $R --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe --all tests/replays/zh/x64 --extra -ignoreAsserts; echo "exit=$?"
fi

for e in $G $Z; do
  n=$(basename $e)
  frei1; (cd $(dirname $e) && ./$n -win -xres 800 -yres 600 -nologo -noaudio -fixedTimeStep -quitAfter 60 -ignoreAsserts; echo "START $e EXIT=$? Leaks=$(grep -c '^Leaked' DebugLogFileD.txt)")
done

f() { n=$1; e=$2; r=$3; p=$4
  echo "##### Path $n #####"
  frei1; $RR run --exe $e --scene replay --replay $r --path tests/render/paths/$p.txt --out render-out/v64-$n --reference render-out/x64ref-$n --extra -ignoreAsserts 2>&1 | grep -E "^DIFFERS|^ERROR" | sed 's/, max.*//'
  echo "Path $n: $(ls render-out/v64-$n/shot_*.bmp 2>/dev/null | wc -l) images, $(grep -c '"pixels_over_threshold": 0' render-out/v64-$n/compare.json 2>/dev/null) pixel-identical"
  python tools/render/inspect_shots.py --quiet render-out/v64-$n | tail -1; }
RA=tests/replays/x64/e0-alpine-assault-2ai-seed1.rep; RZ=tests/replays/zh/x64/e0zh-green-pastures-2ai-seed1.rep
f quer $G $RA quer
f rundum $G $RA rundum
f zoom $G $RA zoom
f rand $G $RA rand
f zh-rundum $Z $RZ rundum
if [ -n "$LECKS" ]; then
  # Acceptance selection of the leak search in the call-stack build
  # build-leak -- only there the tool separates growth into cache and rest. Both games, runner runs
  # four in parallel, the window scene alongside; under 10 minutes.
  echo "##### build-leak (Aufrufketten) #####"
  [ -f build-leak/CMakeCache.txt ] || "$C" --preset x64-debug -B build-leak -DENABLE_MEMORYPOOL_STACKTRACE=ON -DBUILD_ZERO_HOUR=ON > /dev/null
  "$C" --build build-leak --config Debug --target GZHNeo GZHNeoZH 2>&1 | grep -E " error |error LNK" | head -20; rc=${PIPESTATUS[0]}; echo "LECKBUILD_EXIT=$rc"; abort_on $rc
  echo "##### Leak search (acceptance selection, both games) #####"
  frei1; python tools/lecksuche/lecksuche.py --build build-leak --auswahl abnahme --parallel 4 --out render-out/v64-lecksuche 2>&1 | grep -E "^[a-z]+-[a-z_]+ +Leaks" ; echo "LECKSUCHE_EXIT=${PIPESTATUS[0]}"
fi
echo VERIFY_X64_DONE
