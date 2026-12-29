#!/bin/bash
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
# Vulkan headers (Khronos), volk (header version) and the Vulkan Memory Allocator (one header) for the
# Linux builds without vcpkg: MinGW build of the game (tools/wine/build_game.sh) and syntax check (tools/syntaxcheck).
# Same revision as the vcpkg ports (vulkan-headers and volk 1.4.357.0, vulkan-memory-allocator 3.4.0); all
# public (Apache-2.0/MIT, MIT, MIT).
#
# Usage:   tools/vulkan/header_holen.sh <work dir>
# Result: <work dir>/Vulkan-Headers/include, <work dir>/volk (volk.h, volk.c) and
# <work dir>/VulkanMemoryAllocator/include (vk_mem_alloc.h). A second call is a no-op.
set -u
VK_TAG=vulkan-sdk-1.4.357.0
ZIEL="${1:?Usage: header_holen.sh <work dir>}"
mkdir -p "$ZIEL" || exit 1
VMA_TAG=v3.4.0
holen() { # <folder> <repo> <tag>
	[ -f "$ZIEL/$1/.stand-$3" ] && return 0
	rm -rf "$ZIEL/$1"
	git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "https://github.com/$2.git" "$ZIEL/$1" \
		&& touch "$ZIEL/$1/.stand-$3" || { echo "Cloning $2 ($3) failed"; return 1; }
}
holen Vulkan-Headers KhronosGroup/Vulkan-Headers "$VK_TAG" || exit 1
holen volk zeux/volk "$VK_TAG" || exit 1
holen VulkanMemoryAllocator GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator "$VMA_TAG" || exit 1
