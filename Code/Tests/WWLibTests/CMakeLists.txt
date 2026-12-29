# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Tests of the WWLib threading and timer classes (CriticalSectionClass, MutexClass, ThreadClass,
# SysTimeClass) and of the Windows-named system functions the sources use on Linux (Lib/GzhSystem.h):
# time, threads, critical sections, floating point control, memory status. Needs no game data.
add_executable(WWLibTests
	WWLibTests.cpp
)

target_link_libraries(WWLibTests PRIVATE WWLib)

find_package(Threads REQUIRED)
target_link_libraries(WWLibTests PRIVATE Threads::Threads)

add_test(NAME WWLibTests COMMAND WWLibTests)
