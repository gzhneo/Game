/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rendercore_boden.cpp -- render core: terrain light per pixel ("terrainlight", RENDER_EFFECT_TERRAIN_LIGHT).
//
// The terrain is prelit on the GPU per vertex (ffp.vs.hlsl, terrainlights.hlsli: ambient, map lights, global
// lights, dynamic lights). With the switch the terrain pixel shaders take the permutation TERRAIN_LIGHT and evaluate
// the same model per pixel with the interpolated terrain normal (terrainpixellight.hlsli):
//
//  - Prepare_Draw asks Tb_Select for the permutation of a lit terrain draw in the scene target, on top of the
//    detail, rock and relief permutations that are on;
//  - the vertex stage then gets the buffer of zeros instead of cbTerrainLights, so the vertex color carries only the
//    tile color and the blend weight;
//  - Tb_Bind binds cbTerrainLights, the height field and its sampler to the pixel stage.
//
// Only while the static prelighting is in the shader. In the CPU cases (HeightMapRenderObjClass::canLightOnGpu) the
// vertex color holds the light and the draws keep the vertex path. The water reflection keeps it as well.
//
// The rock mantle ("rockmantle", Set_Terrain_Mantle) always takes this permutation, with TERRAIN_MANTLE on top: its light
// follows the normal of its own mesh, which the height field of the vertex path does not know. With the mantle the terrain
// is lit per pixel as well, also without "terrainlight": both meet in one line, and the permutation TERRAIN_FOOT spreads
// stones of the wall over the ground there (rockmaterial.hlsli). MANTLE_LIGHT: the mantle takes ray traced light
// (rendercore_mantle.cpp).

#include <string.h>
#include "rendercore_internal.h"
#include "renderobjects.h"
#include "rendercore.h"
#include "rendercb.h"
#include "renderdevice.h"
#include "renderslots.h"
#include "wwdebug.h"

bool RenderCore::Tb_Possible()
{
	if (!M->tl_mode || M->tl_cb_data.stat.x <= 0.0f || !M->tl_cb || !M->tr_srv[2]) return false;
	if (M->current_render_target || !M->context || !M->device) return false;
	if (!M->tr_height_sampler) {
		GPU_SAMPLER_DESC sd;
		::ZeroMemory(&sd, sizeof(sd));
		sd.Filter         = GPU_FILTER_MIN_MAG_MIP_LINEAR;
		sd.AddressU       = GPU_TEXTURE_ADDRESS_CLAMP;
		sd.AddressV       = GPU_TEXTURE_ADDRESS_CLAMP;
		sd.AddressW       = GPU_TEXTURE_ADDRESS_CLAMP;
		sd.MaxAnisotropy  = 1;
		sd.ComparisonFunc = GPU_COMPARISON_NEVER;
		sd.MaxLOD         = GPU_FLOAT32_MAX;
		if (FAILED(M->device->CreateSamplerState(&sd, &M->tr_height_sampler))) {
			M->tr_height_sampler = nullptr;
			return false;
		}
	}
	return true;
}

bool RenderCore::Tb_Active()
{
	if (!(RenderDevice::Get_Effect_Settings().flags & RENDER_EFFECT_TERRAIN_LIGHT) && !Tm_Foot_Active()) return false;
	if (!Tb_Possible()) return false;
	if (!M->tb_logged) {
		M->tb_logged = true;
		WWDEBUG_SAY(("Terrain light: per pixel\n"));
	}
	return true;
}

WW3DPixelShaderHandle RenderCore::Tb_Pixel_Shader(WW3DPixelShaderHandle base, bool with_detail, bool with_rock, bool with_normal, bool with_mantle, bool with_extra)
{
	const int k = (with_detail ? 1 : 0) | (with_rock ? 2 : 0) | (with_normal ? 4 : 0) | (with_mantle ? 8 : 0) | (with_extra ? 16 : 0);
	if (base->light_variant[k] || base->light_failed[k] || !base->detail_source) return base->light_variant[k];
	GPU_SHADER_MACRO macros[7];
	int m = 0;
	macros[m].Name = "TERRAIN_LIGHT"; macros[m++].Definition = "1";
	if (with_detail) { macros[m].Name = "TERRAIN_DETAIL"; macros[m++].Definition = "1"; }
	if (with_rock) { macros[m].Name = "TERRAIN_ROCK"; macros[m++].Definition = "1"; }
	if (with_normal) { macros[m].Name = "TERRAIN_NORMAL"; macros[m++].Definition = "1"; }
	if (with_mantle) { macros[m].Name = "TERRAIN_MANTLE"; macros[m++].Definition = "1"; }
	if (with_extra) { macros[m].Name = with_mantle ? "MANTLE_LIGHT" : "TERRAIN_FOOT"; macros[m++].Definition = "1"; }
	macros[m].Name = nullptr;
	macros[m].Definition = nullptr;
	GpuBlob* code = nullptr;
	if (SUCCEEDED(Compile_FFP_Shader(base->detail_source, base->detail_source_len, base->detail_name, macros, "ps_4_0", &code)) && code) {
		WW3DPixelShaderObject* obj = W3DNEW WW3DPixelShaderObject;
		::ZeroMemory(obj, sizeof(*obj));
		obj->refcount = 1;
		if (SUCCEEDED(M->device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &obj->shader)))
			base->light_variant[k] = obj;
		else
			delete obj;
	}
	if (code) code->Release();
	if (!base->light_variant[k]) {
		WWDEBUG_SAY(("Terrain light: %s with TERRAIN_LIGHT%s does not compile, %s\n", base->detail_name,
			with_mantle ? " and TERRAIN_MANTLE" : "", with_mantle ? "no rock mantle" : "vertex light there"));
		base->light_failed[k] = true;
	}
	return base->light_variant[k];
}

/// The shader file (with or without folders) is one of the terrain base pass: terrain*.ps.hlsl.
static bool Tb_Is_Base_Pass(const char* path)
{
	const char* file = path;
	for (const char* c = path; *c; ++c) if (*c == '\\' || *c == '/') file = c + 1;
	return ::strncmp(file, "terrain", 7) == 0;
}

bool RenderCore::Tb_Select(WW3DPixelShaderHandle& ps, bool with_detail, bool with_rock, bool with_normal)
{
	WW3DPixelShaderHandle base = M->pixel_shader;
	if (!base || !base->detail_source) return false;
	// ps is the terrain shader itself or the permutation of its layers chosen before
	if (ps != base && !with_detail && !with_rock && !with_normal) return false;
	if (!Tb_Active()) return false;
	// the ground at the foot of the rock; the road shader draws only the third layer of a cell and has no part in it
	const bool foot = with_rock && Tm_Foot_Active() && Tb_Is_Base_Pass(base->detail_name);
	WW3DPixelShaderHandle variant = foot ? Tb_Pixel_Shader(base, with_detail, with_rock, with_normal, false, true) : nullptr;
	M->tm_bind = variant != nullptr;
	if (!variant) variant = Tb_Pixel_Shader(base, with_detail, with_rock, with_normal, false, false);
	if (!variant) return false;
	ps = variant;
	M->tb_stat_draws += 1.0;
	return true;
}

bool RenderCore::Tm_Select(WW3DPixelShaderHandle& ps, bool with_detail, bool with_rock, bool with_normal)
{
	WW3DPixelShaderHandle base = M->pixel_shader;
	if (!base || !base->detail_source || !with_rock || !M->tm_map_srv[0] || !Tb_Possible()) return false;
	WW3DPixelShaderHandle variant = M->tm_lit ? Tb_Pixel_Shader(base, with_detail, with_rock, with_normal, true, true) : nullptr;
	M->tm_bind_light = variant != nullptr;
	if (!variant) variant = Tb_Pixel_Shader(base, with_detail, with_rock, with_normal, true, false);
	if (!variant) return false;
	M->tm_bind = true;
	ps = variant;
	return true;
}

void RenderCore::Tb_Bind()
{
	GpuContext* c = M->context;
	c->PSSetConstantBuffers(RENDER_SLOT_CB_TERRAIN_LIGHTS, 1, &M->tl_cb);
	c->PSSetShaderResources(RENDER_SLOT_T_TERRAIN_HEIGHT, 1, &M->tr_srv[2]);
	c->PSSetSamplers(RENDER_SLOT_S_TERRAIN_HEIGHT, 1, &M->tr_height_sampler);
	number_of_API_calls += 3;
}
