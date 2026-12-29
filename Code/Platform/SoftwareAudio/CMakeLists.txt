# The software mixer behind the XAudio2 and X3DAudio interfaces the game uses (compat/), for the platforms
# other than Windows. No engine and no SDL: the SDL output (SdlAudioOutput.cpp) is part of GameEngineDevice.
find_package(Threads REQUIRED)
add_library(SoftwareAudio STATIC
	SoftwareAudio.cpp
	X3DAudio.cpp
)
target_include_directories(SoftwareAudio PUBLIC
	${CMAKE_CURRENT_SOURCE_DIR}
	${CMAKE_CURRENT_SOURCE_DIR}/compat
	${SHARED_LIB_INCLUDE}
)
target_compile_options(SoftwareAudio PRIVATE ${ENGINE_STRICT_OPTIONS})
target_link_libraries(SoftwareAudio PUBLIC Threads::Threads)
