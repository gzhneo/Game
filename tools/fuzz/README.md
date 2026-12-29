# Fuzzing

The targets in this folder test parsers that read **files from outside**: archives, replays,
save games, maps. This is exactly where the code from 1995 to 2003 lives that trusts its inputs.

## Targets

| Target | Tests | Status |
|---|---|---|
| `FuzzCompression.cpp` | `CompressionManager::decompressData` (EA RefPack, BTree, Huffman, ZLib) | done, all findings fixed (see below) |
| `FuzzW3DChunks.cpp` | `ChunkLoadClass` (WWLib), the basis of all W3D models, animations, hierarchies | done 2026-09-27, findings fixed |
| `FuzzWavParser.cpp` | `ParseWavAndDecode` (PCM, IMA ADPCM) | done 2026-09-27, findings fixed |
| `engine/` (INI) | `INI::load` with the game logic loaded, as a `map.ini` reaches it (MinGW, Wine) | done 2026-09-29, findings fixed, see `engine/README.md` |
| `FuzzMapReader.cpp` | map model of the new editor (`Code/Tools/Editors/MapEditor/Model`): chunk container, dictionaries, all map sections; also checks that what is written stays the same when written a second time | done 2026-09-27; first finding (name table with duplicate ID) fixed |
| `FuzzBabylon.cpp` | readers of the translation tool Babylon: `main.db` (with write-read stability), tables `.xlsx`/`.ods`/`.csv`, `Generals.str`, `.csf` as a source | done 2026-10-10, no finding |
| `engine/` (maps, replays, save games, LAN lobby, network game) | `.map` (`DataChunk`), replays, save games (`XferLoad`), lobby and game packets with the game logic loaded | done 2026-09-29 to 2026-10-01, see `engine/README.md` |
| `FuzzBigArchive.cpp`, `FuzzZipArchive.cpp`, `FuzzTextFiles.cpp`, `FuzzTarga.cpp`, `FuzzSession.cpp` | `.big` index, ZIP mods, string tables, TGA, session messages | done, see below |
| `engine/W3DFuzz.cpp` | W3D loader in the game (meshes, hierarchies, animations, HLOD, aggregates, boxes, ...), DDS reader (`DDSFileClass`) | done 2026-10-06, findings fixed |

## Overnight run

    tools/fuzz/nachtlauf.sh [seconds per target, default 3600] [concurrent, default cores/2]

runs every target for a fixed time: first the libFuzzer targets (`linux/run.sh` with `FUZZ_PARALLEL`), then the
engine fuzzers under Wine (`engine/run.sh`, built once, then run in separate working folders in parallel with `HARNESS_SECONDS`,
each kind with its own Wine prefix). The seed of the engine fuzzers is the date (`NACHTLAUF_SAAT`), so every night brings different sequences;
corpus and findings stay under `NACHTLAUF_DIR` (default `/tmp/cnc-nachtlauf`), the list of findings is in
`ergebnis.txt`. `NACHTLAUF_TEIL=libfuzzer|engine` runs only one part.

## On Linux with libFuzzer (cloud sessions, gate)

    tools/fuzz/linux/run.sh [seconds per target]

builds the targets natively with clang, libFuzzer, AddressSanitizer and UBSan (strict: the first case of
undefined behavior counts as a finding) and runs each of them (`FUZZ_PARALLEL=<n>` runs several at once,
`FUZZ_ZIELE="fuzz_w3d ..."` only these); `tools/gate.sh --full` calls it with 60 s
per target. The sources come from the mirror of the syntax check (spelling of the includes);
`linux/native_compat.h` adds MSVC spellings, `linux/shim/` replaces `ForceOrder.h` and the
XAudio2 manager (only `WaveFormatInfo`) for the WAV parser. Seed files under `seeds/`; for W3D this
holds `ShatterPlanes0.w3d` from `WW3D2/RequiredAssets` and self-generated chunks.

Findings from the first Linux run (2026-09-27): `ChunkLoadClass` read damaged files endlessly,
the WAV parser read chunk sizes misaligned, the Huffman decoder had three places with
undefined behavior. While reviewing the DDS reader (not natively buildable) another finding turned up.

`FuzzBigArchive.cpp` tests the directory of `.big` archives (`Engine::readBigArchiveDirectory`); the
input is read in pieces of varying size, as a file read can deliver them, and every accepted
entry must lie within the input. Seed under `seeds/big/`. The real archives are checked under Windows by
`tools/abnahme/big_check.py` with the same rules (step "BIG archives" in the check script).

`FuzzZipArchive.cpp` tests the ZIP reader for mods (`Engine::readZipArchiveDirectory`, `Engine::extractZipEntry`): end record,
central directory, local headers and deflate streams come from the input; every accepted entry is extracted and must have
the announced size. Seed under `seeds/zip/` (stored, deflate with folder entry and comment, empty).

`FuzzBabylon.cpp` sends every input through all readers of the translation tool Babylon (`Code/Tools/Editors/Babylon`): `main.db`, translation tables `.xlsx`/`.ods`/`.csv` (these come from translators), `Generals.str` and
`.csf`/`.str` as a source. An accepted database must write and read back stably, an accepted
table is imported into a small database. Seed under `seeds/babylon/` (one file of each format, generated with
`BabylonTool`). Before it was added: 30,000 randomly corrupted files under ASan/UBSan and 120 s of libFuzzer (191,874 runs) without findings (2026-10-10).

`FuzzTextFiles.cpp` sends every input through both string table readers (`Engine::readCsf`, `Engine::readStr`) and
checks the length limits of every entry. Seed under `seeds/text/` (a small `.csf`, a `map.str`).

`FuzzTarga.cpp` loads every input through the TGA reader (`WWLib/TARGA.CPP`), once like `TextureLoader` (palette
of 256 entries, image from the reader) and once with both from the reader; the files are supplied by an in-memory `FileFactory`,
`linux/shim/targa_native.h` replaces the Windows parts of `ffactory.h`. Linux only (no CMake target: the target defines
`_TheFileFactory` itself). Seed under `seeds/tga/`, including the RLE overflow.

## Two modes

**With libFuzzer** (MSVC, `/fsanitize=fuzzer`):

```
cmake --preset x64-debug -DENABLE_FUZZERS=ON
cmake --build build-x64 --target FuzzCompression
build-x64\tools\fuzz\Debug\FuzzCompression.exe -max_total_time=3600 tools\fuzz\seeds\compression
```

**Without libFuzzer** (anywhere, also without Windows): the targets are also ordinary programs that take
their input files as arguments. `dumbfuzz.py` mutates seed files and calls them with
them:

```
python tools/fuzz/dumbfuzz.py --target build/FuzzCompression --seeds tools/fuzz/seeds/compression \
    --runs 20000 --out fuzz-findings
```

With an ASan build (`-fsanitize=address` or `/fsanitize=address`) even this simple
variant finds accesses beyond buffer bounds.

## Findings from the first run (2026-09-14)

Against the unhardened state: **831 crashes in 4,000 calls** (762 heap overflows, 69 SEGV),
all in the EA decoders:

- `REF_decode` (RefPack) follows lengths and back references from the file without any check and
  writes past the target buffer or reads far beyond the source.
- `BTREE_decode`/`BTREE_chase` walks along tree nodes that come from the file; a cycle
  makes the recursion never end, writing past the target as it goes.

Fixed by `REF_decode_bounded` and `BTREE_decode_bounded` (limits for source, target,
back references and recursion depth); `CompressionManager` only uses these now. For valid data
they deliver bit-identical results, checked with an equality test each against the original decoder
(500 and 300 random data sets, output and returned lengths identical). Afterwards:
**0 findings in 10,000 calls**, and in the long run 0 in 60,000.

`HUFF_decode` had the same weakness and in addition **two infinite loops** that only became visible after the
memory hardening (fuzzing reported them as timeout hits): the loop in
`SQgetnum` that consumes no input, and the leapfrog table whose `unsigned char` counter
runs in a circle. `HUFF_decode_bounded` closes both together with the memory limits;
equality test over 300 data sets, afterwards 40,000 fuzzing calls without a finding.

## Targets with the engine

The targets that need an initialized engine (file system, `NameKeyGenerator`, memory pool) have run since
2026-09-29 in the harness under `engine/` (MinGW, Wine): INI, maps, replays, save games, LAN lobby, network game and,
since 2026-10-06, the W3D models and DDS textures (`engine/README.md`).

## Network packets (`netpacket/`)

`tools/fuzz/netpacket/run.sh [iterations] [--write-golden]` builds `NetPacketTests.exe` with MinGW (mirror and libraries of `tools/linuxtests/run.sh`) and runs it under Wine: round trip of all 27 command types (write, read, write again) against `golden.txt` -- the wire format must not change by accident -- and fuzzing of `NetPacket::ConstructNetCommandMsgFromRawData` and `getCommandList`. Every input sits directly before a page locked with `VirtualAlloc`, so a read behind the packet shows up as a page fault; also `-fsanitize=bounds` in trap mode (MinGW has no ASan runtime). Stubs for engine singletons in `net_stubs.cpp`. In the gate with 50,000 (fast) or 500,000 inputs (`--full`). `--write-golden` only after an intended format change.

**Differential test** (`NetPacketDiff.cpp`, `NETPACKET_DIFF=<sequences>`, default 2,000, in the gate 2,000 or 20,000 with `--full`): `run.sh` fetches `NetPacket.h/.cpp` from the reference state `REF_COMMIT` (serialization before the table-driven rewrite, EA code with the fixes), renames the classes textually to `RefNetPacket` and links both versions into the same program. Random command sequences of all types (consecutive and jumping IDs, frames, players, relays) are written with both -- the return value of `addCommand`, the packet bytes and the command count must be equal --, large commands are split into wrapper packets with both, and the packets (unchanged and corrupted) are read with both (`getCommandList`, `ConstructNetCommandMsgFromRawData`); the commands read are compared through the reference writer. The wrapper IDs come from a global 16-bit counter that the test turns around once for the reference. When splitting, RunAheadMetrics, LoadComplete, TimeOutStart and wrappers are left out: the reference computed their size wrongly, and in the game they are never split. The test found two bugs and secures the table-driven rewrite (3.7 million commands, three seeds, no difference); `--seed <n>` selects other sequences. Needs the full git history.
