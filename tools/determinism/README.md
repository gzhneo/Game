# Determinism tools

The replay tools (`runner.py`, `compare_crc.py`, `deepcrc_diff.py`, `logikkennung.py`) are described in
`tests/replays/README.md` and in their own `--help`. This file is about `platformcheck.py`.

## platformcheck.py: do two builds compute the same game?

Builds can only play together and exchange replays if the game logic computes the same bits. For the math
functions that is why it calls `LogicMath` (`Code/Core/LogicMath`, compiled into the program) and not the math
library of the compiler; `mathcheck.py` (part of `tools/gate.sh`) rejects direct calls. `platformcheck.py`
answers whether it worked for one build against the references of the native Linux build, without EA game data. It

1. runs `MathProbe` (`Code/Tools/Diagnostics/MathProbe`): a checksum of the results of every math function over
   about a million arguments each -- the functions of the logic (`logic_...` and the exact ones of the runtime)
   and, for information, those of the system's math library;
2. generates the free test data of both games and checks that they are the same files as for the references;
3. plays three AI matches per game with a CRC in every logic frame (building, path finding, combat);
4. compares all of it with `tests/platformcheck` and prints one result line.

### Windows (MSVC)

In a Developer PowerShell in the source folder, with Python 3 on `PATH`:

```
cmake --preset x64-debug
cmake --build build-x64 --config Release --target GZHNeo GZHNeoZH MathProbe
python tools\determinism\platformcheck.py --build build-x64 --deep
```

The first two lines are the normal build (skip the configuration if `build-x64` exists). The measurement itself
should take a few minutes. It starts the game once per match; windows may open one after the other. The programs are copied
into the work folder `platformcheck-out`; the build folder and the game data linked into it are not touched, and
the runs use their own user folder.

Expected output when the builds agree:

```
Math functions of the game logic: 31 checked, 0 differ
Math library of the system (not used by the game logic): 17 of 23 differ: atan2f sinf cosf ...

  zh-skirmish        equal      3143 frames (built ... destroyed ...)
  ...
RESULT: EQUAL -- all 6 matches and all 31 math functions of the game logic.
```

A difference in the second line is expected and does not count.

and otherwise, for example:

```
Math functions of the game logic: 31 checked, 3 differ: logic_atan2f logic_sinf logic_cosf

  zh-skirmish        DIFFERENT  from frame 10 of 3143 (reference 1234ABCD, here 5678EF01)
  ...
RESULT: DIFFERENT -- 6 of 6 matches differ; the two builds cannot play together.
Report to send back: ...\platformcheck-out\platformcheck-report.zip
```

`RESULT: NOT MEASURED` means that the comparison would say nothing (other test data, references of another logic
revision, a program from another source state, a run that did not finish); the line says which.

**To send back:** the console output, and `platformcheck-out\platformcheck-report.zip` if the run names one. The zip
holds the result, the checksums of `MathProbe`, the CRC history of every match and, with `--deep`, dumps of the game
state around the first differing frame of up to two matches. It holds no paths or user names.

Exit code: 0 equal, 1 something differs, 2 not measured.

### Linux

```
python3 tools/determinism/platformcheck.py --build <CMake build folder of the game>
```

A MinGW build under Wine (`tools/wine/build_game.sh --generals <folder>`) is measured with `--mingw <folder>` and
`--probe <MathProbe.exe>`. It says nothing about MSVC, which compiles the same sources with another code
generator.

### Looking at a difference

- `MathProbe --blocks <function>` prints a checksum per 4096 arguments; run it in both builds, then
  `MathProbe --dump <function> <first> <count>` for the first differing block shows the arguments and result bits.
  `MathProbe --eval <function> <x> [y]` evaluates one call.
- The dumps of the other side come from `platformcheck.py --build <folder> --dump <match> <frame>`; compare with
  `deepcrc_diff.py`.

### References

`tests/platformcheck` holds the CRC history of every match (`*.crc.gz`, four bytes per frame) and
`reference.json` (logic ID and revision, compiler and C library, checksums of the test data, `MathProbe`). They are
valid for one logic revision and one state of the test data generator; the tool refuses them afterwards. Record them
again, with a native Linux Release build, after a logic change:

```
python3 tools/determinism/platformcheck.py --build <CMake build folder> --record
```

The math library of the system they were recorded on only appears in the information line: a system with another
glibc computes the same game.

### With EA game data: the reference replays on Linux

The reference replays under `tests/replays` were recorded on Windows on EA maps. Where a copy of the game data is
available on Linux (not part of the repository), the native build can play them:

```
tools/linuxnativ/run_game.sh --build <build folder> --time 3600 <Zero Hour data copy> \
    -runner -replay "$PWD/tests/replays/zh/x64/<name>.rep" -crcLog run.crc -crcLogInterval 30
python3 tools/determinism/compare_crc.py tests/replays/zh/x64/<name>.crc "<Zero Hour data copy>/run.crc"
```

(Generals: `--generals`, the Generals data and `tests/replays/x64`.) The data folder receives a copy of the program
and links to `Shaders` and `ProjectData`, so use a copy of the data, never an installation. Do not rely on the
game's own desync message here; compare the CRC logs.
