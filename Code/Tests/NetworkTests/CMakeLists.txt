# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
#
# Linux tests of the sockets the game uses (UdpSocket, the adapter queries, PortMapper). They talk
# to each other and to a router of their own on the loopback: nothing leaves the machine. PreRTS.h
# next to the test stands in for the engine header, so the sources build without the engine.
add_executable(NetworkTests
	NetworkTests.cpp
	${SHARED_GAMEENGINE_DIR}/GameNetwork/PortMapper.cpp
	${SHARED_GAMEENGINE_DIR}/GameNetwork/PosixNetwork.cpp
	${SHARED_GAMEENGINE_DIR}/GameNetwork/SecuritySoftware.cpp
	${SHARED_GAMEENGINE_DIR}/GameNetwork/UdpSocket.cpp
	${SHARED_GAMEENGINE_DIR}/GameNetwork/UdpSocketPosix.cpp
)

# this folder first: its PreRTS.h replaces the engine's
target_include_directories(NetworkTests BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(NetworkTests PRIVATE
	${SHARED_GAMEENGINE_DIR}
	${SHARED_ENGINE_DIR}
	${SHARED_CORE_DIR}
	${SHARED_CORE_DIR}/WWLib
)

find_package(Threads REQUIRED)
target_link_libraries(NetworkTests PRIVATE EngineCore Threads::Threads)

add_test(NAME NetworkTests COMMAND NetworkTests)
