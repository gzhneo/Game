# What WW3D2 and GameEngineDevice need on Linux beyond the compiler: SDL 3, DirectXTex with DirectXMath and
# DirectX-Headers, the Vulkan headers with volk and the memory allocator, the DirectX Shader Compiler as
# libdxcompiler.so, FreeType and fontconfig. tools/linux_einrichten.sh installs them at the default places.
# Sets GZH_LINUX_RENDERER_MISSING to the names of what was not found (empty: all there).

set(GZH_DIRECTXTEX_PREFIX "/opt/directxtex-oct2025" CACHE PATH "DirectXTex, DirectXMath and DirectX-Headers (Linux)")
set(GZH_VKDEPS_PREFIX "/opt/vulkan-deps-1.4.357.0" CACHE PATH "Vulkan-Headers, volk and Vulkan Memory Allocator sources (Linux)")
set(GZH_DXC_LIBRARY_PREFIX "/opt/dxcompiler-linux-1.9.2602.24" CACHE PATH "DirectX Shader Compiler release for Linux")
set(GZH_DXC_LIBRARY "${GZH_DXC_LIBRARY_PREFIX}/lib/libdxcompiler.so")

set(GZH_LINUX_RENDERER_MISSING "")
find_package(SDL3 3.4 CONFIG QUIET HINTS /opt/sdl3-3.4.22)
if(NOT SDL3_FOUND)
	list(APPEND GZH_LINUX_RENDERER_MISSING "SDL 3.4")
endif()
# Its configuration looks for DirectX-Headers and DirectXMath, which lie beside it.
list(APPEND CMAKE_PREFIX_PATH "${GZH_DIRECTXTEX_PREFIX}")
find_package(directxtex CONFIG QUIET)
if(NOT directxtex_FOUND)
	list(APPEND GZH_LINUX_RENDERER_MISSING "DirectXTex")
endif()
foreach(_header
		"${GZH_VKDEPS_PREFIX}/Vulkan-Headers/include/vulkan/vulkan.h"
		"${GZH_VKDEPS_PREFIX}/volk/volk.h"
		"${GZH_VKDEPS_PREFIX}/VulkanMemoryAllocator/include/vk_mem_alloc.h")
	if(NOT EXISTS "${_header}")
		list(APPEND GZH_LINUX_RENDERER_MISSING "${_header}")
	endif()
endforeach()
if(NOT EXISTS "${GZH_DXC_LIBRARY}")
	list(APPEND GZH_LINUX_RENDERER_MISSING "libdxcompiler.so")
endif()
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
	pkg_check_modules(GZH_FONT QUIET IMPORTED_TARGET GLOBAL freetype2 fontconfig)
endif()
if(NOT GZH_FONT_FOUND)
	list(APPEND GZH_LINUX_RENDERER_MISSING "FreeType and fontconfig (libfreetype-dev, libfontconfig-dev)")
endif()
