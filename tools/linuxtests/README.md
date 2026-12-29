# Running unit tests on Linux

`tools/syntaxcheck` only compiles files (`-fsyntax-only`) -- it does not link and does not run anything.
Missing symbols, wrong source lists in CMake and every runtime error slip through. This
directory closes the gap for the unit tests: it builds
`Code/Tests/UnitTests` (per game; under CMake a target `UnitTests` for both since 2026-09-23) with the
**MinGW cross compiler** against the real
Windows headers into an `.exe` and runs it under **Wine**.

So the twelve tests can also be reproduced without a Windows machine -- and they cover the libraries that
the alignment touched, as well as the places where
phase 4 touches determinism:

| Test | Checks |
|---|---|
| `Vector4_AddSub` | WWMath (the 1997 typo) |
| `Matrix3D_GetInverse_RoundTrip` | WWMath |
| `BezierSegment_StraightLine` | GameEngine/Common |
| `StlStyleStringHash_ContentBased` | `STLTypedefs.h` |
| `WavParser_Pcm`, `WavParser_ImaAdpcm` | GameEngineDevice, plus `AsciiString` |
| `CompressionManager_RefPack`, `CompressionManager_ZLib` | Compression (the decoders) |
| `CRC_KnownVector` | `Common/crc.h` -- the checksum the replay test measures with; Zero Hour has a second, inline version of it |
| `RealToInt_Truncation` | `REAL_TO_INT` from `Lib/BaseType.h`, used throughout the game logic |
| `RealToIntCeilFloor_ExactIntegers` | `REAL_TO_INT_CEIL`/`_FLOOR` (pathfinder, PartitionManager) |
| `Coord2D_ToAngle` | `Coord2D::toAngle` from `Lib/BaseType.h`, compared against `atan2` in `double` |
| `KeyDefs_DInput` | scan code mapping of the keyboard (`GameClient/KeyScanCode.h`) |
| `StrTrim_BothEnds` | `strtrim`/`wcstrim` from WWLib (trailing whitespace after leading whitespace stayed) |

## Requirements (Debian/Ubuntu)

    apt-get install -y g++-mingw-w64-x86-64 libz-mingw-w64-dev wine64 clang mingw-w64-x86-64-dev

## Usage

    tools/linuxtests/run.sh

Output as under Windows (`[PASS] …`, at the end `All 12 tests passed.`), return value 0 on success.
`LINUXTESTS_DIR` selects another location for mirror and object files.

`RenderUnitTests` read terrain tiles from DDS with DirectXTex. The MinGW version is built by
`tools/wine/build_game.sh --nur-deps` on the first run (fetches DirectXMath, DirectX-Headers and DirectXTex from
github.com/microsoft) into the Wine output folder `CNC_WINE_DIR`, without it to `<LINUXTESTS_DIR>/wine`; afterwards the
step takes seconds.

Status 2026-09-17: **12 of 12** (back then per tree; since phase 8 step 6/7 the test exists once). Counter-check that the run can fail at all:
`W -= v.W` in `vector4.h` changed to `W = v.W` -- 2 tests fail, return value 1.

## How it works

1. **Mirror.** `tools/syntaxcheck/setup.sh` builds the symlink mirror with the
   upper/lower case aliases (`Lib/Basetype.h` -> `Lib/BaseType.h`) and the harness patches
   from `patches.py`. The same tool as the syntax check, one source of truth.
   The source comes from `Code/` (`SYNTAXCHECK_SHARED`), see `tools/syntaxcheck/README.md`.
2. **System headers.** `sysalias.py` creates aliases for system headers that the code base
   spells differently from how MinGW stores them (`<EXCPT.H>`, `<TCHAR.H>`). `Code/` is searched.
3. **Libraries.** `sources.py` reads the source lists from the `CMakeLists.txt` of the
   libraries, so that no second list arises that can go stale. Everything is compiled into
   `libengine.a`; the linker takes only what it needs from it.
   `WWDownload` (EA FTP patch download) is removed.
4. **Test target.** Sources as in `Code/Tests/UnitTests/CMakeLists.txt`, plus `poolstubs.cpp`.
5. **Run** under Wine, in its own `WINEPREFIX`.

Statically linked (`-static`), otherwise the `.exe` looks for `libstdc++-6.dll` and Wine aborts with 53
before a test runs.

## What is a substitute here -- and what is not

**Real existing code** is tested: WWMath, Compression, Bezier, WavParser and `AsciiString`
are compiled from the repo and executed. Only things the test does not check anyway are
replaced:

- `poolstubs.cpp` passes the memory pool through to `malloc`/`free`. `GameMemory.cpp` would pull in
  half the engine through `GlobalData.h`/`ClientRandomValue.h` -- for the same reason
  `Code/Tests/UnitTests/UnitTestStubs.cpp` already has a stub for the `new`/`delete` overloads. The
  class layouts come unchanged from the real headers.
- `shim/xaudio2.h` and `shim/x3daudio.h`: MinGW does not ship the XAudio2 headers.
  `WavParser.h` includes `XAudio2AudioManager.h` only for `WaveFormatInfo`. The stub
  only declares; XAudio2 is never linked. If the interface deviates, `XAudio2SoundCallback` fails
  at `override` -- the error is noticed immediately.

## Limits

- **No substitute for the Windows build.** MinGW is not MSVC: different STL, different warnings,
  no `/permissive-`. What runs here can still fail under MSVC (and vice versa).
- MinGW cannot compile 22 of the 145 library sources (old MSVC constructs: `_asm`,
  `__try/__except`, incomplete `enum` forward declarations). They end up in `skipped.txt`.
  As long as none of the omitted symbols is needed, it links; otherwise the run aborts
  audibly. The list is thus also a yardstick for the C++20 modernization.
- The game itself can **not** be built or started this way: Direct3D, MFC tools and
  the game data (`*.big`) are missing. A replay or image comparison still needs
  Windows. DXVK does not help -- it translates D3D to Vulkan but replaces neither compiler
  nor game data.
