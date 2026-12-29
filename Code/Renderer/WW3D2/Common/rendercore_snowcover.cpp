/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// rendercore_snowcover.cpp -- render core: lying snow on models and its glitter ("snowcover").
//
// The game marks the render objects that take snow (RenderObjClass::Set_Takes_Snow: standing things on snow maps whose
// model has no snow version of its own); the mark reaches a draw through its light environment. Such draws use the
// SNOW_COVER permutation of ffp.ps.hlsl: snow on what faces up and has nothing above it, lit like the model. What lies above
// comes from the height map of the falling snow (Sn_Render_Cover) of an earlier frame; without shadow maps there is none and
// snow lies below roofs too.
//
// Ruts of vehicles ("snowtracks"): the strips of the track marks with snowtracks.ps.hlsl instead of the fixed function.
//
// Glitter: one pass over the opaque scene after the shadows (snowglitter.ps.hlsl), on every sunlit snow.
#include "rendercore_internal.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "wwdebug.h"
#include <math.h>
#include <string.h>

namespace {

const float SNOW_COLOR[3]   = { 0.84f, 0.87f, 0.92f };	///< on maps without known snow ground
const float SNOW_LEAST_LUMA = 0.70f;					///< snow on roofs is never grayer than this
const float GLITTER         = 0.9f;						///< a flash against the light of the sun

float Luma(const float* c)
{
	return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
}

}  // namespace

void RenderCore::Set_Snow_Cover(bool on)
{
	if (M->ls_model == on) return;
	M->ls_model = on;
	if (RenderDevice::Get_Effect_Settings().snow_cover > 0.0f) M->object_cb_dirty = true;
}

float RenderCore::Ls_Strength()
{
	return M->ls_model ? RenderDevice::Get_Effect_Settings().snow_cover : 0.0f;
}

bool RenderCore::Set_Snow_Tracks(bool on)
{
	M->ls_tracks = false;
	if (!on || !(RenderDevice::Get_Effect_Settings().snow_tracks > 0.0f) || M->ls_tracks_failed || !Ls_Ensure_Buffer()) return false;
	if (!M->ls_tracks_ps) {
		GpuPixelShader* shader = Fx_Create_Pixel_Shader(M->device, "snowtracks.ps.hlsl", nullptr);
		if (!shader) {
			WWDEBUG_SAY(("Tracks in snow: snowtracks.ps.hlsl unavailable, plain track marks\n"));
			M->ls_tracks_failed = true;
			return false;
		}
		WW3DPixelShaderObject* obj = W3DNEW WW3DPixelShaderObject;
		::ZeroMemory(obj, sizeof(*obj));
		obj->refcount = 1;
		obj->shader = shader;
		M->ls_tracks_ps = obj;
	}
	M->ls_tracks = true;
	return true;
}

bool RenderCore::Ls_Ensure_Buffer()
{
	if (!M->ls_cb && !M->ls_failed && M->device) {
		M->ls_cb = Create_Constant_Buffer(M->device, sizeof(FFPLyingSnowCB));
		M->ls_failed = !M->ls_cb;
		M->ls_frame = 0;
	}
	return M->ls_cb != nullptr;
}

// Everything but the glitter pass's own part; the models are drawn before that pass and get by without it.
void RenderCore::Ls_Upload()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	FFPLyingSnowCB& cb = M->ls_data;
	// Snow of the ground, half its tint: ground textures are often mixed with earth.
	const float ground = M->tr_snow_cells ? Luma(M->tr_snow_color) : 0.0f;
	const bool known = ground > 0.05f;
	const float luma = !known ? Luma(SNOW_COLOR) : (ground > SNOW_LEAST_LUMA) ? ground : SNOW_LEAST_LUMA;
	float color[3];
	for (int k = 0; k < 3; ++k) {
		const float neutral = SNOW_COLOR[k] / Luma(SNOW_COLOR);
		const float c = luma * (known ? 0.5f * (neutral + M->tr_snow_color[k] / ground) : neutral);
		color[k] = (c < 1.0f) ? c : 1.0f;
	}
	Fx_Set_Float4(cb.color, color[0], color[1], color[2], fx.snow_cover);
	if (!Sn_Cover_Constants(cb.cover, cb.coverRange)) Fx_Set_Float4(cb.cover, 0.0f, 0.0f, 0.0f, 0.0f);
	Fx_Set_Float4(cb.glitter, GLITTER * fx.snow_cover, 0.0f, known ? ground : luma, 0.0f);
	Fx_Set_Float4(cb.tracks, fx.snow_tracks, 0.0f, 0.0f, 0.0f);
	const FFPFrameCB& f = M->frame_cb;
	cb.ambient = f.ambient;
	for (int l = 0; l < 3; ++l) {
		const FFPFloat4& ray = f.sunRay[l];
		const float length = sqrtf(ray.x * ray.x + ray.y * ray.y + ray.z * ray.z);
		const bool on = ray.w != 0.0f && length > 1e-6f;
		const float scale = on ? 1.0f / length : 0.0f;
		Fx_Set_Float4(cb.sunRay[l], ray.x * scale, ray.y * scale, ray.z * scale, on ? 1.0f : 0.0f);
		cb.sunColor[l] = f.sunDiffuse[l];
	}
	Upload_Constant_Buffer(M->context, M->ls_cb, &cb, sizeof(cb));
	M->ls_frame = M->fx_frame + 1;
	M->ls_cover_frame = M->sn_cover_frame;
}

void RenderCore::Ls_Bind()
{
	if (M->ls_frame != M->fx_frame + 1 || M->ls_cover_frame != M->sn_cover_frame) Ls_Upload();
	GpuShaderResourceView* cover = (M->ls_data.cover.w > 0.0f) ? M->sn_cover_srv : nullptr;
	M->context->PSSetConstantBuffers(RENDER_SLOT_CB_LYING_SNOW, 1, &M->ls_cb);
	M->context->PSSetShaderResources(RENDER_SLOT_T_SNOW_COVER, 1, &cover);
	number_of_API_calls += 2;
	M->ls_stat_draws += 1.0;
}

void RenderCore::Ls_Run_Glitter()
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (!(fx.snow_cover > 0.0f) || !M->fx_depth_valid || !M->fx_depth_handle || M->ls_failed) return;
	M->ls_stat_frames += 1.0;
	if (M->frame_cb.sunRay[0].w == 0.0f || !Fx_Ensure_Resources() || !Ls_Ensure_Buffer() || !Fx_Ensure_Post_Target()) return;
	if (!M->ls_glitter_ps) {
		M->ls_glitter_ps = Fx_Create_Pixel_Shader(M->device, "snowglitter.ps.hlsl", nullptr);
		if (!M->ls_glitter_ps) {
			WWDEBUG_SAY(("Lying snow: snowglitter.ps.hlsl unavailable, lying snow off\n"));
			Ls_Release_Resources();
			M->ls_failed = true;
			return;
		}
	}
	FFPLyingSnowCB& cb = M->ls_data;
	if (!Mat_Inverse(M->fx_view, cb.viewToWorld)) return;
	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_GLITTER));
	const WW3DViewport full = M->viewport;
	bool copied = true;
	if (M->sample_count == 1 && M->scene_format == GPU_FORMAT_B8G8R8A8_UNORM) M->context->CopyResource(M->fx_post_tex, M->scene_color);
	else copied = Fx_Convert_Scene(M->fx_post_rtv, full);
	if (copied) {
		if (M->fx_cb_dirty) Fx_Upload_Constants();
		Ls_Upload();
		cb.glitter.y = 2.0f / (fabsf(M->fx_cb_data.projA.y) * static_cast<float>(full.Height));
		Upload_Constant_Buffer(M->context, M->ls_cb, &cb, sizeof(cb));
		M->context->PSSetConstantBuffers(RENDER_SLOT_CB_LYING_SNOW, 1, &M->ls_cb);
		Fx_Full_Screen_Pass(M->scene_rtv, full, M->ls_glitter_ps, M->fx_post_srv, M->fx_depth_handle->srv, M->fx_blend_add);
		number_of_API_calls += 3;
		Fx_Restore_Bindings();
	}
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_GLITTER));
}

void RenderCore::Ls_Release_Resources()
{
	Gpu_Release(M->ls_glitter_ps);
	Gpu_Release(M->ls_cb);
	if (M->ls_tracks_ps) { Release_Resource(M->ls_tracks_ps); M->ls_tracks_ps = nullptr; }
	M->ls_tracks = false;
	M->ls_tracks_failed = false;
	M->ls_frame = 0;
	M->ls_failed = false;
}
