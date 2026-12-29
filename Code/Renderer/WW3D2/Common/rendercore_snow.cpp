/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_snow.cpp -- render core: falling snow built by the vertex shader ("snowfall").
//
// The game asks once per frame after the particles (Draw_Snow). There is no vertex buffer: snowfall.vs.hlsl gets the
// place of every flake from its number and the layers of snowfield.h.
//
// Roofs: the shadow casters of the frame are drawn a second time from straight above into a height map around the view.
// Lying snow on models (rendercore_snowcover.cpp) reads it too.
// Buildings hardly change, so the map is renewed every few frames or when the view has moved. The casters exist only with
// shadow maps; without them the snow falls everywhere.

#include <math.h>
#include <string.h>
#include "rendercore_internal.h"
#include "renderobjects.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "snowfield.h"
#include "wwdebug.h"

namespace {

const unsigned COVER_TEXELS = 1024;
const float COVER_EDGE      = SNOW_WIDE_BOX + 192.0f;	///< world; the rest is room for the view to move between two maps
const float COVER_MOVE      = 64.0f;					///< renewed when the view moved this far
const float COVER_STEP      = 32.0f;					///< grid of the map's corner
const unsigned COVER_FRAMES = 4;						///< renewed at the latest after this many frames
const unsigned COVER_STALE  = 12;						///< an older map is not used
const float COVER_ABOVE     = 200.0f;					///< above the highest ground
const float SHELTER_DEPTH   = 45.0f;					///< no snow down to this far below a surface

// Light on a flake: it scatters from all sides, so it takes a share of every sun whatever the direction.
const float LIGHT_AMBIENT   = 1.0f;
const float LIGHT_SUN       = 0.65f;
const float LIGHT_FILL      = 0.35f;		///< the lights after the sun, out of reach of the clouds

const float FADE_DISTANCE   = 2.0f;			///< soft edge in front of the scene (world)

}  // namespace

bool RenderCore::Sn_Ensure_Resources()
{
	if (M->sn_failed || !M->device) return false;
	if (M->sn_vs) return true;
	if (!Fx_Ensure_Resources()) return false;
	unsigned length = 0;
	char* source = Load_Shader_Source("snowfall.vs.hlsl", &length);
	GpuBlob* code = nullptr;
	if (source && SUCCEEDED(Compile_FFP_Shader(source, length, "snowfall.vs.hlsl", nullptr, "vs_4_0", &code)) && code)
		M->device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &M->sn_vs);
	if (code) code->Release();
	delete[] source;
	M->sn_ps = Fx_Create_Pixel_Shader(M->device, "snowfall.ps.hlsl", nullptr);
	M->sn_cb = Create_Constant_Buffer(M->device, sizeof(FFPSnowCB));
	GPU_DEPTH_STENCIL_DESC dd;
	::ZeroMemory(&dd, sizeof(dd));
	dd.DepthEnable    = TRUE;
	dd.DepthWriteMask = GPU_DEPTH_WRITE_MASK_ZERO;
	dd.DepthFunc      = GPU_COMPARISON_LESS_EQUAL;
	if (FAILED(M->device->CreateDepthStencilState(&dd, &M->sn_depth))) M->sn_depth = nullptr;
	if (!M->sn_vs || !M->sn_ps || !M->sn_cb || !M->sn_depth) {
		WWDEBUG_SAY(("Render: snowfall.vs.hlsl or its resources unavailable, the snow stays on the CPU\n"));
		Sn_Release_Resources();
		M->sn_failed = true;
		return false;
	}
	return true;
}

bool RenderCore::Sn_Ensure_Cover()
{
	if (M->sn_cover_srv) return true;
	if (M->sn_cover_failed || !M->device) return false;
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = td.Height = COVER_TEXELS;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = GPU_FORMAT_R32_TYPELESS;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_DEPTH_STENCIL | GPU_BIND_SHADER_RESOURCE;
	bool ok = SUCCEEDED(M->device->CreateTexture2D(&td, nullptr, &M->sn_cover_tex));
	if (ok) {
		GPU_DEPTH_STENCIL_VIEW_DESC dv;
		::ZeroMemory(&dv, sizeof(dv));
		dv.Format = GPU_FORMAT_D32_FLOAT;
		dv.ViewDimension = GPU_DSV_DIMENSION_TEXTURE2D;
		GPU_SHADER_RESOURCE_VIEW_DESC sv;
		::ZeroMemory(&sv, sizeof(sv));
		sv.Format = GPU_FORMAT_R32_FLOAT;
		sv.ViewDimension = GPU_SRV_DIMENSION_TEXTURE2D;
		sv.Texture2D.MipLevels = 1;
		ok = SUCCEEDED(M->device->CreateDepthStencilView(M->sn_cover_tex, &dv, &M->sn_cover_dsv)) &&
			SUCCEEDED(M->device->CreateShaderResourceView(M->sn_cover_tex, &sv, &M->sn_cover_srv));
	}
	if (!ok) {
		WWDEBUG_SAY(("Render: height map for the snow cannot be created, it falls through roofs\n"));
		Gpu_Release(M->sn_cover_srv);
		Gpu_Release(M->sn_cover_dsv);
		Gpu_Release(M->sn_cover_tex);
		M->sn_cover_failed = true;
	}
	return ok;
}

void RenderCore::Sn_Release_Resources()
{
	M->sn_cover_valid = false;
	M->sn_frame = 0;
	Gpu_Release(M->sn_cover_srv);
	Gpu_Release(M->sn_cover_dsv);
	Gpu_Release(M->sn_cover_tex);
	Gpu_Release(M->sn_vs);
	Gpu_Release(M->sn_ps);
	Gpu_Release(M->sn_cb);
	Gpu_Release(M->sn_depth);
	M->sn_failed = false;
	M->sn_cover_failed = false;
}

// Called while the casters of the frame are still recorded. Whether it snows is known from the frame before; lying snow
// needs the map as well.
void RenderCore::Sn_Render_Cover()
{
	const bool lying = RenderDevice::Get_Effect_Settings().snow_cover > 0.0f;
	if ((!lying && (!M->sn_frame || M->fx_frame > M->sn_frame)) || !M->sh_count || !M->sh_cb_draw) return;
	if (lying) {
		const WW3DMatrixRaw& view = M->fx_view;
		const float toward = (M->fx_cb_data.projB.y < 0.0f) ? -1.0f : 1.0f;
		float camera[3], forward[3];
		for (int k = 0; k < 3; ++k) {
			camera[k] = -(view.m[3][0] * view.m[k][0] + view.m[3][1] * view.m[k][1] + view.m[3][2] * view.m[k][2]);
			forward[k] = toward * view.m[k][2];
		}
		Snow_Wide_Center(camera, forward, M->sn_wide_center);
	}
	const float corner[2] = { M->sn_wide_center[0] - 0.5f * COVER_EDGE, M->sn_wide_center[1] - 0.5f * COVER_EDGE };
	if (M->sn_cover_valid && M->fx_frame - M->sn_cover_frame < COVER_FRAMES &&
		fabsf(corner[0] - M->sn_cover_origin[0]) < COVER_MOVE && fabsf(corner[1] - M->sn_cover_origin[1]) < COVER_MOVE)
		return;
	if (!Sn_Ensure_Cover()) return;

	M->sn_cover_origin[0] = floorf(corner[0] / COVER_STEP + 0.5f) * COVER_STEP;
	M->sn_cover_origin[1] = floorf(corner[1] / COVER_STEP + 0.5f) * COVER_STEP;
	M->sn_cover_top = M->sn_ground[1] + COVER_ABOVE;
	M->sn_cover_range = M->sn_cover_top - M->sn_ground[0] + 20.0f;
	WW3DMatrixRaw& m = M->sn_cover_matrix;
	::ZeroMemory(&m, sizeof(m));
	m.m[0][0] = 2.0f / COVER_EDGE;
	m.m[1][1] = 2.0f / COVER_EDGE;
	m.m[2][2] = -1.0f / M->sn_cover_range;
	m.m[3][0] = -2.0f * M->sn_cover_origin[0] / COVER_EDGE - 1.0f;
	m.m[3][1] = -2.0f * M->sn_cover_origin[1] / COVER_EDGE - 1.0f;
	m.m[3][2] = M->sn_cover_top / M->sn_cover_range;
	m.m[3][3] = 1.0f;

	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_SNOW));
	GpuContext* c = M->context;
	GpuShaderResourceView* no_srv = nullptr;
	c->VSSetShaderResources(RENDER_SLOT_T_SNOW_COVER, 1, &no_srv);
	if (lying) c->PSSetShaderResources(RENDER_SLOT_T_SNOW_COVER, 1, &no_srv);
	M->sn_cover_active = true;
	Sh_Bind_Map_States(COVER_TEXELS);
	M->sh_instanced = Sh_Fill_Instances();
	c->OMSetRenderTargets(0, nullptr, M->sn_cover_dsv);
	c->ClearDepthStencilView(M->sn_cover_dsv, GPU_CLEAR_DEPTH, 1.0f, 0);
	Sh_Draw_Casters(M->sh_ground_known ? M->sh_ground_end : 0, M->sh_count);		// the ground shelters nothing
	M->sn_cover_active = false;
	number_of_API_calls += 3;
	Sh_End_Map();
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_SNOW));
	M->sn_cover_frame = M->fx_frame;
	M->sn_cover_valid = true;
	M->sn_stat_covers += 1.0;
}

bool RenderCore::Sn_Cover_Constants(FFPFloat4& cover, FFPFloat4& range)
{
	if (!M->sn_cover_valid || !M->sn_cover_srv || M->fx_frame - M->sn_cover_frame > COVER_STALE) return false;
	Fx_Set_Float4(cover, M->sn_cover_origin[0], M->sn_cover_origin[1], 1.0f / COVER_EDGE, static_cast<float>(COVER_TEXELS));
	Fx_Set_Float4(range, M->sn_cover_top, M->sn_cover_range, SHELTER_DEPTH, 0.0f);
	return true;
}

bool RenderCore::Draw_Snow(const RenderSnowParams& params)
{
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (!M->context || !(fx.snowfall > 0.0f) || !Sn_Ensure_Resources()) return false;
	GpuContext* c = M->context;

	// Camera in the world: columns of the view matrix; the sign of the depth axis is that of the projection.
	const WW3DMatrixRaw& view = params.view;
	const WW3DMatrixRaw proj = Taa_Jitter_Projection();
	const float toward = (proj.m[2][3] < 0.0f) ? -1.0f : 1.0f;
	SnowFieldInput in;
	for (int k = 0; k < 3; ++k) {
		in.camera[k] = -(view.m[3][0] * view.m[k][0] + view.m[3][1] * view.m[k][1] + view.m[3][2] * view.m[k][2]);
		in.forward[k] = toward * view.m[k][2];
	}
	in.milliseconds = params.milliseconds;
	in.strength = fx.snowfall;
	in.density = params.density;
	in.velocity = params.velocity;
	in.swirl = params.swirl;
	SnowFieldConstants field;
	Snow_Field_Constants(in, field);
	Snow_Wide_Center(in.camera, in.forward, M->sn_wide_center);
	const bool in_scene = !M->current_render_target;
	if (in_scene) M->sn_frame = M->fx_frame + 1;
	if (!field.flakes) return true;

	static FFPSnowCB cb;
	::ZeroMemory(&cb, sizeof(cb));
	Mat_Multiply(view, proj, cb.viewProj);
	static_assert(sizeof(cb.layer) == sizeof(field.layer) && sizeof(cb.center) == sizeof(field.center) && sizeof(cb.look) == sizeof(field.look) &&
		sizeof(cb.phase) == sizeof(field.phase) && sizeof(cb.swirl) == sizeof(field.swirl), "constants of the layers");
	::memcpy(cb.layer, field.layer, sizeof(cb.layer));
	::memcpy(cb.center, field.center, sizeof(cb.center));
	::memcpy(cb.look, field.look, sizeof(cb.look));
	::memcpy(cb.phase, field.phase, sizeof(cb.phase));
	::memcpy(&cb.swirl, field.swirl, sizeof(cb.swirl));

	const FFPFrameCB& f = M->frame_cb;
	float ambient[3] = { f.ambient.x * LIGHT_AMBIENT, f.ambient.y * LIGHT_AMBIENT, f.ambient.z * LIGHT_AMBIENT };
	for (int l = 1; l < 3; ++l) {
		if (f.sunRay[l].w == 0.0f) continue;
		ambient[0] += LIGHT_FILL * f.sunDiffuse[l].x;
		ambient[1] += LIGHT_FILL * f.sunDiffuse[l].y;
		ambient[2] += LIGHT_FILL * f.sunDiffuse[l].z;
	}
	Fx_Set_Float4(cb.ambient, ambient[0], ambient[1], ambient[2], 0.0f);
	const float sun = (f.sunRay[0].w != 0.0f) ? LIGHT_SUN : 0.0f;
	Fx_Set_Float4(cb.sun, sun * f.sunDiffuse[0].x, sun * f.sunDiffuse[0].y, sun * f.sunDiffuse[0].z, 0.0f);
	const bool clouds = M->cf_active && M->cf_noise_srv;
	if (clouds) {
		::memcpy(&cb.cloud[0], M->cf_data.sun, sizeof(cb.cloud[0]));
		::memcpy(&cb.cloud[1], M->cf_data.shape, sizeof(cb.cloud[1]));
		::memcpy(&cb.cloud[2], M->cf_data.drift, sizeof(cb.cloud[2]));
	}
	const bool lights = Tl_Ensure_Buffer();
	Fx_Set_Float4(cb.right, view.m[0][0], view.m[1][0], view.m[2][0], 0.5f * fabsf(proj.m[1][1]) * static_cast<float>(M->viewport.Height));
	Fx_Set_Float4(cb.up, view.m[0][1], view.m[1][1], view.m[2][1], lights ? 1.0f : 0.0f);
	const bool cover = Sn_Cover_Constants(cb.cover, cb.coverRange);
	GpuShaderResourceView* shroud = params.shroud ? params.shroud->srv : nullptr;
	if (shroud) Fx_Set_Float4(cb.shroud, params.shroud_scale[0], params.shroud_scale[1], params.shroud_offset[0], params.shroud_offset[1]);
	const bool soft = in_scene && M->fx_depth_valid && M->fx_depth_handle;
	Fx_Set_Float4(cb.flags, shroud ? 1.0f : 0.0f, soft ? 1.0f / FADE_DISTANCE : 0.0f, 0.0f, 0.0f);
	// The light pass has lit the scene already and no later pass tints the flakes: its strongest lights go along.
	if (in_scene && M->pl_frame == M->fx_frame + 1) {
		const FFPParticleLightsCB& near_lights = M->pl_cb_data;
		unsigned count = static_cast<unsigned>(near_lights.info.x);
		if (count > FFP_SNOW_LIGHTS) count = FFP_SNOW_LIGHTS;
		for (unsigned i = 0; i < count; ++i) {
			const FFPFloat4& color = near_lights.color[i];
			cb.light[i] = near_lights.pos[i];
			cb.lightAxis[i] = near_lights.axis[i];
			Fx_Set_Float4(cb.lightColor[i], fx.lights * color.x, fx.lights * color.y, fx.lights * color.z, 0.0f);
		}
		cb.flags.z = static_cast<float>(count);
		cb.flags.w = 1.0f;
	}
	Upload_Constant_Buffer(c, M->sn_cb, &cb, sizeof(cb));
	if (M->fx_cb_dirty) Fx_Upload_Constants();

	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_SNOW_DRAW));
	c->OMSetRenderTargets(1, &M->bound_rtv, M->bound_dsv);
	c->IASetInputLayout(nullptr);
	c->IASetPrimitiveTopology(GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	c->VSSetShader(M->sn_vs, nullptr, 0);
	c->PSSetShader(M->sn_ps, nullptr, 0);
	c->VSSetConstantBuffers(RENDER_SLOT_CB_SNOW, 1, &M->sn_cb);
	c->PSSetConstantBuffers(RENDER_SLOT_CB_SNOW, 1, &M->sn_cb);
	c->PSSetConstantBuffers(RENDER_SLOT_CB_EFFECTS, 1, &M->fx_cb);
	c->VSSetConstantBuffers(RENDER_SLOT_CB_TERRAIN_LIGHTS, 1, lights ? &M->tl_cb : &M->tl_cb_off);
	GpuShaderResourceView* above[2] = { cover ? M->sn_cover_srv : nullptr, shroud };
	static_assert(RENDER_SLOT_T_SNOW_SHROUD == RENDER_SLOT_T_SNOW_COVER + 1, "bound together");
	c->VSSetShaderResources(RENDER_SLOT_T_SNOW_COVER, 2, above);
	if (clouds) c->VSSetShaderResources(RENDER_SLOT_T_CLOUDS, 1, &M->cf_noise_srv);
	GpuShaderResourceView* depth = soft ? M->fx_depth_handle->srv : nullptr;
	c->PSSetShaderResources(RENDER_SLOT_T_SCENE_DEPTH, 1, &depth);
	c->OMSetBlendState(M->fx_blend_premul, nullptr, 0xFFFFFFFF);
	c->OMSetDepthStencilState(M->sn_depth, 0);
	c->RSSetState(M->fx_raster);
	c->Draw(6 * field.flakes, 0);
	GpuShaderResourceView* nulls[2] = { nullptr, nullptr };
	c->VSSetShaderResources(RENDER_SLOT_T_SNOW_COVER, 2, nulls);
	c->PSSetShaderResources(RENDER_SLOT_T_SCENE_DEPTH, 1, nulls);
	number_of_API_calls += 18;
	Fx_Restore_Bindings();
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_SNOW_DRAW));
	M->sn_stat_frames += 1.0;
	M->sn_stat_flakes += static_cast<double>(field.flakes);
	return true;
}
