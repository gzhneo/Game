# Commands from a stranger's hand: replays with altered commands

In a network game every machine executes the commands of all players
(`GameLogic::logicMessageDispatcher`); a replay contains the same commands, and playback executes
them the same way. A manipulated replay therefore tests command execution the way a manipulated
player reaches it. The reader itself is tested with `tools/fuzz/engine/run.sh replay`; this is
about execution, and that needs a running game with the game data, so Windows.

    python tools/fuzz/replaycmd/replaycmd.py selftest <rep>...     read the format and write it back unchanged
    python tools/fuzz/replaycmd/replaycmd.py dump <rep>            list the commands
    python tools/fuzz/replaycmd/replaycmd.py types                 network commands with their number
    python tools/fuzz/replaycmd/replaycmd.py mutate <rep> <folder> [--count N] [--seed S] [--from-frame F]
    python tools/fuzz/replaycmd/replaycmd.py play --exe <exe> <folder> [--timeout S] [--extra ...]

- **mutate** (Linux or Windows): the reference replays (AI against AI, local player observer)
  only contain camera and CRC commands. Each variant therefore gets one to eight inserted commands
  of an AI player (mostly after a selection of object IDs `MSG_CREATE_SELECTED_GROUP`), type from
  all network commands of `MessageStream.h`, argument list random from usual values (small
  numbers, object IDs up to 3000, places on the map) and limit values (-1, `INT_MIN`, NaN, infinity,
  1e9). In addition existing commands are altered (argument value, player number, argument list shortened,
  lengthened, type swapped). `manifest.txt` names for each variant what was changed.
- **play** (Windows): plays every variant with `-runner -replay -multiInstance` (window, `tools/determinism/runner.py`
  `run_game`, several games at once with `--parallel N`) and writes `bericht.txt`: OK, deviation (expected, exit code 2: the
  altered commands change the game), CRASH (other exit code; with `--parallel 1` with a crash report under `Crashes\`, in it
  `Stack.txt` with the call chain), HANG (time limit). Run the debug build with `--extra -ignoreAsserts`: every assertion
  is then listed with its variant in `assertions.txt` (from the logs `m<pid>_DebugLogFileD.txt`), the most frequent at the end of the output.

Suggested run (Windows, debug build, Zero Hour):

    python tools/fuzz/replaycmd/replaycmd.py mutate tests/replays/zh/x64/e0zh-green-pastures-2ai-seed1.rep fuzzrep --count 300 --from-frame 300
    python tools/fuzz/replaycmd/replaycmd.py play --exe build-x64/GeneralsMD/Code/Main/Debug/GZHNeoZH.exe fuzzrep --timeout 900 --extra -ignoreAsserts

Every conspicuous variant is a finding: variant, line from `manifest.txt`,
call chain from the crash report.

## Limits

- The commands come from AI players of a running game; playback in observer mode
  does not test commands of a local human player.
- After the first altered command the game deviates; later commands in the file meet
  a different state (this is intended, but a finding cannot always be assigned to the first command:
  compare `manifest.txt` and the frame in the crash report).
