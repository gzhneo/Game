/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_mantle.cpp -- render core: the rock mantle ("rockmantle"), its surroundings and its ray traced light ("rtrock=n").
//
// The mantle is a finer mesh over the steep terrain, drawn after it with the terrain shaders (rendercore_boden.cpp picks the
// TERRAIN_MANTLE permutation). Three maps with one texel per map cell tell its material and the ground at its foot what lies
// around the rock (Set_Terrain_Ground_Cells, Engine/RockGround.h, rockmaterial.hlsli).
//
// Ray traced light, only with "rtshadows" and a device that offers ray tracing. The terrain announces the parts of the
// mantle one after the other (RenderMantlePass):
//
//  1. CASTERS: every tile of the mantle is recorded as a caster, nothing is drawn.
//  2. DEPTH: the visible tiles are drawn into the depth buffer only.
//  3. Trace_Terrain_Mantle: a top-level structure of its own from the terrain tiles and the mantle (their bottom-level
//     structures come from the cache the shadows use later in the frame). rockrays.ps.hlsl shoots per rock pixel one ray into
//     the cone of the sun and n rays over the hemisphere; what does not hit sees the sky, what hits sees the lit ground.
//     The result, color of the indirect light and share of the sun, is averaged over 4x4 pixels along the surface.
//  4. COLOR: the mantle is drawn with the MANTLE_LIGHT permutation, which reads that light at its pixel.
//
// Rays before the shading instead of rays in the pixel shader of the rock: only the light is averaged, not the texture,
// and hidden rock costs no rays.
//
// The shadow mask (rendercore_shadows.cpp) knows the rock pixels from two depth copies, one before the mantle and one after
// the terrain: where they differ the mantle was drawn. Rays from the rock start close to the surface there, and rock with
// ray traced light takes no terrain shadow from the mask, its light has it already.

#include <math.h>
#include <string.h>
#include "rendercore_internal.h"
#include "renderobjects.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "wwdebug.h"
#include "Engine/RockGround.h"

static const float TM_RAY_OFFSET = 0.08f;		///< start of a ray above the rock (world units), plus TM_RAY_OFFSET_W per distance
static const float TM_RAY_OFFSET_W = 0.0004f;	///< the depth buffer gets coarser with the distance
static const float TM_REACH = 500.0f;			///< length of the hemisphere rays
static const float TM_SKY = 1.12f;				///< light of the open sky in units of the ambient light
static const float TM_BOUNCE = 1.0f;			///< strength of the light from the ground
static const float TM_BOUNCE_AMBIENT = 0.55f;	///< ambient light on the ground that is hit
static const float TM_SUN_WIDTH = 0.04f;		///< penumbra per distance, as the soft shadows

bool RenderCore::Terrain_Mantle_Available()
{
	return RenderDevice::Get_Effect_Settings().rock_mantle > 0.0f && Tr_Active();
}

// ---- What lies around the rock -----------------------------------------------------------------------------------

void RenderCore::Set_Terrain_Ground_Cells(const RenderTerrainCellTexture* cells, int width, int height)
{
	Tm_Release_Ground();
	if (!cells || !M->device || !M->td_table_valid || !M->tr_heights || width != M->tr_width || height != M->tr_height) return;
	const FFPTerrainDetailCB& table = M->td_cb_data;
	const int* materials = &table.cells[0].x;
	const int* colors = &M->tr_cb_data.colors[0].x;
	const auto entry = [&](float u, float v) {
		const int column = static_cast<int>(u * table.atlas.x * table.atlas.z), row = static_cast<int>(v * table.atlas.y * table.atlas.z);
		return (column >= 0 && row >= 0 && column < table.grid.x && row < table.grid.y) ? row * table.grid.x + column : -1;
	};
	std::vector<Engine::RockGroundCell> look(static_cast<size_t>(width) * static_cast<size_t>(height));
	for (size_t i = 0; i < look.size(); ++i) {
		const RenderTerrainCellTexture& cell = cells[i];
		const int k[2] = { entry(cell.u0, cell.v0), entry(cell.u1, cell.v1) };
		const bool known[2] = { k[0] >= 0 && (static_cast<unsigned>(colors[k[0]]) >> 24) != 0, k[1] >= 0 && (static_cast<unsigned>(colors[k[1]]) >> 24) != 0 };
		if (!known[0] && !known[1]) continue;
		const float second = !known[0] ? 1.0f : (known[1] ? cell.blend : 0.0f);
		float rgb[3];
		for (int c = 0; c < 3; ++c) {
			const int shift = 16 - 8 * c;
			const float a = known[0] ? static_cast<float>((colors[k[0]] >> shift) & 0xFF) : 0.0f;
			const float b = known[1] ? static_cast<float>((colors[k[1]] >> shift) & 0xFF) : 0.0f;
			rgb[c] = a + (b - a) * second;
		}
		Engine::RockGroundCell& out = look[i];
		out.r = static_cast<unsigned char>(rgb[0] + 0.5f);
		out.g = static_cast<unsigned char>(rgb[1] + 0.5f);
		out.b = static_cast<unsigned char>(rgb[2] + 0.5f);
		out.material = static_cast<unsigned char>(materials[second > 0.5f ? k[1] : k[0]] & 0xFF);
		out.known = true;
	}
	Engine::RockGroundMaps maps;
	Engine::buildRockGround(look.data(), M->tr_heights, width, height, maps);
	const std::vector<unsigned char>* data[TM_MAPS] = { &maps.ground, &maps.soil, &maps.stone };
	for (int i = 0; i < TM_MAPS; ++i) {
		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = static_cast<UINT>(width);  td.Height = static_cast<UINT>(height);
		td.MipLevels = 1;  td.ArraySize = 1;
		td.Format = GPU_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_IMMUTABLE;
		td.BindFlags = GPU_BIND_SHADER_RESOURCE;
		GPU_SUBRESOURCE_DATA init;
		::ZeroMemory(&init, sizeof(init));
		init.pSysMem = data[i]->data();
		init.SysMemPitch = static_cast<UINT>(width) * 4;
		if (data[i]->empty() || FAILED(M->device->CreateTexture2D(&td, &init, &M->tm_map_tex[i])) ||
			FAILED(M->device->CreateShaderResourceView(M->tm_map_tex[i], nullptr, &M->tm_map_srv[i]))) {
			WWDEBUG_SAY(("Rock mantle: the maps of the ground (%d x %d) cannot be created, plain rock\n", width, height));
			Tm_Release_Ground();
			return;
		}
	}
}

bool RenderCore::Terrain_Ground_Cells_Missing()
{
	return M->tm_map_srv[0] == nullptr;
}

void RenderCore::Tm_Release_Ground()
{
	for (int i = 0; i < TM_MAPS; ++i) {
		Gpu_Release(M->tm_map_srv[i]);
		Gpu_Release(M->tm_map_tex[i]);
	}
}

bool RenderCore::Tm_Foot_Active()
{
	return M->tm_map_srv[0] != nullptr && Terrain_Mantle_Available() && Tb_Possible();
}

/// After Bind_Textures: the slots belong to texture stages the terrain does not use. The stage cache learns what is bound
/// there, so the next draw puts its own textures back.
void RenderCore::Tm_Bind(bool light)
{
	GpuShaderResourceView* srvs[4] = { light ? M->tm_light_srv[1] : M->bound_srv[RENDER_SLOT_T_ROCK_LIGHT], M->tm_map_srv[1], M->tm_map_srv[2], M->tm_map_srv[0] };
	M->context->PSSetShaderResources(RENDER_SLOT_T_ROCK_LIGHT, 4, srvs);
	for (int i = 0; i < 4; ++i) M->bound_srv[RENDER_SLOT_T_ROCK_LIGHT + i] = srvs[i];
	if (light) M->context->PSSetConstantBuffers(RENDER_SLOT_CB_ROCK_RAYS, 1, &M->tm_cb);
	number_of_API_calls += light ? 2 : 1;
}

// ---- Parts of the mantle -----------------------------------------------------------------------------------------

bool RenderCore::Terrain_Mantle_Rays()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	return fx.rt_rock > 0 && M->sh_recording && !M->current_render_target && !M->tm_rays_failed && Rt_Sun_Wanted() &&
		M->device->Ray_Tracing() != nullptr && M->tm_map_srv[0] != nullptr && Tb_Possible();
}

void RenderCore::Set_Terrain_Mantle(RenderMantlePass pass)
{
	// The first part of the scene pass: what the mask needs to tell the rock from the ground.
	if (pass != RENDER_MANTLE_OFF && M->tm_pass == RENDER_MANTLE_OFF && M->sh_recording && !M->tm_before_valid &&
		!M->current_render_target && Rt_Sun_Wanted() && M->device->Ray_Tracing())
		Tm_Copy_Depth_Before();
	if ((pass == RENDER_MANTLE_DEPTH) != (M->tm_pass == RENDER_MANTLE_DEPTH)) {
		if (pass == RENDER_MANTLE_DEPTH) {
			M->tm_color_write = M->render_states[WW3D_RS_COLORWRITEENABLE];
			M->render_states[WW3D_RS_COLORWRITEENABLE] = 0;
		}
		else
			M->render_states[WW3D_RS_COLORWRITEENABLE] = M->tm_color_write;
		M->state_keys_dirty = true;
	}
	if (pass == RENDER_MANTLE_CASTERS) M->tm_recorded = true;
	M->tm_pass = pass;
}

void RenderCore::Tm_Scene_Begin()
{
	M->tm_before_valid = false;
	M->tm_after_valid = false;
	M->tm_recorded = false;
	M->tm_lit = false;
}

void RenderCore::Tm_Copy_Depth_Before()
{
	if (!M->scene_depth) return;
	if (!M->tm_depth_tex && !Fx_Create_Depth_Copy(&M->tm_depth_tex, &M->tm_depth_rtv, &M->tm_depth_srv)) return;
	if (M->sample_count > 1) {
		if (!Fx_Resolve_Depth(M->tm_depth_rtv)) return;
	}
	else
		M->context->CopyResource(M->tm_depth_tex, M->scene_depth);
	++number_of_API_calls;
	M->tm_before_valid = true;
}

bool RenderCore::Tm_Ensure_Rays()
{
	if (!M->tm_rays_ps) {
		static const GPU_SHADER_MACRO rays[] = { { "ROCK_RAYQUERY", "1" }, { nullptr, nullptr } };
		static const GPU_SHADER_MACRO blur[] = { { "ROCK_BLUR", "1" }, { nullptr, nullptr } };
		M->tm_rays_ps = Fx_Create_Pixel_Shader(M->device, "rockrays.ps.hlsl", rays, "ps_5_0");
		M->tm_blur_ps = M->tm_rays_ps ? Fx_Create_Pixel_Shader(M->device, "rockrays.ps.hlsl", blur, "ps_5_0") : nullptr;
		M->tm_cb = M->tm_blur_ps ? Create_Constant_Buffer(M->device, sizeof(FFPRockRaysCB)) : nullptr;
		if (!M->tm_cb) {
			WWDEBUG_SAY(("Rock mantle: rockrays.ps.hlsl does not compile, the rock keeps the light without rays\n"));
			Tm_Release_Rays();
			M->tm_rays_failed = true;
			return false;
		}
	}
	for (int i = 0; i < 2; ++i) {
		if (M->tm_light_tex[i]) continue;
		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = M->scene_width; td.Height = M->scene_height; td.MipLevels = 1; td.ArraySize = 1;
		td.Format = GPU_FORMAT_R8G8B8A8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_DEFAULT;
		td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
		if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->tm_light_tex[i])) ||
			FAILED(M->device->CreateRenderTargetView(M->tm_light_tex[i], nullptr, &M->tm_light_rtv[i])) ||
			FAILED(M->device->CreateShaderResourceView(M->tm_light_tex[i], nullptr, &M->tm_light_srv[i]))) {
			Tm_Release_Targets();
			M->tm_rays_failed = true;
			return false;
		}
	}
	return true;
}

void RenderCore::Tm_Release_Targets()
{
	Tm_Scene_Begin();
	for (int i = 0; i < 2; ++i) {
		Gpu_Release(M->tm_light_srv[i]);
		Gpu_Release(M->tm_light_rtv[i]);
		Gpu_Release(M->tm_light_tex[i]);
	}
	Gpu_Release(M->tm_depth_srv);
	Gpu_Release(M->tm_depth_rtv);
	Gpu_Release(M->tm_depth_tex);
}

void RenderCore::Tm_Release_Rays()
{
	Tm_Release_Targets();
	Gpu_Release(M->tm_rays_ps);
	Gpu_Release(M->tm_blur_ps);
	Gpu_Release(M->tm_cb);
	M->tm_rays_failed = false;
}

void RenderCore::Trace_Terrain_Mantle()
{
	M->tm_lit = false;
	if (!M->tm_recorded || !M->tm_before_valid || !Terrain_Mantle_Rays() || !Tm_Ensure_Rays()) return;
	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_RT_ROCK));
	GpuAccelStructure* scene = Rt_Build_Rock_Scene();
	if (scene) {
		// The copy of the depth with the mantle; the one of the whole scene replaces it later in the frame.
		Fx_Copy_Depth();
		if (M->fx_depth_valid && M->fx_depth_handle) M->tm_lit = Tm_Shoot(scene);
		M->fx_depth_valid = false;
		scene->Release();
		if (M->tm_lit) M->tm_stat_frames += 1.0;
	}
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_RT_ROCK));
}

bool RenderCore::Tm_Shoot(GpuAccelStructure* scene)
{
	GpuRayTracing* rt = M->device->Ray_Tracing();
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	const FFPTerrainLightsCB& lights = M->tl_cb_data;
	FFPRockRaysCB cb;
	::ZeroMemory(&cb, sizeof(cb));
	if (!Mat_Inverse(M->sh_view, cb.viewToWorld)) return false;
	const float rays = static_cast<float>(fx.rt_rock > TM_MAX_RAYS ? static_cast<unsigned>(TM_MAX_RAYS) : fx.rt_rock);
	Fx_Set_Float4(cb.sun, M->sh_sun[0], M->sh_sun[1], M->sh_sun[2], M->sh_depth_range);
	const float axis[3] = { M->sh_sun[0], M->sh_sun[1], M->sh_sun[2] };
	float u[3], v[3];
	const float width = ((fx.flags & RENDER_EFFECT_SOFT_SHADOWS) && fx.shadow_soft > 0.0f) ? fx.shadow_soft : 1.0f;
	Rt_Cone_Basis(axis, Rt_Cone_Radius(TM_SUN_WIDTH, width), u, v);
	Fx_Set_Float4(cb.coneU, u[0], u[1], u[2], rays);
	// With temporal antialiasing the pattern of the rays moves on with every frame and the history averages it.
	const unsigned phase = M->taa_in_scene ? (M->fx_frame - M->taa_phase_base) & 7u : 0u;
	Fx_Set_Float4(cb.coneV, v[0], v[1], v[2], static_cast<float>(phase) * 0.125f);
	Fx_Set_Float4(cb.sunColor, lights.stat_diffuse[0].x, lights.stat_diffuse[0].y, lights.stat_diffuse[0].z, TM_REACH);
	Fx_Set_Float4(cb.ambient, lights.stat_ambient.x, lights.stat_ambient.y, lights.stat_ambient.z, TM_BOUNCE_AMBIENT);
	Fx_Set_Float4(cb.gain, TM_SKY, TM_BOUNCE, TM_RAY_OFFSET, TM_RAY_OFFSET_W);
	Fx_Set_Float4(cb.map, 1.0f / static_cast<float>(M->tr_width), 1.0f / static_cast<float>(M->tr_height), static_cast<float>(M->tr_border),
		(M->tr_cell > 0.0f) ? 1.0f / M->tr_cell : 0.1f);
	// The ground next to the rock takes terrain shadows from the mask, weakened by this share; the edge of the rock follows it.
	float terrain = fx.shadow_terrain_strength;
	terrain = (terrain < 0.0f) ? 0.0f : ((terrain > 1.0f) ? 1.0f : terrain);
	Fx_Set_Float4(cb.edge, 1.0f - M->sh_shadow_color[0], 1.0f - M->sh_shadow_color[1], 1.0f - M->sh_shadow_color[2], terrain);
	Fx_Set_Float4(cb.height, 255.0f * M->tr_height_scale, 0.0f, 0.0f, 0.0f);
	Upload_Constant_Buffer(M->context, M->tm_cb, &cb, sizeof(cb));
	if (M->fx_cb_dirty) Fx_Upload_Constants();

	GpuContext* c = M->context;
	c->PSSetConstantBuffers(RENDER_SLOT_CB_ROCK_RAYS, 1, &M->tm_cb);
	GpuShaderResourceView* inputs[2] = { M->tr_srv[2], M->tm_map_srv[0] };
	c->PSSetShaderResources(2, 2, inputs);
	rt->SetAccelerationStructure(scene);
	Fx_Full_Screen_Pass(M->tm_light_rtv[0], M->viewport, M->tm_rays_ps, M->tm_depth_srv, M->fx_depth_handle->srv, M->fx_blend_all);
	rt->SetAccelerationStructure(nullptr);
	Fx_Full_Screen_Pass(M->tm_light_rtv[1], M->viewport, M->tm_blur_ps, M->tm_light_srv[0], M->fx_depth_handle->srv, M->fx_blend_all);
	GpuShaderResourceView* none[2] = { nullptr, nullptr };
	c->PSSetShaderResources(2, 2, none);
	number_of_API_calls += 4;
	Fx_Restore_Bindings();
	return true;
}
