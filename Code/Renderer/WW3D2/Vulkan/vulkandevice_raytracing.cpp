/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// vulkandevice_raytracing.cpp -- acceleration structures of the Vulkan device layer (GpuRayTracing).
//
// Only present when the program asked for ray tracing at start and the device offers it (vulkanrequirements.h,
// Gpu::Create). Structures are built in the command buffer of the frame, outside a rendering scope. The
// scratch memory and the instance data come from arenas of the frame in flight, which are reset once the
// frame's fence has signalled; structures and their storage go through the deferred deletion list.

#include "vulkandevice_internal.h"
#include "wwdebug.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace vkdev {

namespace {

const VkDeviceSize SCRATCH_CHUNK_BYTES = 4u << 20;
const VkDeviceSize INSTANCE_CHUNK_BYTES = 1u << 20;
const VkDeviceSize INSTANCE_ALIGNMENT = 16;
/// The arena also holds what shaders read by address (Frame_Data).
const VkBufferUsageFlags INSTANCE_USAGE = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
	VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

VkDeviceAddress Address_Of(VkDevice device, const Slice& slice)
{
	VkBufferDeviceAddressInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
	info.buffer = slice.buffer;
	return vkGetBufferDeviceAddress(device, &info) + slice.offset;
}

VkDeviceAddress Align_Up(VkDeviceAddress value, VkDeviceSize alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}

/// The frame reads the buffer, in a build or by its address: a discard must not hand its slice out again before that.
void Keep_Buffer(Gpu* gpu, Buffer* buffer)
{
	buffer->last_use = gpu->Serial();
	buffer->m_used_since_discard = true;
}

}  // namespace

// ==================================================================================================
// Objects
// ==================================================================================================

AccelStructure::AccelStructure(Gpu* gpu, bool top)
	: Object<GpuAccelStructure>(gpu), m_top(top), m_handle(VK_NULL_HANDLE), m_address(0)
{
	memset(&m_storage, 0, sizeof(m_storage));
}

AccelStructure::~AccelStructure()
{
	// The structure goes before the buffer that holds it.
	m_gpu->Retire(VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, reinterpret_cast<uint64_t>(m_handle));
	m_gpu->Retire(VK_OBJECT_TYPE_BUFFER, reinterpret_cast<uint64_t>(m_storage.buffer), m_storage.allocation);
}

void AccelStructure::Drop_Handles()
{
	if (m_handle) vkDestroyAccelerationStructureKHR(m_gpu->Vk(), m_handle, nullptr);
	m_gpu->Free_Slice(m_storage);
	m_handle = VK_NULL_HANDLE;
	m_address = m_vertices = m_indices = 0;
}

// ==================================================================================================
// Device
// ==================================================================================================

GpuRayTracing* Gpu::Ray_Tracing()
{
	return m_rt_enabled ? static_cast<GpuRayTracing*>(this) : nullptr;
}

const char* Gpu::Ray_Tracing_Reason()
{
	return m_rt_reason[0] ? m_rt_reason : "not requested";
}

bool Gpu::Create_Ray_Tracing()
{
	m_rt_enabled = false;
	if (!m_rt_device) return true;
	VkPhysicalDeviceAccelerationStructurePropertiesKHR as_properties = {};
	as_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
	VkPhysicalDeviceProperties2 properties = {};
	properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
	properties.pNext = &as_properties;
	vkGetPhysicalDeviceProperties2(m_physical, &properties);
	m_rt.scratch_alignment = std::max<VkDeviceSize>(as_properties.minAccelerationStructureScratchOffsetAlignment, 1);
	m_rt.max_instances = static_cast<uint32_t>(std::min<uint64_t>(as_properties.maxInstanceCount, UINT32_MAX));
	m_rt.max_primitives = static_cast<uint32_t>(std::min<uint64_t>(as_properties.maxPrimitiveCount, UINT32_MAX));

	// What a shader reads when no structure is bound: a top-level structure without instances.
	GpuAccelStructure* empty = nullptr;
	m_rt_enabled = true;
	if (FAILED(BuildTopLevel(nullptr, 0, &empty)) || !empty) {
		m_rt_enabled = false;
		std::snprintf(m_rt_reason, sizeof(m_rt_reason), "the empty top-level structure could not be built");
		WWDEBUG_SAY(("Vulkan: ray tracing not used (%s)\n", m_rt_reason));
		return false;
	}
	m_rt.empty_top = static_cast<AccelStructure*>(empty);
	WWDEBUG_SAY(("Vulkan: ray tracing on (acceleration structures and ray queries)\n"));
	return true;
}

void Gpu::Destroy_Ray_Tracing()
{
	m_accel_top.Reset();
	if (m_rt.empty_top) {
		m_rt.empty_top->Release();
		m_rt.empty_top = nullptr;
	}
	for (unsigned i = 0; i < FRAMES_IN_FLIGHT; ++i) {
		for (RtChunk& c : m_rt.scratch[i]) Free_Slice(c.slice);
		for (RtChunk& c : m_rt.instances[i]) Free_Slice(c.slice);
		m_rt.scratch[i].clear();
		m_rt.instances[i].clear();
	}
	m_rt_enabled = false;
}

void Gpu::Recycle_Ray_Tracing(unsigned frame)
{
	// The frame is complete: the memory of its builds is free again; one chunk of each kind stays.
	for (std::vector<RtChunk>* list : { &m_rt.scratch[frame], &m_rt.instances[frame] }) {
		while (list->size() > 1) {
			Free_Slice(list->back().slice);
			list->pop_back();
		}
		for (RtChunk& c : *list) c.used = 0;
	}
}

bool Gpu::Rt_Take(std::vector<RtChunk>& chunks, VkDeviceSize size, VkDeviceSize alignment, VkBufferUsageFlags usage, bool host,
				  VkDeviceSize chunk_bytes, VkDeviceAddress* address, uint8_t** mapped)
{
	for (int attempt = 0; attempt < 2; ++attempt) {
		for (RtChunk& c : chunks) {
			const VkDeviceAddress at = Align_Up(c.address + c.used, alignment);
			if (at + size <= c.address + c.size) {
				c.used = at + size - c.address;
				*address = at;
				if (mapped) *mapped = c.slice.mapped ? c.slice.mapped + (at - c.address) : nullptr;
				return true;
			}
		}
		if (attempt) break;
		RtChunk chunk = {};
		chunk.size = std::max(size + alignment, chunk_bytes);
		if (!Allocate_Buffer(chunk.size, usage, host, false, chunk.slice)) return false;
		chunk.address = Address_Of(m_device, chunk.slice);
		chunks.push_back(chunk);
	}
	return false;
}

VkCommandBuffer Gpu::Rt_Commands()
{
	VkCommandBuffer cmd = m_frames[m_frame].cmd;
	End_Rendering();
	if (m_barrier_pending || m_draw_since_barrier) Barrier_All(cmd);
	m_barrier_pending = m_draw_since_barrier = false;
	return cmd;
}

void Gpu::Rt_Barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 stages, VkAccessFlags2 access)
{
	VkMemoryBarrier2 barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
	barrier.srcAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
	barrier.dstStageMask = stages;
	barrier.dstAccessMask = access;
	VkDependencyInfo dependency = {};
	dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	dependency.memoryBarrierCount = 1;
	dependency.pMemoryBarriers = &barrier;
	vkCmdPipelineBarrier2(cmd, &dependency);
}

bool Gpu::Rt_Create_Structure(AccelStructure* structure, const VkAccelerationStructureBuildGeometryInfoKHR& info, uint32_t primitives,
							  VkAccelerationStructureBuildSizesInfoKHR* sizes)
{
	sizes->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
	vkGetAccelerationStructureBuildSizesKHR(m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &primitives, sizes);
	if (!Allocate_Buffer(sizes->accelerationStructureSize,
			VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, false, structure->m_storage))
		return false;
	VkAccelerationStructureCreateInfoKHR create = {};
	create.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
	create.buffer = structure->m_storage.buffer;
	create.offset = structure->m_storage.offset;
	create.size = sizes->accelerationStructureSize;
	create.type = structure->m_top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	if (vkCreateAccelerationStructureKHR(m_device, &create, nullptr, &structure->m_handle) != VK_SUCCESS) {
		structure->m_handle = VK_NULL_HANDLE;
		return false;
	}
	VkAccelerationStructureDeviceAddressInfoKHR address = {};
	address.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
	address.accelerationStructure = structure->m_handle;
	structure->m_address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &address);
	return true;
}

// ==================================================================================================
// GpuRayTracing
// ==================================================================================================

HRESULT Gpu::CreateBottomLevel(const GPU_RT_GEOMETRY_DESC* geometry, GpuAccelStructure** out)
{
	if (!geometry || !geometry->vb) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	if (!m_rt_enabled || m_lost) return E_FAIL;

	Buffer* vb = static_cast<Buffer*>(geometry->vb);
	Buffer* ib = geometry->ib ? static_cast<Buffer*>(geometry->ib) : nullptr;
	// Only buffers created with the build input usage (vertex and index buffers while ray tracing is on).
	if (vb->Is_Staging() || !(vb->m_desc.BindFlags & GPU_BIND_VERTEX_BUFFER)) return E_INVALIDARG;
	if (ib && (ib->Is_Staging() || !(ib->m_desc.BindFlags & GPU_BIND_INDEX_BUFFER))) return E_INVALIDARG;
	if (geometry->vb_stride < 3 * sizeof(float) || geometry->vertex_count < 3) return E_INVALIDARG;
	VkIndexType index_type = VK_INDEX_TYPE_NONE_KHR;
	uint32_t index_bytes = 0;
	if (ib) {
		if (geometry->index_format == GPU_FORMAT_R16_UINT) { index_type = VK_INDEX_TYPE_UINT16; index_bytes = 2; }
		else if (geometry->index_format == GPU_FORMAT_R32_UINT) { index_type = VK_INDEX_TYPE_UINT32; index_bytes = 4; }
		else return E_INVALIDARG;
		if (geometry->index_count < 3) return E_INVALIDARG;
		if (static_cast<uint64_t>(geometry->ib_offset) + static_cast<uint64_t>(geometry->index_count) * index_bytes > ib->m_desc.ByteWidth) return E_INVALIDARG;
	}
	const uint32_t primitives = (ib ? geometry->index_count : geometry->vertex_count) / 3;
	if (primitives > m_rt.max_primitives) return E_INVALIDARG;

	// Vulkan has no base vertex: the vertex data starts at the first vertex the indices count from.
	const int64_t first = static_cast<int64_t>(geometry->vb_offset) + static_cast<int64_t>(geometry->base_vertex) * geometry->vb_stride;
	const int64_t last = first + static_cast<int64_t>(geometry->vertex_count - 1) * geometry->vb_stride + 3 * static_cast<int64_t>(sizeof(float));
	if (first < 0 || last > static_cast<int64_t>(vb->m_desc.ByteWidth)) return E_INVALIDARG;

	VkAccelerationStructureGeometryKHR geo = {};
	geo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
	geo.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
	geo.flags = (geometry->flags & GPU_RT_GEOMETRY_OPAQUE) ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0;
	geo.geometry.triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
	geo.geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
	geo.geometry.triangles.vertexData.deviceAddress = Address_Of(m_device, vb->m_current) + static_cast<VkDeviceAddress>(first);
	geo.geometry.triangles.vertexStride = geometry->vb_stride;
	geo.geometry.triangles.maxVertex = geometry->vertex_count - 1;
	geo.geometry.triangles.indexType = index_type;
	if (ib) geo.geometry.triangles.indexData.deviceAddress = Address_Of(m_device, ib->m_current) + geometry->ib_offset;

	VkAccelerationStructureBuildGeometryInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
	info.flags = (geometry->flags & GPU_RT_BUILD_FAST) ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
													   : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
	info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	info.geometryCount = 1;
	info.pGeometries = &geo;

	AccelStructure* structure = new AccelStructure(this, false);
	VkAccelerationStructureBuildSizesInfoKHR sizes = {};
	VkDeviceAddress scratch = 0;
	if (!Rt_Create_Structure(structure, info, primitives, &sizes) ||
		!Rt_Take(m_rt.scratch[m_frame], sizes.buildScratchSize, m_rt.scratch_alignment,
			VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, SCRATCH_CHUNK_BYTES, &scratch, nullptr)) {
		structure->Release();
		Log_Once("a bottom-level acceleration structure could not be created (out of memory)");
		return E_OUTOFMEMORY;
	}
	info.dstAccelerationStructure = structure->m_handle;
	info.scratchData.deviceAddress = scratch;
	VkAccelerationStructureBuildRangeInfoKHR range = {};
	range.primitiveCount = primitives;
	const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
	VkCommandBuffer cmd = Rt_Commands();
	vkCmdBuildAccelerationStructuresKHR(cmd, 1, &info, &ranges);
	Keep_Buffer(this, vb);
	if (ib) Keep_Buffer(this, ib);
	structure->m_vertices = geo.geometry.triangles.vertexData.deviceAddress;
	structure->m_indices = ib ? geo.geometry.triangles.indexData.deviceAddress : 0;
	*out = structure;
	return S_OK;
}

HRESULT Gpu::BuildTopLevel(const GPU_RT_INSTANCE* instances, UINT count, GpuAccelStructure** out)
{
	if (count && !instances) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	if (!m_rt_enabled || m_lost) return E_FAIL;
	if (count > m_rt.max_instances) return E_INVALIDARG;

	// Instance data in host memory of the frame; instances without a built structure are left out.
	VkDeviceAddress data = 0;
	uint8_t* mapped = nullptr;
	const VkDeviceSize bytes = std::max<VkDeviceSize>(count, 1) * sizeof(VkAccelerationStructureInstanceKHR);
	if (!Rt_Take(m_rt.instances[m_frame], bytes, INSTANCE_ALIGNMENT,
			INSTANCE_USAGE, true, INSTANCE_CHUNK_BYTES, &data, &mapped) || !mapped) {
		Log_Once("instance memory for the top-level acceleration structure exhausted");
		return E_OUTOFMEMORY;
	}
	VkAccelerationStructureInstanceKHR* records = reinterpret_cast<VkAccelerationStructureInstanceKHR*>(mapped);
	uint32_t used = 0;
	for (UINT i = 0; i < count; ++i) {
		const AccelStructure* blas = static_cast<const AccelStructure*>(instances[i].blas);
		if (!blas || blas->m_top || !blas->m_handle) continue;
		VkAccelerationStructureInstanceKHR& r = records[used++];
		memset(&r, 0, sizeof(r));
		static_assert(sizeof(r.transform.matrix) == sizeof(instances[0].transform), "transform layout");
		memcpy(r.transform.matrix, instances[i].transform, sizeof(r.transform.matrix));
		r.instanceCustomIndex = instances[i].id & 0xFFFFFFu;
		r.mask = instances[i].mask & 0xFFu;
		// Without a flag the front is the side the normal (v1 - v0) x (v2 - v0) points to: counterclockwise in the engine's
		// right-handed world, although the API calls it clockwise (it counts left-handed).
		r.flags = (instances[i].flags & GPU_RT_INSTANCE_TWO_SIDED) ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0;
		if (instances[i].flags & GPU_RT_INSTANCE_CUTOUT) r.flags |= VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR;
		r.accelerationStructureReference = blas->m_address;
	}

	VkAccelerationStructureGeometryKHR geo = {};
	geo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
	geo.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
	geo.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
	geo.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
	geo.geometry.instances.data.deviceAddress = data;
	VkAccelerationStructureBuildGeometryInfoKHR info = {};
	info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
	info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
	info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
	info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
	info.geometryCount = 1;
	info.pGeometries = &geo;

	AccelStructure* structure = new AccelStructure(this, true);
	VkAccelerationStructureBuildSizesInfoKHR sizes = {};
	VkDeviceAddress scratch = 0;
	if (!Rt_Create_Structure(structure, info, used, &sizes) ||
		!Rt_Take(m_rt.scratch[m_frame], sizes.buildScratchSize, m_rt.scratch_alignment,
			VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, SCRATCH_CHUNK_BYTES, &scratch, nullptr)) {
		structure->Release();
		Log_Once("the top-level acceleration structure could not be created (out of memory)");
		return E_OUTOFMEMORY;
	}
	info.dstAccelerationStructure = structure->m_handle;
	info.scratchData.deviceAddress = scratch;
	VkAccelerationStructureBuildRangeInfoKHR range = {};
	range.primitiveCount = used;
	const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
	VkCommandBuffer cmd = Rt_Commands();
	// The lower structures were written by this or an earlier submission; the result is read by shaders later in the frame.
	Rt_Barrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	vkCmdBuildAccelerationStructuresKHR(cmd, 1, &info, &ranges);
	Rt_Barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
	*out = structure;
	return S_OK;
}

void Gpu::SetAccelerationStructure(GpuAccelStructure* top)
{
	AccelStructure* structure = static_cast<AccelStructure*>(top);
	m_accel_top.Set(structure && structure->m_top ? structure : nullptr);
}

bool Gpu::Geometry_Address(GpuAccelStructure* bottom, GpuBuffer* vb, GpuBuffer* ib, UINT64* vertices, UINT64* indices)
{
	const AccelStructure* structure = static_cast<const AccelStructure*>(bottom);
	if (!structure || structure->m_top || !structure->m_vertices || !vertices || !indices) return false;
	if (vb) Keep_Buffer(this, static_cast<Buffer*>(vb));
	if (ib) Keep_Buffer(this, static_cast<Buffer*>(ib));
	*vertices = structure->m_vertices;
	*indices = structure->m_indices;
	return true;
}

bool Gpu::Frame_Data(const void* data, UINT bytes, UINT64* address)
{
	if (!Shader_Addresses() || m_lost || !data || !bytes || !address) return false;
	VkDeviceAddress at = 0;
	uint8_t* mapped = nullptr;
	if (!Rt_Take(m_rt.instances[m_frame], bytes, INSTANCE_ALIGNMENT, INSTANCE_USAGE, true, INSTANCE_CHUNK_BYTES, &at, &mapped) || !mapped)
		return false;
	memcpy(mapped, data, bytes);
	*address = at;
	return true;
}

}  // namespace vkdev
