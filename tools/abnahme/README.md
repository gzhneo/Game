# Acceptance runs under Windows (64 bit)

Only 64 bit is built and checked (x86 was removed; the last
x86 state is in the tag `x86_Letzter_Stand`).

| Script | Purpose |
|---|---|
| `verify_x64.sh [--release]` | acceptance of one slice: build `build-x64` (with `--release` also release), `ctest`, 10 image comparisons against `render-out/x64ref-*`, all x64 reference replays of both games in debug (with `--release` also in release -- release and debug must compute the same), two starts with leak check, five camera paths with image check (`tools/render/inspect_shots.py`). End: line `VERIFY_X64_DONE`. |
| `verify_x64.sh --lecks` | additionally the acceptance selection of the leak search (`tools/lecksuche`) in the call-stack build `build-leak` (built incrementally): start, menus with growth, skirmish with growth per game, the same campaign mission three times, LAN game, quitting in a game and on the loading screen, save/load, window scene; both games, runner runs four in parallel. End `LECKSUCHE_EXIT` (0 = no leaks, no residual growth, no live D3D11 objects). Under 10 minutes extra (plus the build). |
| `make_x64_refs.sh` | creates the references `render-out/x64ref-*` from the current state. Call only deliberately: after an intended image change, and having looked at the deviation beforehand. |
| `abnahme_parallel.sh <prefix>` | **the usual acceptance**: builds `build-x64` (debug and release), `build-x64-tools` and aborts on build errors; `ctest`; six replay sets in parallel in the runner (classic and new AI, both games, debug and release); image comparisons and five camera paths against `render-out/<prefix>-*`, up to three games at once (`--multiInstance`); start tests of both games with leak counting. Intermediate results in `render-out/abnahme/`, end `ABNAHME_DONE`. About 40 minutes. |
| `check_windows.ps1` | **check report to pass on** (PowerShell, without Git Bash): build `build-x64` and `build-x64-tools` (debug and release), `ctest` without and with assets, all reference replay sets (classic and new AI, test aids; every replay on its own, seven at once, the longest first, in the background in parallel with start and WorldBuilder tests; the long 7-AI replays only in release, with `-Voll` also in debug; `-ReplayParallel 1` for timing measurements), start tests of both games with evaluation of their own `m<PID>_DebugLogFileD.txt` (`-multiInstance`) (assertions, leaks, live D3D11 objects, messages of the validation layer, DDS not loaded, crash reports, watchdog), WorldBuilder of both games. Optional `-Bildvergleich <prefix>`, `-Lecksuche`, `-Tastatur`, `-Editor` (map editor with Qt 6: build preset `x64-editor` and self-test through `tools/mapeditor/bauen_windows.ps1`, build folder `build-x64-editor`; runs next to the replays; the first run builds Qt, afterwards it comes from the vcpkg cache, about 9 minutes); `-Schnell` only build and `ctest`, `-OhneBau` with existing exes. Result in a file `render-out\pruefung\pruefbericht_<time>.md` (overview table, time per section including waiting for the queue, excerpts per error), individual logs next to it. **Fast flow (about 5 minutes instead of 46):** the build of `build-x64` and `build-x64-tools` runs concurrently per configuration, map limits and archive check run as background processes from the start of the script, both start tests run together (`slot.py` with `parallel=2`), and the four replay tests of `ctest -L assets` (replays one by one, 37 minutes sequentially) are omitted in the standard run because the script's replay pool checks the same references in parallel. What is missing as a result: the long debug replays (7 AI), they run with `-Voll` in the pool; `-CtestAssets` additionally runs `ctest -L assets -j 4`. The WorldBuilder test only runs with `-WorldBuilder` (deprecated, put on hold). Call: `powershell -ExecutionPolicy Bypass -File tools\abnahme\check_windows.ps1`. |
| `map_limits.py` | all EA maps (`maps.big`, `MapsZH.big`) against the limits of the map readers, without starting the game: reports maps that the reader would reject, truncate, discard or patch. Expected: none. Part of `check_windows.ps1`. |
| `big_check.py` | all `.big` archives of the asset folders (or the ones passed) by the rules of the archive reader; a rejected archive would not be loaded by the game; plus every `.tga` in them against the header check of the TGA reader. Expected: nothing rejected. Part of `check_windows.ps1`. |
| `wnd_check.py` | all window layouts (`.wnd`) of the `.big` archives read like the layout reader (`GameWindowManagerScript.cpp`): reports files that break off before their end (the reader used to hang on them), data fields that do not fit the window type (`LISTBOXDATA` in a `STATICTEXT`), values outside the limits the reader clamps them to (list length, columns, text length, tabs, sliders, rectangles), and the deepest nesting of child windows (limit 9). Expected: nothing (80 layouts, 1,594 windows, nesting 6). Part of `check_windows.ps1`. |
| `slot.py` | queue for game starts when several agents and the user work in parallel: `wait_free()` or `wait_free(parallel=3)` right before the start. One folder for the whole machine (`%LOCALAPPDATA%\CnC_Modernisierung\spiel_warteschlange`, changeable through `CNC_WARTESCHLANGE`); fair order, start lock, orphaned marks skipped after an hour. Runner runs (`-runner`) do not count. |

**Backend:** image comparisons and camera paths run under Direct3D 11, plus
the shell map of Zero Hour (`x64ref-zh-shell-d3d11`). Only Direct3D 11 exists:
`--mit-d3d9`, the references `x64ref-*-d3d9` and `run_render_test.py --backend` are gone
(`run_render_test.py` sets `-d3d11` itself so that an old Options.ini entry
`RenderBackend = D3D9` does not trigger a message). The reference folders keep the suffix `-d3d11`.

Call from Git Bash in the repository root, e.g.
`bash tools/abnahme/verify_x64.sh --release > abnahme.log 2>&1`. The scripts start the game
in a window; do not move the mouse over the game window meanwhile. A run takes about
15 minutes (a bit longer with release). Known flaky spot: hover pop-ups in the
camera paths. The former occasional hang after loading was
a minimized window and is fixed.

The tools (x64) are built by the preset `x64-tools` (`BUILD.md`, "Tools"); they are not part
of the standard run but are built along when tools or shared headers change.
