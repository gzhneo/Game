/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_water.cpp -- what the water takes from the scene and gives to it.
//
//  - Shadows (Set_Shadow_Receiver): the water shaders look up the sun's shadow of this scene pass.
//  - Water map (Set_Water_Map, Bind_Water_Map): distance to the shore, openness, wind and level by world position.
//  - Reflections (Set_Ray_Reflections): rendercore_reflections.cpp.
//  - Waves (Set_Water_Waves, Bind_Water_Waves): tiles with the slopes of open water, new in every frame.
//  - Shore wash (Set_Shore_Wash): wet ground and the water that runs up the beach, a pass over the opaque scene
//    (shorewash.ps.hlsl) before its shadows are applied and before the water is drawn.

#include "renderobjects.h"
#include "rendercore.h"
#include "renderstates.h"
#include "renderformat.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "wwdebug.h"
#include "rendercore_internal.h"

// --- Receivers after the mask ----------------------------------------------------------------------------
// Water is drawn after Scene_Opaque_Done, so the mask does not reach it. Its shaders look the shadow up themselves
// (SCENE_SHADOW, sunshadow.hlsli) in the maps, constants and ray traced scene of this scene pass, which stay valid
// until the next pass begins or the frame ends.

void RenderCore::Set_Shadow_Receiver(bool enable)
{
	M->sr_mode = enable && M->sr_valid && !M->current_render_target;
	if (!enable) M->rr_on = false;
	if (!enable && M->sr_bound) Sr_Unbind();
}

WW3DPixelShaderHandle RenderCore::Sr_Pixel_Shader(WW3DPixelShaderHandle base, bool rays, bool reflections)
{
	const int k = (rays ? 1 : 0) | (reflections ? 2 : 0);
	if (base->shadow_variant[k] || base->shadow_failed[k]) return base->shadow_variant[k];
	GPU_SHADER_MACRO macros[4];
	unsigned n = 0;
	macros[n].Name = "SCENE_SHADOW"; macros[n].Definition = "1"; ++n;
	if (rays) { macros[n].Name = "SHADOW_RAYQUERY"; macros[n].Definition = "2"; ++n; }
	if (reflections) { macros[n].Name = "REFLECTION_RAYQUERY"; macros[n].Definition = "1"; ++n; }
	macros[n].Name = nullptr; macros[n].Definition = nullptr;
	GpuBlob* code = nullptr;
	if (SUCCEEDED(Compile_FFP_Shader(base->detail_source, base->detail_source_len, base->detail_name, macros,
									 k ? "ps_5_0" : "ps_4_0", &code)) && code) {
		WW3DPixelShaderObject* obj = W3DNEW WW3DPixelShaderObject;
		::ZeroMemory(obj, sizeof(*obj));
		obj->refcount = 1;
		if (SUCCEEDED(M->device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &obj->shader)))
			base->shadow_variant[k] = obj;
		else
			delete obj;
	}
	if (code) code->Release();
	if (!base->shadow_variant[k]) {
		WWDEBUG_SAY(("Shadows: %s with SCENE_SHADOW%s%s does not compile, no shadows on that water\n", base->detail_name,
					 rays ? " and SHADOW_RAYQUERY" : "", reflections ? " and REFLECTION_RAYQUERY" : ""));
		base->shadow_failed[k] = true;
	}
	return base->shadow_variant[k];
}

void RenderCore::Sr_Bind()
{
	GpuContext* c = M->context;
	// Slots without a map of their own get the main map, as in Sh_Apply.
	GpuShaderResourceView* maps[3] = { M->sh_srv, M->sr_near ? M->sh_near_srv : M->sh_srv, M->sr_terrain ? M->sh_ter_srv : M->sh_srv };
	c->PSSetConstantBuffers(RENDER_SLOT_CB_SHADOW_APPLY, 1, &M->sh_cb_apply);
	c->PSSetShaderResources(RENDER_SLOT_T_SUN_MAP, 3, maps);
	c->PSSetSamplers(RENDER_SLOT_S_SUN_COMPARE, 1, &M->sh_cmp);
	number_of_API_calls += 3;
	Rr_Bind();
	if (M->rt_top && M->device->Ray_Tracing()) M->device->Ray_Tracing()->SetAccelerationStructure(M->rt_top);
	M->sr_bound = true;
}

void RenderCore::Sr_Unbind()
{
	// The maps become depth targets again in the next frame.
	GpuShaderResourceView* nulls[3] = { nullptr, nullptr, nullptr };
	if (M->context) {
		M->context->PSSetShaderResources(RENDER_SLOT_T_SUN_MAP, 3, nulls);
		if (M->rr_atlas_srv) M->context->PSSetShaderResources(RENDER_SLOT_T_REFLECTION, 1, nulls);
	}
	if (M->rt_top && M->device && M->device->Ray_Tracing()) M->device->Ray_Tracing()->SetAccelerationStructure(nullptr);
	number_of_API_calls++;
	M->sr_bound = false;
}

void RenderCore::Sr_End()
{
	if (M->sr_bound) Sr_Unbind();
	M->sr_mode = false;
	M->sr_valid = false;
	M->rr_on = false;
}

// --- Water map -------------------------------------------------------------------------------------------

void RenderCore::Set_Water_Map(const RenderWaterMap* map)
{
	if (!map || !map->texels || !map->width || !map->height || !M->device) {
		Wm_Release_Map();
		return;
	}
	if (M->wm_version == map->version) return;		// also after a failed attempt
	Wm_Release_Map();
	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = map->width;  td.Height = map->height;
	td.MipLevels = 1;  td.ArraySize = 1;
	td.Format = GPU_FORMAT_R16G16B16A16_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_IMMUTABLE;
	td.BindFlags = GPU_BIND_SHADER_RESOURCE;
	GPU_SUBRESOURCE_DATA init;
	init.pSysMem = map->texels;
	init.SysMemPitch = map->width * 8;
	init.SysMemSlicePitch = 0;
	if (SUCCEEDED(M->device->CreateTexture2D(&td, &init, &M->wm_tex)) &&
		FAILED(M->device->CreateShaderResourceView(M->wm_tex, nullptr, &M->wm_srv)))
		Gpu_Release(M->wm_tex);
	M->wm_version = map->version;
	const float w = map->texel * static_cast<float>(map->width), h = map->texel * static_cast<float>(map->height);
	Fx_Set_Float4(M->wm_uv, 1.0f / w, 1.0f / h, -map->origin_x / w, -map->origin_y / h);
	if (!M->wm_srv) {
		WWDEBUG_SAY(("Water map (%u x %u) cannot be created, no surf\n", map->width, map->height));
	}
}

bool RenderCore::Bind_Water_Map(bool bind)
{
	if (!M->context) return false;
	const bool ready = bind && M->wm_srv && Fx_Ensure_Resources();
	GpuShaderResourceView* srv = ready ? M->wm_srv : nullptr;
	M->context->PSSetShaderResources(RENDER_SLOT_T_WATER_MAP, 1, &srv);
	if (ready) M->context->PSSetSamplers(RENDER_SLOT_S_WATER_MAP, 1, &M->fx_linear);
	number_of_API_calls += ready ? 2 : 1;
	return ready;
}

void RenderCore::Wm_Release_Map()
{
	Gpu_Release(M->wm_srv);
	Gpu_Release(M->wm_tex);
	M->wm_version = 0;
}

// --- Waves -----------------------------------------------------------------------------------------------

void RenderCore::Set_Water_Waves(const RenderWaterWaves* waves)
{
	if (!waves || !waves->texels || !waves->size || !waves->levels || !M->device || !M->context) {
		Ww_Release_Waves();
		return;
	}
	if (M->ww_version == waves->version || M->ww_failed) return;
	if (M->ww_size != waves->size) {
		Ww_Release_Waves();
		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = td.Height = waves->size;
		td.MipLevels = waves->levels;  td.ArraySize = 1;
		td.Format = GPU_FORMAT_R16G16B16A16_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_DEFAULT;
		td.BindFlags = GPU_BIND_SHADER_RESOURCE;
		for (int i = 0; i < 3; ++i) {
			if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->ww_tex[i])) ||
				FAILED(M->device->CreateShaderResourceView(M->ww_tex[i], nullptr, &M->ww_srv[i]))) {
				Ww_Release_Waves();
				M->ww_failed = true;
				WWDEBUG_SAY(("Water waves (%u x %u) cannot be created\n", waves->size, waves->size));
				return;
			}
		}
		M->ww_size = waves->size;
		M->ww_srv[2]->AddRef();
		M->ww_short = Fx_Make_Handle(M->ww_tex[2], M->ww_srv[2], GPU_FORMAT_R16G16B16A16_UNORM, waves->size, waves->size);
	}
	const unsigned short* texels = waves->texels;
	for (int i = 0; i < 3; ++i) {
		for (unsigned level = 0; level < waves->levels; ++level) {
			const unsigned edge = waves->size >> level;
			M->context->UpdateSubresource(M->ww_tex[i], level, nullptr, texels, edge * 8, 0);
			texels += static_cast<size_t>(edge) * edge * 4;
		}
	}
	number_of_API_calls += 3 * waves->levels;
	M->ww_version = waves->version;
}

WW3DTextureHandle RenderCore::Bind_Water_Waves(bool bind)
{
	if (!M->context) return nullptr;
	const bool ready = bind && M->ww_version != 0;
	GpuShaderResourceView* none = nullptr;
	M->context->PSSetShaderResources(RENDER_SLOT_T_WAVES_SWELL, 1, ready ? &M->ww_srv[0] : &none);
	M->context->PSSetShaderResources(RENDER_SLOT_T_WAVES_WIND, 1, ready ? &M->ww_srv[1] : &none);
	number_of_API_calls += 2;
	return ready ? M->ww_short : nullptr;
}

void RenderCore::Ww_Release_Waves()
{
	if (M->ww_short) { Release_Resource(M->ww_short); M->ww_short = nullptr; }
	for (int i = 0; i < 3; ++i) {
		Gpu_Release(M->ww_srv[i]);
		Gpu_Release(M->ww_tex[i]);
	}
	M->ww_version = 0;
	M->ww_size = 0;
	M->ww_failed = false;
}

// --- Wakes and rings ---------------------------------------------------------------------------------------

void RenderCore::Set_Water_Ripples(const RenderWaterRipples* ripples)
{
	if (!M->device || !M->context) {
		Wk_Release_Ripples();
		return;
	}
	if (!ripples || !ripples->texels || !ripples->size) {
		M->wk_version = 0;		// they come and go, the texture stays
		return;
	}
	if (M->wk_version == ripples->version || M->wk_failed) return;
	if (M->wk_size != ripples->size) {
		Wk_Release_Ripples();
		GPU_TEXTURE2D_DESC td;
		::ZeroMemory(&td, sizeof(td));
		td.Width = td.Height = ripples->size;
		td.MipLevels = 1;  td.ArraySize = 1;
		td.Format = GPU_FORMAT_R16G16B16A16_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = GPU_USAGE_DEFAULT;
		td.BindFlags = GPU_BIND_SHADER_RESOURCE;
		if (FAILED(M->device->CreateTexture2D(&td, nullptr, &M->wk_tex)) ||
			FAILED(M->device->CreateShaderResourceView(M->wk_tex, nullptr, &M->wk_srv))) {
			Wk_Release_Ripples();
			M->wk_failed = true;
			WWDEBUG_SAY(("Water ripples (%u x %u) cannot be created\n", ripples->size, ripples->size));
			return;
		}
		M->wk_size = ripples->size;
	}
	M->context->UpdateSubresource(M->wk_tex, 0, nullptr, ripples->texels, ripples->size * 8, 0);
	++number_of_API_calls;
	M->wk_version = ripples->version;
}

bool RenderCore::Bind_Water_Ripples(bool bind)
{
	if (!M->context) return false;
	const bool ready = bind && M->wk_version != 0 && Fx_Ensure_Resources();
	GpuShaderResourceView* srv = ready ? M->wk_srv : nullptr;
	M->context->PSSetShaderResources(RENDER_SLOT_T_WATER_RIPPLES, 1, &srv);
	if (ready) M->context->PSSetSamplers(RENDER_SLOT_S_WATER_MAP, 1, &M->fx_linear);
	number_of_API_calls += ready ? 2 : 1;
	return ready;
}

void RenderCore::Wk_Release_Ripples()
{
	Gpu_Release(M->wk_srv);
	Gpu_Release(M->wk_tex);
	M->wk_version = 0;
	M->wk_size = 0;
	M->wk_failed = false;
}

// --- Shore wash ------------------------------------------------------------------------------------------

void RenderCore::Set_Shore_Wash(const RenderShoreWash* wash)
{
	M->sw_on = wash != nullptr;
	if (wash) M->sw_params = *wash;
}

bool RenderCore::Sw_Ensure_Resources()
{
	if (M->sw_ps) return true;
	if (M->sw_failed || !M->device) return false;
	M->sw_ps = Fx_Create_Pixel_Shader(M->device, "shorewash.ps.hlsl", nullptr);
	M->sw_cb = Create_Constant_Buffer(M->device, sizeof(FFPShoreWashCB));
	bool ok = M->sw_ps && M->sw_cb;
	GPU_SAMPLER_DESC sd;
	::ZeroMemory(&sd, sizeof(sd));
	sd.Filter         = GPU_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU       = GPU_TEXTURE_ADDRESS_WRAP;
	sd.AddressV       = GPU_TEXTURE_ADDRESS_WRAP;
	sd.AddressW       = GPU_TEXTURE_ADDRESS_WRAP;
	sd.ComparisonFunc = GPU_COMPARISON_NEVER;
	sd.MaxLOD         = GPU_FLOAT32_MAX;
	ok = ok && SUCCEEDED(M->device->CreateSamplerState(&sd, &M->sw_wrap));
	if (!ok) {
		WWDEBUG_SAY(("Water: shorewash.ps.hlsl or its states missing, no wet shore\n"));
		Sw_Release_Resources();
		M->sw_failed = true;
	}
	return ok;
}

void RenderCore::Sw_Release_Resources()
{
	Gpu_Release(M->sw_ps);
	Gpu_Release(M->sw_cb);
	Gpu_Release(M->sw_wrap);
	M->sw_failed = false;
}

void RenderCore::Sw_Run()
{
	if (!M->sw_on || !M->wm_srv || !M->fx_depth_valid || !M->fx_depth_handle) return;
	const RenderShoreWash& p = M->sw_params;
	if (!p.foam || !p.foam->srv || !p.wind || !p.wind->srv || !Sw_Ensure_Resources()) return;
	FFPShoreWashCB cb;
	if (!Mat_Inverse(M->transforms[WW3D_TS_VIEW], cb.viewToWorld)) return;
	cb.uv = M->wm_uv;
	Fx_Set_Float4(cb.waves, p.waves, p.spacing, p.stretch, 0.0f);
	Fx_Set_Float4(cb.wash, p.run_up_sea, p.run_up_lake, p.wet, p.foam_strength);
	const bool shroud = p.shroud && p.shroud->srv;
	if (shroud) Fx_Set_Float4(cb.shroud, p.shroud_uv[0], p.shroud_uv[1], p.shroud_uv[2], p.shroud_uv[3]);
	else Fx_Set_Float4(cb.shroud, 0.0f, 0.0f, 0.0f, 0.0f);
	Fx_Set_Float4(cb.foam, p.foam_color[0], p.foam_color[1], p.foam_color[2], 0.0f);
	const WW3DMatrixRaw& proj = M->transforms[WW3D_TS_PROJECTION];
	const WW3DMatrixRaw& drawn = Taa_Jitter_Projection();
	const float to_ndc = (proj.m[2][3] != 0.0f) ? 1.0f / proj.m[2][3] : 0.0f;
	Fx_Set_Float4(cb.jitter, (drawn.m[2][0] - proj.m[2][0]) * to_ndc * 0.5f * static_cast<float>(M->viewport.Width),
		(drawn.m[2][1] - proj.m[2][1]) * to_ndc * -0.5f * static_cast<float>(M->viewport.Height), 0.0f, 0.0f);
	Upload_Constant_Buffer(M->context, M->sw_cb, &cb, sizeof(cb));
	if (M->fx_cb_dirty) Fx_Upload_Constants();
	GpuContext* c = M->context;
	c->PSSetConstantBuffers(RENDER_SLOT_CB_SHORE_WASH, 1, &M->sw_cb);
	GpuShaderResourceView* maps[3] = { p.foam->srv, p.wind->srv, shroud ? p.shroud->srv : nullptr };
	c->PSSetShaderResources(2, 3, maps);
	c->PSSetSamplers(1, 1, &M->sw_wrap);
	Bind_Water_Map(true);
	Fx_Full_Screen_Pass(M->scene_rtv, M->viewport, M->sw_ps, nullptr, M->fx_depth_handle->srv, M->fx_blend_premul);
	Bind_Water_Map(false);
	GpuShaderResourceView* nulls[3] = { nullptr, nullptr, nullptr };
	c->PSSetShaderResources(2, 3, nulls);
	number_of_API_calls += 4;
	Fx_Restore_Bindings();
}
