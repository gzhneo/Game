/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_raytracing.cpp -- ray traced shadows of rigid casters, terrain and dynamic geometry: sun and dynamic lights.
//
// Every scene pass, before the shadow map is drawn (Scene_Opaque_Done), the recorded casters are sorted: the opaque
// triangle lists (rtclassify.h) go into a ray tracing scene in world space, everything else stays in the shadow map.
// A caster in the scene is marked (RenderShadowCaster::rt) and left out of the map; the mask shader
// (shadowmask.ps.hlsl, SHADOW_RAYQUERY) shoots rays toward the sun per pixel and combines them with the map.
//
//  - Objects and terrain are separate instance masks: the mask shader applies the terrain rules to terrain hits.
//  - Bottom-level structures of unchanging meshes (objects, terrain) are built once and kept in a cache (RtBlasCache)
//    keyed by buffers and draw range; writing or releasing one of the buffers drops the entries built from it.
//  - The terrain comes from tiles fixed to the map when the terrain reports them (Set_Terrain_Ray_Tiles): the drawn terrain is
//    a window of vertex buffers that moves with the camera and is rewritten as it moves, which would drop its structures
//    every frame. A tile has a vertex buffer of positions of its own, filled when it is first needed and again only when
//    its version changes, and all tiles share one index buffer; their structures live in the cache like those of rigid
//    casters. The terrain's own draws are left out of the shadow map then and do not go into the scene.
//  - Structures of casters whose buffers change from frame to frame (dynamic buffers, copied ranges, draws without
//    index buffer, which includes CPU skins) are built for one scene pass with the fast-build flag, up to
//    RT_FRAME_TRIANGLES triangles; equal draws within the pass share a structure. They are released together with the
//    top-level structure, after the structure that names them.
//  - The top-level structure is built anew every scene pass from the casters' world matrices and released when the
//    light pass is done, or with sun shadows on water and smoke kept until the next one begins (Sr_End). The device layer
//    ends the render scope itself for the builds.
//  - The rock mantle is a caster like any other, with an instance mask of its own (RT_MASK_ROCK). Its light can come from rays
//    too; for that a second top-level structure of terrain and mantle exists before the mantle is drawn (Rt_Build_Rock_Scene).
//  - The dynamic lights (rtlights=n, rendercore_lights.cpp) shoot rays into the same scene. When only they use it, no caster is
//    marked and the shadow map stays complete; without a shadow map the casters are recorded for the scene alone (sh_rays_only).
//  - Smoke and dust (rtsmoke, particles.vs.hlsl with PARTICLE_RAYQUERY) shoot rays to the sun from the vertex shader. They need the
//    sun of the shadow map; like the lights they mark no caster.
//  - With several rays per pixel (rtshadows=n) the mask shader shoots them into the cone of the sun, a different turn per
//    pixel, into a target of its own; a depth guided average over 4x4 pixels (SHADOW_BLUR) cancels the pattern and is
//    applied to the scene. One ray per pixel stays the direct pass of the plain variant.
//  - With sun shafts the casters of the scene go into the shadow map after the mask is applied (Sh_Add_Ray_Casters): the
//    shafts march through the map.
//  - Without ray tracing on the device (Direct3D 11, no extensions, not requested) nothing here runs and the shadow map
//    draws everything.

#include "rendercore_internal.h"

#include <string.h>
#include <vector>

namespace {

const unsigned MAX_CACHE_ENTRIES = 4096;
const unsigned MAX_IDLE_FRAMES = 600;
const unsigned TILE_STRIDE = static_cast<unsigned>(3 * sizeof(float));		// position only

double Cpu_Milliseconds()
{
	static double scale = 0.0;
	if (scale == 0.0) {
		LARGE_INTEGER f;
		::QueryPerformanceFrequency(&f);
		scale = 1000.0 / static_cast<double>(f.QuadPart);
	}
	LARGE_INTEGER t;
	::QueryPerformanceCounter(&t);
	return static_cast<double>(t.QuadPart) * scale;
}

void Release_Handle(void* /*user*/, void* handle)
{
	static_cast<GpuAccelStructure*>(handle)->Release();
}

// user is the structure cache: the structures built from the vertex buffer go before it does.
void Release_Tile(void* user, void* handle)
{
	if (user) static_cast<RtBlasCache*>(user)->Buffer_Written(handle);
	static_cast<GpuBuffer*>(handle)->Release();
}

static_assert(static_cast<int>(RT_TILE_CELLS) == static_cast<int>(RENDER_TERRAIN_RAY_TILE_CELLS), "the terrain and the scene agree on the size of a tile");

}  // namespace

bool RenderCore::Rt_Sun_Wanted() const
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	return fx.rt_shadows > 0 && (fx.flags & RENDER_EFFECT_SHADOW_MAP) != 0 && !M->sh_rays_only && !M->rt_shader_failed && M->device != nullptr;
}

bool RenderCore::Rt_Lights_Wanted()
{
	return RenderDevice::Get_Effect_Settings().rt_lights > 0 && !M->lt_ray_failed && Lights_In_Scene_Pass() && M->device->Ray_Tracing() != nullptr;
}

bool RenderCore::Rt_Wanted()
{
	return Rt_Sun_Wanted() || Rt_Lights_Wanted() || Rt_Reflections_Wanted() || Rt_Smoke_Wanted();
}

bool RenderCore::Rt_Smoke_Wanted()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	const unsigned needed = RENDER_EFFECT_SHADOW_MAP | RENDER_EFFECT_PARTICLE_LIGHT;
	return fx.rt_smoke > 0 && (fx.flags & needed) == needed && fx.particle_light > 0.0f && !M->sh_rays_only && !M->pa_ray_failed &&
		   M->device != nullptr && M->device->Ray_Tracing() != nullptr;
}

void RenderCore::Rt_Release_Scene()
{
	// The structures of this pass go after the top-level structure that names them.
	if (M->rt_top) {
		if (M->device && M->device->Ray_Tracing()) M->device->Ray_Tracing()->SetAccelerationStructure(nullptr);
		M->rt_top->Release();
		M->rt_top = nullptr;
	}
	M->rr_ready = false;
	if (M->rt_frame_cache) M->rt_frame_cache->Clear();
	M->rt_frame_triangles = 0;
	M->rt_cutout_triangles = 0;
	M->rt_ground_instances = 0;
}

bool RenderCore::Wants_Terrain_Ray_Tiles()
{
	return M->sh_recording && !M->current_render_target && Rt_Wanted() && M->device->Ray_Tracing() != nullptr;
}

bool RenderCore::Set_Terrain_Ray_Tiles(const RenderTerrainRayTiles* tiles)
{
	M->rt_tiles_open = false;
	if (!tiles) return true;
	if (!Wants_Terrain_Ray_Tiles() || !tiles->tiles || !tiles->fill || tiles->count == 0 || tiles->count > RT_TILE_MAX) return false;
	memcpy(M->rt_tile_list, tiles->tiles, tiles->count * sizeof(RenderTerrainRayTile));
	M->rt_tile_count = tiles->count;
	M->rt_tile_fill = tiles->fill;
	M->rt_tile_user = tiles->user;
	M->rt_tiles_open = true;
	return true;
}

void RenderCore::Rt_Release_Resources()
{
	Rt_Release_Scene();
	M->rt_tile_count = 0;
	M->rt_tile_fill = nullptr;
	M->rt_tile_user = nullptr;
	M->rt_tiles_open = false;
	delete M->rt_tiles;			// before the cache: its structures go with the buffers
	M->rt_tiles = nullptr;
	Gpu_Release(M->rt_tile_ib);
	delete M->rt_cache;
	M->rt_cache = nullptr;
	delete M->rt_frame_cache;
	M->rt_frame_cache = nullptr;
	delete[] M->rt_instances;
	M->rt_instances = nullptr;
	Gpu_Release(M->sh_rt_ps);
	Gpu_Release(M->sh_rt_soft_ps);
	Gpu_Release(M->sh_rt_blur_ps);
	Rt_Release_Mask_Target();
	Tm_Release_Rays();
	Rr_Release_Resources();
	M->rt_shader_failed = false;
	M->rt_soft_failed = false;
}

bool RenderCore::Rt_Ensure_Mask_Target()
{
	if (M->rt_mask_tex) return true;
	if (!M->device) return false;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = M->scene_width; td.Height = M->scene_height; td.MipLevels = 1; td.ArraySize = 1;
	td.Format = GPU_FORMAT_R8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->rt_mask_tex)) ||
		FAILED(M->device->CreateRenderTargetView(M->rt_mask_tex, nullptr, &M->rt_mask_rtv)) ||
		FAILED(M->device->CreateShaderResourceView(M->rt_mask_tex, nullptr, &M->rt_mask_srv))) {
		Rt_Release_Mask_Target();
		return false;
	}
	return true;
}

void RenderCore::Rt_Release_Mask_Target()
{
	Gpu_Release(M->rt_mask_srv);
	Gpu_Release(M->rt_mask_rtv);
	Gpu_Release(M->rt_mask_tex);
}

void RenderCore::Rt_Buffer_Written(void* buffer)
{
	if (M->rt_cache && buffer) M->rt_cache->Buffer_Written(buffer);
}

// Instances for the terrain tiles reported in this scene pass, appended at instances. false (and instances as before) if a
// tile could not be made: the terrain draws then go into the scene as they are.
bool RenderCore::Rt_Add_Terrain_Tiles(GpuRayTracing* rt, unsigned frame, unsigned& instances, unsigned& built)
{
	if (!M->rt_tile_count || !M->rt_tile_fill || instances + M->rt_tile_count > RT_INSTANCE_MAX) return false;
	if (!M->rt_tile_ib) {
		static unsigned short indices[RT_TILE_INDICES];
		Rt_Tile_Indices(indices);
		GPU_BUFFER_DESC bd;
		::ZeroMemory(&bd, sizeof(bd));
		bd.ByteWidth = static_cast<UINT>(sizeof(indices));
		bd.Usage = GPU_USAGE_DEFAULT;
		bd.BindFlags = GPU_BIND_INDEX_BUFFER;
		GPU_SUBRESOURCE_DATA init;
		::ZeroMemory(&init, sizeof(init));
		init.pSysMem = indices;
		if (FAILED(M->device->CreateBuffer(&bd, &init, &M->rt_tile_ib)) || !M->rt_tile_ib) {
			M->rt_tile_ib = nullptr;
			return false;
		}
	}
	if (!M->rt_tiles) M->rt_tiles = new RtTileTable(MAX_IDLE_FRAMES, Release_Tile, M->rt_cache);
	M->rt_tiles->Expire(frame);

	const unsigned first = instances;
	std::vector<float> positions;
	for (unsigned k = 0; k < M->rt_tile_count; ++k) {
		const RenderTerrainRayTile& tile = M->rt_tile_list[k];
		GpuBuffer* vb = static_cast<GpuBuffer*>(M->rt_tiles->Find(tile.x, tile.y, tile.version, frame));
		if (!vb) {
			positions.resize(static_cast<size_t>(RT_TILE_VERTICES) * 3);
			M->rt_tile_fill(M->rt_tile_user, tile.x, tile.y, positions.data());
			GPU_BUFFER_DESC bd;
			::ZeroMemory(&bd, sizeof(bd));
			bd.ByteWidth = static_cast<UINT>(RT_TILE_VERTICES * 3 * sizeof(float));
			bd.Usage = GPU_USAGE_DEFAULT;
			bd.BindFlags = GPU_BIND_VERTEX_BUFFER;
			GPU_SUBRESOURCE_DATA init;
			::ZeroMemory(&init, sizeof(init));
			init.pSysMem = positions.data();
			if (FAILED(M->device->CreateBuffer(&bd, &init, &vb)) || !vb) {
				instances = first;
				return false;
			}
			M->rt_tiles->Add(tile.x, tile.y, tile.version, vb, frame);
		}
		const RtKey key = { vb, M->rt_tile_ib, 0, TILE_STRIDE, 0, RT_TILE_INDICES, 0 };
		GpuAccelStructure* blas = static_cast<GpuAccelStructure*>(M->rt_cache->Find(key, frame));
		if (!blas) {
			GPU_RT_GEOMETRY_DESC geometry;
			::ZeroMemory(&geometry, sizeof(geometry));
			geometry.vb = vb;
			geometry.vb_stride = TILE_STRIDE;
			geometry.vertex_count = RT_TILE_VERTICES;
			geometry.ib = M->rt_tile_ib;
			geometry.index_format = GPU_FORMAT_R16_UINT;
			geometry.index_count = RT_TILE_INDICES;
			geometry.flags = GPU_RT_GEOMETRY_OPAQUE;
			if (FAILED(rt->CreateBottomLevel(&geometry, &blas)) || !blas) {
				instances = first;
				return false;
			}
			if (!M->rt_cache->Add(key, blas, frame)) {
				blas->Release();		// the cache is full of structures used in this frame
				instances = first;
				return false;
			}
			++built;
			M->rt_stat_tile_built += 1.0;
		}
		const unsigned id = Rt_Take_Instance(instances);
		if (id == RT_INSTANCE_MAX) {
			instances = first;
			return false;
		}
		GPU_RT_INSTANCE& instance = M->rt_instances[id];
		instance.blas = blas;
		::ZeroMemory(instance.transform, sizeof(instance.transform));
		instance.transform[0][0] = instance.transform[1][1] = instance.transform[2][2] = 1.0f;
		instance.id = id;
		instance.mask = RT_MASK_GROUND;
		instance.flags = 0;
		if (M->rr_records && Rt_Reflections_Wanted()) Rr_Describe(instance.id, blas, nullptr);
	}
	return true;
}

void RenderCore::Rt_Ensure_Caches()
{
	if (M->rt_cache) return;
	M->rt_cache = new RtBlasCache(MAX_CACHE_ENTRIES, MAX_IDLE_FRAMES, Release_Handle, nullptr);
	M->rt_frame_cache = new RtBlasCache(SH_MAX_CASTERS, 0, Release_Handle, nullptr);
	static_assert(RT_INSTANCE_MAX >= static_cast<int>(SH_MAX_CASTERS) + static_cast<int>(RT_TILE_MAX), "room for every tile and every caster");
	M->rt_instances = W3DNEWARRAY GPU_RT_INSTANCE[RT_INSTANCE_MAX];
	WWDEBUG_SAY(("Ray traced scene on (%s%s%s%s)\n", Rt_Sun_Wanted() ? " sun shadows" : "", Rt_Lights_Wanted() ? " light shadows" : "",
		Rt_Reflections_Wanted() ? " reflections" : "", Rt_Smoke_Wanted() ? " smoke" : ""));
}

static RtKey Rt_Caster_Key(const RenderShadowCaster& r)
{
	const RtKey key = { r.vb, r.ib, r.vb_offset, r.vb_stride, r.start, r.count, r.base_vertex };
	return key;
}

RtCasterTraits RenderCore::Rt_Traits(const RenderShadowCaster& r, bool ground) const
{
	RtCasterTraits t = {};
	t.indexed = r.ib != nullptr;
	t.triangle_list = r.topology == static_cast<unsigned>(GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	t.ground = ground;
	t.rock = (r.rt_traits & RT_TRAIT_ROCK) != 0;
	t.alpha_test = r.alpha_srv != nullptr;
	t.trees = r.vs == SH_VS_TREES;
	t.dynamic_buffers = (r.rt_traits & RT_TRAIT_DYNAMIC) != 0;
	t.preserved = (r.rt_traits & RT_TRAIT_PRESERVED) != 0;
	t.position_ok = (r.rt_traits & RT_TRAIT_POSITION) != 0;
	t.skin_count = r.skin_count;
	t.count = r.count;
	t.vb_stride = r.vb_stride;
	t.vb_bytes = r.vb_bytes;
	t.vb_offset = r.vb_offset;
	t.base_vertex = r.base_vertex;
	return t;
}

GpuAccelStructure* RenderCore::Rt_Caster_Structure(GpuRayTracing* rt, const RenderShadowCaster& r, const RtCasterTraits& t, RtBlasCache* cache,
	bool dynamic, bool& built)
{
	const unsigned frame = M->fx_frame;
	const RtKey key = Rt_Caster_Key(r);
	GpuAccelStructure* blas = static_cast<GpuAccelStructure*>(cache->Find(key, frame));
	if (blas) return blas;
	GPU_RT_GEOMETRY_DESC geometry;
	::ZeroMemory(&geometry, sizeof(geometry));
	geometry.vb = r.vb;
	geometry.vb_offset = r.vb_offset;
	geometry.vb_stride = r.vb_stride;
	geometry.vertex_count = Rt_Vertex_Count(t);
	if (t.indexed) {
		geometry.ib = r.ib;
		geometry.index_format = GPU_FORMAT_R16_UINT;
		geometry.ib_offset = r.start * 2;
		geometry.index_count = r.count - r.count % 3;
		geometry.base_vertex = r.base_vertex;
	}
	geometry.flags = GPU_RT_GEOMETRY_OPAQUE | (dynamic ? GPU_RT_BUILD_FAST : 0u);
	if (FAILED(rt->CreateBottomLevel(&geometry, &blas)) || !blas) return nullptr;
	if (!cache->Add(key, blas, frame)) {
		blas->Release();		// the cache is full of structures used in this frame
		return nullptr;
	}
	built = true;
	return blas;
}

// The terrain and its rock mantle for the light of the rock, before anything else is recorded. The tiles stay reported for
// Rt_Build_Scene, and the structures it needs later in the frame come out of the cache then.
GpuAccelStructure* RenderCore::Rt_Build_Rock_Scene()
{
	GpuRayTracing* rt = M->device->Ray_Tracing();
	if (!rt) return nullptr;
	Rt_Ensure_Caches();
	const unsigned frame = M->fx_frame;
	unsigned instances = 0, built = 0;
	if (!Rt_Add_Terrain_Tiles(rt, frame, instances, built)) return nullptr;
	unsigned rock = 0;
	for (unsigned i = 0; i < M->sh_count; ++i) {
		const RenderShadowCaster& r = M->sh_casters[i];
		if (!(r.rt_traits & RT_TRAIT_ROCK) || !r.count || !r.vb) continue;
		const RtCasterTraits t = Rt_Traits(r, true);
		if (Rt_Classify(t) != RT_REASON_GROUND) continue;
		bool added = false;
		GpuAccelStructure* blas = Rt_Caster_Structure(rt, r, t, M->rt_cache, false, added);
		if (!blas) return nullptr;
		if (added) ++built;
		const unsigned id = Rt_Take_Instance(instances);
		if (id == RT_INSTANCE_MAX) break;
		GPU_RT_INSTANCE& instance = M->rt_instances[id];
		instance.blas = blas;
		Rt_Transform_From_Row_Matrix(r.world.m, instance.transform);
		instance.id = id;
		instance.mask = RT_MASK_ROCK;
		instance.flags = 0;
		++rock;
	}
	M->rt_stat_built += built;
	GpuAccelStructure* scene = nullptr;
	if (rock == 0 || FAILED(rt->BuildTopLevel(M->rt_instances, instances, &scene))) return nullptr;
	return scene;
}

void RenderCore::Rt_Build()
{
	if (!Rt_Wanted() || !M->device->Ray_Tracing()) return;
	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_RT_BUILD));
	const double start = Cpu_Milliseconds();
	Rt_Build_Scene();
	M->rt_stat_cpu_ms += Cpu_Milliseconds() - start;
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_RT_BUILD));
}

void RenderCore::Rt_Build_Scene()
{
	Rt_Release_Scene();
	GpuRayTracing* rt = M->device->Ray_Tracing();
	if (!rt) return;
	if (Rt_Sun_Wanted() && !M->sh_rt_ps) {
		static const GPU_SHADER_MACRO macros[] = { { "SHADOW_RAYQUERY", "1" }, { nullptr, nullptr } };
		M->sh_rt_ps = Fx_Create_Pixel_Shader(M->device, "shadowmask.ps.hlsl", macros, "ps_5_0");
		if (!M->sh_rt_ps) {
			M->rt_shader_failed = true;
			WWDEBUG_SAY(("Shadows: shadowmask.ps.hlsl with SHADOW_RAYQUERY does not compile, ray traced sun shadows stay off\n"));
		}
	}
	const bool sun = Rt_Sun_Wanted();
	const bool lights = Rt_Lights_Wanted() && Lt_Ensure_Ray_Shaders();
	const bool reflections = M->rr_records != nullptr && Rt_Reflections_Wanted();
	const bool smoke = Rt_Smoke_Wanted() && Pa_Ensure_Ray_Shader();
	if (!sun && !lights && !reflections && !smoke) return;
	const unsigned char in_rays = static_cast<unsigned char>(sun ? 1 : 0);		// 1: the shadow map leaves the caster out; the other uses alone change nothing there
	if (sun && Rt_Ray_Count(RenderDevice::Get_Effect_Settings().rt_shadows) > 1 && !M->sh_rt_soft_ps && !M->rt_soft_failed) {
		static const GPU_SHADER_MACRO soft_macros[] = { { "SHADOW_RAYQUERY", "2" }, { nullptr, nullptr } };
		static const GPU_SHADER_MACRO blur_macros[] = { { "SHADOW_BLUR", "1" }, { nullptr, nullptr } };
		M->sh_rt_soft_ps = Fx_Create_Pixel_Shader(M->device, "shadowmask.ps.hlsl", soft_macros, "ps_5_0");
		M->sh_rt_blur_ps = M->sh_rt_soft_ps ? Fx_Create_Pixel_Shader(M->device, "shadowmask.ps.hlsl", blur_macros, "ps_5_0") : nullptr;
		if (!M->sh_rt_soft_ps || !M->sh_rt_blur_ps) {
			Gpu_Release(M->sh_rt_soft_ps);
			Gpu_Release(M->sh_rt_blur_ps);
			M->rt_soft_failed = true;
			WWDEBUG_SAY(("Shadows: shadowmask.ps.hlsl with several rays does not compile, one ray per pixel\n"));
		}
	}
	Rt_Ensure_Caches();

	const unsigned frame = M->fx_frame;
	M->rt_cache->Expire(frame);
	unsigned instances = 0, built = 0, built_dynamic = 0, rt_casters = 0, cutouts = 0;
	// The terrain from its tiles; the terrain's own draws are then left out of the scene and the shadow map.
	const bool tiled = Rt_Add_Terrain_Tiles(rt, frame, instances, built);
	const unsigned tile_instances = tiled ? instances : 0;
	M->rt_ground_instances = tile_instances;
	unsigned class_count[RT_REASON_COUNT] = {};
	double class_triangles[RT_REASON_COUNT] = {};
	for (unsigned i = 0; i < M->sh_count; ++i) {
		RenderShadowCaster& r = M->sh_casters[i];
		r.rt = 0;
		if (!r.count || !r.vb) continue;		// dropped
		if (tiled && (r.rt_traits & RT_TRAIT_TERRAIN_TILE)) {
			r.rt = in_rays;
			++rt_casters;
			++class_count[RT_REASON_TILE];
			class_triangles[RT_REASON_TILE] += r.count / 3;
			continue;
		}
		const RtCasterTraits t = Rt_Traits(r, i < M->sh_ground_end);
		RtReason reason = Rt_Classify(t);
		const RtReason kept = reason;
		bool cutout = false;
		if (reflections && (reason == RT_REASON_ALPHA || reason == RT_REASON_TREES) && Rr_Has_Texture(i)) {
			const RtReason as_cutout = Rt_Classify_Cutout(t);
			cutout = as_cutout == RT_REASON_RIGID || as_cutout == RT_REASON_DYNAMIC;
			if (cutout) reason = as_cutout;
		}
		if (reason == RT_REASON_RIGID || reason == RT_REASON_GROUND || reason == RT_REASON_DYNAMIC) {
			const bool dynamic = reason == RT_REASON_DYNAMIC;
			RtBlasCache* cache = dynamic ? M->rt_frame_cache : M->rt_cache;
			const unsigned triangles = (t.indexed ? r.count : Rt_Vertex_Count(t)) / 3;
			GpuAccelStructure* blas = static_cast<GpuAccelStructure*>(cache->Find(Rt_Caster_Key(r), frame));
			if (!blas) {
				const bool room = !dynamic || (cutout ? Rt_Budget_Take(M->rt_cutout_triangles, RT_CUTOUT_TRIANGLES, triangles)
													  : Rt_Budget_Take(M->rt_frame_triangles, RT_FRAME_TRIANGLES, triangles));
				if (!room) reason = RT_REASON_BUDGET;
				else {
					bool added = false;
					blas = Rt_Caster_Structure(rt, r, t, cache, dynamic, added);
					if (added) {
						++built;
						if (dynamic) ++built_dynamic;
					}
				}
			}
			const unsigned id = blas ? Rt_Take_Instance(instances) : static_cast<unsigned>(RT_INSTANCE_MAX);
			if (id != RT_INSTANCE_MAX) {
				GPU_RT_INSTANCE& instance = M->rt_instances[id];
				instance.blas = blas;
				Rt_Transform_From_Row_Matrix(r.world.m, instance.transform);
				instance.id = id;
				instance.mask = cutout ? static_cast<unsigned>(RT_MASK_CUTOUTS) : Rt_Instance_Mask(t);
				instance.flags = cutout ? (GPU_RT_INSTANCE_CUTOUT | GPU_RT_INSTANCE_TWO_SIDED)
					: ((r.rt_traits & RT_TRAIT_TWO_SIDED) ? GPU_RT_INSTANCE_TWO_SIDED : 0u);
				if (t.ground) ++M->rt_ground_instances;
				if (reflections) Rr_Describe(instance.id, blas, &r);
				if (cutout) ++cutouts;		// its shadow stays in the shadow map
				else {
					r.rt = in_rays;
					++rt_casters;
				}
			}
			else if (blas) reason = RT_REASON_BUDGET;		// no entry left
			else if (reason != RT_REASON_BUDGET) reason = RT_REASON_FAILED;
			if (cutout) reason = kept;
		}
		++class_count[reason];
		class_triangles[reason] += (t.indexed ? r.count : Rt_Vertex_Count(t)) / 3;
	}
	M->rt_frame_built = built;
	M->rt_stat_built += built;
	M->rt_stat_dynamic_built += built_dynamic;

	if (instances > 0) {
		const HRESULT hr = rt->BuildTopLevel(M->rt_instances, instances, &M->rt_top);
		if (FAILED(hr) || !M->rt_top) {
			// Every caster goes back into the shadow map.
			M->rt_top = nullptr;
			for (unsigned i = 0; i < M->sh_count; ++i) M->sh_casters[i].rt = 0;
			M->rt_ground_instances = 0;
			instances = 0;
			rt_casters = 0;
			cutouts = 0;
			WWDEBUG_SAY(("Shadows: the ray tracing scene could not be built, the shadow map draws everything\n"));
		}
	}
	M->rt_instance_count = instances;
	if (reflections) Rr_Finish();		// without a structure too: the thumbnails given out above are drawn in any case
	++M->rt_stat_frames;
	M->rt_stat_instances += instances;
	M->rt_stat_cutouts += cutouts;
	M->rt_stat_tiles += (instances > 0) ? tile_instances : 0;
	M->rt_stat_rest += M->sh_count - rt_casters;
	M->rt_tile_count = 0;
	M->rt_tile_fill = nullptr;
	M->rt_tile_user = nullptr;
	for (unsigned c = 0; c < RT_REASON_COUNT; ++c) {
		M->rt_stat_class[c] += class_count[c];
		M->rt_stat_triangles[c] += class_triangles[c];
	}
}

void RenderCore::Rt_Statistics(char* text, unsigned size)
{
	if (!text || !size) return;
	text[0] = 0;
	GpuRayTracing* rt = M->device ? M->device->Ray_Tracing() : nullptr;
	if (!rt) {
		_snprintf_s(text, size, _TRUNCATE, "RAYTRACING not used (%s)", M->device ? M->device->Ray_Tracing_Reason() : "no device");
		return;
	}
	if (M->rt_shader_failed && !Rt_Lights_Wanted() && !Rt_Smoke_Wanted()) {
		_snprintf_s(text, size, _TRUNCATE, "RAYTRACING not used (shader)");
		return;
	}
	const double frames = M->rt_stat_frames ? static_cast<double>(M->rt_stat_frames) : 1.0;
	const unsigned rays = M->rt_soft_failed ? 1u : Rt_Ray_Count(RenderDevice::Get_Effect_Settings().rt_shadows);
	_snprintf_s(text, size, _TRUNCATE, "RAYTRACING blas %u built %.0f frame %u instances %.1f rest %.1f dynbuilt %.1f cpu %.3f ms rays %u tiles %.1f tilebuilt %.0f rock %.0f lights %.1f smoke %.1f",
		M->rt_cache ? M->rt_cache->Size() : 0u, M->rt_stat_built, M->rt_frame_built, M->rt_stat_instances / frames,
		M->rt_stat_rest / frames, M->rt_stat_dynamic_built / frames, M->rt_stat_cpu_ms / frames, rays,
		M->rt_stat_tiles / frames, M->rt_stat_tile_built, M->tm_stat_frames,
		(M->lt_stat_passes > 0.0) ? M->lt_stat_shadowed / M->lt_stat_passes : 0.0, M->pl_stat_rays / frames);
	if (Rt_Reflections_Wanted()) {
		const size_t used = strlen(text);
		_snprintf_s(text + used, size - used, _TRUNCATE, " reflections thumbnails %u cutouts %.1f",
			M->rr_cells ? static_cast<unsigned>(M->rr_cells->size()) : 0u, M->rt_stat_cutouts / frames);
	}
	// Casters per class and frame with their triangles: what the next class to move into the ray would bring.
	for (unsigned c = 0; c < RT_REASON_COUNT; ++c) {
		if (M->rt_stat_class[c] <= 0.0) continue;
		const size_t used = strlen(text);
		_snprintf_s(text + used, size - used, _TRUNCATE, " %s %.1f (%.0f tris)", Rt_Reason_Name(static_cast<RtReason>(c)),
			M->rt_stat_class[c] / frames, M->rt_stat_triangles[c] / frames);
	}
}
