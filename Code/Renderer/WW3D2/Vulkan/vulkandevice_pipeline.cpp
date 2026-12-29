/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// vulkandevice_pipeline.cpp -- shaders, input layouts, state objects, descriptor set layouts and the
// pipelines built from them.

#include "vulkandevice_internal.h"
#include "wwdebug.h"

#include <algorithm>
#include <cfloat>
#include "Engine/Watchdog.h"
#include <cstdio>
#include <cstring>
#include <unordered_set>

namespace vkdev {

namespace {
const size_t KEY_LIST_MAX = 4096;
}

// ==================================================================================================
// Translation tables
// ==================================================================================================

namespace {

VkBlendFactor Vk_Blend(GPU_BLEND b)
{
	switch (b) {
	case GPU_BLEND_ZERO:				return VK_BLEND_FACTOR_ZERO;
	case GPU_BLEND_ONE:					return VK_BLEND_FACTOR_ONE;
	case GPU_BLEND_SRC_COLOR:			return VK_BLEND_FACTOR_SRC_COLOR;
	case GPU_BLEND_INV_SRC_COLOR:		return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
	case GPU_BLEND_SRC_ALPHA:			return VK_BLEND_FACTOR_SRC_ALPHA;
	case GPU_BLEND_INV_SRC_ALPHA:		return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	case GPU_BLEND_DEST_ALPHA:			return VK_BLEND_FACTOR_DST_ALPHA;
	case GPU_BLEND_INV_DEST_ALPHA:		return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
	case GPU_BLEND_DEST_COLOR:			return VK_BLEND_FACTOR_DST_COLOR;
	case GPU_BLEND_INV_DEST_COLOR:		return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
	case GPU_BLEND_SRC_ALPHA_SAT:		return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
	case GPU_BLEND_BLEND_FACTOR:		return VK_BLEND_FACTOR_CONSTANT_COLOR;
	case GPU_BLEND_INV_BLEND_FACTOR:	return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
	case GPU_BLEND_SRC1_COLOR:			return VK_BLEND_FACTOR_SRC1_COLOR;
	case GPU_BLEND_INV_SRC1_COLOR:		return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
	case GPU_BLEND_SRC1_ALPHA:			return VK_BLEND_FACTOR_SRC1_ALPHA;
	case GPU_BLEND_INV_SRC1_ALPHA:		return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
	default:							return VK_BLEND_FACTOR_ONE;
	}
}

VkBlendOp Vk_Blend_Op(GPU_BLEND_OP op)
{
	switch (op) {
	case GPU_BLEND_OP_SUBTRACT:		return VK_BLEND_OP_SUBTRACT;
	case GPU_BLEND_OP_REV_SUBTRACT:	return VK_BLEND_OP_REVERSE_SUBTRACT;
	case GPU_BLEND_OP_MIN:			return VK_BLEND_OP_MIN;
	case GPU_BLEND_OP_MAX:			return VK_BLEND_OP_MAX;
	default:						return VK_BLEND_OP_ADD;
	}
}

VkCompareOp Vk_Compare(GPU_COMPARISON_FUNC f)
{
	switch (f) {
	case GPU_COMPARISON_NEVER:			return VK_COMPARE_OP_NEVER;
	case GPU_COMPARISON_LESS:			return VK_COMPARE_OP_LESS;
	case GPU_COMPARISON_EQUAL:			return VK_COMPARE_OP_EQUAL;
	case GPU_COMPARISON_LESS_EQUAL:		return VK_COMPARE_OP_LESS_OR_EQUAL;
	case GPU_COMPARISON_GREATER:		return VK_COMPARE_OP_GREATER;
	case GPU_COMPARISON_NOT_EQUAL:		return VK_COMPARE_OP_NOT_EQUAL;
	case GPU_COMPARISON_GREATER_EQUAL:	return VK_COMPARE_OP_GREATER_OR_EQUAL;
	default:							return VK_COMPARE_OP_ALWAYS;
	}
}

VkStencilOp Vk_Stencil(GPU_STENCIL_OP op)
{
	switch (op) {
	case GPU_STENCIL_OP_ZERO:		return VK_STENCIL_OP_ZERO;
	case GPU_STENCIL_OP_REPLACE:	return VK_STENCIL_OP_REPLACE;
	case GPU_STENCIL_OP_INCR_SAT:	return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
	case GPU_STENCIL_OP_DECR_SAT:	return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
	case GPU_STENCIL_OP_INVERT:		return VK_STENCIL_OP_INVERT;
	case GPU_STENCIL_OP_INCR:		return VK_STENCIL_OP_INCREMENT_AND_WRAP;
	case GPU_STENCIL_OP_DECR:		return VK_STENCIL_OP_DECREMENT_AND_WRAP;
	default:						return VK_STENCIL_OP_KEEP;
	}
}

VkStencilOpState Vk_Stencil_State(const GPU_DEPTH_STENCILOP_DESC& d, const GPU_DEPTH_STENCIL_DESC& desc)
{
	VkStencilOpState s = {};
	s.failOp = Vk_Stencil(d.StencilFailOp);
	s.passOp = Vk_Stencil(d.StencilPassOp);
	s.depthFailOp = Vk_Stencil(d.StencilDepthFailOp);
	s.compareOp = Vk_Compare(d.StencilFunc);
	s.compareMask = desc.StencilReadMask;
	s.writeMask = desc.StencilWriteMask;
	return s;
}

VkSamplerAddressMode Vk_Address(GPU_TEXTURE_ADDRESS_MODE m)
{
	switch (m) {
	case GPU_TEXTURE_ADDRESS_MIRROR:		return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
	case GPU_TEXTURE_ADDRESS_CLAMP:			return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	case GPU_TEXTURE_ADDRESS_BORDER:		return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
	case GPU_TEXTURE_ADDRESS_MIRROR_ONCE:	return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
	default:								return VK_SAMPLER_ADDRESS_MODE_REPEAT;
	}
}

/// D3D11 filter encoding: bit 0 mip linear, bit 2 mag linear, bit 4 min linear, 0x40 anisotropic, 0x80 comparison.
void Vk_Filter(GPU_FILTER filter, VkFilter* min, VkFilter* mag, VkSamplerMipmapMode* mip, bool* anisotropic, bool* comparison)
{
	const unsigned f = static_cast<unsigned>(filter);
	*anisotropic = (f & 0x40u) != 0;
	*comparison = (f & 0x180u) == 0x80u;
	*mip = ((f & 0x01u) || *anisotropic) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	*mag = ((f & 0x04u) || *anisotropic) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	*min = ((f & 0x10u) || *anisotropic) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
}

/// The border colors Vulkan offers; D3D11 allows any, the game uses black and white.
VkBorderColor Vk_Border(const FLOAT* c)
{
	if (c[3] == 0.0f && c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f) return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	if (c[0] >= 1.0f && c[1] >= 1.0f && c[2] >= 1.0f) return VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
	return VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
}

uint64_t Hash(uint64_t h, const void* data, size_t size)
{
	const uint8_t* p = static_cast<const uint8_t*>(data);
	for (size_t i = 0; i < size; ++i) {
		h ^= p[i];
		h *= 0x100000001B3ull;
	}
	return h;
}

}  // namespace

VkPrimitiveTopology Vk_Topology(GPU_PRIMITIVE_TOPOLOGY topology, uint32_t* topology_class)
{
	VkPrimitiveTopology t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	uint32_t c = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	switch (topology) {
	case GPU_PRIMITIVE_TOPOLOGY_POINTLIST:		t = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; c = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
	case GPU_PRIMITIVE_TOPOLOGY_LINELIST:		t = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; c = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
	case GPU_PRIMITIVE_TOPOLOGY_LINESTRIP:		t = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; c = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
	case GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST:	break;
	case GPU_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP:	t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
	default: {
		const unsigned v = static_cast<unsigned>(topology);
		const unsigned first = static_cast<unsigned>(GPU_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST);
		if (v >= first && v < first + 32) {
			t = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
			c = 100 + (v - first + 1);
		}
		break;
	}
	}
	if (topology_class) *topology_class = c;
	return t;
}

bool PipelineKey::operator==(const PipelineKey& o) const { return memcmp(this, &o, sizeof(PipelineKey)) == 0; }

size_t PipelineKeyHash::operator()(const PipelineKey& k) const
{
	return static_cast<size_t>(Hash(0xCBF29CE484222325ull, &k, sizeof(k)));
}

// ==================================================================================================
// Layouts and defaults
// ==================================================================================================

/// Pipeline cache file beside the shader cache of the render core (%LOCALAPPDATA%\GZHNeo\ShaderCache).
bool Gpu::Pipeline_Cache_Path(char* path, size_t size, const char* prefix) const
{
#if defined(_WIN32)
	char base[MAX_PATH];
	const DWORD length = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base));
	if (length == 0 || length >= sizeof(base)) return false;
	char folder[MAX_PATH];
	std::snprintf(folder, sizeof(folder), "%s\\GZHNeo", base);
	CreateDirectoryA(folder, nullptr);
	std::snprintf(folder, sizeof(folder), "%s\\GZHNeo\\ShaderCache", base);
	CreateDirectoryA(folder, nullptr);
	const int n = std::snprintf(path, size, "%s\\%s_%04x_%04x.bin", folder, prefix, m_properties.vendorID, m_properties.deviceID);
#else
	char folder[MAX_PATH];
	if (!GzhUserCacheFolder("ShaderCache", folder, sizeof(folder))) return false;
	const int n = std::snprintf(path, size, "%s%s_%04x_%04x.bin", folder, prefix, m_properties.vendorID, m_properties.deviceID);
#endif
	return n > 0 && static_cast<size_t>(n) < size;
}

bool Gpu::Create_Layouts()
{
	static const VkShaderStageFlags stages[STAGE_COUNT] = {
		VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT,
		VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT };
	for (unsigned s = 0; s < STAGE_COUNT; ++s) {
		VkDescriptorSetLayoutBinding bindings[CB_SLOTS + SRV_SLOTS + SAMPLER_SLOTS + 1] = {};
		unsigned n = 0;
		for (unsigned i = 0; i < CB_SLOTS; ++i, ++n) {
			bindings[n].binding = SPIRV_BINDING_CB + i;
			bindings[n].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			bindings[n].descriptorCount = 1;
			bindings[n].stageFlags = stages[s];
		}
		for (unsigned i = 0; i < SRV_SLOTS; ++i, ++n) {
			bindings[n].binding = Spirv_Srv_Binding(i);
			bindings[n].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
			bindings[n].descriptorCount = 1;
			bindings[n].stageFlags = stages[s];
		}
		for (unsigned i = 0; i < SAMPLER_SLOTS; ++i, ++n) {
			bindings[n].binding = SPIRV_BINDING_SAMPLER + i;
			bindings[n].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
			bindings[n].descriptorCount = 1;
			bindings[n].stageFlags = stages[s];
		}
		if ((s == STAGE_PS || s == STAGE_VS) && m_rt_device) {
			bindings[n].binding = SPIRV_BINDING_ACCEL;
			bindings[n].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
			bindings[n].descriptorCount = 1;
			bindings[n].stageFlags = stages[s];
			++n;
		}
		VkDescriptorSetLayoutCreateInfo create = {};
		create.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		create.bindingCount = n;
		create.pBindings = bindings;
		if (vkCreateDescriptorSetLayout(m_device, &create, nullptr, &m_set_layouts[s]) != VK_SUCCESS) return false;
	}
	VkPipelineLayoutCreateInfo layout = {};
	layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layout.setLayoutCount = STAGE_COUNT;
	layout.pSetLayouts = m_set_layouts;
	if (vkCreatePipelineLayout(m_device, &layout, nullptr, &m_pipeline_layout) != VK_SUCCESS) return false;
	// The driver checks the header (vendor, device, cache UUID) and ignores data of another driver.
	std::vector<uint8_t> saved;
	char path[MAX_PATH];
	if (Pipeline_Cache_Path(path, sizeof(path))) {
		FILE* file = fopen(path, "rb");
		if (file) {
			if (fseek(file, 0, SEEK_END) == 0) {
				const long size = ftell(file);
				if (size > 0 && size < (256L << 20) && fseek(file, 0, SEEK_SET) == 0) {
					saved.resize(static_cast<size_t>(size));
					if (fread(saved.data(), 1, saved.size(), file) != saved.size()) saved.clear();
				}
			}
			fclose(file);
		}
	}
	VkPipelineCacheCreateInfo cache = {};
	cache.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
	cache.initialDataSize = saved.size();
	cache.pInitialData = saved.empty() ? nullptr : saved.data();
	if (vkCreatePipelineCache(m_device, &cache, nullptr, &m_pipeline_cache) != VK_SUCCESS) {
		cache.initialDataSize = 0;
		cache.pInitialData = nullptr;
		if (vkCreatePipelineCache(m_device, &cache, nullptr, &m_pipeline_cache) != VK_SUCCESS) m_pipeline_cache = VK_NULL_HANDLE;
	}
	if (!saved.empty()) { WWDEBUG_SAY(("Vulkan: pipeline cache %u KB from disk\n", static_cast<unsigned>(saved.size() >> 10))); }
	m_pipeline_stats = PipelineStats();
	m_pipeline_stats.disk_kb = cache.initialDataSize ? static_cast<unsigned>(saved.size() >> 10) : 0;
	Load_Key_List();

	// What empty slots read in Direct3D 11: zeros, and the default sampler.
	GPU_TEXTURE2D_DESC td = {};
	td.Width = td.Height = td.MipLevels = td.ArraySize = 1;
	td.Format = GPU_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_SHADER_RESOURCE;
	const uint32_t zero = 0;
	GPU_SUBRESOURCE_DATA init = { &zero, 4, 4 };
	m_null_texture = new Texture(this, td);
	if (!m_null_texture->Create(&init)) return false;
	VkImageViewCreateInfo view = {};
	view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view.image = m_null_texture->m_image;
	view.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view.format = VK_FORMAT_R8G8B8A8_UNORM;
	view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	view.subresourceRange.levelCount = 1;
	view.subresourceRange.layerCount = 1;
	if (vkCreateImageView(m_device, &view, nullptr, &m_null_view) != VK_SUCCESS) return false;
	GPU_BUFFER_DESC bd = {};
	bd.ByteWidth = 65536;
	bd.Usage = GPU_USAGE_DEFAULT;
	bd.BindFlags = GPU_BIND_CONSTANT_BUFFER | GPU_BIND_VERTEX_BUFFER;
	std::vector<uint8_t> zeros(bd.ByteWidth, 0);
	GPU_SUBRESOURCE_DATA binit = { zeros.data(), 0, 0 };
	m_null_buffer = new Buffer(this, bd);
	if (!m_null_buffer->Create(&binit)) return false;
	GPU_SAMPLER_DESC sd = {};
	sd.Filter = GPU_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = GPU_TEXTURE_ADDRESS_CLAMP;
	sd.MaxAnisotropy = 1;
	sd.ComparisonFunc = GPU_COMPARISON_NEVER;
	sd.MaxLOD = FLT_MAX;
	m_default_sampler = Create_Sampler(sd);
	return m_default_sampler != VK_NULL_HANDLE;
}

void Gpu::Destroy_Layouts()
{
	// Written next to the temporary name first, so a crash cannot leave half a file.
	char path[MAX_PATH], temp[MAX_PATH + 24];
	size_t size = 0;
	if (m_pipeline_cache && Pipeline_Cache_Path(path, sizeof(path)) &&
		vkGetPipelineCacheData(m_device, m_pipeline_cache, &size, nullptr) == VK_SUCCESS && size > 0) {
		std::vector<uint8_t> data(size);
		if (vkGetPipelineCacheData(m_device, m_pipeline_cache, &size, data.data()) == VK_SUCCESS) {
			std::snprintf(temp, sizeof(temp), "%s.%lu.tmp", path, static_cast<unsigned long>(::GetCurrentProcessId()));	// several games may run
			FILE* file = fopen(temp, "wb");
			if (file) {
				const bool ok = fwrite(data.data(), 1, size, file) == size;
				if (fclose(file) == 0 && ok && MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
					WWDEBUG_SAY(("Vulkan: pipeline cache %u KB written\n", static_cast<unsigned>(size >> 10)));
				}
				else DeleteFileA(temp);
			}
		}
	}
	Save_Key_List();
	Release_Preloaded();
	m_shader_store.clear();
	for (auto& p : m_pipelines) {
		if (!p.second.shared) vkDestroyPipeline(m_device, p.second.pipeline, nullptr);
	}
	m_pipelines.clear();
	m_prebuild_pending.clear();
	for (auto& p : m_prebuilt) vkDestroyPipeline(m_device, p.second, nullptr);
	m_prebuilt.clear();
	if (m_pipeline_cache) vkDestroyPipelineCache(m_device, m_pipeline_cache, nullptr);
	if (m_pipeline_layout) vkDestroyPipelineLayout(m_device, m_pipeline_layout, nullptr);
	for (VkDescriptorSetLayout& l : m_set_layouts) {
		if (l) vkDestroyDescriptorSetLayout(m_device, l, nullptr);
		l = VK_NULL_HANDLE;
	}
	m_pipeline_cache = VK_NULL_HANDLE;
	m_pipeline_layout = VK_NULL_HANDLE;
	if (m_null_view) vkDestroyImageView(m_device, m_null_view, nullptr);
	m_null_view = VK_NULL_HANDLE;
	if (m_default_sampler) vkDestroySampler(m_device, m_default_sampler, nullptr);
	m_default_sampler = VK_NULL_HANDLE;
	if (m_null_texture) m_null_texture->Release();
	if (m_null_buffer) m_null_buffer->Release();
	m_null_texture = nullptr;
	m_null_buffer = nullptr;
	// The two releases above went to the garbage list of the current frame.
	for (Frame& f : m_frames) Destroy_Garbage(f.garbage);
}

// ==================================================================================================
// Shaders
// ==================================================================================================

template <class Interface>
Shader<Interface>::Shader(Gpu* gpu, unsigned s) : Object<Interface>(gpu)
{
	stage = s;
	id = this->m_id;
	memset(&reflection, 0, sizeof(reflection));
	module = VK_NULL_HANDLE;
}

template <class Interface>
void Shader<Interface>::Drop_Handles()
{
	VkDevice device = this->m_gpu->Vk();
	if (module) vkDestroyShaderModule(device, module, nullptr);
	module = VK_NULL_HANDLE;
	for (const Linked& l : linked) {
		if (l.module) vkDestroyShaderModule(device, l.module, nullptr);
	}
	linked.clear();
}

template <class Interface>
bool Shader<Interface>::Recreate_Handles()
{
	return this->m_gpu->Create_Shader_Module(words, &module);
}

template <class Interface>
Shader<Interface>::~Shader()
{
	this->m_gpu->Keep_Shader(this);
	this->m_gpu->Forget_Pipelines(id);
	this->m_gpu->Unregister_Part(content, static_cast<ShaderBase*>(this));
	this->m_gpu->Retire(VK_OBJECT_TYPE_SHADER_MODULE, reinterpret_cast<uint64_t>(module));
	for (const Linked& l : linked) this->m_gpu->Retire(VK_OBJECT_TYPE_SHADER_MODULE, reinterpret_cast<uint64_t>(l.module));
}

InputLayout::~InputLayout()
{
	m_gpu->Forget_Pipelines(m_id);
	m_gpu->Unregister_Part(m_content, this);
}

template <class Interface, class Desc>
StateObject<Interface, Desc>::~StateObject()
{
	this->m_gpu->Forget_Pipelines(this->m_id);
	this->m_gpu->Unregister_Part(m_content, this);
}

template class StateObject<GpuBlendState, GPU_BLEND_DESC>;
template class StateObject<GpuDepthStencilState, GPU_DEPTH_STENCIL_DESC>;
template class StateObject<GpuRasterizerState, GPU_RASTERIZER_DESC>;

template class Shader<GpuVertexShader>;
template class Shader<GpuPixelShader>;
template class Shader<GpuHullShader>;
template class Shader<GpuDomainShader>;

HRESULT Gpu::Create_Shader(unsigned stage, const void* code, SIZE_T size, GpuObject** out)
{
	if (!code || size < 20 || (size % 4) != 0) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	ShaderBase* base = nullptr;
	GpuObject* object = nullptr;
	switch (stage) {
	case STAGE_VS: { VertexShader* s = new VertexShader(this, stage); base = s; object = s; break; }
	case STAGE_PS: { PixelShader* s = new PixelShader(this, stage); base = s; object = s; break; }
	case STAGE_HS: { HullShader* s = new HullShader(this, stage); base = s; object = s; break; }
	default:       { DomainShader* s = new DomainShader(this, stage); base = s; object = s; break; }
	}
	base->words.resize(size / 4);
	memcpy(base->words.data(), code, size);
	base->source = base->words;
	char error[256];
	if (!Spirv_Prepare(base->words, stage, base->reflection, error, sizeof(error))) {
		WWDEBUG_SAY(("Vulkan: shader not usable: %s\n", error));
		object->Release();
		return E_INVALIDARG;
	}
	if (base->reflection.accel && (!m_rt_device || (stage != STAGE_PS && stage != STAGE_VS))) {
		WWDEBUG_SAY(("Vulkan: shader not usable: it needs an acceleration structure (%s)\n", m_rt_device ? "vertex and pixel stage only" : "ray tracing is not on"));
		object->Release();
		return E_INVALIDARG;
	}
	if (!Create_Shader_Module(base->words, &base->module)) {
		WWDEBUG_SAY(("Vulkan: vkCreateShaderModule failed\n"));
		object->Release();
		return E_FAIL;
	}
	base->content = Hash(0x5348u, base->words.data(), base->words.size() * sizeof(uint32_t));
	Register_Part(base->content, base);
	*out = object;
	return S_OK;
}

HRESULT Gpu::CreateVertexShader(const void* code, SIZE_T size, void*, GpuVertexShader** out)
{
	GpuObject* o = nullptr;
	const HRESULT hr = Create_Shader(STAGE_VS, code, size, out ? &o : nullptr);
	if (out) *out = static_cast<GpuVertexShader*>(o);
	return hr;
}

HRESULT Gpu::CreatePixelShader(const void* code, SIZE_T size, void*, GpuPixelShader** out)
{
	GpuObject* o = nullptr;
	const HRESULT hr = Create_Shader(STAGE_PS, code, size, out ? &o : nullptr);
	if (out) *out = static_cast<GpuPixelShader*>(o);
	return hr;
}

HRESULT Gpu::CreateHullShader(const void* code, SIZE_T size, void*, GpuHullShader** out)
{
	GpuObject* o = nullptr;
	const HRESULT hr = Create_Shader(STAGE_HS, code, size, out ? &o : nullptr);
	if (out) *out = static_cast<GpuHullShader*>(o);
	return hr;
}

HRESULT Gpu::CreateDomainShader(const void* code, SIZE_T size, void*, GpuDomainShader** out)
{
	GpuObject* o = nullptr;
	const HRESULT hr = Create_Shader(STAGE_DS, code, size, out ? &o : nullptr);
	if (out) *out = static_cast<GpuDomainShader*>(o);
	return hr;
}

VkShaderModule Gpu::Stage_Module(ShaderBase* shader, ShaderBase* previous)
{
	if (!previous) return shader->module;
	for (const ShaderBase::Linked& l : shader->linked) {
		if (l.previous == previous->id) return l.module ? l.module : shader->module;
	}
	ShaderBase::Linked link;
	link.previous = previous->id;
	link.module = shader->module;
	std::vector<uint32_t> words = shader->words;
	if (Spirv_Link_Inputs(words, shader->reflection, previous->reflection)) {
		if (!Create_Shader_Module(words, &link.module)) return VK_NULL_HANDLE;
	}
	else {
		link.module = VK_NULL_HANDLE;		// same locations: the plain module
	}
	shader->linked.push_back(link);
	return link.module ? link.module : shader->module;
}

// ==================================================================================================
// Input layouts and state objects
// ==================================================================================================

HRESULT Gpu::CreateInputLayout(const GPU_INPUT_ELEMENT_DESC* elements, UINT count, const void*, SIZE_T, GpuInputLayout** out)
{
	if (!elements && count) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	InputLayout* layout = new InputLayout(this);
	unsigned next_offset[VB_SLOTS] = {};
	for (UINT i = 0; i < count; ++i) {
		const GPU_INPUT_ELEMENT_DESC& e = elements[i];
		const FormatInfo& f = Format_Info(e.Format);
		if (e.InputSlot >= VB_SLOTS || f.format == VK_FORMAT_UNDEFINED) {
			WWDEBUG_SAY(("Vulkan: input element %s%u with format %d not supported\n", e.SemanticName, e.SemanticIndex, static_cast<int>(e.Format)));
			layout->Release();
			return E_INVALIDARG;
		}
		InputElement el = {};
		Spirv_Split_Semantic(e.SemanticName ? e.SemanticName : "", el.semantic, sizeof(el.semantic), nullptr);
		el.index = e.SemanticIndex;
		el.format = f.format;
		el.slot = e.InputSlot;
		el.offset = (e.AlignedByteOffset == GPU_APPEND_ALIGNED_ELEMENT) ? next_offset[e.InputSlot] : e.AlignedByteOffset;
		el.per_instance = e.InputSlotClass == GPU_INPUT_PER_INSTANCE_DATA;
		next_offset[e.InputSlot] = el.offset + f.block_bytes;
		layout->m_elements.push_back(el);
	}
	uint64_t content = 0x494Cu;
	for (const InputElement& e : layout->m_elements) {
		content = Hash(content, e.semantic, strlen(e.semantic));
		const uint32_t fields[5] = { e.index, static_cast<uint32_t>(e.format), e.slot, e.offset, e.per_instance ? 1u : 0u };
		content = Hash(content, fields, sizeof(fields));
	}
	layout->m_content = content;
	Register_Part(content, layout);
	*out = layout;
	return S_OK;
}

HRESULT Gpu::CreateBlendState(const GPU_BLEND_DESC* desc, GpuBlendState** out)
{
	if (!desc) return E_INVALIDARG;
	if (!out) return S_FALSE;
	BlendState* state = new BlendState(this, *desc);
	state->m_content = Hash(0x4253u, desc, sizeof(*desc));
	Register_Part(state->m_content, state);
	*out = state;
	return S_OK;
}

HRESULT Gpu::CreateDepthStencilState(const GPU_DEPTH_STENCIL_DESC* desc, GpuDepthStencilState** out)
{
	if (!desc) return E_INVALIDARG;
	if (!out) return S_FALSE;
	DepthStencilState* state = new DepthStencilState(this, *desc);
	state->m_content = Hash(0x4453u, desc, sizeof(*desc));
	Register_Part(state->m_content, state);
	*out = state;
	return S_OK;
}

HRESULT Gpu::CreateRasterizerState(const GPU_RASTERIZER_DESC* desc, GpuRasterizerState** out)
{
	if (!desc) return E_INVALIDARG;
	if (!out) return S_FALSE;
	RasterizerState* state = new RasterizerState(this, *desc);
	state->m_content = Hash(0x5253u, desc, sizeof(*desc));
	Register_Part(state->m_content, state);
	*out = state;
	return S_OK;
}

VkSampler Gpu::Create_Sampler(const GPU_SAMPLER_DESC& d)
{
	VkSamplerCreateInfo create = {};
	create.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	bool anisotropic = false, comparison = false;
	Vk_Filter(d.Filter, &create.minFilter, &create.magFilter, &create.mipmapMode, &anisotropic, &comparison);
	create.addressModeU = Vk_Address(d.AddressU);
	create.addressModeV = Vk_Address(d.AddressV);
	create.addressModeW = Vk_Address(d.AddressW);
	create.mipLodBias = d.MipLODBias;
	create.anisotropyEnable = (anisotropic && d.MaxAnisotropy > 1) ? VK_TRUE : VK_FALSE;
	create.maxAnisotropy = static_cast<float>(d.MaxAnisotropy < 1 ? 1 : (d.MaxAnisotropy > 16 ? 16 : d.MaxAnisotropy));
	if (create.maxAnisotropy > m_properties.limits.maxSamplerAnisotropy) create.maxAnisotropy = m_properties.limits.maxSamplerAnisotropy;
	create.compareEnable = comparison ? VK_TRUE : VK_FALSE;
	create.compareOp = Vk_Compare(d.ComparisonFunc);
	create.minLod = d.MinLOD;
	create.maxLod = d.MaxLOD > 1000.0f ? VK_LOD_CLAMP_NONE : d.MaxLOD;
	create.borderColor = Vk_Border(d.BorderColor);
	VkSampler sampler = VK_NULL_HANDLE;
	if (vkCreateSampler(m_device, &create, nullptr, &sampler) != VK_SUCCESS) return VK_NULL_HANDLE;
	return sampler;
}

SamplerState::~SamplerState()
{
	m_gpu->Retire(VK_OBJECT_TYPE_SAMPLER, reinterpret_cast<uint64_t>(m_sampler));
}

void SamplerState::Drop_Handles()
{
	if (m_sampler) vkDestroySampler(m_gpu->Vk(), m_sampler, nullptr);
	m_sampler = VK_NULL_HANDLE;
}

bool SamplerState::Recreate_Handles()
{
	m_sampler = m_gpu->Create_Sampler(m_desc);
	return m_sampler != VK_NULL_HANDLE;
}

HRESULT Gpu::CreateSamplerState(const GPU_SAMPLER_DESC* desc, GpuSamplerState** out)
{
	if (!desc) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	SamplerState* s = new SamplerState(this, *desc);
	s->m_sampler = Create_Sampler(*desc);
	if (!s->m_sampler) {
		s->Release();
		return E_FAIL;
	}
	*out = s;
	return S_OK;
}

Query::~Query()
{
	if (m_active) m_gpu->End(this);
	m_gpu->Retire(VK_OBJECT_TYPE_QUERY_POOL, reinterpret_cast<uint64_t>(m_pool));
}

VkQueryPool Query::Create_Pool()
{
	VkQueryPoolCreateInfo create = {};
	create.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	create.queryCount = 1;
	if (m_desc.Query == GPU_QUERY_TIMESTAMP) {
		create.queryType = VK_QUERY_TYPE_TIMESTAMP;
	}
	else if (m_desc.Query == GPU_QUERY_PIPELINE_STATISTICS && m_gpu->m_pipeline_statistics) {
		create.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS;
		create.pipelineStatistics = PIPELINE_STATISTICS;
	}
	else {
		return VK_NULL_HANDLE;
	}
	VkQueryPool pool = VK_NULL_HANDLE;
	if (vkCreateQueryPool(m_gpu->Vk(), &create, nullptr, &pool) != VK_SUCCESS) return VK_NULL_HANDLE;
	return pool;
}

void Query::Drop_Handles()
{
	if (m_pool) vkDestroyQueryPool(m_gpu->Vk(), m_pool, nullptr);
	m_pool = VK_NULL_HANDLE;
	m_active = false;
	m_written = false;
}

bool Query::Recreate_Handles()
{
	m_pool = Create_Pool();
	return true;		// kinds without a pool stay without, as at creation
}

HRESULT Gpu::CreateQuery(const GPU_QUERY_DESC* desc, GpuQuery** out)
{
	if (!desc) return E_INVALIDARG;
	if (!out) return S_FALSE;
	*out = nullptr;
	Query* q = new Query(this, *desc);
	q->m_pool = q->Create_Pool();
	*out = q;
	return S_OK;
}

// ==================================================================================================
// Pipelines
// ==================================================================================================

VkPipeline Gpu::Find_Pipeline()
{
	PipelineKey key;
	memset(&key, 0, sizeof(key));
	for (unsigned s = 0; s < STAGE_COUNT; ++s) key.shader[s] = m_stages[s].code ? m_stages[s].code->id : 0;
	key.input_layout = m_input_layout ? m_input_layout->Id() : 0;
	key.blend = m_blend ? m_blend->Id() : 0;
	key.depth_stencil = m_depth_stencil ? m_depth_stencil->Id() : 0;
	key.rasterizer = m_rasterizer ? m_rasterizer->Id() : 0;
	Vk_Topology(m_topology, &key.topology_class);
	for (unsigned i = 0; i < RT_SLOTS; ++i) {
		if (!m_targets[i]) continue;
		key.color_formats[i] = static_cast<uint32_t>(m_targets[i]->format);
		key.color_count = i + 1;
		key.samples = static_cast<uint32_t>(m_targets[i]->texture->m_samples);
	}
	if (m_depth) {
		key.depth_format = static_cast<uint32_t>(m_depth->format);
		key.samples = static_cast<uint32_t>(m_depth->texture->m_samples);
	}
	if (!key.samples) key.samples = 1;
	auto found = m_pipelines.find(key);
	if (found != m_pipelines.end()) {
		found->second.used = true;
		return found->second.pipeline;
	}
	PipelineParts parts = {};
	for (unsigned s = 0; s < STAGE_COUNT; ++s) parts.shader[s] = m_stages[s].code;
	if (m_input_layout) {
		parts.elements = m_input_layout->m_elements.data();
		parts.element_count = static_cast<unsigned>(m_input_layout->m_elements.size());
	}
	if (m_blend) parts.blend = &m_blend->m_desc;
	if (m_depth_stencil) parts.depth_stencil = &m_depth_stencil->m_desc;
	if (m_rasterizer) parts.rasterizer = &m_rasterizer->m_desc;
	PipelineEntry entry = {};
	entry.used = true;
	PipelineRecord& rec = entry.record;
	rec.content = key;
	for (unsigned s = 0; s < STAGE_COUNT; ++s) rec.content.shader[s] = parts.shader[s] ? parts.shader[s]->content : 0;
	rec.content.input_layout = m_input_layout ? m_input_layout->m_content : 0;
	rec.content.blend = m_blend ? m_blend->m_content : 0;
	rec.content.depth_stencil = m_depth_stencil ? m_depth_stencil->m_content : 0;
	rec.content.rasterizer = m_rasterizer ? m_rasterizer->m_content : 0;
	rec.valid = parts.element_count <= PipelineRecord::MAX_ELEMENTS;
	if (rec.valid) {
		rec.has_layout = m_input_layout.Get() != nullptr;
		rec.element_count = parts.element_count;
		for (unsigned i = 0; i < parts.element_count; ++i) rec.elements[i] = parts.elements[i];
		if ((rec.has_blend = parts.blend != nullptr)) rec.blend = *parts.blend;
		if ((rec.has_depth_stencil = parts.depth_stencil != nullptr)) rec.depth_stencil = *parts.depth_stencil;
		if ((rec.has_rasterizer = parts.rasterizer != nullptr)) rec.rasterizer = *parts.rasterizer;
	}
	// Built ahead from the key list of the last run?
	auto ahead = m_prebuilt.find(rec.content);
	if (ahead != m_prebuilt.end()) {
		entry.pipeline = ahead->second;
		entry.shared = true;
		m_pipelines.emplace(key, entry);
		return entry.pipeline;
	}
	LARGE_INTEGER start, end, frequency;
	QueryPerformanceCounter(&start);
	VkPipeline pipeline = Create_Pipeline(key, parts);
	QueryPerformanceCounter(&end);
	QueryPerformanceFrequency(&frequency);
	const double ms = static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
	PipelineStats& st = m_pipeline_stats;
	if (pipeline) ++st.built; else ++st.failed;
	st.total_ms += ms;
	st.frame_ms += ms;
	++st.frame_built;
	entry.pipeline = pipeline;
	m_pipelines.emplace(key, entry);		// failures too, so they are not retried every draw
	return pipeline;
}

void Gpu::End_Frame_Statistics()
{
	PipelineStats& st = m_pipeline_stats;
	++st.frames;
	if (m_frame_barriers.size() < FRAME_SAMPLES_MAX) {
		m_frame_barriers.push_back(static_cast<uint32_t>(st.barriers - st.mark_barriers));
		m_frame_transitions.push_back(static_cast<uint32_t>(st.transitions - st.mark_transitions));
		m_frame_renderings.push_back(static_cast<uint32_t>(st.renderings - st.mark_renderings));
	}
	st.mark_barriers = st.barriers;
	st.mark_transitions = st.transitions;
	st.mark_renderings = st.renderings;
	if (!st.frame_built) return;
	++st.frames_with_builds;
	if (st.frame_ms > st.worst_ms) {
		st.worst_ms = st.frame_ms;
		st.worst_built = st.frame_built;
		st.worst_frame = m_serial;
	}
	// Two milliseconds of a 16.7 ms frame are a noticeable stall.
	if (st.frame_ms >= 2.0) {
		++st.frames_over;
		if (st.spike_count < PIPELINE_SPIKES) st.spikes[st.spike_count++] = { m_serial, st.frame_built, static_cast<float>(st.frame_ms) };
	}
	st.frame_ms = 0.0;
	st.frame_built = 0;
}

// Median and maximum of per-frame values.
static void Median_Max(const std::vector<uint32_t>& values, unsigned* median, unsigned* maximum)
{
	*median = *maximum = 0;
	if (values.empty()) return;
	std::vector<uint32_t> sorted(values);
	std::sort(sorted.begin(), sorted.end());
	*median = sorted[sorted.size() / 2];
	*maximum = sorted.back();
}

void Gpu::Get_Device_Statistics(char* text, unsigned size)
{
	if (!text || !size) return;
	const PipelineStats& st = m_pipeline_stats;
	unsigned b_med, b_max, t_med, t_max, r_med, r_max;
	Median_Max(m_frame_barriers, &b_med, &b_max);
	Median_Max(m_frame_transitions, &t_med, &t_max);
	Median_Max(m_frame_renderings, &r_med, &r_max);
	int n = std::snprintf(text, size, "VULKANPIPELINES frames %u built %u failed %u time %.1f ms frames_with_builds %u over_2ms %u "
		"worst_frame %.1f ms (%u, frame %llu) disk_cache %u KB in_memory %u per_frame_median barriers %u transitions %u "
		"renderings %u per_frame_max barriers %u transitions %u renderings %u total barriers %llu transitions %llu",
		st.frames, st.built, st.failed, st.total_ms, st.frames_with_builds, st.frames_over, st.worst_ms, st.worst_built,
		static_cast<unsigned long long>(st.worst_frame), st.disk_kb, static_cast<unsigned>(m_pipelines.size()), b_med, t_med, r_med,
		b_max, t_max, r_max, static_cast<unsigned long long>(st.barriers), static_cast<unsigned long long>(st.transitions));
	if (n > 0 && static_cast<unsigned>(n) < size) {
		n += std::snprintf(text + n, size - n, " prebuild %s key_list %u prebuilt %u prebuild_failed %u prebuild_time %.1f ms pending %u shaders_preloaded %u",
			m_prebuild_enabled ? "on" : "off", m_keys_loaded, st.prebuilt, st.prebuild_failed, st.prebuild_ms,
			static_cast<unsigned>(m_prebuild_pending.size()), st.preloaded_shaders);
	}
	for (unsigned i = 0; i < st.spike_count && n > 0 && static_cast<unsigned>(n) < size; ++i) {
		const PipelineSpike& s = st.spikes[i];
		n += std::snprintf(text + n, size - n, "%s%llu:%u:%.1f", i ? "," : " spikes ", static_cast<unsigned long long>(s.frame), s.count, s.ms);
	}
}

void Gpu::Forget_Pipelines(uint64_t id)
{
	// Without this the cache grows with every shader and state object a long session creates and drops.
	for (auto it = m_pipelines.begin(); it != m_pipelines.end();) {
		const PipelineKey& k = it->first;
		bool uses = k.input_layout == id || k.blend == id || k.depth_stencil == id || k.rasterizer == id;
		for (unsigned s = 0; s < STAGE_COUNT; ++s) uses = uses || k.shader[s] == id;
		if (!uses) {
			++it;
			continue;
		}
		if (it->second.pipeline == m_bound_pipeline) m_bound_pipeline = VK_NULL_HANDLE;
		if (it->second.used && it->second.pipeline && it->second.record.valid && m_retired_used.size() < KEY_LIST_MAX) m_retired_used.push_back(it->second.record);
		if (!it->second.shared) Retire(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<uint64_t>(it->second.pipeline));
		it = m_pipelines.erase(it);
	}
}

VkPipeline Gpu::Create_Pipeline(const PipelineKey& key, const PipelineParts& parts)
{
	ShaderBase* vs = parts.shader[STAGE_VS];
	ShaderBase* ps = parts.shader[STAGE_PS];
	ShaderBase* hs = parts.shader[STAGE_HS];
	ShaderBase* ds = parts.shader[STAGE_DS];
	if (!vs) {
		WWDEBUG_SAY(("Vulkan: pipeline without vertex shader\n"));
		return VK_NULL_HANDLE;
	}
	const bool tessellation = hs && ds && key.topology_class > 100;

	VkPipelineShaderStageCreateInfo stages[4] = {};
	uint32_t stage_count = 0;
	auto add = [&](VkShaderStageFlagBits bit, VkShaderModule module) {
		stages[stage_count].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stages[stage_count].stage = bit;
		stages[stage_count].module = module;
		stages[stage_count].pName = "main";
		++stage_count;
	};
	add(VK_SHADER_STAGE_VERTEX_BIT, vs->module);
	ShaderBase* last = vs;
	if (tessellation) {
		add(VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, Stage_Module(hs, vs));
		add(VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, Stage_Module(ds, hs));
		last = ds;
	}
	if (ps) add(VK_SHADER_STAGE_FRAGMENT_BIT, Stage_Module(ps, last));
	for (uint32_t i = 0; i < stage_count; ++i) {
		if (!stages[i].module) {
			WWDEBUG_SAY(("Vulkan: shader module for stage %u could not be linked\n", i));
			return VK_NULL_HANDLE;
		}
	}

	// Vertex input: every shader input to the element with the same semantic.
	VkVertexInputAttributeDescription attributes[SPIRV_MAX_IO] = {};
	VkVertexInputBindingDescription bindings[VB_SLOTS] = {};
	uint32_t attribute_count = 0, binding_count = 0;
	unsigned slots_used = 0;
	for (unsigned i = 0; i < vs->reflection.input_count; ++i) {
		const SpirvIo& in = vs->reflection.inputs[i];
		if (in.location == ~0u) continue;
		const InputElement* match = nullptr;
		if (parts.elements) {
			for (const InputElement* ep = parts.elements; ep != parts.elements + parts.element_count; ++ep) {
				const InputElement& e = *ep;
				if (e.index == in.index && strcmp(e.semantic, in.semantic) == 0) { match = &e; break; }
			}
		}
		if (!match) {
			char text[96];
			std::snprintf(text, sizeof(text), "vertex shader input %s%u has no input layout element", in.semantic, in.index);
			WWDEBUG_SAY(("Vulkan: %s\n", text));
			return VK_NULL_HANDLE;
		}
		attributes[attribute_count].location = in.location;
		attributes[attribute_count].binding = match->slot;
		attributes[attribute_count].format = match->format;
		attributes[attribute_count].offset = match->offset;
		++attribute_count;
		if (!(slots_used & (1u << match->slot))) {
			slots_used |= 1u << match->slot;
			bindings[binding_count].binding = match->slot;
			bindings[binding_count].stride = 0;		// dynamic
			bindings[binding_count].inputRate = match->per_instance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
			++binding_count;
		}
	}
	VkPipelineVertexInputStateCreateInfo vertex_input = {};
	vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertex_input.vertexBindingDescriptionCount = binding_count;
	vertex_input.pVertexBindingDescriptions = bindings;
	vertex_input.vertexAttributeDescriptionCount = attribute_count;
	vertex_input.pVertexAttributeDescriptions = attributes;

	VkPipelineInputAssemblyStateCreateInfo assembly = {};
	assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	assembly.topology = key.topology_class > 100 ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : static_cast<VkPrimitiveTopology>(key.topology_class);
	VkPipelineTessellationStateCreateInfo tess = {};
	tess.sType = VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO;
	tess.patchControlPoints = key.topology_class > 100 ? key.topology_class - 100 : 1;
	if (key.topology_class > 100 && !tessellation) {
		WWDEBUG_SAY(("Vulkan: patch list without hull and domain shader\n"));
		return VK_NULL_HANDLE;
	}

	VkPipelineViewportStateCreateInfo viewport = {};
	viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;

	GPU_RASTERIZER_DESC rd = {};
	rd.FillMode = GPU_FILL_SOLID;
	rd.CullMode = GPU_CULL_BACK;
	rd.DepthClipEnable = TRUE;
	if (parts.rasterizer) rd = *parts.rasterizer;
	VkPipelineRasterizationStateCreateInfo raster = {};
	raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	raster.depthClampEnable = rd.DepthClipEnable ? VK_FALSE : VK_TRUE;
	raster.polygonMode = (rd.FillMode == GPU_FILL_WIREFRAME && m_fill_mode_non_solid) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
	raster.cullMode = rd.CullMode == GPU_CULL_NONE ? VK_CULL_MODE_NONE : (rd.CullMode == GPU_CULL_FRONT ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT);
	// The viewport is flipped (negative height), so the D3D winding holds as is.
	raster.frontFace = rd.FrontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
	raster.depthBiasEnable = (rd.DepthBias != 0 || rd.SlopeScaledDepthBias != 0.0f) ? VK_TRUE : VK_FALSE;
	raster.depthBiasConstantFactor = static_cast<float>(rd.DepthBias);
	raster.depthBiasClamp = rd.DepthBiasClamp;
	raster.depthBiasSlopeFactor = rd.SlopeScaledDepthBias;
	raster.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisample = {};
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = static_cast<VkSampleCountFlagBits>(key.samples);
	GPU_BLEND_DESC bd = {};
	bd.RenderTarget[0].RenderTargetWriteMask = 0x0F;
	bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].SrcBlendAlpha = GPU_BLEND_ONE;
	bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].DestBlendAlpha = GPU_BLEND_ZERO;
	bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = GPU_BLEND_OP_ADD;
	if (parts.blend) bd = *parts.blend;
	multisample.alphaToCoverageEnable = bd.AlphaToCoverageEnable ? VK_TRUE : VK_FALSE;

	GPU_DEPTH_STENCIL_DESC dd = {};
	dd.DepthEnable = TRUE;
	dd.DepthWriteMask = GPU_DEPTH_WRITE_MASK_ALL;
	dd.DepthFunc = GPU_COMPARISON_LESS;
	if (parts.depth_stencil) dd = *parts.depth_stencil;
	VkPipelineDepthStencilStateCreateInfo depth = {};
	depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	if (key.depth_format) {
		depth.depthTestEnable = dd.DepthEnable ? VK_TRUE : VK_FALSE;
		depth.depthWriteEnable = (dd.DepthEnable && dd.DepthWriteMask == GPU_DEPTH_WRITE_MASK_ALL) ? VK_TRUE : VK_FALSE;
		depth.depthCompareOp = Vk_Compare(dd.DepthFunc);
		depth.stencilTestEnable = dd.StencilEnable ? VK_TRUE : VK_FALSE;
		depth.front = Vk_Stencil_State(dd.FrontFace, dd);
		depth.back = Vk_Stencil_State(dd.BackFace, dd);
	}

	VkPipelineColorBlendAttachmentState attachments[RT_SLOTS] = {};
	for (uint32_t i = 0; i < key.color_count; ++i) {
		const GPU_RENDER_TARGET_BLEND_DESC& b = bd.RenderTarget[bd.IndependentBlendEnable ? i : 0];
		attachments[i].blendEnable = b.BlendEnable ? VK_TRUE : VK_FALSE;
		attachments[i].srcColorBlendFactor = Vk_Blend(b.SrcBlend);
		attachments[i].dstColorBlendFactor = Vk_Blend(b.DestBlend);
		attachments[i].colorBlendOp = Vk_Blend_Op(b.BlendOp);
		attachments[i].srcAlphaBlendFactor = Vk_Blend(b.SrcBlendAlpha);
		attachments[i].dstAlphaBlendFactor = Vk_Blend(b.DestBlendAlpha);
		attachments[i].alphaBlendOp = Vk_Blend_Op(b.BlendOpAlpha);
		attachments[i].colorWriteMask = b.RenderTargetWriteMask & 0x0F;		// R, G, B, A in the same bit order
	}
	VkPipelineColorBlendStateCreateInfo blend = {};
	blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blend.attachmentCount = key.color_count;
	blend.pAttachments = attachments;

	const VkDynamicState dynamic_states[] = {
		VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
		VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE };
	VkPipelineDynamicStateCreateInfo dynamic = {};
	dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	// The stride state must be set before every draw of a pipeline that has it, so only pipelines with
	// vertex buffers get it (the last entry).
	dynamic.dynamicStateCount = static_cast<uint32_t>(sizeof(dynamic_states) / sizeof(dynamic_states[0])) - (binding_count ? 0 : 1);
	dynamic.pDynamicStates = dynamic_states;

	VkFormat color_formats[RT_SLOTS];
	for (uint32_t i = 0; i < RT_SLOTS; ++i) color_formats[i] = static_cast<VkFormat>(key.color_formats[i]);
	VkPipelineRenderingCreateInfo rendering = {};
	rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	rendering.colorAttachmentCount = key.color_count;
	rendering.pColorAttachmentFormats = color_formats;
	rendering.depthAttachmentFormat = static_cast<VkFormat>(key.depth_format);
	const VkFormat depth_format = static_cast<VkFormat>(key.depth_format);
	if (depth_format == VK_FORMAT_D24_UNORM_S8_UINT || depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT) rendering.stencilAttachmentFormat = depth_format;

	VkGraphicsPipelineCreateInfo create = {};
	create.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	create.pNext = &rendering;
	create.stageCount = stage_count;
	create.pStages = stages;
	create.pVertexInputState = &vertex_input;
	create.pInputAssemblyState = &assembly;
	create.pTessellationState = tessellation ? &tess : nullptr;
	create.pViewportState = &viewport;
	create.pRasterizationState = &raster;
	create.pMultisampleState = &multisample;
	create.pDepthStencilState = &depth;
	create.pColorBlendState = &blend;
	create.pDynamicState = &dynamic;
	create.layout = m_pipeline_layout;
	VkPipeline pipeline = VK_NULL_HANDLE;
	// Building a pipeline without a cache entry can take long; keep the watchdog informed.
	Engine::Watchdog::get().heartbeat(Engine::WATCHDOG_MAIN);
	const VkResult result = vkCreateGraphicsPipelines(m_device, m_pipeline_cache, 1, &create, nullptr, &pipeline);
	Engine::Watchdog::get().heartbeat(Engine::WATCHDOG_MAIN);
	if (result != VK_SUCCESS) {
		WWDEBUG_SAY(("Vulkan: vkCreateGraphicsPipelines failed (%d)\n", static_cast<int>(result)));
		return VK_NULL_HANDLE;
	}
	return pipeline;
}

// ==================================================================================================
// Build ahead from the key list of the last run
// ==================================================================================================

namespace {

struct KeyListHeader
{
	uint32_t	magic;
	uint32_t	record_size;
	uint32_t	count;
	uint32_t	version;
	uint64_t	checksum;	///< over the records
};

const uint32_t KEY_LIST_MAGIC = 0x4B505A47u;	// "GZPK"
const uint32_t KEY_LIST_VERSION = 3;
const uint64_t LIST_CHECKSUM_SEED = 0xCBF29CE484222325ull;

}

void Gpu::Register_Part(uint64_t content, void* part)
{
	if (!content || !part) return;
	m_parts[content] = part;
	m_parts_changed = true;
}

void Gpu::Unregister_Part(uint64_t content, void* part)
{
	if (!content) return;
	auto found = m_parts.find(content);
	if (found != m_parts.end() && found->second == part) m_parts.erase(found);
}

void Gpu::Load_Key_List()
{
	m_prebuild_pending.clear();
	m_retired_used.clear();
	m_keys_loaded = 0;
	char path[MAX_PATH];
	if (!Pipeline_Cache_Path(path, sizeof(path), "vulkan_pipeline_keys")) return;
	FILE* file = fopen(path, "rb");
	if (!file) return;
	KeyListHeader header = {};
	if (fread(&header, sizeof(header), 1, file) == 1 && header.magic == KEY_LIST_MAGIC && header.version == KEY_LIST_VERSION &&
		header.record_size == sizeof(PipelineRecord) && header.count <= KEY_LIST_MAX) {
		m_prebuild_pending.resize(header.count);
		if (header.count && fread(m_prebuild_pending.data(), sizeof(PipelineRecord), header.count, file) != header.count) m_prebuild_pending.clear();
		// The driver gets what stands here, so a damaged file must not reach it.
		if (Hash(LIST_CHECKSUM_SEED, m_prebuild_pending.data(), m_prebuild_pending.size() * sizeof(PipelineRecord)) != header.checksum)
			m_prebuild_pending.clear();
	}
	fclose(file);
	m_keys_loaded = static_cast<unsigned>(m_prebuild_pending.size());
	m_parts_changed = true;
	if (m_keys_loaded) {
		Load_Shader_List();
		// Before the first draw: the loading screen already needs some of the pipelines.
		Prebuild_Pipelines();
	}
	if (m_keys_loaded) { WWDEBUG_SAY(("Vulkan: %u pipeline keys of the last run\n", m_keys_loaded)); }
}

void Gpu::Save_Key_List()
{
	std::unordered_set<PipelineKey, PipelineKeyHash> unique;
	std::vector<const PipelineRecord*> records;
	auto add = [&](const PipelineRecord& r) {
		if (r.valid && records.size() < KEY_LIST_MAX && unique.insert(r.content).second) records.push_back(&r);
	};
	for (const PipelineRecord& r : m_retired_used) add(r);
	for (const auto& p : m_pipelines) {
		if (p.second.used && p.second.pipeline) add(p.second.record);
	}
	// A short visit (menu only) must not shrink the list of a long game.
	if (records.empty() || (m_pipeline_stats.frames < 3000 && records.size() < m_keys_loaded / 2)) return;
	char path[MAX_PATH], temp[MAX_PATH + 8];
	if (!Pipeline_Cache_Path(path, sizeof(path), "vulkan_pipeline_keys")) return;
	std::snprintf(temp, sizeof(temp), "%s.tmp", path);
	FILE* file = fopen(temp, "wb");
	if (!file) return;
	KeyListHeader header = { KEY_LIST_MAGIC, static_cast<uint32_t>(sizeof(PipelineRecord)), static_cast<uint32_t>(records.size()), KEY_LIST_VERSION, LIST_CHECKSUM_SEED };
	for (const PipelineRecord* r : records) header.checksum = Hash(header.checksum, r, sizeof(*r));
	bool ok = fwrite(&header, sizeof(header), 1, file) == 1;
	for (size_t i = 0; ok && i < records.size(); ++i) ok = fwrite(records[i], sizeof(PipelineRecord), 1, file) == 1;
	if (fclose(file) == 0 && ok && MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
		WWDEBUG_SAY(("Vulkan: %u pipeline keys written\n", static_cast<unsigned>(records.size())));
		Save_Shader_List(records);
	}
	else DeleteFileA(temp);
}

void Gpu::Keep_Shader(const ShaderBase* shader)
{
	if (!shader->content || m_shader_store.count(shader->content)) return;
	bool needed = false;
	for (unsigned s = 0; s < STAGE_COUNT && !needed; ++s) {
		for (const auto& p : m_pipelines) {
			if (p.second.used && p.second.record.content.shader[s] == shader->content) { needed = true; break; }
		}
		for (const PipelineRecord& r : m_retired_used) needed = needed || r.content.shader[s] == shader->content;
	}
	if (!needed) return;
	m_shader_store[shader->content] = StoredShader{ shader->stage, shader->source };
}

void Gpu::Release_Preloaded()
{
	for (GpuObject* o : m_preloaded) o->Release();
	m_preloaded.clear();
}

namespace {

struct ShaderListHeader
{
	uint32_t	magic;
	uint32_t	version;
	uint32_t	count;
	uint32_t	reserved;
	uint64_t	checksum;	///< over everything after the header
};

const uint32_t SHADER_LIST_MAGIC = 0x53505A47u;	// "GZPS"

}

void Gpu::Save_Shader_List(const std::vector<const PipelineRecord*>& records)
{
	std::unordered_map<uint64_t, StoredShader> shaders;
	for (const PipelineRecord* r : records) {
		for (unsigned s = 0; s < STAGE_COUNT; ++s) {
			const uint64_t content = r->content.shader[s];
			if (!content || shaders.count(content)) continue;
			auto live = m_parts.find(content);
			if (live != m_parts.end()) {
				const ShaderBase* b = static_cast<const ShaderBase*>(live->second);
				shaders[content] = StoredShader{ b->stage, b->source };
				continue;
			}
			auto kept = m_shader_store.find(content);
			if (kept != m_shader_store.end()) shaders[content] = kept->second;
		}
	}
	char path[MAX_PATH], temp[MAX_PATH + 8];
	if (shaders.empty() || !Pipeline_Cache_Path(path, sizeof(path), "vulkan_pipeline_shaders")) return;
	std::snprintf(temp, sizeof(temp), "%s.tmp", path);
	FILE* file = fopen(temp, "wb");
	if (!file) return;
	ShaderListHeader header = { SHADER_LIST_MAGIC, KEY_LIST_VERSION, static_cast<uint32_t>(shaders.size()), 0, LIST_CHECKSUM_SEED };
	bool ok = fwrite(&header, sizeof(header), 1, file) == 1;
	for (const auto& s : shaders) {
		const uint64_t content = s.first;
		const uint32_t fields[2] = { s.second.stage, static_cast<uint32_t>(s.second.words.size()) };
		header.checksum = Hash(header.checksum, &content, sizeof(content));
		header.checksum = Hash(header.checksum, fields, sizeof(fields));
		header.checksum = Hash(header.checksum, s.second.words.data(), s.second.words.size() * sizeof(uint32_t));
		ok = ok && fwrite(&content, sizeof(content), 1, file) == 1 && fwrite(fields, sizeof(fields), 1, file) == 1 &&
			fwrite(s.second.words.data(), sizeof(uint32_t), s.second.words.size(), file) == s.second.words.size();
	}
	ok = ok && fseek(file, 0, SEEK_SET) == 0 && fwrite(&header, sizeof(header), 1, file) == 1;	// now with the checksum
	if (fclose(file) == 0 && ok && MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
		WWDEBUG_SAY(("Vulkan: %u shaders written for the key list\n", static_cast<unsigned>(shaders.size())));
	}
	else DeleteFileA(temp);
}

void Gpu::Load_Shader_List()
{
	std::unordered_set<uint64_t> wanted;
	for (const PipelineRecord& r : m_prebuild_pending) {
		for (unsigned s = 0; s < STAGE_COUNT; ++s) {
			if (r.content.shader[s]) wanted.insert(r.content.shader[s]);
		}
	}
	char path[MAX_PATH];
	if (!Pipeline_Cache_Path(path, sizeof(path), "vulkan_pipeline_shaders")) return;
	FILE* file = fopen(path, "rb");
	if (!file) return;
	ShaderListHeader header = {};
	if (fread(&header, sizeof(header), 1, file) == 1 && header.magic == SHADER_LIST_MAGIC && header.version == KEY_LIST_VERSION &&
		header.count <= KEY_LIST_MAX) {
		// Read as a whole and checked before the driver gets any of it.
		std::vector<uint8_t> data;
		if (fseek(file, 0, SEEK_END) == 0) {
			const long size = ftell(file);
			const long start = static_cast<long>(sizeof(header));
			if (size > start && size < (256L << 20) && fseek(file, start, SEEK_SET) == 0) {
				data.resize(static_cast<size_t>(size - start));
				if (fread(data.data(), 1, data.size(), file) != data.size()) data.clear();
			}
		}
		if (Hash(LIST_CHECKSUM_SEED, data.data(), data.size()) != header.checksum) data.clear();
		size_t at = 0;
		for (uint32_t i = 0; i < header.count; ++i) {
			uint64_t content = 0;
			uint32_t fields[2] = {};
			if (data.size() - at < sizeof(content) + sizeof(fields)) break;
			memcpy(&content, &data[at], sizeof(content));
			memcpy(fields, &data[at + sizeof(content)], sizeof(fields));
			at += sizeof(content) + sizeof(fields);
			if (fields[0] >= STAGE_COUNT || fields[1] == 0 || fields[1] > (data.size() - at) / sizeof(uint32_t)) break;
			std::vector<uint32_t> words(fields[1]);
			memcpy(words.data(), &data[at], words.size() * sizeof(uint32_t));
			at += words.size() * sizeof(uint32_t);
			if (!wanted.count(content)) continue;
			GpuObject* object = nullptr;
			if (SUCCEEDED(Create_Shader(fields[0], words.data(), words.size() * sizeof(uint32_t), &object)) && object) {
				m_preloaded.push_back(object);
				++m_pipeline_stats.preloaded_shaders;
			}
		}
	}
	fclose(file);
}

void Gpu::Prebuild_Pipelines()
{
	if (!m_preloaded.empty() && (m_prebuild_pending.empty() || m_pipeline_stats.frames >= 300)) Release_Preloaded();
	if (!m_prebuild_enabled || m_prebuild_pending.empty() || !m_parts_changed || !m_device || m_orphaned) return;
	// The first frames (start, loading) build everything that is ready; later a frame loses no more than the budget.
	const double budget_ms = m_pipeline_stats.frames < 30 ? 1.0e9 : 6.0;
	LARGE_INTEGER frequency, begin;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&begin);
	bool complete = true;
	size_t i = 0;
	while (i < m_prebuild_pending.size()) {
		const PipelineRecord& rec = m_prebuild_pending[i];
		PipelineParts parts = {};
		PipelineKey key = rec.content;
		bool found = true;
		for (unsigned s = 0; s < STAGE_COUNT; ++s) {
			if (!rec.content.shader[s]) continue;
			auto it = m_parts.find(rec.content.shader[s]);
			if (it == m_parts.end()) { found = false; break; }
			parts.shader[s] = static_cast<ShaderBase*>(it->second);
			key.shader[s] = parts.shader[s]->id;
		}
		if (!found || !parts.shader[STAGE_VS]) {
			++i;		// shaders not created yet (or gone): wait
			continue;
		}
		if (rec.has_layout) {
			parts.elements = rec.elements;
			parts.element_count = rec.element_count;
		}
		if (rec.has_blend) parts.blend = &rec.blend;
		if (rec.has_depth_stencil) parts.depth_stencil = &rec.depth_stencil;
		if (rec.has_rasterizer) parts.rasterizer = &rec.rasterizer;
		const PipelineKey content = rec.content;
		LARGE_INTEGER start, end;
		QueryPerformanceCounter(&start);
		VkPipeline pipeline = Create_Pipeline(key, parts);
		QueryPerformanceCounter(&end);
		PipelineStats& st = m_pipeline_stats;
		if (pipeline) ++st.prebuilt; else ++st.prebuild_failed;
		st.prebuild_ms += static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
		if (pipeline && !m_prebuilt.emplace(content, pipeline).second) Retire(VK_OBJECT_TYPE_PIPELINE, reinterpret_cast<uint64_t>(pipeline));
		m_prebuild_pending[i] = m_prebuild_pending.back();
		m_prebuild_pending.pop_back();
		if (static_cast<double>(end.QuadPart - begin.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart) >= budget_ms) {
			complete = false;
			break;
		}
	}
	m_parts_changed = !complete;
}

}  // namespace vkdev
