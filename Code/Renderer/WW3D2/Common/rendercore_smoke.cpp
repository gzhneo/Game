/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// rendercore_smoke.cpp -- render core: smoke that casts and receives sun shadows ("smokeshadows").
//
// Smoke and dust (the lit billboards of Draw_Particles) are drawn after the shadow mask, so the smoke of a frame is
// collected and shades the next one. Ss_Render_Map draws it from the sun into a small map of optical depth and mean light
// depth (smokefield.hlsli) in the light space of the new frame. The shadow mask darkens the opaque scene with it
// (shadowmask.ps.hlsl with CLOUDS); the particles read it and the shadow map per vertex (particles.vs.hlsl).
#include "rendercore_internal.h"
#include "smokerecord.h"
#include <math.h>

namespace {

const unsigned SMOKE_TEXELS     = 512;
const float SMOKE_DENSITY       = 0.7f;		///< share of the optical depth on the screen that counts toward the sun, strength 1
const float SMOKE_LARGEST       = 0.85f;	///< smoke never takes all of the sun
const float SMOKE_THIN          = 4.0f;		///< least half thickness of a cloud (world)
const float SMOKE_PUFF          = 0.6f;		///< half thickness of one particle (share of its size)
const float SMOKE_OWN           = 0.75f;	///< how far the smoke itself goes toward the shadow color: it scatters light inside
const float SMOKE_MAP_BIAS      = 4.0f;		///< shadow map against smoke (world)

}  // namespace

bool RenderCore::Ss_Ensure_Resources()
{
	if (M->ss_srv) return true;
	if (M->ss_failed || !M->device || !Fx_Ensure_Resources()) return false;
	unsigned length = 0;
	char* source = Load_Shader_Source("smokemap.vs.hlsl", &length);
	GpuBlob* code = nullptr;
	if (source && SUCCEEDED(Compile_FFP_Shader(source, length, "smokemap.vs.hlsl", nullptr, "vs_4_0", &code)) && code &&
		SUCCEEDED(M->device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &M->ss_vs))) {
		static_assert(sizeof(RenderParticleInstance) == 24, "instance layout below");
		GPU_INPUT_ELEMENT_DESC el[3] = {
			{ "POSITION", 0, GPU_FORMAT_R32G32B32A32_FLOAT, 0, 0,  GPU_INPUT_PER_INSTANCE_DATA, 1 },
			{ "COLOR",    0, GPU_FORMAT_R8G8B8A8_UNORM,     0, 16, GPU_INPUT_PER_INSTANCE_DATA, 1 },
			{ "TEXCOORD", 0, GPU_FORMAT_R8G8B8A8_UINT,      0, 20, GPU_INPUT_PER_INSTANCE_DATA, 1 },
		};
		if (FAILED(M->device->CreateInputLayout(el, 3, code->GetBufferPointer(), code->GetBufferSize(), &M->ss_layout))) M->ss_layout = nullptr;
	}
	if (code) code->Release();
	delete[] source;
	M->ss_ps = Fx_Create_Pixel_Shader(M->device, "smokemap.ps.hlsl", nullptr);
	M->ss_cb = Create_Constant_Buffer(M->device, sizeof(FFPSmokeMapCB));

	// Densities add up; the alpha channel keeps the nearest point.
	GPU_BLEND_DESC bd;
	::ZeroMemory(&bd, sizeof(bd));
	GPU_RENDER_TARGET_BLEND_DESC& rt = bd.RenderTarget[0];
	rt.BlendEnable = TRUE;
	rt.SrcBlend = GPU_BLEND_ONE;       rt.DestBlend = GPU_BLEND_ONE;       rt.BlendOp = GPU_BLEND_OP_ADD;
	rt.SrcBlendAlpha = GPU_BLEND_ONE;  rt.DestBlendAlpha = GPU_BLEND_ONE;  rt.BlendOpAlpha = GPU_BLEND_OP_MAX;
	rt.RenderTargetWriteMask = GPU_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(M->device->CreateBlendState(&bd, &M->ss_blend))) M->ss_blend = nullptr;

	GPU_TEXTURE2D_DESC td;
	::ZeroMemory(&td, sizeof(td));
	td.Width = td.Height = SMOKE_TEXELS;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = GPU_FORMAT_R16G16B16A16_FLOAT;
	td.SampleDesc.Count = 1;
	td.Usage = GPU_USAGE_DEFAULT;
	td.BindFlags = GPU_BIND_RENDER_TARGET | GPU_BIND_SHADER_RESOURCE;
	if (!M->ss_vs || !M->ss_layout || !M->ss_ps || !M->ss_cb || !M->ss_blend ||
		FAILED(M->device->CreateTexture2D(&td, nullptr, &M->ss_tex)) ||
		FAILED(M->device->CreateRenderTargetView(M->ss_tex, nullptr, &M->ss_rtv)) ||
		FAILED(M->device->CreateShaderResourceView(M->ss_tex, nullptr, &M->ss_srv))) {
		WWDEBUG_SAY(("Smoke shadows: smokemap shaders or the map unavailable, smoke casts no shadow\n"));
		Ss_Release_Resources();
		M->ss_failed = true;
		return false;
	}
	return true;
}

void RenderCore::Ss_Clear_Record()
{
	if (!M->ss_record) return;
	for (unsigned g = 0; g < M->ss_record->groups; ++g)
		static_cast<GpuShaderResourceView*>(M->ss_record->group[g].texture)->Release();
	M->ss_record->groups = 0;
	M->ss_record->count = 0;
}

void RenderCore::Ss_Release_Resources()
{
	Ss_Clear_Record();
	delete M->ss_record;
	M->ss_record = nullptr;
	delete[] M->ss_sorted;
	M->ss_sorted = nullptr;
	delete[] M->ss_batch;
	M->ss_batch = nullptr;
	M->ss_batch_count = 0;
	M->ss_shade = false;
	M->ss_valid = false;
	Gpu_Release(M->ss_srv);
	Gpu_Release(M->ss_rtv);
	Gpu_Release(M->ss_tex);
	Gpu_Release(M->ss_blend);
	Gpu_Release(M->ss_cb);
	Gpu_Release(M->ss_ps);
	Gpu_Release(M->ss_layout);
	Gpu_Release(M->ss_vs);
	M->ss_failed = false;
}

// Smoke of the scene in a frame with shadow maps; the light and the mask of this frame are done already.
bool RenderCore::Ss_Collecting()
{
	return M->ss_shade && !M->current_render_target;
}

void RenderCore::Ss_Keep_Batch(const RenderParticleInstance* particles, unsigned count)
{
	M->ss_batch_count = 0;
	if (!Ss_Collecting()) return;
	if (!M->ss_batch) M->ss_batch = W3DNEWARRAY RenderParticleInstance[SMOKE_MAX_PARTICLES];
	M->ss_batch_count = (count < SMOKE_MAX_PARTICLES) ? count : static_cast<unsigned>(SMOKE_MAX_PARTICLES);
	::memcpy(M->ss_batch, particles, M->ss_batch_count * sizeof(RenderParticleInstance));
}

void RenderCore::Ss_Collect_Batch(unsigned first, unsigned count, const RenderParticleSetup& setup)
{
	if (first >= M->ss_batch_count) return;
	const unsigned rest = M->ss_batch_count - first;
	Ss_Collect(M->ss_batch + first, (count < rest) ? count : rest, setup);
}

void RenderCore::Ss_Collect(const RenderParticleInstance* particles, unsigned count, const RenderParticleSetup& setup)
{
	if (!Ss_Collecting() || !setup.lit || !setup.billboard) return;
	const WW3DTextureHandle t = M->textures[0];
	GpuShaderResourceView* srv = t ? t->srv : nullptr;
	if (!srv) return;
	if (!M->ss_record) {
		M->ss_record = W3DNEW SmokeRecord;
		M->ss_record->groups = 0;
		M->ss_record->count = 0;
	}
	if (M->ss_record_frame != M->fx_frame) {
		Ss_Clear_Record();
		M->ss_record_frame = M->fx_frame;
	}
	if (Smoke_Add(*M->ss_record, srv, setup.uv, particles, count)) srv->AddRef();		// held until the map is drawn
}

void RenderCore::Ss_Render_Map()
{
	M->ss_valid = false;
	M->ss_shade = false;
	const RenderEffectSettings& fx = RenderDevice::Get_Effect_Settings();
	if (!(fx.smoke_shadows > 0.0f)) {
		Ss_Clear_Record();
		return;
	}
	// The mask with CLOUDS also holds the smoke; it needs the noise texture bound.
	if (!Ss_Ensure_Resources() || !Cf_Ensure_Noise() || !Cf_Ensure_Masks()) return;
	const WW3DMatrixRaw& light = M->sh_light;
	const float per_world = sqrtf(light.m[0][0] * light.m[0][0] + light.m[1][0] * light.m[1][0] + light.m[2][0] * light.m[2][0]);
	const float strength = (fx.smoke_shadows > 2.0f) ? 2.0f : fx.smoke_shadows;
	Fx_Set_Float4(M->ss_field, SMOKE_DENSITY * strength, SMOKE_THIN / M->sh_depth_range, SMOKE_LARGEST, 0.0f);
	M->ss_shade = true;

	SmokeRecord* record = M->ss_record;
	if (!record || !record->count || M->ss_record_frame + 1 != M->fx_frame || !Pa_Ensure_Resources() || !M->pa_table_valid) return;
	if (!M->ss_sorted) M->ss_sorted = W3DNEWARRAY RenderParticleInstance[SMOKE_MAX_PARTICLES];
	Smoke_Sort(*record, M->ss_sorted);
	unsigned offset = 0;
	static_assert(static_cast<unsigned>(SMOKE_MAX_PARTICLES) * sizeof(RenderParticleInstance) <= UP_RING_BYTES, "one upload");
	if (!Pa_Write_Ring(M->ss_sorted, record->count * static_cast<unsigned>(sizeof(RenderParticleInstance)), &offset)) return;

	Fx_Timestamp(Fx_Ts_Begin(FX_RANGE_SMOKE));
	GpuContext* c = M->context;
	if (M->pa_table_dirty) {
		Upload_Constant_Buffer(c, M->pa_table_cb, &M->pa_table, sizeof(M->pa_table));
		M->pa_table_dirty = false;
	}
	GpuShaderResourceView* nulls[3] = { nullptr, nullptr, nullptr };
	c->PSSetShaderResources(0, 3, nulls);
	c->OMSetRenderTargets(1, &M->ss_rtv, nullptr);
	const FLOAT none[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	c->ClearRenderTargetView(M->ss_rtv, none);
	GPU_VIEWPORT v;
	v.TopLeftX = 0.0f;  v.TopLeftY = 0.0f;
	v.Width = static_cast<FLOAT>(SMOKE_TEXELS);  v.Height = static_cast<FLOAT>(SMOKE_TEXELS);
	v.MinDepth = 0.0f;  v.MaxDepth = 1.0f;
	c->RSSetViewports(1, &v);
	c->RSSetState(M->fx_raster);
	c->OMSetDepthStencilState(M->fx_depth_off, 0);
	c->OMSetBlendState(M->ss_blend, nullptr, 0xFFFFFFFF);
	c->IASetInputLayout(M->ss_layout);
	c->IASetPrimitiveTopology(GPU_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	c->VSSetShader(M->ss_vs, nullptr, 0);
	c->PSSetShader(M->ss_ps, nullptr, 0);
	GpuBuffer* cbs[2] = { M->ss_cb, M->pa_table_cb };
	c->VSSetConstantBuffers(RENDER_SLOT_CB_SMOKE_MAP, 2, cbs);
	c->PSSetSamplers(0, 1, &M->sh_alpha_sampler);
	const UINT stride = static_cast<UINT>(sizeof(RenderParticleInstance)), at = offset;
	c->IASetVertexBuffers(0, 1, &M->up_ring, &stride, &at);
	number_of_API_calls += 14;

	FFPSmokeMapCB cb;
	cb.worldToLight = light;
	Fx_Set_Float4(cb.scale, per_world, SMOKE_PUFF / M->sh_depth_range, 0.0f, 0.0f);
	for (unsigned g = 0; g < record->groups; ++g) {
		const SmokeGroup& group = record->group[g];
		Fx_Set_Float4(cb.uv01, group.uv[0][0], group.uv[0][1], group.uv[1][0], group.uv[1][1]);
		Fx_Set_Float4(cb.uv23, group.uv[2][0], group.uv[2][1], group.uv[3][0], group.uv[3][1]);
		Upload_Constant_Buffer(c, M->ss_cb, &cb, sizeof(cb));
		GpuShaderResourceView* srv = static_cast<GpuShaderResourceView*>(group.texture);
		c->PSSetShaderResources(0, 1, &srv);
		c->DrawInstanced(6, group.count, 0, group.first);
		number_of_API_calls += 2;
	}
	M->ss_stat_frames += 1.0;
	M->ss_stat_particles += static_cast<double>(record->count);
	Ss_Clear_Record();
	M->pa_batch_count = 0;					// the ring may have started over
	::memset(&M->pa_cb_data, 0xFF, sizeof(M->pa_cb_data));
	Sh_End_Map();
	M->ss_valid = true;
	Fx_Timestamp(Fx_Ts_End(FX_RANGE_SMOKE));
}

// Constants and textures for lit particles; false: smoke stays as lit as before.
bool RenderCore::Ss_Bind_Particles(FFPParticleCB& cb)
{
	if (!Ss_Collecting()) return false;
	cb.worldToLight = M->sh_light;
	cb.smokeField = M->ss_field;
	if (!M->ss_valid) cb.smokeField.x = 0.0f;
	Fx_Set_Float4(cb.shadeColor, M->sh_shadow_color[0], M->sh_shadow_color[1], M->sh_shadow_color[2], SMOKE_OWN);
	const WW3DMatrixRaw& light = M->sh_light;
	const float per_world = sqrtf(light.m[0][0] * light.m[0][0] + light.m[1][0] * light.m[1][0] + light.m[2][0] * light.m[2][0]);
	Fx_Set_Float4(cb.shadeMap, static_cast<float>(SMOKE_TEXELS), static_cast<float>(M->sh_size), SMOKE_MAP_BIAS / M->sh_depth_range, 0.5f * per_world);
	GpuShaderResourceView* maps[2] = { M->ss_valid ? M->ss_srv : nullptr, M->sh_srv };
	static_assert(RENDER_SLOT_T_SMOKE_SHADOW == RENDER_SLOT_T_SMOKE + 1, "bound together");
	M->context->VSSetShaderResources(RENDER_SLOT_T_SMOKE, 2, maps);
	M->ss_bound = true;
	++number_of_API_calls;
	return true;
}

// Before the maps become targets again.
void RenderCore::Ss_Unbind()
{
	if (!M->ss_bound || !M->context) return;
	GpuShaderResourceView* nulls[2] = { nullptr, nullptr };
	M->context->VSSetShaderResources(RENDER_SLOT_T_SMOKE, 2, nulls);
	M->ss_bound = false;
	++number_of_API_calls;
}
