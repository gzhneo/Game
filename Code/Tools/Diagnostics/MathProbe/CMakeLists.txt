# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# MathProbe: checksums of the results of the math functions the game logic uses, to compare builds
# (tools/determinism/platformcheck.py). No engine code; the compile options of the whole project apply, as
# they do for the logic.

add_executable(MathProbe main.cpp)
target_link_libraries(MathProbe PRIVATE LogicMath)
target_compile_options(MathProbe PRIVATE ${ENGINE_STRICT_OPTIONS} $<$<CXX_COMPILER_ID:MSVC>:/WX>)
