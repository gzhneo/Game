# The renderer of the builds other than Windows run for real and without game data: SDL window, Vulkan device
# layer, shaders compiled with libdxcompiler.so, texture, triangle, text, resize and read back
# (LinuxRenderTests.cpp). Under X11 in a virtual X server and on the offscreen driver of SDL; needs a Vulkan
# driver (Mesa lavapipe is enough) and the validation layer, whose messages fail the test.
add_executable(LinuxRenderTests
	LinuxRenderTests.cpp
	${SHARED_CODE_DIR}/Tests/RenderUnitTests/RenderUnitTestStubs.cpp	# memory pool glue and DebugCrash without GameEngine
	${SHARED_PLATFORM_DIR}/SdlDevice/Common/SdlAppWindow.cpp
	${SHARED_PLATFORM_DIR}/SdlDevice/Common/SdlRenderWindow.cpp
	${SHARED_PLATFORM_DIR}/SdlDevice/Common/SdlSystem.cpp
	${SHARED_PLATFORM_DIR}/SdlDevice/Common/SdlWindow.cpp
)
target_include_directories(LinuxRenderTests PRIVATE
	${SHARED_PLATFORM_DIR}
	${SHARED_GAMEENGINE_DIR}
	${SHARED_ENGINE_DIR}
	${SHARED_LIB_INCLUDE}
	${SHARED_CORE_DIR}
)
target_link_libraries(LinuxRenderTests PRIVATE WW3D2 EngineCore SDL3::SDL3 ${CMAKE_DL_LIBS})
# The renderer loads the shader compiler from the folder of the program.
add_custom_command(TARGET LinuxRenderTests POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GZH_DXC_LIBRARY}" "$<TARGET_FILE_DIR:LinuxRenderTests>")

set(_args --shaders "${SHARED_DATA_DIR}/Shaders")
add_test(NAME LinuxRenderTests_offscreen
	COMMAND LinuxRenderTests --driver offscreen ${_args} --work "${CMAKE_CURRENT_BINARY_DIR}/offscreen")
set(_tests LinuxRenderTests_offscreen)
find_program(XVFB_RUN xvfb-run)
if(XVFB_RUN)
	add_test(NAME LinuxRenderTests_x11
		COMMAND ${XVFB_RUN} -a $<TARGET_FILE:LinuxRenderTests> --driver x11 ${_args} --work "${CMAKE_CURRENT_BINARY_DIR}/x11")
	list(APPEND _tests LinuxRenderTests_x11)
else()
	message(WARNING "LinuxRenderTests: xvfb-run missing, the X11 run is left out")
endif()
set_tests_properties(${_tests} PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "Vulkan-Validation|Validation Error")
