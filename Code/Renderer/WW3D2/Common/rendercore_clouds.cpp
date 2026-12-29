/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_clouds.cpp -- render core: cloud field over the map ("clouds") and mist near the ground ("groundmist").
//
// Clouds: one tiling noise texture (cloudfield.h) shades everything the sun lights. The opaque scene gets it in the shadow
// mask (shadowmask.ps.hlsl with CLOUDS, Sh_Apply), the water and lit particles, which are drawn later, in their own
// shaders. While the field is active the game leaves out its cloud texture on terrain, roads and bridges.
//
// Mist: atmosphere.ps.hlsl marches the layer above the ground at half resolution and lights it through the shadow map, the
// terrain map, the clouds and the ray traced scene. The same path draws the sun shafts without mist while a ray traced scene
// is present: its casters are missing in the shadow map, so the full resolution pass (ATMOSPHERE) would not see them, and
// a ray per step would be too slow there.

#include <string.h>
#include "rendercore_internal.h"
#include "renderobjects.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "wwdebug.h"

namespace {

// Density at the ground per world unit at strength 1, scale height and thickness of the layer (world). Seen from the usual
// camera the mist takes about a tenth of the light at the ground.
const float MIST_DENSITY    = 0.0025f;
const float MIST_HEIGHT     = 30.0f;
const float MIST_LAYER      = 4.0f * MIST_HEIGHT;
// A low sun comes with denser mist, a high one with thinner: factor at the horizon and in the zenith.
const float MIST_LOW_SUN    = 1.6f;
const float MIST_HIGH_SUN   = 0.7f;
// Swathes: period of the noise (world), drift (world units per second), strength.
const float MIST_PERIOD     = 900.0f;
const double MIST_DRIFT[2]  = { 7.0, 4.0 };
const float MIST_SWATHES    = 0.75f;
// Color in the shade: share of the ambient light and tint; gain of the sun light the mist scatters. Together they keep the
// mist about as bright as the ground it covers.
const float MIST_AMBIENT    = 0.7f;
const float MIST_TINT[3]    = { 0.90f, 0.95f, 1.0f };
const float MIST_SUN        = 0.8f;

float Clamp2(float v)
{
	return (v < 0.0f) ? 0.0f : ((v > 2.0f) ? 2.0f : v);
}

}  // namespace

// --- Cloud field ---------------------------------------------------------------------------------------

bool RenderCore::Cf_Ensure_Noise()
{
	if (M->cf_noise_srv) return true;
	if (M->cf_failed || !M->device) return false;
	unsigned char* texels = W3DNEWARRAY unsigned char[static_cast<size_t>(CLOUD_NOISE_SIZE) * static_cast<size_t>(CLOUD_NOISE_SIZE)];
	Cloud_Noise(texels);
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = CLOUD_NOISE_SIZE;  td.Height = CLOUD_NOISE_SIZE;  td.MipLevels = 1;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_R8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_IMMUTABLE;
	td.BindFlags = GPU_BIND_SHADER_RESOURCE;
	GPU_SUBRESOURCE_DATA init;
	::ZeroMemory(&init, sizeof(init));
	init.pSysMem = texels;
	init.SysMemPitch = CLOUD_NOISE_SIZE;
	if (FAILED(M->device->CreateTexture2D(&td, &init, &M->cf_noise_tex)) ||
		FAILED(M->device->CreateShaderResourceView(M->cf_noise_tex, nullptr, &M->cf_noise_srv))) {
		Gpu_Release(M->cf_noise_srv);
		Gpu_Release(M->cf_noise_tex);
		M->cf_failed = true;
		WWDEBUG_SAY(("Clouds: noise texture cannot be created, cloud field and ground mist stay off\n"));
	}
	delete[] texels;
	return M->cf_noise_srv != nullptr;
}

bool RenderCore::Cf_Ensure_Masks()
{
	if (M->cf_mask_failed) return false;
	const bool rays = Rt_Wanted() && M->device->Ray_Tracing() != nullptr && !M->rt_shader_failed;
	const bool soft = rays && Rt_Ray_Count(RenderDevice::Get_Effect_Settings().rt_shadows) > 1;
	const bool want[3] = { true, rays, soft };
	static const GPU_SHADER_MACRO macros[3][3] = {
		{ { "CLOUDS", "1" }, { nullptr, nullptr }, { nullptr, nullptr } },
		{ { "CLOUDS", "1" }, { "SHADOW_RAYQUERY", "1" }, { nullptr, nullptr } },
		{ { "CLOUDS", "1" }, { "SHADOW_RAYQUERY", "2" }, { nullptr, nullptr } },
	};
	for (int i = 0; i < 3; ++i) {
		if (!want[i] || M->cf_mask_tried[i]) continue;
		M->cf_mask_tried[i] = true;
		M->cf_mask_ps[i] = i ? Fx_Create_Pixel_Shader(M->device, "shadowmask.ps.hlsl", macros[i], "ps_5_0")
							 : Fx_Create_Pixel_Shader(M->device, "shadowmask.ps.hlsl", macros[i]);
		if (!M->cf_mask_ps[i])
		{
			WWDEBUG_SAY(("Clouds: shadowmask.ps.hlsl with CLOUDS (variant %d) does not compile\n", i));
		}
	}
	// Without the ray variant the ray traced casters would lose their shadows; without the third one ray per pixel is left.
	if (!M->cf_mask_ps[0] || (rays && !M->cf_mask_ps[1])) M->cf_mask_failed = true;
	return !M->cf_mask_failed;
}

void RenderCore::Cf_Begin(const RenderShadowParams& params)
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	M->cf_milliseconds = params.milliseconds;
	if (!params.clouds || fx.clouds <= 0.0f || M->sh_sun[2] <= 0.0f) return;
	if (!Cf_Ensure_Noise() || !Cf_Ensure_Masks()) return;
	const float sun[3] = { M->sh_sun[0], M->sh_sun[1], M->sh_sun[2] };
	const float color[3] = { M->sh_shadow_color[0], M->sh_shadow_color[1], M->sh_shadow_color[2] };
	Cloud_Field_Constants(sun, Clamp2(fx.clouds), params.milliseconds, color, M->cf_data);
	M->cf_active = true;
}

void RenderCore::Cf_Release_Resources()
{
	M->cf_active = false;
	Gpu_Release(M->cf_noise_srv);
	Gpu_Release(M->cf_noise_tex);
	for (int i = 0; i < 3; ++i) {
		Gpu_Release(M->cf_mask_ps[i]);
		M->cf_mask_tried[i] = false;
	}
	M->cf_failed = false;
	M->cf_mask_failed = false;
	for (int i = 0; i < 2; ++i) {
		Gpu_Release(M->gm_march_ps[i]);
		M->gm_march_tried[i] = false;
	}
	Gpu_Release(M->gm_compose_ps);
	M->gm_compose_tried = false;
	Gpu_Release(M->gm_ground_srv);
	Gpu_Release(M->gm_ground_tex);
	M->gm_ground_dirty = true;
	Gm_Release_Target();
}

bool RenderCore::Cloud_Field_Active()
{
	return M->cf_active;
}

bool RenderCore::Use_Cloud_Field(float* constants)
{
	if (!M->cf_active || !M->context || !constants) return false;
	static_assert(sizeof(M->cf_data) == 16 * sizeof(float), "four vectors");
	::memcpy(constants, &M->cf_data, sizeof(M->cf_data));
	M->context->PSSetShaderResources(RENDER_SLOT_T_WATER_CLOUDS, 1, &M->cf_noise_srv);
	++number_of_API_calls;
	return true;
}

// --- Ground mist and sun shafts with a ray traced scene --------------------------------------------------

bool RenderCore::Gm_Wanted()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (fx.ground_mist > 0.0f) return true;
	return M->rt_top && Rt_Sun_Wanted() && (fx.flags & RENDER_EFFECT_ATMOSPHERE) && fx.sun_shafts > 0.0f;
}

bool RenderCore::Gm_Ensure_Shaders(bool rays)
{
	static const GPU_SHADER_MACRO march[2][3] = {
		{ { "ATMO_PASS", "0" }, { nullptr, nullptr }, { nullptr, nullptr } },
		{ { "ATMO_PASS", "0" }, { "ATMO_RAYQUERY", "1" }, { nullptr, nullptr } },
	};
	static const GPU_SHADER_MACRO compose[2] = { { "ATMO_PASS", "1" }, { nullptr, nullptr } };
	const int k = rays ? 1 : 0;
	if (!M->gm_march_tried[k]) {
		M->gm_march_tried[k] = true;
		M->gm_march_ps[k] = Fx_Create_Pixel_Shader(M->device, "atmosphere.ps.hlsl", march[k], "ps_5_0");
		if (!M->gm_march_ps[k])
		{
			WWDEBUG_SAY(("Mist: atmosphere.ps.hlsl (march, rays %d) does not compile\n", k));
		}
	}
	if (!M->gm_compose_tried) {
		M->gm_compose_tried = true;
		M->gm_compose_ps = Fx_Create_Pixel_Shader(M->device, "atmosphere.ps.hlsl", compose, "ps_5_0");
		if (!M->gm_compose_ps)
		{
			WWDEBUG_SAY(("Mist: atmosphere.ps.hlsl (composition) does not compile\n"));
		}
	}
	return M->gm_march_ps[k] && M->gm_compose_ps;
}

bool RenderCore::Gm_Ensure_Target()
{
	if (M->gm_tex) return true;
	if (M->gm_target_failed || !M->device) return false;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = (M->scene_width + 1) / 2;  td.Height = (M->scene_height + 1) / 2;  td.MipLevels = 1;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_R16G16B16A16_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->gm_tex)) ||
		FAILED(M->device->CreateRenderTargetView(M->gm_tex, nullptr, &M->gm_rtv)) ||
		FAILED(M->device->CreateShaderResourceView(M->gm_tex, nullptr, &M->gm_srv))) {
		Gm_Release_Target();
		M->gm_target_failed = true;
		WWDEBUG_SAY(("Mist: target cannot be created\n"));
		return false;
	}
	return true;
}

void RenderCore::Gm_Release_Target()
{
	Gpu_Release(M->gm_srv);
	Gpu_Release(M->gm_rtv);
	Gpu_Release(M->gm_tex);
	M->gm_target_failed = false;
}

void RenderCore::Gm_Ensure_Ground()
{
	if (!M->gm_ground_dirty || !M->tr_heights) return;
	M->gm_ground_dirty = false;
	Gpu_Release(M->gm_ground_srv);
	Gpu_Release(M->gm_ground_tex);
	const int nx = Ground_Blocks(M->tr_width), ny = Ground_Blocks(M->tr_height);
	if (nx <= 0 || ny <= 0 || M->tr_cell <= 0.0f) return;
	float* ground = W3DNEWARRAY float[static_cast<size_t>(nx) * static_cast<size_t>(ny)];
	Ground_Smooth(M->tr_heights, M->tr_width, M->tr_height, M->tr_height_scale, ground);
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = static_cast<UINT>(nx);  td.Height = static_cast<UINT>(ny);  td.MipLevels = 1;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_R32_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_IMMUTABLE;
	td.BindFlags = GPU_BIND_SHADER_RESOURCE;
	GPU_SUBRESOURCE_DATA init;
	::ZeroMemory(&init, sizeof(init));
	init.pSysMem = ground;
	init.SysMemPitch = static_cast<UINT>(nx) * 4;
	if (FAILED(M->device->CreateTexture2D(&td, &init, &M->gm_ground_tex)) ||
		FAILED(M->device->CreateShaderResourceView(M->gm_ground_tex, nullptr, &M->gm_ground_srv))) {
		Gpu_Release(M->gm_ground_srv);
		Gpu_Release(M->gm_ground_tex);
		WWDEBUG_SAY(("Mist: ground height texture cannot be created, the mist lies above the lowest point of the map\n"));
	}
	delete[] ground;
}

// a holds the constants of Sh_Apply with those of the height fog and the shafts from Sh_Atmosphere.
bool RenderCore::Gm_Run(FFPShadowApplyCB& a, const WW3DMatrixRaw& view_to_world, bool shafts)
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	const float strength = Clamp2(fx.ground_mist);
	GpuRayTracing* ray_tracing = (M->rt_top && Rt_Sun_Wanted()) ? M->device->Ray_Tracing() : nullptr;
	// Without the ray variant the ray traced casters throw no shadow into the mist.
	const bool rays = ray_tracing && Gm_Ensure_Shaders(true);
	if ((!rays && !Gm_Ensure_Shaders(false)) || !Cf_Ensure_Noise() || !Gm_Ensure_Target()) return false;

	a.viewToWorld = view_to_world;
	Fx_Set_Float4(a.sunWorld, M->sh_sun[0], M->sh_sun[1], M->sh_sun[2], M->sh_depth_range);
	const bool split = M->sh_ter_valid && M->sh_ter_srv;
	if (strength > 0.0f) {
		Gm_Ensure_Ground();
		const float up = (M->sh_sun[2] < 0.0f) ? 0.0f : ((M->sh_sun[2] > 1.0f) ? 1.0f : M->sh_sun[2]);
		const double seconds = M->cf_milliseconds / 1000.0;
		const double move[2] = { -seconds * MIST_DRIFT[0] / MIST_PERIOD, -seconds * MIST_DRIFT[1] / MIST_PERIOD };
		Fx_Set_Float4(a.mist, MIST_DENSITY * strength * (MIST_LOW_SUN + (MIST_HIGH_SUN - MIST_LOW_SUN) * up), 1.0f / MIST_HEIGHT,
			MIST_LAYER, 1.0f / MIST_PERIOD);
		Fx_Set_Float4(a.mistMove, static_cast<float>(move[0] - floor(move[0])), static_cast<float>(move[1] - floor(move[1])),
			MIST_SWATHES, 1.0f);
		const FFPFloat4& ambient = M->frame_cb.ambient;
		Fx_Set_Float4(a.mistColor, ambient.x * MIST_AMBIENT * MIST_TINT[0], ambient.y * MIST_AMBIENT * MIST_TINT[1],
			ambient.z * MIST_AMBIENT * MIST_TINT[2], MIST_SUN * (shafts ? a.atmo.w : 1.0f));
		const bool ground = M->gm_ground_srv != nullptr;
		if (ground) {
			const float w = static_cast<float>(Ground_Blocks(M->tr_width) * GROUND_BLOCK);
			const float h = static_cast<float>(Ground_Blocks(M->tr_height) * GROUND_BLOCK);
			const float border = static_cast<float>(M->tr_border) + 0.5f;
			Fx_Set_Float4(a.ground, 1.0f / (M->tr_cell * w), 1.0f / (M->tr_cell * h), border / w, border / h);
		}
		Fx_Set_Float4(a.groundBase, ground ? 1.0f : 0.0f, M->tr_min_height, split ? 1.0f : 0.0f, 0.0f);
	}
	else {
		// Shafts alone: the medium of Sh_Atmosphere, above the lowest point of the map, without swathes and veil.
		Fx_Set_Float4(a.mist, a.atmo.x, a.atmo.y, 4.0f / a.atmo.y, 0.0f);
		Fx_Set_Float4(a.mistMove, 0.0f, 0.0f, 0.0f, 0.0f);
		Fx_Set_Float4(a.mistColor, 0.0f, 0.0f, 0.0f, a.atmo.w);
		Fx_Set_Float4(a.groundBase, 0.0f, a.atmo.z, split ? 1.0f : 0.0f, 0.0f);
	}
	Upload_Constant_Buffer(M->context, M->sh_cb_apply, &a, sizeof(a));
	if (M->fx_cb_dirty) Fx_Upload_Constants();

	GpuContext* c = M->context;
	c->PSSetConstantBuffers(RENDER_SLOT_CB_SHADOW_APPLY, 1, &M->sh_cb_apply);
	// An empty slot gets the color placeholder under Vulkan, a comparison sampler needs a depth format.
	GpuShaderResourceView* maps[4] = { M->sh_srv, split ? M->sh_ter_srv : M->sh_srv, M->cf_noise_srv, M->gm_ground_srv };
	c->PSSetShaderResources(2, 4, maps);
	GpuSamplerState* samplers[2] = { M->sh_cmp, M->sh_alpha_sampler };
	c->PSSetSamplers(1, 2, samplers);
	WW3DViewport half;
	half.X = M->viewport.X / 2;  half.Y = M->viewport.Y / 2;
	half.Width = (M->viewport.X + M->viewport.Width + 1) / 2 - half.X;
	half.Height = (M->viewport.Y + M->viewport.Height + 1) / 2 - half.Y;
	half.MinZ = 0.0f;  half.MaxZ = 1.0f;
	if (rays) ray_tracing->SetAccelerationStructure(M->rt_top);
	Fx_Full_Screen_Pass(M->gm_rtv, half, M->gm_march_ps[rays ? 1 : 0], nullptr, M->fx_depth_handle->srv, M->fx_blend_all);
	if (rays) ray_tracing->SetAccelerationStructure(nullptr);
	GpuShaderResourceView* null_srv[4] = { nullptr, nullptr, nullptr, nullptr };
	c->PSSetShaderResources(2, 4, null_srv);
	c->PSSetShaderResources(RENDER_SLOT_T_ATMO_SHROUD, 1, &M->at_shroud);
	Fx_Full_Screen_Pass(M->scene_rtv, M->viewport, M->gm_compose_ps, M->gm_srv, M->fx_depth_handle->srv, M->fx_blend_premul);
	c->PSSetShaderResources(RENDER_SLOT_T_ATMO_SHROUD, 1, null_srv);
	number_of_API_calls += 4;
	Fx_Restore_Bindings();
	M->gm_stat_frames += 1.0;
	return true;
}
