/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// rendercore_skylight.cpp -- render core: ray traced sky light with color bleeding ("skylight").
//
// Runs after the sun shadows and before the dynamic lights, while the ray traced scene of the sun shadows exists, and takes
// the place of the ambient occlusion (GTAO, SSAO). Without a ray traced scene (Direct3D 11, rtshadows off) Sl_Run() returns
// false and the ambient occlusion runs as set. Passes: skylight.ps.hlsl.
#include "rendercore_internal.h"
#include "skylight.h"

namespace {

const float SKY_LENGTH   = 110.0f;		///< rays over the surface (world), fading out over the second half
const float SKY_CONTACT  = 9.0f;		///< steps through the depth copy (world)
const float SKY_FILL     = 0.35f;		///< share of the lights after the sun that counts as light from all around
const float SKY_DARKEST  = 0.08f;		///< least ambient light per channel, the factor divides by it
const float SKY_TINT[3]  = { 0.94f, 1.0f, 1.10f };

}  // namespace

bool RenderCore::Sl_Ensure_Resources()
{
	if (M->sl_tried) return M->sl_cb != nullptr;
	if (!Fx_Ensure_Resources()) return false;
	M->sl_tried = true;
	static const GPU_SHADER_MACRO passes[3][2] = { { { "SKY_PASS", "0" }, { nullptr, nullptr } }, { { "SKY_PASS", "1" }, { nullptr, nullptr } },
												   { { "SKY_PASS", "2" }, { nullptr, nullptr } } };
	bool ok = true;
	for (int i = 0; ok && i < 3; ++i) {
		M->sl_ps[i] = Fx_Create_Pixel_Shader(M->device, "skylight.ps.hlsl", passes[i], "ps_5_0");
		ok = M->sl_ps[i] != nullptr;
	}
	if (ok) M->sl_cb = Create_Constant_Buffer(M->device, sizeof(FFPSkyLightCB));
	if (!M->sl_cb)
	{
		WWDEBUG_SAY(("Sky light: skylight.ps.hlsl or its resources unavailable, ambient occlusion as set\n"));
	}
	return M->sl_cb != nullptr;
}

bool RenderCore::Sl_Ensure_Targets()
{
	if (M->sl_tex[1]) return true;
	if (M->sl_target_failed || !M->device) return false;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = (M->scene_width + 1) / 2;  td.Height = (M->scene_height + 1) / 2;  td.MipLevels = 1;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_R16G16B16A16_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	for (int i = 0; i < 2; ++i) {
		if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->sl_tex[i])) ||
			FAILED(M->device->CreateRenderTargetView(M->sl_tex[i], nullptr, &M->sl_rtv[i])) ||
			FAILED(M->device->CreateShaderResourceView(M->sl_tex[i], nullptr, &M->sl_srv[i]))) {
			Sl_Release_Targets();
			M->sl_target_failed = true;
			WWDEBUG_SAY(("Sky light: targets cannot be created, ambient occlusion as set\n"));
			return false;
		}
	}
	return true;
}

void RenderCore::Sl_Release_Targets()
{
	for (int i = 0; i < 2; ++i) {
		Gpu_Release(M->sl_srv[i]);
		Gpu_Release(M->sl_rtv[i]);
		Gpu_Release(M->sl_tex[i]);
	}
	M->sl_target_failed = false;
}

void RenderCore::Sl_Release_Resources()
{
	Sl_Release_Targets();
	for (int i = 0; i < 3; ++i) Gpu_Release(M->sl_ps[i]);
	Gpu_Release(M->sl_cb);
	M->sl_tried = false;
}

bool RenderCore::Sl_Run()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (!(fx.sky_light > 0.0f) || !M->rt_top || !Rt_Sun_Wanted() || !M->fx_depth_valid || !M->fx_depth_handle) return false;
	GpuRayTracing* ray_tracing = M->device->Ray_Tracing();
	if (!ray_tracing || !Sl_Ensure_Resources() || !Sl_Ensure_Targets() || !Fx_Ensure_Post_Target()) return false;

	FFPSkyLightCB cb;
	::ZeroMemory(&cb, sizeof(cb));
	if (!Mat_Inverse(M->fx_view, cb.viewToWorld)) return false;
	const FFPFrameCB& f = M->frame_cb;
	float ambient[3] = { f.ambient.x, f.ambient.y, f.ambient.z };
	for (int l = 1; l < 3; ++l) {
		if (f.sunRay[l].w == 0.0f) continue;
		ambient[0] += SKY_FILL * f.sunDiffuse[l].x;
		ambient[1] += SKY_FILL * f.sunDiffuse[l].y;
		ambient[2] += SKY_FILL * f.sunDiffuse[l].z;
	}
	for (float& a : ambient) if (a < SKY_DARKEST) a = SKY_DARKEST;
	Fx_Set_Float4(cb.ambient, ambient[0], ambient[1], ambient[2], fx.sky_light);
	const bool sun = f.sunRay[0].w != 0.0f;
	Fx_Set_Float4(cb.sun, sun ? f.sunDiffuse[0].x : 0.0f, sun ? f.sunDiffuse[0].y : 0.0f, sun ? f.sunDiffuse[0].z : 0.0f, M->sh_depth_range);
	Fx_Set_Float4(cb.sunWorld, M->sh_sun[0], M->sh_sun[1], M->sh_sun[2], SKY_LENGTH);
	float view[3];
	for (int k = 0; k < 3; ++k)
		view[k] = M->sh_sun[0] * M->fx_view.m[0][k] + M->sh_sun[1] * M->fx_view.m[1][k] + M->sh_sun[2] * M->fx_view.m[2][k];
	// The tessellated terrain lies up to its largest displacement off the triangles in the structure.
	Fx_Set_Float4(cb.sunView, view[0], view[1], view[2], M->tt_drawn ? Tt_Max_Displacement(fx, M->tt_rock_amp) : 0.0f);
	Fx_Set_Float4(cb.tint, SKY_TINT[0], SKY_TINT[1], SKY_TINT[2], SKY_CONTACT);
	float directions[SKY_DIRECTIONS][4];
	Sky_Directions(directions);
	static_assert(sizeof(cb.directions) == sizeof(directions), "directions of the shader");
	::memcpy(cb.directions, directions, sizeof(cb.directions));

	const WW3DViewport full = M->viewport;
	WW3DViewport half = full;
	half.X = full.X / 2;
	half.Y = full.Y / 2;
	half.Width = (full.X + full.Width + 1) / 2 - half.X;
	half.Height = (full.Y + full.Height + 1) / 2 - half.Y;

	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_SKY_LIGHT));
	bool copied = true;
	if (M->sample_count == 1 && M->scene_format == GPU_FORMAT_B8G8R8A8_UNORM) M->context->CopyResource(M->fx_post_tex, M->scene_color);
	else copied = Fx_Convert_Scene(M->fx_post_rtv, full);
	if (copied) {
		if (M->fx_cb_dirty) Fx_Upload_Constants();
		GpuContext* c = M->context;
		Upload_Constant_Buffer(c, M->sl_cb, &cb, sizeof(cb));
		c->PSSetConstantBuffers(RENDER_SLOT_CB_SKY_LIGHT, 1, &M->sl_cb);
		GpuShaderResourceView* const depth = M->fx_depth_handle->srv;
		GpuShaderResourceView* null_srv = nullptr;
		c->PSSetShaderResources(2, 1, &null_srv);
		ray_tracing->SetAccelerationStructure(M->rt_top);
		Fx_Full_Screen_Pass(M->sl_rtv[0], half, M->sl_ps[0], M->fx_post_srv, depth, M->fx_blend_all);
		ray_tracing->SetAccelerationStructure(nullptr);
		// A target leaves the output with the next one; only then it may be read.
		c->OMSetRenderTargets(1, &M->sl_rtv[1], nullptr);
		c->PSSetShaderResources(2, 1, &M->sl_srv[0]);
		Fx_Full_Screen_Pass(M->sl_rtv[1], half, M->sl_ps[1], nullptr, depth, M->fx_blend_all);
		GpuRenderTargetView* scene = M->scene_rtv;
		c->OMSetRenderTargets(1, &scene, nullptr);
		c->PSSetShaderResources(2, 1, &M->sl_srv[1]);
		Fx_Full_Screen_Pass(M->scene_rtv, full, M->sl_ps[2], M->fx_post_srv, depth, M->fx_blend_premul);
		c->PSSetShaderResources(2, 1, &null_srv);
		number_of_API_calls += 8;
		Fx_Restore_Bindings();
		M->sl_stat_frames += 1.0;
	}
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_SKY_LIGHT));
	return copied;
}
