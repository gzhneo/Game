/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// vulkanrequirements.cpp -- see vulkanrequirements.h.

#include "vulkanrequirements.h"
#include "WW3D2/Common/gpuadapter.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

// Version layout of VK_MAKE_API_VERSION: variant 3 bits, major 7, minor 10, patch 12.
constexpr unsigned Major(unsigned v) { return (v >> 22) & 0x7Fu; }
constexpr unsigned Minor(unsigned v) { return (v >> 12) & 0x3FFu; }
constexpr unsigned Patch(unsigned v) { return v & 0xFFFu; }

const char* const MISSING_NAMES[VULKAN_MISSING_COUNT] = {
	"Vulkan 1.3",
	"VK_KHR_swapchain",
	"graphics queue with window presentation",
	"dynamicRendering",
	"synchronization2",
	"tessellationShader",
	"samplerAnisotropy",
	"textureCompressionBC",
	"depthClamp",
	"depthBiasClamp",
	"B8G8R8A8_UNORM render target",
	"depth/stencil format D24S8 or D32S8",
};

const char* const RT_MISSING_NAMES[VULKAN_RT_MISSING_COUNT] = {
	"VK_KHR_acceleration_structure",
	"VK_KHR_ray_query",
	"VK_KHR_deferred_host_operations",
	"bufferDeviceAddress",
	"accelerationStructure",
	"rayQuery",
};

// Higher is preferred.
int Type_Rank(int type)
{
	switch (type) {
	case VULKAN_DEVICE_DISCRETE:	return 4;
	case VULKAN_DEVICE_INTEGRATED:	return 3;
	case VULKAN_DEVICE_VIRTUAL:		return 2;
	case VULKAN_DEVICE_CPU:			return 0;
	default:						return 1;
	}
}

}  // namespace

unsigned Vulkan_Missing_Requirements(const VulkanDeviceInfo& d)
{
	unsigned missing = 0;
	if (Major(d.api_version) < 1 || (Major(d.api_version) == 1 && Minor(d.api_version) < 3))
		missing |= VULKAN_MISSING_API_1_3;
	if (!d.swapchain)			missing |= VULKAN_MISSING_SWAPCHAIN;
	if (!d.present)				missing |= VULKAN_MISSING_PRESENT;
	if (!d.dynamic_rendering)	missing |= VULKAN_MISSING_DYNAMIC_RENDERING;
	if (!d.synchronization2)	missing |= VULKAN_MISSING_SYNCHRONIZATION2;
	if (!d.tessellation)		missing |= VULKAN_MISSING_TESSELLATION;
	if (!d.anisotropy)			missing |= VULKAN_MISSING_ANISOTROPY;
	if (!d.bc_textures)			missing |= VULKAN_MISSING_BC_TEXTURES;
	if (!d.depth_clamp)			missing |= VULKAN_MISSING_DEPTH_CLAMP;
	if (!d.depth_bias_clamp)	missing |= VULKAN_MISSING_DEPTH_BIAS_CLAMP;
	if (!d.bgra_target)			missing |= VULKAN_MISSING_BGRA_TARGET;
	if (!d.depth_d24s8 && !d.depth_d32s8) missing |= VULKAN_MISSING_DEPTH_STENCIL;
	return missing;
}

void Vulkan_Describe_Missing(unsigned missing, char* text, unsigned size)
{
	if (!text || size == 0) return;
	text[0] = 0;
	size_t used = 0;
	for (unsigned bit = 0; bit < VULKAN_MISSING_COUNT; ++bit) {
		if (!(missing & (1u << bit))) continue;
		const int n = std::snprintf(text + used, size - used, "%s%s", used ? ", " : "", MISSING_NAMES[bit]);
		if (n < 0 || used + static_cast<size_t>(n) >= size) {
			text[size - 1] = 0;
			return;
		}
		used += static_cast<size_t>(n);
	}
}

unsigned Vulkan_Missing_Ray_Tracing(const VulkanDeviceInfo& d)
{
	unsigned missing = 0;
	if (!d.rt_acceleration_structure_ext)	missing |= VULKAN_RT_MISSING_ACCELERATION_STRUCTURE_EXT;
	if (!d.rt_ray_query_ext)				missing |= VULKAN_RT_MISSING_RAY_QUERY_EXT;
	if (!d.rt_deferred_host_ext)			missing |= VULKAN_RT_MISSING_DEFERRED_HOST_EXT;
	if (!d.rt_buffer_device_address)		missing |= VULKAN_RT_MISSING_BUFFER_DEVICE_ADDRESS;
	if (!d.rt_acceleration_structure)		missing |= VULKAN_RT_MISSING_ACCELERATION_STRUCTURE;
	if (!d.rt_ray_query)					missing |= VULKAN_RT_MISSING_RAY_QUERY;
	return missing;
}

void Vulkan_Describe_Ray_Tracing(unsigned missing, char* text, unsigned size)
{
	if (!text || size == 0) return;
	text[0] = 0;
	if (!missing) return;
	size_t used = static_cast<size_t>(std::snprintf(text, size, "ray tracing: missing "));
	if (used >= size) { text[size - 1] = 0; return; }
	bool first = true;
	for (unsigned bit = 0; bit < VULKAN_RT_MISSING_COUNT; ++bit) {
		if (!(missing & (1u << bit))) continue;
		const int n = std::snprintf(text + used, size - used, "%s%s", first ? "" : ", ", RT_MISSING_NAMES[bit]);
		if (n < 0 || used + static_cast<size_t>(n) >= size) {
			text[size - 1] = 0;
			return;
		}
		used += static_cast<size_t>(n);
		first = false;
	}
}

bool Vulkan_Is_Ray_Query_Macro(const char* name)
{
	if (!name) return false;
	const size_t length = std::strlen(name);
	static const char PREFIX[] = "RAYQUERY";
	static const char SUFFIX[] = "_RAYQUERY";
	if (length >= sizeof(PREFIX) - 1 && std::strncmp(name, PREFIX, sizeof(PREFIX) - 1) == 0) return true;
	return length >= sizeof(SUFFIX) - 1 && std::strcmp(name + length - (sizeof(SUFFIX) - 1), SUFFIX) == 0;
}

int Vulkan_Choose_Device(const VulkanDeviceInfo* devices, unsigned count)
{
	int best = -1;
	for (unsigned i = 0; i < count; ++i) {
		const VulkanDeviceInfo& d = devices[i];
		if (Vulkan_Missing_Requirements(d) != 0) continue;
		if (best < 0) { best = static_cast<int>(i); continue; }
		const VulkanDeviceInfo& b = devices[best];
		const int rank = Type_Rank(d.type), best_rank = Type_Rank(b.type);
		if (rank > best_rank || (rank == best_rank && d.local_memory > b.local_memory))
			best = static_cast<int>(i);
	}
	return best;
}

int Vulkan_Choose_Device_Preferred(const VulkanDeviceInfo* devices, unsigned count, const char* choice)
{
	if (choice && *choice && devices && count) {
		std::vector<GpuAdapter::Candidate> candidates;
		for (unsigned i = 0; i < count; ++i)
			candidates.push_back({ devices[i].vendor_id, devices[i].device_id, devices[i].name });
		const int wanted = GpuAdapter::Choose(choice, candidates.data(), count);
		if (wanted >= 0 && Vulkan_Missing_Requirements(devices[wanted]) == 0) return wanted;
	}
	return Vulkan_Choose_Device(devices, count);
}

const char* Vulkan_Device_Type_Name(int type)
{
	switch (type) {
	case VULKAN_DEVICE_INTEGRATED:	return "integrated";
	case VULKAN_DEVICE_DISCRETE:	return "discrete";
	case VULKAN_DEVICE_VIRTUAL:		return "virtual";
	case VULKAN_DEVICE_CPU:			return "cpu";
	default:						return "other";
	}
}

void Vulkan_Version_Text(unsigned version, char* text, unsigned size)
{
	if (!text || size == 0) return;
	std::snprintf(text, size, "%u.%u.%u", Major(version), Minor(version), Patch(version));
}
