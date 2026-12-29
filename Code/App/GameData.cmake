# What every game program has beside it on every platform: shaders, the project's data, the install rules and the
# links to the game data. Included by CMakeLists.txt after the target ${GAME_EXE_NAME} exists.

# The HLSL shaders from Data/Shaders are copied to Shaders/ next to the exe; the D3D11 backend
# loads "shaders\\sm4\\<name>.ps.hlsl" from the local file system.
# The copies below only add files. A renamed or removed one would stay in existing build folders and be
# loaded there (every free content folder is), so what the source no longer has goes first.
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} "-DSOURCE=${SHARED_DATA_DIR}" "-DTARGET=$<TARGET_FILE_DIR:${GAME_EXE_NAME}>"
		-P "${CMAKE_SOURCE_DIR}/cmake/RemoveStaleData.cmake"
	VERBATIM
)
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHARED_DATA_DIR}/Shaders" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/Shaders"
)

# Project game data (detail levels in GameLODOverride.ini, see GameLOD.cpp) goes to its own folder
# ProjectData next to the exe, apart from EA's Data: Data is a junction into the shared asset
# folder, so writing there would modify the assets, and creating it as a real folder would keep
# LinkAssets from placing the junction.
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHARED_DATA_DIR}/INI" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/INI"
)
# Texts the project adds to the game (Data/Text/<language>.str, see GameTextManager::loadProjectStrings).
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHARED_DATA_DIR}/Text" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Text"
)
# Rendezvous servers shipped with the game (Data/Network/Rendezvous.txt, see GameLobby::loadServers).
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHARED_DATA_DIR}/Network" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Network"
)
# Terrain detail textures from CC0 photo scans (Data/Textures/BodenDetail), loaded by the D3D11
# backend from ProjectData/Textures/BodenDetail.
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${SHARED_DATA_DIR}/Textures" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Textures"
)

# Free content packages (Data/FreierBoden, Data/FreieStrassen, Data/BaeumeFrei, CC0) go to ProjectData/Inhalt; the
# game loads every folder there above the texture package (ArchiveFileSystem::loadFreeContent, -freeContent ea switches it off). Only
# changed files are copied, the packages are large; the tier folder of an older copy is removed (the package now
# holds its highest version with a manifest).
add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Inhalt/FreieStrassen/Texturstufen"
	COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${SHARED_DATA_DIR}/FreierBoden" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Inhalt/FreierBoden"
	COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${SHARED_DATA_DIR}/FreieStrassen" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Inhalt/FreieStrassen"
	COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${SHARED_DATA_DIR}/BaeumeFrei" "$<TARGET_FILE_DIR:${GAME_EXE_NAME}>/ProjectData/Inhalt/BaeumeFrei"
)

# Install (root CMakeLists.txt): <prefix>/Generals or <prefix>/ZeroHour with everything the game needs next to
# the exe except EA's game data.
string(REPLACE " " "" GAME_INSTALL_DIR "${GAME_EDITION_NAME}")
install(TARGETS ${GAME_EXE_NAME} RUNTIME DESTINATION ${GAME_INSTALL_DIR})
install(DIRECTORY "${SHARED_DATA_DIR}/Shaders" DESTINATION ${GAME_INSTALL_DIR})
install(DIRECTORY "${SHARED_DATA_DIR}/INI" "${SHARED_DATA_DIR}/Text" "${SHARED_DATA_DIR}/Network" "${SHARED_DATA_DIR}/Textures"
	DESTINATION ${GAME_INSTALL_DIR}/ProjectData)
if(GZH_INSTALL_FREE_CONTENT)
	install(DIRECTORY "${SHARED_DATA_DIR}/FreierBoden" "${SHARED_DATA_DIR}/FreieStrassen" "${SHARED_DATA_DIR}/BaeumeFrei"
		DESTINATION ${GAME_INSTALL_DIR}/ProjectData/Inhalt)
endif()

# Game assets: after each build cmake/LinkAssets.cmake links missing .big archives, extra files,
# Data and (Zero Hour only) ZH_Generals from GAME_ASSETS_DIR into the exe folder (cache variable
# GENERALS_ASSETS_DIR or GENERALSZH_ASSETS_DIR). Without a folder the step is left out and the exe
# needs the game data by other means; a folder that does not exist yet only warns at build time.
if(GAME_ASSETS_DIR)
	add_custom_command(TARGET ${GAME_EXE_NAME} POST_BUILD
		COMMAND ${CMAKE_COMMAND} "-DASSETS_DIR=${GAME_ASSETS_DIR}" -DTARGET_DIR=$<TARGET_FILE_DIR:${GAME_EXE_NAME}> -P ${CMAKE_SOURCE_DIR}/cmake/LinkAssets.cmake
		VERBATIM
	)
else()
	message(WARNING "${GAME_EXE_NAME}: no asset folder set (GENERALS_ASSETS_DIR / GENERALSZH_ASSETS_DIR or the "
		"environment variables GZH_ASSETS_GENERALS / GZH_ASSETS_ZH); the build does not link game data next to the exe.")
endif()
