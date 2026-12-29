# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# LogicMath: the elementary functions of the game logic, compiled into the program so that every build
# computes the same bits (README.md). Header: #include "LogicMath/LogicMath.h".

add_library(LogicMath STATIC
	LogicMath.cpp
)
target_include_directories(LogicMath PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# The results must not depend on options of the project. The sources of others are not written for its
# warning levels (MSVC: pragmas in LogicMath.cpp).
if(NOT MSVC)
	set_source_files_properties(LogicMath.cpp PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off;-fno-fast-math")
endif()
