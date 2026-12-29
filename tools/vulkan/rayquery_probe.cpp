/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rayquery_probe.cpp -- proves that HLSL with RayQuery, translated by DXC with the switches of the
// game shaders (shader_spirv.py, profile ps_6_5), runs in a Vulkan device under the validation layer.
//
// Builds a bottom-level structure from one triangle and a top-level structure with one instance
// (translation, instance mask 0x01), then draws a full screen pass into a 64x64 target whose pixel
// shader shoots one ray per pixel (top-level structure at binding 48, set 0; ray mask in b0). Reads
// the target back and checks: pixels under the translated triangle hit, the others free; with ray
// mask 0x02 every pixel is free. Any message of the validation layer is an error.
//
// Build:  g++ -std=c++20 -O1 -o rayquery_probe tools/vulkan/rayquery_probe.cpp -lvulkan
// Usage:  rayquery_probe <folder with the *.spv of shader_spirv.py --out>
// Exit:   0 ok ("rayquery probe ok"), 1 failed, 2 no Vulkan instance, device or validation layer,
//         3 skipped, the device does not offer ray queries ("rayquery probe skipped (<reason>)").

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr int kExitFailed = 1;
constexpr int kExitNoVulkan = 2;
constexpr int kExitSkipped = 3;
constexpr uint32_t kSize = 64;
constexpr uint32_t kTlasBinding = 48;

int g_messages = 0;

VKAPI_ATTR VkBool32 VKAPI_CALL On_Message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
	VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
	if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
		++g_messages;
		std::printf("   %s: %s\n", severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "validation error" : "validation warning",
			data && data->pMessage ? data->pMessage : "?");
	}
	return VK_FALSE;
}

int Fail(const char* what, VkResult result = VK_SUCCESS)
{
	if (result != VK_SUCCESS) std::printf("rayquery probe FAILED: %s (VkResult %d)\n", what, static_cast<int>(result));
	else std::printf("rayquery probe FAILED: %s\n", what);
	return kExitFailed;
}

bool Has_Layer(const char* name)
{
	uint32_t count = 0;
	vkEnumerateInstanceLayerProperties(&count, nullptr);
	std::vector<VkLayerProperties> layers(count);
	vkEnumerateInstanceLayerProperties(&count, layers.data());
	return std::any_of(layers.begin(), layers.end(), [&](const VkLayerProperties& l) { return std::strcmp(l.layerName, name) == 0; });
}

std::vector<uint32_t> Read_Words(const std::filesystem::path& path)
{
	std::ifstream in(path, std::ios::binary);
	std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::vector<uint32_t> words(bytes.size() / 4);
	if (!words.empty()) std::memcpy(words.data(), bytes.data(), words.size() * 4);
	return words;
}

std::filesystem::path Find_Module(const std::filesystem::path& folder, const char* suffix)
{
	std::filesystem::path found;
	for (const auto& entry : std::filesystem::directory_iterator(folder)) {
		const std::string name = entry.path().filename().string();
		if (name.size() > std::strlen(suffix) && name.compare(name.size() - std::strlen(suffix), std::strlen(suffix), suffix) == 0) found = entry.path();
	}
	return found;
}

struct Buffer {
	VkBuffer buffer = VK_NULL_HANDLE;
	VkDeviceMemory memory = VK_NULL_HANDLE;
	VkDeviceAddress address = 0;
	void* mapped = nullptr;
};

struct Context {
	VkPhysicalDevice physical = VK_NULL_HANDLE;
	VkDevice device = VK_NULL_HANDLE;
	VkPhysicalDeviceMemoryProperties memory{};
	PFN_vkGetBufferDeviceAddress get_address = nullptr;
};

bool Create_Buffer(Context& c, VkDeviceSize size, VkBufferUsageFlags usage, bool host_visible, Buffer& out)
{
	VkBufferCreateInfo info{};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = usage;
	if (vkCreateBuffer(c.device, &info, nullptr, &out.buffer) != VK_SUCCESS) return false;
	VkMemoryRequirements req{};
	vkGetBufferMemoryRequirements(c.device, out.buffer, &req);
	const VkMemoryPropertyFlags want = host_visible ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
	                                                : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
	uint32_t type = ~0u;
	for (uint32_t i = 0; i < c.memory.memoryTypeCount; ++i) {
		if ((req.memoryTypeBits & (1u << i)) && (c.memory.memoryTypes[i].propertyFlags & want) == want) { type = i; break; }
	}
	if (type == ~0u) return false;
	VkMemoryAllocateFlagsInfo flags{};
	flags.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
	flags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
	VkMemoryAllocateInfo alloc{};
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.pNext = &flags;
	alloc.allocationSize = req.size;
	alloc.memoryTypeIndex = type;
	if (vkAllocateMemory(c.device, &alloc, nullptr, &out.memory) != VK_SUCCESS) return false;
	if (vkBindBufferMemory(c.device, out.buffer, out.memory, 0) != VK_SUCCESS) return false;
	if (host_visible && vkMapMemory(c.device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped) != VK_SUCCESS) return false;
	if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
		VkBufferDeviceAddressInfo address{};
		address.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
		address.buffer = out.buffer;
		out.address = c.get_address(c.device, &address);
	}
	return true;
}

void Destroy_Buffer(Context& c, Buffer& b)
{
	if (b.buffer) vkDestroyBuffer(c.device, b.buffer, nullptr);
	if (b.memory) vkFreeMemory(c.device, b.memory, nullptr);
	b = Buffer{};
}

bool Has_Extension(const std::vector<VkExtensionProperties>& list, const char* name)
{
	return std::any_of(list.begin(), list.end(), [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
}

bool Expect_Hit(uint32_t x, uint32_t y, bool& skip)
{
	// Triangle (0,0) (0.5,0) (0,0.5) moved by (0.25,0.25); pixel centres at (x + 0.5) / 64. The
	// hypotenuse runs through the pixel centres of x + y == 63, which are left out.
	skip = (x + y == kSize - 1);
	const float u = (x + 0.5f) / kSize, v = (y + 0.5f) / kSize;
	return u >= 0.25f && v >= 0.25f && (u - 0.25f) + (v - 0.25f) <= 0.5f;
}

}  // namespace

int main(int argc, char** argv)
{
	if (argc < 2) {
		std::fprintf(stderr, "usage: rayquery_probe <folder with *.spv>\n");
		return kExitNoVulkan;
	}
	const std::filesystem::path folder = argv[1];
	const char* layer = "VK_LAYER_KHRONOS_validation";
	if (!Has_Layer(layer)) {
		std::fprintf(stderr, "validation layer missing (package vulkan-validationlayers)\n");
		return kExitNoVulkan;
	}

	VkApplicationInfo app{};
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.pApplicationName = "rayquery_probe";
	app.apiVersion = VK_API_VERSION_1_3;
	VkDebugUtilsMessengerCreateInfoEXT messenger_info{};
	messenger_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
	messenger_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
	messenger_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
	messenger_info.pfnUserCallback = On_Message;
	const char* instance_extension = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
	VkInstanceCreateInfo instance_info{};
	instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instance_info.pNext = &messenger_info;
	instance_info.pApplicationInfo = &app;
	instance_info.enabledLayerCount = 1;
	instance_info.ppEnabledLayerNames = &layer;
	instance_info.enabledExtensionCount = 1;
	instance_info.ppEnabledExtensionNames = &instance_extension;
	VkInstance instance = VK_NULL_HANDLE;
	if (vkCreateInstance(&instance_info, nullptr, &instance) != VK_SUCCESS) {
		std::fprintf(stderr, "no Vulkan 1.3 instance\n");
		return kExitNoVulkan;
	}
	VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
	auto create_messenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
	auto destroy_messenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
	if (create_messenger) create_messenger(instance, &messenger_info, nullptr, &messenger);

	uint32_t device_count = 0;
	vkEnumeratePhysicalDevices(instance, &device_count, nullptr);
	std::vector<VkPhysicalDevice> devices(device_count);
	vkEnumeratePhysicalDevices(instance, &device_count, devices.data());
	Context c;
	VkPhysicalDeviceProperties properties{};
	for (VkPhysicalDevice d : devices) {
		vkGetPhysicalDeviceProperties(d, &properties);
		if (properties.apiVersion >= VK_API_VERSION_1_3) { c.physical = d; break; }
	}
	if (!c.physical) {
		std::fprintf(stderr, "no device with Vulkan 1.3\n");
		return kExitNoVulkan;
	}
	vkGetPhysicalDeviceMemoryProperties(c.physical, &c.memory);

	// What the device offers.
	uint32_t extension_count = 0;
	vkEnumerateDeviceExtensionProperties(c.physical, nullptr, &extension_count, nullptr);
	std::vector<VkExtensionProperties> offered(extension_count);
	vkEnumerateDeviceExtensionProperties(c.physical, nullptr, &extension_count, offered.data());
	const char* extensions[] = { VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
		VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME };
	for (const char* name : extensions) {
		if (!Has_Extension(offered, name)) {
			std::printf("rayquery probe skipped (device %s lacks %s)\n", properties.deviceName, name);
			return kExitSkipped;
		}
	}
	VkPhysicalDeviceAccelerationStructureFeaturesKHR as_features{};
	as_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
	VkPhysicalDeviceRayQueryFeaturesKHR rq_features{};
	rq_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
	VkPhysicalDeviceVulkan13Features features13{};
	features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
	VkPhysicalDeviceVulkan12Features features12{};
	features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	VkPhysicalDeviceFeatures2 features{};
	features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	features.pNext = &features12;
	features12.pNext = &features13;
	features13.pNext = &as_features;
	as_features.pNext = &rq_features;
	vkGetPhysicalDeviceFeatures2(c.physical, &features);
	if (!features12.bufferDeviceAddress) { std::printf("rayquery probe skipped (device %s lacks bufferDeviceAddress)\n", properties.deviceName); return kExitSkipped; }
	if (!as_features.accelerationStructure) { std::printf("rayquery probe skipped (device %s lacks accelerationStructure)\n", properties.deviceName); return kExitSkipped; }
	if (!rq_features.rayQuery) { std::printf("rayquery probe skipped (device %s lacks rayQuery)\n", properties.deviceName); return kExitSkipped; }
	if (!features13.dynamicRendering) return Fail("device lacks dynamicRendering");

	// Enable only what the probe needs.
	VkPhysicalDeviceAccelerationStructureFeaturesKHR as_enable{};
	as_enable.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
	as_enable.accelerationStructure = VK_TRUE;
	VkPhysicalDeviceRayQueryFeaturesKHR rq_enable{};
	rq_enable.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
	rq_enable.pNext = &as_enable;
	rq_enable.rayQuery = VK_TRUE;
	VkPhysicalDeviceVulkan13Features enable13{};
	enable13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
	enable13.pNext = &rq_enable;
	enable13.dynamicRendering = VK_TRUE;
	VkPhysicalDeviceVulkan12Features enable12{};
	enable12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	enable12.pNext = &enable13;
	enable12.bufferDeviceAddress = VK_TRUE;
	VkPhysicalDeviceFeatures2 enable{};
	enable.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	enable.pNext = &enable12;

	uint32_t family_count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(c.physical, &family_count, nullptr);
	std::vector<VkQueueFamilyProperties> families(family_count);
	vkGetPhysicalDeviceQueueFamilyProperties(c.physical, &family_count, families.data());
	uint32_t family = ~0u;
	for (uint32_t i = 0; i < family_count; ++i) {
		if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { family = i; break; }
	}
	if (family == ~0u) return Fail("no graphics queue");
	const float priority = 1.0f;
	VkDeviceQueueCreateInfo queue_info{};
	queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queue_info.queueFamilyIndex = family;
	queue_info.queueCount = 1;
	queue_info.pQueuePriorities = &priority;
	VkDeviceCreateInfo device_info{};
	device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	device_info.pNext = &enable;
	device_info.queueCreateInfoCount = 1;
	device_info.pQueueCreateInfos = &queue_info;
	device_info.enabledExtensionCount = static_cast<uint32_t>(std::size(extensions));
	device_info.ppEnabledExtensionNames = extensions;
	VkResult result = vkCreateDevice(c.physical, &device_info, nullptr, &c.device);
	if (result != VK_SUCCESS) return Fail("vkCreateDevice", result);
	VkDevice device = c.device;
	VkQueue queue = VK_NULL_HANDLE;
	vkGetDeviceQueue(device, family, 0, &queue);

	c.get_address = reinterpret_cast<PFN_vkGetBufferDeviceAddress>(vkGetDeviceProcAddr(device, "vkGetBufferDeviceAddress"));
	auto create_as = reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>(vkGetDeviceProcAddr(device, "vkCreateAccelerationStructureKHR"));
	auto destroy_as = reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>(vkGetDeviceProcAddr(device, "vkDestroyAccelerationStructureKHR"));
	auto get_sizes = reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>(vkGetDeviceProcAddr(device, "vkGetAccelerationStructureBuildSizesKHR"));
	auto build_as = reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>(vkGetDeviceProcAddr(device, "vkCmdBuildAccelerationStructuresKHR"));
	auto get_as_address = reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>(vkGetDeviceProcAddr(device, "vkGetAccelerationStructureDeviceAddressKHR"));
	auto begin_rendering = reinterpret_cast<PFN_vkCmdBeginRendering>(vkGetDeviceProcAddr(device, "vkCmdBeginRendering"));
	auto end_rendering = reinterpret_cast<PFN_vkCmdEndRendering>(vkGetDeviceProcAddr(device, "vkCmdEndRendering"));
	if (!c.get_address || !create_as || !destroy_as || !get_sizes || !build_as || !get_as_address || !begin_rendering || !end_rendering)
		return Fail("a device function is missing");

	VkPhysicalDeviceAccelerationStructurePropertiesKHR as_properties{};
	as_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
	VkPhysicalDeviceProperties2 properties2{};
	properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
	properties2.pNext = &as_properties;
	vkGetPhysicalDeviceProperties2(c.physical, &properties2);
	const VkDeviceSize scratch_align = std::max<VkDeviceSize>(as_properties.minAccelerationStructureScratchOffsetAlignment, 1);

	// Scene: one triangle, one instance moved by (0.25, 0.25, 0), mask 0x01.
	const float vertices[9] = { 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f };
	const uint32_t indices[3] = { 0, 1, 2 };
	const VkBufferUsageFlags input_usage = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	Buffer vertex_buffer, index_buffer, instance_buffer, blas_buffer, tlas_buffer, scratch_blas, scratch_tlas, constants, readback;
	if (!Create_Buffer(c, sizeof(vertices), input_usage, true, vertex_buffer) || !Create_Buffer(c, sizeof(indices), input_usage, true, index_buffer) ||
		!Create_Buffer(c, sizeof(VkAccelerationStructureInstanceKHR), input_usage, true, instance_buffer))
		return Fail("input buffers");
	std::memcpy(vertex_buffer.mapped, vertices, sizeof(vertices));
	std::memcpy(index_buffer.mapped, indices, sizeof(indices));
	VkAccelerationStructureInstanceKHR tlas_instance{};
	tlas_instance.transform = { { { 1, 0, 0, 0.25f }, { 0, 1, 0, 0.25f }, { 0, 0, 1, 0 } } };
	tlas_instance.instanceCustomIndex = 0;
	tlas_instance.mask = 0x01;
	tlas_instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;

	VkAccelerationStructureGeometryKHR blas_geometry{};
	blas_geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
	blas_geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	blas_geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
	blas_geometry.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
	blas_geometry.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
	blas_geometry.geometry.triangles.vertexData.deviceAddress = vertex_buffer.address;
	blas_geometry.geometry.triangles.vertexStride = 3 * sizeof(float);
	blas_geometry.geometry.triangles.maxVertex = 2;
	blas_geometry.geometry.triangles.indexType = VK_INDEX_TYPE_UINT32;
	blas_geometry.geometry.triangles.indexData.deviceAddress = index_buffer.address;
	VkAccelerationStructureBuildGeometryInfoKHR blas_info{};
	blas_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	blas_info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	blas_info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	blas_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	blas_info.geometryCount = 1;
	blas_info.pGeometries = &blas_geometry;
	const uint32_t blas_primitives = 1;
	VkAccelerationStructureBuildSizesInfoKHR blas_sizes{};
	blas_sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	get_sizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &blas_info, &blas_primitives, &blas_sizes);

	const VkBufferUsageFlags as_usage = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	const VkBufferUsageFlags scratch_usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
	if (!Create_Buffer(c, blas_sizes.accelerationStructureSize, as_usage, false, blas_buffer) ||
		!Create_Buffer(c, blas_sizes.buildScratchSize + scratch_align, scratch_usage, false, scratch_blas))
		return Fail("bottom-level buffers");
	VkAccelerationStructureCreateInfoKHR blas_create{};
	blas_create.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
	blas_create.buffer = blas_buffer.buffer;
	blas_create.size = blas_sizes.accelerationStructureSize;
	blas_create.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	VkAccelerationStructureKHR blas = VK_NULL_HANDLE, tlas = VK_NULL_HANDLE;
	result = create_as(device, &blas_create, nullptr, &blas);
	if (result != VK_SUCCESS) return Fail("vkCreateAccelerationStructureKHR (bottom level)", result);
	VkAccelerationStructureDeviceAddressInfoKHR address_info{};
	address_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
	address_info.accelerationStructure = blas;
	tlas_instance.accelerationStructureReference = get_as_address(device, &address_info);
	std::memcpy(instance_buffer.mapped, &tlas_instance, sizeof(tlas_instance));

	VkAccelerationStructureGeometryKHR tlas_geometry{};
	tlas_geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
	tlas_geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	tlas_geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
	tlas_geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
	tlas_geometry.geometry.instances.data.deviceAddress = instance_buffer.address;
	VkAccelerationStructureBuildGeometryInfoKHR tlas_info{};
	tlas_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	tlas_info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	tlas_info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
	tlas_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	tlas_info.geometryCount = 1;
	tlas_info.pGeometries = &tlas_geometry;
	const uint32_t tlas_primitives = 1;
	VkAccelerationStructureBuildSizesInfoKHR tlas_sizes{};
	tlas_sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	get_sizes(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &tlas_info, &tlas_primitives, &tlas_sizes);
	if (!Create_Buffer(c, tlas_sizes.accelerationStructureSize, as_usage, false, tlas_buffer) ||
		!Create_Buffer(c, tlas_sizes.buildScratchSize + scratch_align, scratch_usage, false, scratch_tlas))
		return Fail("top-level buffers");
	VkAccelerationStructureCreateInfoKHR tlas_create = blas_create;
	tlas_create.buffer = tlas_buffer.buffer;
	tlas_create.size = tlas_sizes.accelerationStructureSize;
	tlas_create.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	result = create_as(device, &tlas_create, nullptr, &tlas);
	if (result != VK_SUCCESS) return Fail("vkCreateAccelerationStructureKHR (top level)", result);

	auto align_up = [&](VkDeviceAddress a) { return (a + scratch_align - 1) / scratch_align * scratch_align; };
	blas_info.dstAccelerationStructure = blas;
	blas_info.scratchData.deviceAddress = align_up(scratch_blas.address);
	tlas_info.dstAccelerationStructure = tlas;
	tlas_info.scratchData.deviceAddress = align_up(scratch_tlas.address);
	VkAccelerationStructureBuildRangeInfoKHR blas_range{};
	blas_range.primitiveCount = 1;
	VkAccelerationStructureBuildRangeInfoKHR tlas_range{};
	tlas_range.primitiveCount = 1;
	const VkAccelerationStructureBuildRangeInfoKHR* blas_ranges = &blas_range;
	const VkAccelerationStructureBuildRangeInfoKHR* tlas_ranges = &tlas_range;

	// Render target, constants, readback.
	VkImageCreateInfo image_info{};
	image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	image_info.imageType = VK_IMAGE_TYPE_2D;
	image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
	image_info.extent = { kSize, kSize, 1 };
	image_info.mipLevels = 1;
	image_info.arrayLayers = 1;
	image_info.samples = VK_SAMPLE_COUNT_1_BIT;
	image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
	image_info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	VkImage image = VK_NULL_HANDLE;
	VkDeviceMemory image_memory = VK_NULL_HANDLE;
	if (vkCreateImage(device, &image_info, nullptr, &image) != VK_SUCCESS) return Fail("vkCreateImage");
	{
		VkMemoryRequirements req{};
		vkGetImageMemoryRequirements(device, image, &req);
		uint32_t type = ~0u;
		for (uint32_t i = 0; i < c.memory.memoryTypeCount; ++i) {
			if ((req.memoryTypeBits & (1u << i)) && (c.memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { type = i; break; }
		}
		VkMemoryAllocateInfo alloc{};
		alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		alloc.allocationSize = req.size;
		alloc.memoryTypeIndex = type;
		if (type == ~0u || vkAllocateMemory(device, &alloc, nullptr, &image_memory) != VK_SUCCESS || vkBindImageMemory(device, image, image_memory, 0) != VK_SUCCESS)
			return Fail("image memory");
	}
	VkImageViewCreateInfo view_info{};
	view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view_info.image = image;
	view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view_info.format = image_info.format;
	view_info.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
	VkImageView view = VK_NULL_HANDLE;
	if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) return Fail("vkCreateImageView");
	if (!Create_Buffer(c, 16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, constants) ||
		!Create_Buffer(c, kSize * kSize * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, readback))
		return Fail("constant and readback buffers");

	// Shaders and pipeline.
	const std::filesystem::path vs_path = Find_Module(folder, "rayquery_probe_vs.spv");
	const std::filesystem::path ps_path = Find_Module(folder, "rayquery_probe_ps.spv");
	if (vs_path.empty() || ps_path.empty()) return Fail("rayquery_probe_vs.spv / rayquery_probe_ps.spv not in the folder (run shader_spirv.py --out)");
	const std::vector<uint32_t> vs_words = Read_Words(vs_path), ps_words = Read_Words(ps_path);
	VkShaderModule vs = VK_NULL_HANDLE, ps = VK_NULL_HANDLE;
	VkShaderModuleCreateInfo module_info{};
	module_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	module_info.codeSize = vs_words.size() * 4;
	module_info.pCode = vs_words.data();
	if ((result = vkCreateShaderModule(device, &module_info, nullptr, &vs)) != VK_SUCCESS) return Fail("vertex shader module", result);
	module_info.codeSize = ps_words.size() * 4;
	module_info.pCode = ps_words.data();
	if ((result = vkCreateShaderModule(device, &module_info, nullptr, &ps)) != VK_SUCCESS) return Fail("pixel shader module", result);

	VkDescriptorSetLayoutBinding bindings[2]{};
	bindings[0].binding = 0;
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[0].descriptorCount = 1;
	bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	bindings[1].binding = kTlasBinding;
	bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	bindings[1].descriptorCount = 1;
	bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	VkDescriptorSetLayoutCreateInfo set_layout_info{};
	set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	set_layout_info.bindingCount = 2;
	set_layout_info.pBindings = bindings;
	VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
	if ((result = vkCreateDescriptorSetLayout(device, &set_layout_info, nullptr, &set_layout)) != VK_SUCCESS) return Fail("descriptor set layout", result);
	VkPipelineLayoutCreateInfo pipeline_layout_info{};
	pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipeline_layout_info.setLayoutCount = 1;
	pipeline_layout_info.pSetLayouts = &set_layout;
	VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
	if ((result = vkCreatePipelineLayout(device, &pipeline_layout_info, nullptr, &pipeline_layout)) != VK_SUCCESS) return Fail("pipeline layout", result);

	VkPipelineShaderStageCreateInfo stages[2]{};
	stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = vs;
	stages[0].pName = "main";
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = ps;
	stages[1].pName = "main";
	VkPipelineVertexInputStateCreateInfo vertex_input{};
	vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	VkPipelineInputAssemblyStateCreateInfo assembly{};
	assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPipelineViewportStateCreateInfo viewport_state{};
	viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport_state.viewportCount = 1;
	viewport_state.scissorCount = 1;
	VkPipelineRasterizationStateCreateInfo raster{};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	raster.lineWidth = 1.0f;
	VkPipelineMultisampleStateCreateInfo multisample{};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
	VkPipelineColorBlendAttachmentState blend_attachment{};
	blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	VkPipelineColorBlendStateCreateInfo blend{};
	blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blend.attachmentCount = 1;
	blend.pAttachments = &blend_attachment;
	const VkDynamicState dynamic_states[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamic{};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic.dynamicStateCount = 2;
	dynamic.pDynamicStates = dynamic_states;
	VkFormat color_format = image_info.format;
	VkPipelineRenderingCreateInfo rendering_info{};
	rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	rendering_info.colorAttachmentCount = 1;
	rendering_info.pColorAttachmentFormats = &color_format;
	VkGraphicsPipelineCreateInfo pipeline_info{};
	pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipeline_info.pNext = &rendering_info;
	pipeline_info.stageCount = 2;
	pipeline_info.pStages = stages;
	pipeline_info.pVertexInputState = &vertex_input;
	pipeline_info.pInputAssemblyState = &assembly;
	pipeline_info.pViewportState = &viewport_state;
	pipeline_info.pRasterizationState = &raster;
	pipeline_info.pMultisampleState = &multisample;
	pipeline_info.pColorBlendState = &blend;
	pipeline_info.pDynamicState = &dynamic;
	pipeline_info.layout = pipeline_layout;
	VkPipeline pipeline = VK_NULL_HANDLE;
	if ((result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline)) != VK_SUCCESS) return Fail("graphics pipeline", result);

	VkDescriptorPoolSize pool_sizes[2] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 }, { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 } };
	VkDescriptorPoolCreateInfo pool_info{};
	pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	pool_info.maxSets = 1;
	pool_info.poolSizeCount = 2;
	pool_info.pPoolSizes = pool_sizes;
	VkDescriptorPool pool = VK_NULL_HANDLE;
	if ((result = vkCreateDescriptorPool(device, &pool_info, nullptr, &pool)) != VK_SUCCESS) return Fail("descriptor pool", result);
	VkDescriptorSetAllocateInfo set_alloc{};
	set_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	set_alloc.descriptorPool = pool;
	set_alloc.descriptorSetCount = 1;
	set_alloc.pSetLayouts = &set_layout;
	VkDescriptorSet set = VK_NULL_HANDLE;
	if ((result = vkAllocateDescriptorSets(device, &set_alloc, &set)) != VK_SUCCESS) return Fail("descriptor set", result);
	VkDescriptorBufferInfo constants_info{ constants.buffer, 0, 16 };
	VkWriteDescriptorSetAccelerationStructureKHR as_write{};
	as_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
	as_write.accelerationStructureCount = 1;
	as_write.pAccelerationStructures = &tlas;
	VkWriteDescriptorSet writes[2]{};
	writes[0].sType = writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[0].dstSet = set;
	writes[0].dstBinding = 0;
	writes[0].descriptorCount = 1;
	writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	writes[0].pBufferInfo = &constants_info;
	writes[1].pNext = &as_write;
	writes[1].dstSet = set;
	writes[1].dstBinding = kTlasBinding;
	writes[1].descriptorCount = 1;
	writes[1].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
	vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);

	VkCommandPoolCreateInfo command_pool_info{};
	command_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	command_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	command_pool_info.queueFamilyIndex = family;
	VkCommandPool command_pool = VK_NULL_HANDLE;
	if ((result = vkCreateCommandPool(device, &command_pool_info, nullptr, &command_pool)) != VK_SUCCESS) return Fail("command pool", result);
	VkCommandBufferAllocateInfo command_alloc{};
	command_alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	command_alloc.commandPool = command_pool;
	command_alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	command_alloc.commandBufferCount = 1;
	VkCommandBuffer cmd = VK_NULL_HANDLE;
	if ((result = vkAllocateCommandBuffers(device, &command_alloc, &cmd)) != VK_SUCCESS) return Fail("command buffer", result);

	// One submission: build both structures, then draw and copy back. Called once per ray mask; the
	// structures are built in the first call only.
	bool built = false;
	auto run = [&](uint32_t ray_mask, std::vector<uint8_t>& pixels) -> VkResult {
		const uint32_t constant_data[4] = { ray_mask, 0, 0, 0 };
		std::memcpy(constants.mapped, constant_data, sizeof(constant_data));
		vkResetCommandBuffer(cmd, 0);
		VkCommandBufferBeginInfo begin{};
		begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		VkResult r = vkBeginCommandBuffer(cmd, &begin);
		if (r != VK_SUCCESS) return r;
		if (!built) {
			build_as(cmd, 1, &blas_info, &blas_ranges);
			VkMemoryBarrier barrier{};
			barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
			barrier.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
			barrier.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &barrier, 0, nullptr, 0, nullptr);
			build_as(cmd, 1, &tlas_info, &tlas_ranges);
			barrier.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
			built = true;
		}
		VkImageMemoryBarrier to_color{};
		to_color.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		to_color.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		to_color.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		to_color.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		to_color.srcQueueFamilyIndex = to_color.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		to_color.image = image;
		to_color.subresourceRange = view_info.subresourceRange;
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_color);

		VkRenderingAttachmentInfo color{};
		color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		color.imageView = view;
		color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		color.clearValue.color = { { 0.0f, 0.0f, 1.0f, 1.0f } };
		VkRenderingInfo rendering{};
		rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		rendering.renderArea = { { 0, 0 }, { kSize, kSize } };
		rendering.layerCount = 1;
		rendering.colorAttachmentCount = 1;
		rendering.pColorAttachments = &color;
		begin_rendering(cmd, &rendering);
		const VkViewport viewport{ 0.0f, 0.0f, static_cast<float>(kSize), static_cast<float>(kSize), 0.0f, 1.0f };
		const VkRect2D scissor{ { 0, 0 }, { kSize, kSize } };
		vkCmdSetViewport(cmd, 0, 1, &viewport);
		vkCmdSetScissor(cmd, 0, 1, &scissor);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &set, 0, nullptr);
		vkCmdDraw(cmd, 3, 1, 0, 0);
		end_rendering(cmd);

		VkImageMemoryBarrier to_copy = to_color;
		to_copy.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		to_copy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		to_copy.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		to_copy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_copy);
		VkBufferImageCopy copy{};
		copy.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
		copy.imageExtent = { kSize, kSize, 1 };
		vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &copy);
		VkMemoryBarrier host_barrier{};
		host_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		host_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		host_barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
		vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host_barrier, 0, nullptr, 0, nullptr);
		r = vkEndCommandBuffer(cmd);
		if (r != VK_SUCCESS) return r;
		VkSubmitInfo submit{};
		submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submit.commandBufferCount = 1;
		submit.pCommandBuffers = &cmd;
		r = vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
		if (r != VK_SUCCESS) return r;
		r = vkQueueWaitIdle(queue);
		if (r != VK_SUCCESS) return r;
		pixels.assign(static_cast<const uint8_t*>(readback.mapped), static_cast<const uint8_t*>(readback.mapped) + kSize * kSize * 4);
		return VK_SUCCESS;
	};

	int exit_code = 0;
	std::vector<uint8_t> pixels;
	if ((result = run(0x01, pixels)) != VK_SUCCESS) exit_code = Fail("submission with ray mask 0x01", result);
	if (!exit_code) {
		uint32_t hits = 0, wrong = 0;
		for (uint32_t y = 0; y < kSize; ++y) {
			for (uint32_t x = 0; x < kSize; ++x) {
				bool skip = false;
				const bool expect = Expect_Hit(x, y, skip);
				if (skip) continue;
				const uint8_t* p = &pixels[(y * kSize + x) * 4];
				const bool hit = p[0] > 128;
				hits += hit;
				if (p[2] != 0 || hit != expect) {
					if (wrong++ < 5) std::printf("   pixel (%u,%u): got r=%u b=%u, expected %s\n", x, y, p[0], p[2], expect ? "hit" : "free");
				}
			}
		}
		if (wrong) exit_code = Fail("pixels differ from the expected hit pattern (mask 0x01)");
		else if (hits == 0) exit_code = Fail("no pixel hit");
	}
	if (!exit_code) {
		if ((result = run(0x02, pixels)) != VK_SUCCESS) exit_code = Fail("submission with ray mask 0x02", result);
		else {
			uint32_t hit_pixels = 0;
			for (uint32_t i = 0; i < kSize * kSize; ++i) hit_pixels += (pixels[i * 4] > 128) || pixels[i * 4 + 2] != 0;
			if (hit_pixels) exit_code = Fail("pixels hit or were not drawn although the ray mask 0x02 matches no instance");
		}
	}

	vkDeviceWaitIdle(device);
	vkDestroyCommandPool(device, command_pool, nullptr);
	vkDestroyDescriptorPool(device, pool, nullptr);
	vkDestroyPipeline(device, pipeline, nullptr);
	vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
	vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
	vkDestroyShaderModule(device, vs, nullptr);
	vkDestroyShaderModule(device, ps, nullptr);
	vkDestroyImageView(device, view, nullptr);
	vkDestroyImage(device, image, nullptr);
	vkFreeMemory(device, image_memory, nullptr);
	destroy_as(device, tlas, nullptr);
	destroy_as(device, blas, nullptr);
	for (Buffer* b : { &vertex_buffer, &index_buffer, &instance_buffer, &blas_buffer, &tlas_buffer, &scratch_blas, &scratch_tlas, &constants, &readback })
		Destroy_Buffer(c, *b);
	vkDestroyDevice(device, nullptr);
	if (messenger && destroy_messenger) destroy_messenger(instance, messenger, nullptr);
	vkDestroyInstance(instance, nullptr);

	if (!exit_code && g_messages) exit_code = Fail("the validation layer reported messages");
	if (!exit_code) {
		std::printf("rayquery probe ok\n");
	}
	return exit_code;
}
