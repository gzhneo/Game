# Removes from a game's exe folder what the copy steps of Code/App/CMakeLists.txt put there in an earlier
# build and Data/ no longer has.
#
#   cmake -DSOURCE=<repository>/Data -DTARGET=<exe folder> -P RemoveStaleData.cmake
#
# Only files inside the copied folders; links are not followed (Data next to the exe is a junction into
# the game assets and is not touched). Unknown folders under ProjectData/Inhalt are only named: somebody
# may have put them there on purpose.

cmake_minimum_required(VERSION 3.20)

if(NOT IS_DIRECTORY "${SOURCE}" OR NOT TARGET)
	message(FATAL_ERROR "RemoveStaleData: SOURCE and TARGET are needed")
endif()

function(remove_stale source target)
	if(NOT IS_DIRECTORY "${target}" OR IS_SYMLINK "${target}" OR NOT IS_DIRECTORY "${source}")
		return()
	endif()
	file(GLOB_RECURSE files LIST_DIRECTORIES false RELATIVE "${target}" "${target}/*")
	foreach(file IN LISTS files)
		if(NOT EXISTS "${source}/${file}")
			message(STATUS "Removing stale ${target}/${file}")
			file(REMOVE "${target}/${file}")
		endif()
	endforeach()
endfunction()

remove_stale("${SOURCE}/Shaders" "${TARGET}/Shaders")
foreach(folder INI Text Network Textures)
	remove_stale("${SOURCE}/${folder}" "${TARGET}/ProjectData/${folder}")
endforeach()

set(packages FreierBoden FreieStrassen BaeumeFrei)
foreach(package IN LISTS packages)
	remove_stale("${SOURCE}/${package}" "${TARGET}/ProjectData/Inhalt/${package}")
endforeach()
file(GLOB present LIST_DIRECTORIES true RELATIVE "${TARGET}/ProjectData/Inhalt" "${TARGET}/ProjectData/Inhalt/*")
foreach(folder IN LISTS present)
	if(NOT folder IN_LIST packages)
		message(STATUS "Note: ${TARGET}/ProjectData/Inhalt/${folder} is no package of this source tree, but the game loads it")
	endif()
endforeach()
