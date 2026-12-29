# The game executable: GZHNeo.exe for Generals, GZHNeoZH.exe for Zero Hour (GAME_EXE_NAME).
# Included per game via Code/Games/GameTargets.cmake, binary folder <Build>/<Game>/Code/Main. Only the
# program icon Generals.ico differs per game (GAME_SPIEL_DIR). Apart from WinMain.cpp, CpuCheck.cpp
# and RTS.RC all code comes from the engine libraries. WinMain.cpp picks the game mutex by edition.
if(NOT WIN32)
	# Linux: PosixMain.cpp and PosixCpuCheck.cpp instead of WinMain.cpp and CpuCheck.cpp. GZH_NULL_MEDIA
	# builds without sound and video.
	add_executable(${GAME_EXE_NAME}
		PosixMain.cpp
		PosixCpuCheck.cpp
	)
	# The check runs on processors without AVX2 and must not contain such instructions itself.
	set_source_files_properties(PosixCpuCheck.cpp PROPERTIES COMPILE_OPTIONS "-mno-avx")
	if(GZH_NULL_MEDIA)
		target_compile_definitions(${GAME_EXE_NAME} PRIVATE GZH_NULL_MEDIA)
	endif()
	target_compile_options(${GAME_EXE_NAME} PRIVATE ${ENGINE_STRICT_OPTIONS})
	target_include_directories(${GAME_EXE_NAME} PRIVATE
		${SHARED_PLATFORM_DIR}
		${SHARED_GAMEENGINE_DIR}
		${SHARED_ENGINE_DIR}
		${SHARED_LIB_INCLUDE}
		${SHARED_CORE_DIR}
		${SHARED_RENDERER_DIR}
		${SHARED_CORE_DIR}/WWLib
		${SHARED_CORE_DIR}/WWDebug
		${SHARED_CORE_DIR}/WWMath
	)
	find_package(SDL3 3.4 REQUIRED CONFIG HINTS /opt/sdl3-3.4.22)
	# The engine and device libraries refer to each other; the GNU linkers search a library only once
	# unless the libraries are grouped.
	target_link_libraries(${GAME_EXE_NAME} PRIVATE
		GameEdition${GAME_SUFFIX}
		"$<LINK_GROUP:RESCAN,GameEngineDevice,GameEngineGameNetwork,GameEngineGameLogic,GameEngineGameClient,GameEngineCommon>"
		SDL3::SDL3
		${CMAKE_DL_LIBS}
	)
	# The renderer loads the shader compiler from the folder of the program.
	add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GZH_DXC_LIBRARY}" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>")
	include("${CMAKE_CURRENT_SOURCE_DIR}/GameData.cmake")
	install(FILES "${GZH_DXC_LIBRARY}" DESTINATION ${GAME_INSTALL_DIR})
	return()
endif()

add_executable(${GAME_EXE_NAME} WIN32
	WinMain.cpp
	CpuCheck.cpp
	RTS.RC
)

# CpuCheck.cpp checks for AVX2 via init_seg(compiler) before all other global constructors and
# exits with a message otherwise. The file itself must not contain AVX2 code; /arch:SSE2 comes
# after the global /arch:AVX2 on the command line and therefore wins.
set_source_files_properties(CpuCheck.cpp PROPERTIES COMPILE_OPTIONS "/arch:SSE2")
# Game name in the title of the AVX2 message in CpuCheck.cpp, per game (the file must not include
# project headers, not even Common/GameEdition.h).
target_compile_definitions(${GAME_EXE_NAME} PRIVATE "GAME_EDITION_NAME=\"${GAME_EDITION_NAME}\""
	"GAME_FILE_DESCRIPTION=\"GZH Neo - ${GAME_EDITION_NAME}\"" "GAME_EXE_FILE=\"${GAME_EXE_NAME}.exe\"")

# /EHa for this program only. WinMain.cpp installs _set_se_translator( DumpExceptionInfo ) to turn
# structured exceptions (access violations etc.) into C++ exceptions; under the global /EHsc the
# translator is never called (warning C4535). Target options come after directory options and CMake
# maps both to the ExceptionHandling property, so the .vcxproj ends up with Async only.
# Not for the engine libraries: /EHa adds cleanup code around non-C++ exceptions there for no benefit.
# /EHa for _set_se_translator; /W4 /WX like the engine libraries.
target_compile_options(${GAME_EXE_NAME} PRIVATE /EHa ${ENGINE_STRICT_OPTIONS} /WX)

# No FFmpeg include path here: FFmpegVideoPlayer.h and VideoDevice/FFmpeg/FFmpegFile.h forward-declare the
# FFmpeg types they expose. Platform/CMakeLists.txt has its own find_package(FFMPEG)
# for the .cpp files that use these types.
target_include_directories(${GAME_EXE_NAME} PRIVATE
	${SHARED_GAMEENGINE_DIR}
	${SHARED_ENGINE_DIR}
	${SHARED_LIB_INCLUDE}
	${SHARED_CORE_DIR}
	${SHARED_RENDERER_DIR}
	${SHARED_CORE_DIR}/WWLib
	${SHARED_CORE_DIR}/WWDebug
	${SHARED_CORE_DIR}/WWMath
	${SHARED_RENDERER_DIR}/WW3D2
	${WW3D2_SCENE_DIRS}
	# RTS.RC includes "Generals.ico" from the per-game folder. The resource compiler searches the
	# same paths as #include; there are no C++ headers in that folder.
	${GAME_SPIEL_DIR}
)

# D3D11, FFmpeg and XAudio2 are linked inside WW3D2/GameEngineDevice and come in transitively.
# The remaining Windows system libraries match the original RTS.dsp.
target_link_libraries(${GAME_EXE_NAME} PRIVATE
	GameEngineDevice
	GameEdition${GAME_SUFFIX}	# selects the game of this executable
	winmm
	dsound
	ws2_32	# network (Transport)
	imm32
	ole32
	oleaut32
	uuid
	shell32
	comdlg32
	advapi32
	gdi32
	user32
	kernel32
	winspool
	odbc32
	odbccp32
)

# The ASan build (preset x64-asan) needs the ASan runtime next to the exe.
if(ENABLE_ASAN)
	get_filename_component(_asanBinDir "${CMAKE_CXX_COMPILER}" DIRECTORY)
	set(_asanDll "${_asanBinDir}/clang_rt.asan_dynamic-x86_64.dll")
	if(EXISTS "${_asanDll}")
		add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_asanDll}" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>")
	else()
		message(WARNING "ASan runtime not found: ${_asanDll} -- copy it next to the executable before starting.")
	endif()
endif()

# RTS.RC embeds a complete manifest (RTS.manifest: DPI awareness, supportedOS up to Windows 11,
# longPathAware, asInvoker). /MANIFEST:NO stops the linker from generating its own, which would
# share resource ID 1 (CREATEPROCESS_MANIFEST_RESOURCE_ID) and fail as a duplicate.
target_link_options(${GAME_EXE_NAME} PRIVATE /MANIFEST:NO)

# vcpkg copies its runtime DLLs (FFmpeg, ZLib, DirectXTex) next to the exe itself with the
# Visual Studio generator (VCPKG_APPLOCAL_DEPS).
#
# The Vulkan renderer loads the shader compiler at runtime (vulkandxc.cpp), so vcpkg does not see it
# as a dependency: dxcompiler.dll is copied explicitly. dxil.dll only signs DXIL and is not needed for
# SPIR-V.
if(GZH_RENDER_VULKAN)
	add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Microsoft::DirectXShaderCompiler>" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>"
	)
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/GameData.cmake")

# The DLLs next to the built exe (FFmpeg, ZLib, DirectXTex from vcpkg, dxcompiler.dll). Collected at install time
# with a flat glob: install(DIRECTORY) would walk into the Data and ZH_Generals junctions.
install(CODE "
	file(GLOB _gzh_dlls \"$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/*.dll\")
	if(NOT _gzh_dlls)
		message(FATAL_ERROR \"no DLLs next to ${GAME_EXE_NAME} -- build the configuration first\")
	endif()
	file(INSTALL \${_gzh_dlls} DESTINATION \"\${CMAKE_INSTALL_PREFIX}/${GAME_INSTALL_DIR}\")
")
install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION ${GAME_INSTALL_DIR})
