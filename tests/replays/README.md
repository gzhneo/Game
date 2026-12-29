# Reference replays

Replays (`*.rep`) with their CRC history (`*.crc`) as a regression reference for the game logic.
`ctest -L assets` plays them with `-runner` (`ReplayDeterminism`, `ReplayDeterminismZH`) and
compares the CRC history; tool: `tools/determinism/runner.py`.

## Folders

```
tests/replays/x64/   Generals, x64
tests/replays/zh/x64 Zero Hour, x64
tests/replays/neueki/x64     Generals, x64, new AI (section "New AI")
tests/replays/neueki/zh/x64  Zero Hour, x64, new AI
```

**x64 only:** the 32-bit build was removed on 2026-09-26, and the x86 references with it (tag
`x86_Letzter_Stand`). The folder names still carry the architecture because replays are bound to it:
x86 and x64 computed the game logic differently (`float` math of the Windows runtime). Within x64 the history is reproducible, and debug and release must
agree (a deviation was a bug).

## Narrowing down deviations

```
GZHNeo.exe -runner -replay <rep> -crcLog run.crc -crcLogInterval 1 -deepCRCFrames 382 383 -ignoreAsserts
python tools/determinism/deepcrc_diff.py a.crc.f383.deep b.crc.f383.deep
```

`-deepCRCFrames from to` writes the complete deep CRC state for every logic frame in the range
(`<crcLog>.f<frame>.deep`) and an index `offset ID name` (`.deep.idx`). `deepcrc_diff.py` compares
two dumps object by object and shows the first differing byte position. Procedure: find the first differing frame with
`-crcLogInterval 1`, then dump the frame before it and that one.

## Recording

```
python tools/determinism/runner.py record --exe build-x64/Generals/Code/Main/Debug/GZHNeo.exe ^
    --map "Alpine Assault" --ai 2 --seed 1 --frames 9000 ^
    --out tests/replays/x64/e0-alpine-assault-2ai-seed1 --extra -ignoreAsserts
```

`--map` is the map folder (`Maps\<name>\<name>.map`). The three Generals references: `Alpine
Assault` (2 AI, seed 1, 9,000 frames), `Tournament Lake` (3 AI, seed 2, 18,000), `Twilight Flame`
(7 AI, seed 3, 36,000).
Intentional logic changes renew the references. **Afterwards** call `python tools/determinism/logikkennung.py`
and commit `Code/GameEngine/Common/LogicVersion.h` as well: the logic ID is a hash over the CRC lines
of these files and decides which versions play each other and play back each other's replays (the gate
`tools/gate.sh` fails as long as it does not match).

**Re-recorded 2026-09-29** (all eight sets of the classic and the new AI, release, same parameters): the remedy against deadlocks
of moving vehicles changes the logic from frame 3,600. An old replay without the remedy keeps running in sync with `-noDeadlockFix`.

**State of the Generals references:** `x64` was re-recorded on 2026-09-22 after the alignment of phase 5 (Generals has since computed
the Zero Hour game logic) (06898367a). The x86 references were dropped on
2026-09-26 with the 32-bit build.

## Checking

```
python tools/determinism/runner.py check --exe build-x64/Generals/Code/Main/Debug/GZHNeo.exe ^
    --all tests/replays/x64 --extra -ignoreAsserts
```

Debug builds need `-ignoreAsserts`. The comparison covers the common section and must reach the
whole reference; a run that ends early is an error.

The first recording `skirmish-usa-vs-gla-2026-09-12.rep` (x86, before X-01, without reference CRC, no longer
ran in sync) was dropped on 2026-09-26 with the 32-bit build.

## Test aids

`testhilfen/x64` and `testhilfen/zh/x64` each contain a short skirmish (3,600 logic frames) in which
`testhilfen/ablauf-2ki.txt` triggers every test aid that touches the game logic as the game command
`MSG_TESTHILFE`. They check that replays with
test aids play back in sync. Not part of `ctest -L assets`; check with
`runner.py check --all tests/replays/testhilfen/x64` or `.../zh/x64`.

## New AI

`neueki/x64` (Generals) and `neueki/zh/x64` (Zero Hour) contain games in which the **new AI**
(`AICommanderPlayer`) leads an alliance: Tournament Lake, `N1,N1,K2,K2`, seed 7,
27,000 logic frames (15 game minutes; including enemy choice in the alliance, help deployments, attacks and the
purchases of the late game). They are kept apart from the references of the classic AI:

- The references of the **classic** AI must never change through work on the new AI.
- The references of the **new** AI show every change to it, including unintended ones. An *intended*
  change to the new AI re-records them deliberately in the same commit (as for the classic one).

`ctest -L assets` checks them as `ReplayNeueKI` and `ReplayNeueKIZH`. By hand:

```
python tools/determinism/runner.py check --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe ^
    --all tests/replays/neueki/zh/x64
```

Re-record (the assignment goes through `--ai` like `-skirmishAI`):

```
python tools/determinism/runner.py record --exe build-x64/GeneralsMD/Code/Main/Release/GZHNeoZH.exe ^
    --map "Tournament Lake" --ai "N1,N1,K2,K2" --seed 7 --frames 27000 ^
    --out tests/replays/neueki/zh/x64/nk-zh-tournament-lake-n1n1k2k2-seed7
```

Another game may run meanwhile (own recording file per process).

**Re-recorded 2026-12-24 (all sixteen sets, Release, same parameters):** the accumulated deliberate logic changes since 2026-12-04, among them a checksum that now covers all upgrade bits, money, power and type masks, so every set changed from its first value. Two new AI sets now end earlier because the game is decided: `neueki/zh/x64/nk-zh-tournament-desert-n1ppk2-seed1` at frame 24,810 of 54,000 (it covers less of the late game than before) and `neueki/zh/x64/nk-fortress-avalanche-8ai-seed3` at frame 34,980 of 36,000. Logic ID `0x146A275A`.

**Re-recorded 2026-12-24 (the six sets of the new AI):** changes to the new AI (parked aircraft, guards, finishing superior games) and fixes against divergence in network games. The classic sets and the debug-helper sets are unchanged. Logic ID `0x36A95985`.

**Re-recorded 2026-12-04 (six sets, Release, same parameters):** nested partition queries keep their own visited set instead of overwriting the one of the outer query, the tread and wheel locomotors no longer produce infinity or NaN for a braking value or turn speed of zero, and bombs without a locomotor get no move order when their plane is shot down. Changed: `x64/e0-tournament-lake-3ai-seed2`, `x64/e0-twilight-flame-7ai-seed3`, `zh/x64/e0zh-tournament-lake-3ai-seed2`, `neueki/x64/nk-twilight-flame-8ai-seed3`, `neueki/zh/x64/nk-fortress-avalanche-8ai-seed3`, `neueki/zh/x64/nk-zh-tournament-desert-n1ppk2-seed1`; the other ten sets play the same. This changes the classic AI's games as well. Logic ID `0x15863F2E`.

**Added 2026-12-03 (two new AI sets with late-game pressure, Release):** `neueki/x64/nk-tournament-desert-n1ppk2-seed1` and `neueki/zh/x64/nk-zh-tournament-desert-n1ppk2-seed1`, `--map "Tournament Desert" --ai "N1++,K2" --seed 1 --frames 54000`. The new AI now keeps the money for a war factory back from the purchases of the classic layer under late pressure; no other reference reaches that pressure, so these two games carry the change. All other sets are unchanged. Logic ID `0x059B008D`.

**Re-recorded 2026-11-29 (the four new AI sets, Release, same parameters):** the new AI keeps two to five workers, rebuilds a lost command center first and skips the skirmish scripts' sell-off while it still has a factory or combat units. The eight-AI sets use `--ai "N1,K1,N2,K2,M3,K3,N4,K4e" --seed 3 --frames 36000` (Twilight Flame, Fortress Avalanche). The classic sets are unchanged. Logic ID `0xEC1F581A`.

**Re-recorded 2026-11-21 (two Zero Hour sets, Release, same parameters):** `zh/x64/e0zh-tournament-lake-3ai-seed2` and
`neueki/zh/x64/nk-fortress-avalanche-8ai-seed3`. A gatherer order of the classic AI that waits for a factory which never
delivers releases the factory after 30 s instead of blocking every further gatherer order. The other twelve sets are
unchanged. Logic ID `0x93F8B96F`.

**Re-recorded 2026-11-17 (the four new AI sets, Release, same parameters):** the command layer takes over fresh script teams by default (`-aiOff takeover` switches it off). The classic sets are unchanged. Logic ID `0xA582C4BF`.

**Re-recorded 2026-11-13 (all fourteen sets of both games, Release, same parameters; the eight-AI sets with
`--ai N1,K1,N2,K2,N3m,K3,N4,K4e --seed 3 --frames 36000`):** script conditions count nested object type lists, the script
condition team survives a subroutine, skirmish build lists are moved by the command center wherever it is listed, and random
calls with real bounds use the real variant. Logic ID `0x81BC50DA`.

**Re-recorded 2026-10-10 (all twelve sets of both games, Release, same parameters; test aids with `--extra -ignoreAsserts -testhilfenAblauf tests/replays/testhilfen/ablauf-2ki.txt`):** save games secure all states of the state machines and the pathfinder CRC reads the wall pieces correctly, the classic AI builds automatic entries and only buildable priority entries, the new AI gets personalities, deadlines and beacons (KA-9 to KA-16). Logic ID `0x62BCB645`.

**Re-recorded 2026-10-08 (Generals):** `e0-alpine-assault-2ai-seed1`, `e0-tournament-lake-3ai-seed2`, `e0-twilight-flame-7ai-seed3` and
`neueki/x64/nk-tournament-lake-n1n1k2k2-seed7` after the deliberate logic change S5b and S6 (reload restarts on a new weapon bonus, drop zone rests on
deactivation, now in Generals as well); Release, same parameters. New: `e0-tournament-tundra-3ai-seed2`
(3 AI, seed 2, 6000 frames, for the camera path `tundra_nacht`). The Zero Hour references stayed the same.
