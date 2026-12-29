# Tests of the software mixer (Code/Platform/SoftwareAudio): it mixes into memory, no sound device.
add_executable(SoftwareAudioTests
	SoftwareAudioTests.cpp
)
target_compile_options(SoftwareAudioTests PRIVATE ${ENGINE_STRICT_OPTIONS})
target_link_libraries(SoftwareAudioTests PRIVATE SoftwareAudio)

add_test(NAME SoftwareAudioTests COMMAND SoftwareAudioTests)
set_tests_properties(SoftwareAudioTests PROPERTIES TIMEOUT 120)
