# Tests of the SDL window package (Code/Platform/SdlDevice) without renderer and game data: window,
# events to the engine's input structures, cursor files, clipboard, monitors, message boxes, Vulkan
# surface. One run per video driver: dummy, offscreen, and X11 in a virtual X server if xvfb-run and
# xdotool are there.
set(_sdldir "${SHARED_PLATFORM_DIR}/SdlDevice")
add_executable(SdlDeviceTests
	SdlDeviceTests.cpp
	${_sdldir}/Common/SdlAppWindow.cpp
	${_sdldir}/Common/SdlProgram.cpp
	${_sdldir}/Common/SdlSystem.cpp
	${_sdldir}/Common/SdlWindow.cpp
	${_sdldir}/GameClient/SdlCursorFile.cpp
	${_sdldir}/GameClient/SdlEvents.cpp
	${_sdldir}/GameClient/SdlKeyQueue.cpp
	${_sdldir}/GameClient/SdlMouseQueue.cpp
	${_sdldir}/GameClient/SdlTextSession.cpp
	${_sdldir}/GameClient/SdlWindowCalls.cpp
)
target_include_directories(SdlDeviceTests PRIVATE
	${SHARED_PLATFORM_DIR}
	${SHARED_GAMEENGINE_DIR}
	${SHARED_ENGINE_DIR}
	${SHARED_LIB_INCLUDE}
	${SHARED_CORE_DIR}
	${SHARED_CORE_DIR}/WWLib
	${SHARED_CORE_DIR}/WWDebug
	${SHARED_CORE_DIR}/WWMath
	${SHARED_RENDERER_DIR}
)
find_package(Vulkan REQUIRED)
target_link_libraries(SdlDeviceTests PRIVATE SDL3::SDL3 Vulkan::Headers ${CMAKE_DL_LIBS})

# A test that hangs (a dialog nobody answers) fails after the time limit.
foreach(_driver dummy offscreen)
	add_test(NAME SdlDeviceTests_${_driver} COMMAND SdlDeviceTests --driver ${_driver})
	set_tests_properties(SdlDeviceTests_${_driver} PROPERTIES TIMEOUT 60)
endforeach()
find_program(XVFB_RUN xvfb-run)
find_program(XDOTOOL xdotool)
if(XVFB_RUN AND XDOTOOL)
	add_test(NAME SdlDeviceTests_x11 COMMAND ${XVFB_RUN} -a $<TARGET_FILE:SdlDeviceTests> --driver x11)
	set_tests_properties(SdlDeviceTests_x11 PROPERTIES TIMEOUT 60)
else()
	message(WARNING "SdlDeviceTests: xvfb-run or xdotool missing, the X11 run is left out")
endif()
