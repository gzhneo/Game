# Building the game on Linux and running it under Wine

EA released no game content, only the source code. This directory builds the game without Windows
(MinGW cross compiler) and runs it under Wine with Direct3D 11 through Mesa software rendering (llvmpipe) on
Xvfb. Game data (`Data\INI`, `.big` archives, ...) is not included; it lives in a data folder that
`run_game.sh` uses as its working directory (synthetic test data: `tools/wine/testdaten/`).

## Building

    tools/wine/build_game.sh [--debug] [--generals] [--nur-deps] [--nur-vulkan|--nur-d3d11] [output folder]

The default output folder is `${TMPDIR:-/tmp}/cnc-wine` (also `CNC_WINE_DIR`). Result: `<output>/game/GZHNeoZH.exe`
(Zero Hour, the master), next to it `Shaders\` (copy of `Data/Shaders`) and `ProjectData\` (copy of `Data/INI`,
`Data/Textures`), like the post-build steps in `Code/App/CMakeLists.txt`. `--generals` additionally builds
`<output>/game-generals/GZHNeo.exe`: the engine is the same for both games, only `GameEdition.cpp`, the title
in `CpuCheck.cpp` and the resources differ.

| Switch | Effect |
|---|---|
| none | `-O2 -DNDEBUG -DIG_DEBUG_STACKTRACE` (like Release) |
| `--debug` | `-O1 -D_DEBUG`: assertions, `DebugLogFile.txt`, bounds checks in the memory pool. First choice when a run aborts: the release build only reports "Uncaught Exception during initialization" |
| `--nur-deps` | only fetch and build DirectXMath, DirectX-Headers, DirectXTex |
| `--nur-vulkan`, `--nur-d3d11` | only one device layer of the renderer (like `GZH_RENDER_D3D11=OFF` and `GZH_RENDER_VULKAN=OFF`); give a separate output folder. Without D3D11 the build links without `d3d11`, `dxgi`, `d3dcompiler` |
| `JOBS=<n>` | parallel compilations (default: number of cores) |

The first build takes about 15 to 25 minutes on four cores (830 files); a second run without changes takes seconds:
the makefile uses `-MMD` dependencies, and the mirror keeps stable timestamps through `tools/fuzz/engine/syncmirror.py`.
Other switches (`--debug` <-> release) recompile everything; use separate output folders for them.

### What the build does differently from the MSVC build

- **Source list** taken from the `CMakeLists.txt` files (`quellen.py`): libraries, `GameEngine`, `GameEngineDevice`,
  `WW3D2`, `Code/App`, plus the `GameEdition.cpp` of both games. Only what is replaced by silent classes is left out:
  `FFmpegFile.cpp`, `FFmpegVideoPlayer.cpp`, `Mp3Parser.cpp`, `XAudio2AudioManager.cpp`.
- **Silent media** (`-DGZH_NULL_MEDIA`, this build only): `Code/Platform/NullMedia/`
  (`NullAudioManager.h`, `NullVideoPlayer.h`), hooked into `Win32GameEngine.h` and `W3DGameClient.h`. No
  sound, no videos; the definitions from the INI files load as usual. Nothing else needs symbols from
  `FFmpegFile`/`Mp3Parser`.
- **DirectXTex** (tag `oct2025`), DirectXMath (`apr2025`) and DirectX-Headers (`v1.619.5`) are cloned from
  github.com/microsoft and built with CMake for MinGW (`<output>/deps`); library only.
- **Switches:** `-std=c++20 -fpermissive -fms-extensions -finput-charset=cp1252 -fno-delete-null-pointer-checks
  -fno-strict-aliasing -fwrapv -ffp-contract=off`, definitions as in the root `CMakeLists.txt`. No
  `-mavx2` (`CpuCheck.cpp` aborts without AVX2 anyway and is compiled without AVX2 code).
- **Compat headers** `compat/`: `gzh_mingw_compat.h` (`SetThreadDescription`, `D3D11_RLDO_IGNORE_INTERNAL`),
  capitalization of `Windows.h` (DirectXTex); `build_game.sh` creates `wrl\client.h` in the output folder.
- **Source changes for MinGW** (behave unchanged under MSVC): `CpuTopology.cpp` reads
  `EfficiencyClass` through the byte offset (the MinGW headers do not know the name), `WinMain.cpp` renames the
  local `strtrim` to `trimToken` (it collided with `WWLib/trim.h`) and calls `_set_se_translator` only under
  MSVC.
- **Link order:** main objects, then the engine libraries as one `--start-group`, then
  `GameEdition`; static (`-static -static-libgcc -static-libstdc++`).

## The same tests against the native Linux build

    cmake --preset linux-release && cmake --build --preset linux-release
    GZH_NATIVE=<CMake build folder> tools/wine/<test>.sh ...

With `GZH_NATIVE` set, `run_game.sh` and every test below start the native game (Vulkan only, through
`tools/linuxnativ/run_game.sh`, lavapipe on Xvfb) instead of the Windows build under Wine; without it nothing changes.
This covers the menu, smoke, replay, save/load, LAN (leaving, map transfer, zoom, two instances, spectator),
selection box, texture package, file system and user map leak tests and the click test. Working folders go under
`<CMake build folder>/game-tests` where a test has no output argument, the user folder of a run is `<data folder>/user`
(no Wine prefix). The leak and map transfer tests need a Debug build (preset `linux-debug`); the replay test compares a
second, Debug build named by `GZH_NATIVE_DEBUG`. What has no native counterpart (Direct3D, the editors) exits with
status 2 and a message. `GZH_VULKAN_VALIDATION=1` enables the validation layer. The shared start logic is in
`game_env.sh`.

## Running

    tools/wine/run_game.sh [--generals] [--zeit <s>] [--auflosung WxH] [--log file] [--fotos <folder> <s>] <data folder> [game switches ...]

Creates links to the exe, `Shaders` and `ProjectData` in the data folder (existing files stay),
starts with the data folder as working directory under its own Xvfb (1280x720x24, own `WINEPREFIX`
`<output>/wineprefix`), software OpenGL (`LIBGL_ALWAYS_SOFTWARE=1`), time limit 120 s, output to
`<data folder>/wine.log`. Return value: the game's, 124 on timeout. `--fotos <folder> <s>` takes a screenshot of the Xvfb
display every `<s>` seconds (`foto_NNNN.png`), also in the menu and independent of the game's screenshot switches. On timeout a
screenshot (`wine.png`) and the window list in the log are written before exiting: otherwise an error dialog of the game waits
forever for a click. Default game switches: `-win -noaudio -novideo -nologo -noshellmap
-ignoreAsserts`.
`--menue` omits `-noshellmap` (main menu with shell map). Before each start the script sets the line `HardwareHint = no` in the
Wine prefix in `Options.ini` (folder `GZH Neo/Zero Hour`, with `--generals`
`GZH Neo/Generals`); otherwise the CPU hint dialog waits for
a click; other values and the line ending stay. `WINEPREFIX_CNC` selects its own prefix (parallel
runs of different agents: use your own prefix and your own data folder, otherwise the exe link in the data folder
points to the build that was started first). If the data folder is missing, the script exits with 2 and names the
generator.

**Generals with the Zero Hour data set:** `GZHNeo.exe` starts with the same data folder and runs a skirmish
(`-skirmish TestSkirmish -skirmishAI 2`) in the debug build up to `-maxFrames`; the only differences at startup are the
game name, the user folder (`GZH Neo/Generals`), the archive names of the
fingerprint and the omission of `Weather.ini`.


The game's crash information ends up in the Wine prefix under
`drive_c/users/<user>/Documents/GZH Neo/Zero Hour/` (`ReleaseCrashInfo.txt`,
with the `--debug` build also `DebugLogFile.txt` in the working directory).

## Texture package and model check

    tools/wine/texturpaket_test.sh [--frames N]

Builds a UHD tier from the test data (`texturpaket_stufe.py`: textures enlarged fourfold, terrain tiles with
`ZHTS4`, the water texture `testwater` as DXT1 DDS with a full mip chain), builds the package from it
(`tools/assets/build_texture_package.py`) and starts four skirmish runs with `-logTextureStats`: without a package and
with `-textureQuality sd|hd|uhd`, plus UHD with a mod (`-mod`) that replaces the water texture at original size.
Checked: line `TEXTUREPACK <tier>`, SD has as many texels as without the package, HD and UHD more, at least one DXT texture,
terrain atlas factor 1/1/2/4, with the mod `TEXTUREPACK replaced 1` and fewer texels than without the mod, every run ends with 0. Folder
`<CNC_WINE_DIR>/testdata-paket`.

`run_game.sh <data folder> -modelCheck <file>` loads every model under `Art\W3D` and every DDS under
`Art\Textures` and quits the game after startup; the `MODELCHECK` lines are written to `<file>` (test data:
330 model files including animations, 462 with `--all`, none rejected).

## File system against VfsDump

    tools/wine/dateisystem_test.sh

Compares the game's resolution (`-dumpFileIndex`) with `VfsDump`, which reproduces the old precedence rule: SD, HD with a
mod folder, `-mod <ZIP>` (each without free content); also UHD with texture package, mod and free content with targeted checks of the
ranks. Data: the test data, the archives from `tools/dateisystem/beispiel.py` and a test package under `ProjectData\Inhalt`.

## Clicking through menus

    tools/wine/klicktest.sh <data folder> <output folder> <step>...

Starts the game with the main menu (`run_game.sh --menue`), finds the Xvfb display and the game window and runs the steps:
`X,Y` clicks at that position in the 800 x 600 layout (converted to the window, button held briefly), `rX,Y` right-clicks there,
`w<s>` waits,
`s<name>` saves a screenshot `<output folder>/<name>.png`, `k<key>` presses a key (xdotool name,
such as `kEscape`). The main menu only appears after the first mouse movement, so begin with `w45 400,300 w3`. At the
end the script only terminates its own game process and reports crash reports. Needs `xdotool` (the session hook
installs it). Example, start a skirmish and open the game menu:

    tools/wine/klicktest.sh data photos w45 400,300 w3 650,290 w40 666,530 w150 kEscape w15 smenue

Software rendering is slow (release about 10, debug about 2 frames per second); choose generous waits, a
click before a menu appears goes nowhere. Several runs at the same time are possible (`run_game.sh` prints its
display); `KLICK_NETNS=<name>` starts the game in a network namespace, `WINEPREFIX_CNC` selects the prefix,
`KLICK_SCHALTER` appends game switches, `KLICK_FAKTOR` (integer) multiplies all waits (debug build: 2).

    tools/wine/lan_zwei.sh <data folder> <output folder>

LAN game of two instances (root, `iproute2`): one network namespace each (10.77.0.1/.2, veth), own prefix
(`<output>/wineprefix-lan1`, `-lan2`) and own data copy; instance 1 hosts, instance 2 joins and accepts,
instance 1 starts; in the game each player issues a build order and sends their rifleman off (host with
left click, classic controls; guest with right click, alternative mouse controls in its prefix) and has it attack its own
command center with the Ctrl key held (`d<key>` holds a key, `u<key>` releases it). At the end the script compares the replays of both
instances (same command stream, `replay1.txt`, `replay2.txt`). Screenshots under `<output folder>/host` and `/gast`,
duration about 14 minutes. `LAN_HOST_PARTIE` and `LAN_GAST_PARTIE` replace the in-game steps. `LAN_KARTE=versus`
plays a skirmish on the map `TestVersus` (bases within sight, fixed start positions): each rifleman attacks the
enemy command center. `LAN_MODUS=internet` takes the lobby in internet mode through a rendezvous server in the
host's namespace (publicly listed game); `LAN_SCHALTER` appends game switches, such as `-netRelayOnly`
for the path through the relay. `klicktest.sh`: `mX,Y` only moves the mouse (before clicking a checkbox); `KLICK_GENERALS=1` starts Generals
instead of Zero Hour.

    tools/wine/lan_zoom.sh <output folder> [entry]

The host's maximum zoom-out value (root, `iproute2`): two instances like `lan_austritt.sh`
(namespaces `gzh-zoom1`/`-zoom2`, prefixes `<output>/wineprefix-zoom1`, `-zoom2`), both with `-maxZoom 1.25`. The host selects
the entry in the lobby (0 = 100 %, 1 = 105 %, 2 = 110 % default, ...), both zoom all the way out in the game (`wheel -40`), then
the host plays back its replay with `-maxZoom 1.25`. Expected: all three heights at 1 % of 310 × value (the replay may sit over different terrain), `ZOOMLIMIT`
in all three logs (below 125 %), `ZM=<percent>;` in the replay header (none at 100 %), CRC histories equal. Result in
`<output folder>/ergebnis.txt`, exit code 0 on success. Duration about 10 minutes.

    tools/wine/lan_austritt.sh [--emulator] <output folder> [rounds]

Leaving a LAN game (root, `iproute2`): like `lan_zwei.sh` two instances in their own network namespaces
(`gzh-aus1`/`-aus2`, prefixes `<output>/wineprefix-aus1`, `-aus2`), but through test scripts (`-testScript`) instead of mouse clicks and
with a freshly generated data set. The guest leaves at logic frame 200 through the game menu, the host issues build orders in the frames around
the exit (button 1 of the command center); both write the checksum of every frame (`-crcLog`,
`-crcLogInterval 1`). Per round the script compares the common frames (`<output folder>/rundeN/ergebnis.txt`), exit code 0
without a mismatch. `--emulator` enables the game's network emulator (default `-netLatency 80 -netJitter 20
-netLoss 2`, `AUSTRITT_EMULATOR` replaces the switches); `tc netem` is not available in the cloud environment's kernel. Duration about
six minutes per round; `CNC_WINE_DIR` selects the build.

## Values of a map.ini

    tools/wine/map_ini_limits.sh

Four short skirmishes with different `map.ini` files: a map must not change `GameData` values that size buffers
allocated before the map, nor the network values. Each value the game keeps is a `MAPINI GameData ...` line in the
run's log. About half a minute; also with `GZH_NATIVE`.

## Saving and loading

    tools/wine/speichern_laden.sh [--generals] [--ki K1,K2] [--seed N] <output folder> [save frame] [frames after]

A skirmish of two computer players on `TestSkirmish` (default `K1,K2`, seed 2) runs twice: once straight through, once
saved after the save frame (default 600 logic frames, saved at frame 608) through the test script and immediately
loaded (`save`, `load`). Both write the checksum of every frame; after loading the game must compute exactly as
without saving (default 600 frames afterwards). On a mismatch the script repeats both runs with full deep dumps
of the last equal and the first differing frame (`-deepCRCFrames`, `-deepCRCFull`) and appends the output of
`tools/determinism/deepcrc_diff.py` to `<output folder>/ergebnis.txt`: differing objects and sections, among them
`MARKER:PartitionOrder` (orderings of the partition) and `MARKER:PathfindCells` (markers and zones of the pathfinding cells).
If only the save-game part differs and no objects, a state is missing entirely from the save game. Exit code 0 without a
mismatch. Duration about five minutes (without a mismatch), in the gate with `--full`.

## Spectating

    tools/wine/zuschauen.sh <output folder> [rounds] [logic frames]

Like `tools/netz/zuschauen_test.py` (variant "direct") under Windows: host and player play a LAN game over the
scenes `tools/netz/szenen/zuschauen_*.txt`, a third instance joins twice in a row as a spectator. Root and `iproute2`:
each instance runs in its own network namespace (`gzh-zu1` to `-zu3`, 10.78.0.1 to .3 on the bridge `gzh-zbr`), with its own
prefix (`<output>/wineprefix-zu1` to `-zu3`) and a freshly generated data set. Loopback instances (`-netLocal`) do not work under Wine
(Wine binds broadcast sockets to all addresses, the second instance does not get the lobby port). Result per round in
`<output folder>/rundeN/ergebnis.txt` (players equal, each spectator became a spectator and has the host's CRCs);
`ZUSCHAUEN_SCHALTER` appends game switches, `ZUSCHAUEN_VORLAUF` sets the seconds until the first spectator (default 20),
`ZUSCHAUEN_FRAMES` the logic frames per spectator (default a quarter of the game), `ZUSCHAUEN_KI=1` makes the host play against an AI
instead of the second instance (two instances, less load). The game must outlast both spectators; under Wine with
software rendering `zuschauen.sh <folder> 2 6000` with `ZUSCHAUEN_FRAMES=450` is enough (one round about 15 to 25 minutes), otherwise
the evaluation reports "game too short". A lock prevents two simultaneous runs. Status 2026-10-10: passed.

## Leak check with a user map

    tools/wine/build_game.sh --debug /tmp/cnc-wine-dbg
    tools/wine/lecks_benutzerkarte.sh <output folder>

The debug build starts up to the main menu and quits, once without and once with a map in the `Maps` folder of the
user data that is not in the map catalog of the test data. The main menu reads it from the file (`MapCache::addMap`, `loadMap`),
the same path as for a map received through map transfer. Both leak reports ("Leaked a block …") must be empty.
`CNC_WINE_DIR` selects the debug build (default `${TMPDIR:-/tmp}/cnc-wine-dbg`); a run takes about two minutes.

## Map transfer with leak check

    tools/wine/lan_kartentransfer.sh <output folder>

Two instances of the debug build in their own network namespaces (10.76.0.1 host, 10.76.0.2 guest; root and `iproute2`): the host
opens a LAN game with a user map including `map.str` and preview image that only it has, the guest joins and receives the
map at the start; both play 200 logic frames, leave the game and quit. Checked are the
files that arrived and both leak reports. About 15 minutes.

## Selection box

    tools/wine/auswahlrahmen.sh <output folder> [WxH ...]

For each resolution (default 3440x1440, 2560x1440, 1024x768) a skirmish with the local player as participant (`-skirmishAI H1,K2`);
the test script command `box [margin]` drags a box with the left mouse button through the normal input around all own
units in view (their projected centers plus margin) and checks that each one is selected afterwards, once at the
start position and once zoomed out, plus a large box each with the units near the top, bottom, left and
right edge (`box 12 top` etc.). After each box `drawRegion` checks that the ground below the edges of the whole
3D view lies in the area that is drawn each frame. At wide resolutions the 3D view reaches under the control bar; there `strip` places a unit by camera in the side strip next to the bar and `strip middle` behind the
bar and triggers "all in view": next to the bar it must be selected, behind it not. About three minutes. The same procedure
for Windows with the real data (skirmish through the menu) is in `tests/render/auswahlrahmen_ablauf.txt`.

## Map editor: build and self-test

    tools/wine/build_mapeditor.sh [--nur-qt] [output folder]
    tools/wine/run_mapeditor.sh [--zeit <s>] [--bilder <folder>]
    tools/gate.sh --editor

`build_mapeditor.sh` builds `MapEditor.exe` and `MapEditorEngine.dll` (`Code/Tools/Editors/MapEditor`) into the same output folder
as the game, under `<output>/mapeditor`:

- **Engine:** calls `build_game.sh` and takes its libraries and switches (`<output>/schalter.sh`); the DLL
  is built as under MSVC from `Engine/*.cpp` with `MAPEDITOR_ENGINE_BUILD`, statically against `libdevice.a`,
  `libengine.a` and DirectXTex.
- **Qt 6.8.3** (qtbase, qtsvg): the prebuilt packages only come through the installer from download.qt.io, which is not reachable
  behind the proxy of the cloud environment. The script therefore clones the sources from github.com/qt and builds
  them once (Linux tools `moc`/`rcc`, then the Windows libraries with MinGW), without OpenGL, network, SQL and
  printing. About 20 to 30 minutes on four cores; afterwards Qt lives under `<output>/qt` (3 GB with build folders).
- **Editor code** as strict as under MSVC (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`); the
  compression library goes into the exe as its own objects (the engine replaces the global `operator new`,
  so it stays in the DLL). `make` with `-MMD`: a second run only recompiles what has changed, also
  after changed headers.

`run_mapeditor.sh` generates fresh test data (`tools/mapeditor/testdaten.py`) and starts
`MapEditor.exe --selftest` with engine and 3D view under its own Xvfb. The run only passes if:

- the self-test ends with 0;
- no line reports `FAIL`;
- Wine reports no crash.

Images, `selftest.log` and `engine.log` are afterwards under `<output>/mapeditor-lauf`. The self-test also checks the image content of the 3D view: the center of the image must be neither mostly black nor magenta
(missing texture) nor a single color. The user's settings stay untouched.

**GUI editor** (`Code/Tools/Editors/GuiEditor`): `build_mapeditor.sh` also builds `GuiEditor.exe`, next to
the same DLL and the same Qt. `tools/wine/run_guieditor.sh [--zeit <s>] [--bilder <folder>]` generates the game's test data
(`tools/wine/testdaten/generate.py`, with window layouts and images) and starts `GuiEditor.exe --selftest`.
The run reads the options menu, control bar and end screen with the game's reader and draws them with its
window system; the first two must be visible, the end screen (all windows hidden) empty. Then it checks
the viewer: list of layouts, hidden windows, click selection, properties, resolution, language and theme,
opening as a file; then editing: new layout with all window types, dragging and sizing with the mouse, undo,
properties, clipboard, tree, saving and re-reading, comparison with the saved version, layout schemas, test mode (operating a button, checkbox, text field). Images (also `Window.png`, the whole window) and
`selftest.log` are under
`<output>/guieditor-lauf`.

`tools/gate.sh --editor` always builds and checks both editors. `tools/gate.sh --full` includes the step as soon as Qt and
the engine are built in the output folder; otherwise the gate prints a hint.

## Requirements

Packages are listed in `tools/linux_einrichten.sh`: MinGW, `wine64`, `xvfb`, Mesa (`libgl1-mesa-dri`,
`libglx-mesa0`), X11 libraries, `x11-apps`/`imagemagick` for screenshots, `ninja-build` for the Qt build.

## Direct3D 11 smoke test (without game data)

    tools/wine/smoke_d3d11.sh [output folder]

Builds `d3d11_smoke.cpp`, opens a window under Wine/Xvfb, creates a device and flip swap chain (like the engine's
backend), clears, reads back a pixel and compiles all shaders from `Data/Shaders/sm4` with `D3DCompile`.
Status: feature level 11_1, readback check passes, 29 of 29 shaders compile.

## Starting without data (status)

Release build: "Technical Difficulties..." (generic error dialog, `ReleaseCrashInfo.txt`: "Uncaught Exception
during initialization"). The `--debug` build names the cause: `DebugLogFile.txt` and dialog "Assertion Failure":
`INI::load, cannot open file 'Data\\INI\\Default\\GameData.ini'` (before that: "no Generals base archives found").
