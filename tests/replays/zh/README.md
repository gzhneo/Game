# Zero Hour reference replays

This folder holds the Zero Hour reference replays (`*.rep`) with their CRC history (`*.crc`), analogous to
`tests/replays/` for Generals and, as there, under `x64/` (the x86 references were dropped on 2026-09-26 with the
32-bit build; `tests/replays/README.md`). Recorded with `GZHNeoZH.exe`:

```
python tools/determinism/runner.py record --exe build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe ^
    --map "Tournament Lake" --ai 3 --seed 2 --frames 18000 ^
    --out tests/replays/zh/x64/e0zh-tournament-lake-3ai-seed2 --extra -ignoreAsserts
```

**Re-recorded on 2026-09-17** (x86 and x64) after a fix: `fast_float_ceil`/`_floor`
in `Lib/BaseType.h` counted one too many for an integer argument, the fix changes the
cell assignment in the PartitionManager and with it the CRC history from frame 0. The Generals references
in `tests/replays/x86` and `x64` are not affected (there the computation was always right).
Changed since: `x64/e0zh-tournament-lake-3ai-seed2` from frame 16860 after a fix (2026-09-19; before that
debug and release computed differently there). The phase 5 alignment did not change the Zero Hour logic.
**x86 re-recorded on 2026-09-23:** for that fix only `x64` had been renewed; the old
x86 recordings deviated in `e0zh-tournament-lake-3ai-seed2` from frame 17190 and in
`e0zh-fortress-avalanche-7ai-seed3` from frame 34860 (equal in CRC to the new ones until then,
`e0zh-green-pastures-2ai-seed1` equal throughout). Re-recorded with x86 debug (state of phase 8
step 4), CRC-equal in the second run.

The three references (first recorded 2026-09-15): `Green Pastures` (Zero Hour's own map, 2 AI, seed 1, 9,000
frames), `Tournament Lake` (3 AI, seed 2, 18,000), `Fortress Avalanche` (8-player map, 7 AI, seed 3,
36,000). The Generals Challenge from the plan cannot be recorded with `-skirmish`
and is still missing.

Everything is checked at once with

```
python tools/determinism/runner.py check --exe <path>/GZHNeoZH.exe --all tests/replays/zh/x64
```

or through the ctest target `ReplayDeterminismZH` (label `assets`), which only exists if the folder of the
build architecture holds at least one `.rep`.

The Generals replays from `tests/replays/` do **not** apply to Zero Hour (different engine data, different
INI sets).
