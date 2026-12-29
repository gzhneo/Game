# Syntax check without Windows (helper tool)

The render files under `Code/Renderer/WW3D2` and
`Code/Platform` can only be built under Windows with MSVC. For
refactorings such as the DirectX 11 preparation it is already
worth a lot to be able to at least **compile** the files: typos, wrong
signatures, forgotten casts and calls that no longer fit show up that way.

This directory builds a check environment from freely available parts:

- **clang** as the compiler, with `--target=x86_64-w64-mingw32`,
- the **MinGW-w64 Windows headers** (`d3d9.h`, `d3d11.h`, `dxgi.h`, `d3dcompiler.h`),
- a **symlink mirror** of the sources in which the case of the includes
  and a few MSVC quirks are straightened out without touching the repository.

It **does not link and does not run anything** (`-fsyntax-only`); the result is
no replacement for the build and the start test under Windows.

## Requirements (Debian/Ubuntu)

    apt-get install -y clang mingw-w64-x86-64-dev

## Usage

    tools/syntaxcheck/setup.sh                     # build the mirror (again after every change)
    tools/syntaxcheck/check.sh Renderer/WW3D2/Common/renderdevice.cpp
    tools/syntaxcheck/checkall.sh Renderer/WW3D2/*.cpp

Paths are relative to the mirror. No output means error-free.
`SYNTAXCHECK_DIR` selects another location for the mirror.

### One source folder

The entire source of both games lives under `Code/`; the former trees `Generals/Code` and `GeneralsMD/Code` no longer exist.
`setup.sh` therefore only mirrors `SYNTAXCHECK_SHARED` (default `Code`); the mirror skips `Tools`.
`SYNTAXCHECK_SOURCE` is only an optional second source folder (default: none) --
an existing entry is never overwritten, the first call wins. Below
`tree/` the source has the same structure as a tree used to have; all `-I` lists and all
path arguments to `check.sh` stay unchanged.

Every file in the mirror belongs to **both** games. Whoever changes it through `tools/refactor/` changes
it for both.

## What the scripts do

| File | Purpose |
|---|---|
| `mktree.py` | symlink mirror of a source tree, every file additionally under lowercase names; called twice (see above) |
| `mkalias.py` | a matching symlink for every include spelling used in the sources |
| `patches.py` | straighten out the remaining MSVC quirk in the mirror (`__try/__except` in `thread.cpp`) |
| `gen_fwd.py` | collective forward declaration for `friend class` names; aliases for system headers in upper case |
| `fixmirror.py` | two-phase lookup in templates: puts `this->` in front of base class members in the mirror |

## Closeness to the real build

`check.sh` takes over what the MSVC build sets per file: C++20, the global definitions of the
root `CMakeLists.txt` (`WIN32_LEAN_AND_MEAN`, `_WIN32_WINNT=0x0A00`, ...), for
`GameEngineDevice` the `ForceOrder.h` included up front through `/FI` (otherwise the `BitTest`
from `winnt.h` wins against the one from `Lib/BaseType.h`) and for `Main` its own folder and
`GAME_EDITION_NAME`. What MinGW lacks compared with the Windows 10 SDK is added by
`compat/mingw_compat.h` (declarations only, `SetThreadDescription`, `D3D11_RLDO_IGNORE_INTERNAL`);
`x3daudio.h` comes from `tools/linuxtests/shim` (through `-idirafter`, real MinGW headers take precedence).
With this state 29 of 832 files fail, before it 83.

## Limits

Some files stay unchecked, list in `baseline.txt`: old MSVC constructs (`static_cast` from `void*` to a function pointer,
CP1252 characters in character literals), missing third-party headers (FFmpeg, DirectXTex) and MinGW's older
XAudio2 interface. They compile under MSVC. `tools/gate.sh --full` fails
as soon as a file **outside** `baseline.txt` fails, and names entries that now
pass -- remove those from the list.
