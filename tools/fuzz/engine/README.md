# Fuzzer with the game logic loaded (INI, maps, replays, save games, LAN lobby, network game, W3D models)

Tests readers of the game logic the way data from other players reaches them: the `map.ini` of a map
(all block parsers and module field parsers including the W3D draw modules) and the `.map` file itself
(map list, sides, teams, scripts, polygon triggers, waypoints, height map, blend tiles, lighting). Both come from the host with every transferred map. Also
replays (exchanged between players), the game info text that a LAN host also sends, and
save games (also exchanged; the load menu reads every file in the save folder), the packets of the
LAN lobby that any machine on the network can send, and the packets of the other players in a network game.

    tools/fuzz/engine/run.sh ini [inputs] [seed]      map.ini (default 20000 inputs, seed 1)
    tools/fuzz/engine/run.sh map [inputs] [seed]      .map files
    tools/fuzz/engine/run.sh replay [inputs] [seed]   replays and game info texts
    tools/fuzz/engine/run.sh save [inputs] [seed]     save games
    tools/fuzz/engine/run.sh lan [inputs] [seed]      LAN lobby packets
    tools/fuzz/engine/run.sh net [inputs] [seed]      packets in a network game (ConnectionManager)
    tools/fuzz/engine/run.sh w3d [inputs] [seed]      W3D models and DDS textures (WW3D2)
    tools/fuzz/engine/run.sh lockstep                 network game with several players (test, not a fuzzer)
    tools/fuzz/engine/run.sh <kind> --run <file>      load one file with a debug log (reproduce)
    HARNESS_VERBOSE=1 ...                             print the debug log and every assertion
    HARNESS_ASSERT_STACK=1 ...                        plus the call chain of the first assertion
    ENGINEFUZZ_DIR=<folder>                           output folder (default /tmp/cnc-enginefuzz)
    HARNESS_SECONDS=<n>                               end the fuzz loop after n seconds (overnight run)
    ENGINEFUZZ_RUN=<folder>, ENGINEFUZZ_NOBUILD=1     own working folder, no build (parallel runs, ../nachtlauf.sh)

## Structure

- `run.sh` builds the whole GameEngine, the W3D part of the device layer (`W3DDevice`, `WW3D2`; nothing is
  drawn) and the libraries with MinGW as a debug configuration (`_DEBUG`: memory pool with
  bounds checks; `-fsanitize=bounds` in trap mode) and runs a harness under Wine. The
  engine code is compiled with `-fsanitize-coverage=trace-pc`: `Harness.cpp` counts the edges
  reached (64K table, hit classes like AFL), and every input that reaches new edges is added to
  the corpus and mutated further. Also `-fsanitize-coverage=trace-cmp`: every comparison
  with a constant and every `switch` case puts the constant into a dictionary (up to 4096 values,
  collected from the start of the fuzz loop, that is from the readers under test;
  chunk versions, command numbers, limits). For 32-bit fields the mutators take a value from it
  every second time; the INI and game info mutators insert it as a number. Measured (same
  seeds, edges reached without/with dictionary): maps 6,685/6,683, replays 3,368/3,396, save games
  1,485/1,426, INI 8,788 after 300,000/8,653 after 100,000 inputs. The gain is small; for the map
  and INI fuzzers the dictionary is full, for the save game fuzzer with 16 values it is too small to help. The first build takes about ten minutes, afterwards `make` only recompiles
  what changed (`syncmirror.py` keeps the timestamps of the mirror; changed switches rebuild everything).
  Work happens in `<output>/run/`.
- `Harness.cpp` sets up the data stores of the game logic (objects and modules, weapons, armor,
  locomotors, OCL, FX, particles, upgrades, sciences, special abilities, AI, crates, terrain,
  roads, animations, images, ranks, player templates, `GameData`, file systems), loads
  `seeds/base/` as game data and reports crashes (input as `crash-<n>.*`, return value 3) and
  hangs of 20 s (`hang-<n>.*`, return value 4), each with a resolved call chain.
- `IniFuzz.cpp` mutates `map.ini` files line by line and token by token and loads them like
  `GameLogic::loadMapINI` (`INI_LOAD_CREATE_OVERRIDES`, `WeaponStore::postProcessLoad`, reset at the
  end of the game). Blocks whose storage the harness does not create (sound, windows, video, user interface)
  are skipped. `seedgen.py` creates, for each registered module (`ModuleFactory` and
  `W3DModuleFactory`, including the `W3D*Draw` modules), an object with all fields; at startup the harness keeps
  only the fields with which the file loads cleanly (217 of 218 modules).
- `MapFuzz.cpp` mutates `.map` files along their chunk structure (values in data chunks, lengths,
  versions, sizes, duplicating or removing chunks, truncating the file) and reads them like the game:
  the map list (`MapCache::updateCache` from `<user data>\Maps\`, twice so that the
  written `MapCache.ini` is read again as well), the logical map data like
  `W3DTerrainLogic::loadMap` (`WorldHeightMap` with `logicalDataOnly`: size, `WorldInfo`, objects,
  `PolygonTriggers`, `SidesList` with players, teams, build lists and scripts; afterwards
  `prepareForMP_or_Skirmish` and `validateSides`), `TerrainLogic::loadMap` (waypoints) and the terrain
  like `W3DTerrainVisual::load` (`WorldHeightMap`: height map, blend tiles, cliffs, lighting;
  textures are not created). The seed is the map editor's sample map.
- `ReplayFuzz.cpp` mutates replays (header fields, 32-bit values and bytes in the command part, truncating,
  copying) and reads them like the replay list (`readReplayHeader`) and playback in
  analysis mode (`analyzeReplay`, `update` to the end: header, game info, every command with its
  arguments; nothing is executed). Every second input is only a mutated game info text for
  `ParseAsciiStringToGameInfo` (the same path as the game options of a LAN host). Seeds are the
  first 16 KB of two reference replays from `tests/replays`.
- `SaveFuzz.cpp` creates two save games with the engine's save code (`XferSave`: header,
  game info, campaign, once with challenge game info) and mutates them (32-bit values, bytes,
  inserted strings including paths, truncating, copying). Reading happens like in the load menu
  (`GameState::getSaveGameInfoFromFile`) and like the block loop of `GameState::xferSaveData`
  with the blocks that load without a running game (game info, campaign with `SkirmishGameInfo`); the
  remaining blocks are skipped like unknown ones. The map inside the save game (`GameStateMap`) and
  all blocks of a running game are not tested.
- `LanFuzz.cpp` sends forged lobby packets to `GameLobby::update`, as any machine on the network
  can send them: a new `GameLobby` per input in one of four roles (in the lobby, host of a
  game, player who joins the first known game after the first packet, player with a
  direct connection to the second address), then up to 32 packets
  from four sender addresses. The handlers (`GameLobbyReceive.cpp`) and the game options
  (`GameLobby::OnGameOptions`) run as in the game; callbacks that only update menus, write settings
  or start the game are empty, and no socket is opened (nothing goes out).
  Seeds are three sequences (lobby, joining a host, joining a game), built by the harness.
  What is mutated: message type, values in the data part, names and option texts without end, sender,
  order and role.
- `NetFuzz.cpp` sends packets from other players to `ConnectionManager::update`, before and during
  the game: three players (slot 0 host and packet router, slot 1 the harness, slot 2 another one),
  plus a fourth, foreign address; a new `ConnectionManager` per input with a transport layer
  without a socket. Afterwards the harness picks up finished frames like `Network::update` (game commands become
  game messages, `PLAYERLEAVE` is executed). Seeds: one packet per command kind (progress,
  file transfer, frames, game command, run-ahead, chat, acknowledgements, disconnect, vote, leave,
  retransmission, split commands), built with the engine's packet class. Without a device the harness replaces
  window manager, game display and `TheNetwork` with empty classes; assertions of the startup packets
  (missing sound event in the test data) are only reported.
- `LockstepTest.cpp` plays a network game with several players in one process: one
  `Engine::EngineContext` per player (network, logic frame, command list, game info), real sockets on the
  loopback interface, started as from the lobby (`attachTransport`, sealed with the keys of the
  slot list). The test is the game loop: frame tick, now and then a game command, `Network::update`, when a
  frame is ready fetch the commands and advance the frame. Scenarios: two players; three players with
  emulator (delay, loss, duplicates, reordering); three players, one leaves. Checked: all reach
  frame 300, all execute the same commands in the same frames, every command exactly once, the exit
  is executed for everyone in the same frame, every chat line arrives exactly once for everyone, the messages
  to the user interface (`LockstepEvents`) are correct. Runs in real time (about 30 s); `NetHarness.h` contains the
  empty window and display classes that it shares with `NetFuzz.cpp`.
- `W3DFuzz.cpp` loads mutated `.w3d` files as a mod would bring them (`WW3DAssetManager::Load_3D_Assets`: meshes with
  materials, skin and AABB tree, hierarchies, classic, compressed and morph animations, HLOD, aggregates, boxes,
  null objects), creates one object of every prototype and plays every loaded animation on every model with bones
  (querying bones over several frames, also outside the animation); afterwards `Free_Assets`. Every second
  kind of input is a DDS texture (`DDSFileClass` with reduction 0 to 3, every level read and copied to A8R8G8B8
  like the texture loader). Mutation happens along the chunk structure (values, IDs, lengths, duplicating chunks, removing,
  shortening, lengthening, inserting chunks from other files) or on the fields of the DDS header. Seeds are generated by
  `w3dseeds.py` entirely from its own specification (prop, tree with hierarchy and HLOD, skin with AABB tree, classic,
  timecoded, delta and morph animation, box, null object; DXT1, DXT5, BC7 with DX10 header, RGBA, cube texture). Without a
  device the textures of the models are not created. When reproducing (`--run`) the output names the loaded
  models and animations. A stack overflow is reported like a crash (`SetThreadStackGuarantee`); if the
  main thread stalls, the watchdog ends the process after 50 s at most.
- `stubs.cpp` replaces what is missing without the program or what MinGW does not compile (`Debug.cpp`: assertions
  are counted; `WinMain`; `texutil.cpp` and the D3D11 backend).
- `seeds/` are purpose-written test data, not game data.

## Limits

- No AddressSanitizer (MinGW); overruns inside a memory pool block are only noticed when
  they hit the boundary marks or crash.
- Coverage only counts edges in the engine code. The dictionary only knows numbers, not
  strings (GCC does not report comparisons with `strcmp`/`stricmp`); the names of the INI fields
  come from `seedgen.py`.
- Without a device: draw modules are read but not created (no drawable), textures and
  models are not loaded; the INI blocks for sound, user interface and video are not tested. A
  crash at a missing subsystem is a harness bug, not a finding.
- Compiled with `-fno-delete-null-pointer-checks`.

## Findings

INI: `LocomotorStore::reset`, tables without a terminating entry, unknown module name,
fields in modules without data, a parser error ended the game, now it aborts the map start;
open: weapons from `map.ini` stay. Maps: chunk readers read past the end of the chunk,
chunk sizes and script parameters unchecked, `normalizeAngle` hung on an infinite angle,
a poisoned `MapCache.ini` ended the game on every start, overruns in `QuotedPrintable`;
the map list did not find the `map.str` of user maps. Replays: `format` threw on
long text. Save games: embedded map written under a foreign path, negative
block size made the load menu and loading loop forever, slot values unchecked. LAN lobby: a foreign
game announcement deleted the running game, crash. Network game: anyone could throw anyone else out of the game
and have foreign units destroyed. Not reached: `Network` itself (run-ahead, destroying a player). W3D models and DDS (2026-10-06):
animation channels, compressed animation, double `delete`, HLOD, DDS reader,
mesh loader, hierarchy, bone index, AABB tree, name fields of the other prototypes,
chunk length against file size, empty mesh, plus findings from the follow-up runs.
