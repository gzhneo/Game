/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// shockwave.ps.hlsl ------------------------------------------------------------------------------
//
// Pressure waves of large explosions: a thin shell around the center of each wave runs over the terrain and the
// objects and shifts their image outward, slightly brighter at the crest. The position of a pixel comes from the depth
// copy, so the ring follows hills and walls. Everything outside the shells stays bit-identical to the source.
//
// Inputs: t0 = scene, t1 = depth copy; cbEffects as in the other full screen passes; cbShockWaves (FFPShockWavesCB in
// WW3D2/rendercb.h).
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"

#define SHOCK_WAVE_MAX 8

cbuffer cbShockWaves : register(SLOT_CB_SHOCK_WAVES)
{
	float4	sk_info;					///< x = count
	float4	sk_pos[SHOCK_WAVE_MAX];		///< camera space, xyz center, w = radius of the shell
	float4	sk_shape[SHOCK_WAVE_MAX];	///< x = 1 / width of the shell, y = shift (world units), z = brightening
};

Texture2D        fx_src    : register(t0);
Texture2D<float> fx_depth  : register(t1);
SamplerState     fx_linear : register(s0);

float2 To_Pixel(float3 p)
{
	const float w = p.z * e_projB.y + e_projB.w;
	const float2 ndc = float2(p.x * e_projA.x + p.z * e_projA.z, p.y * e_projA.y + p.z * e_projA.w) / w;
	return e_view.xy + float2(ndc.x + 1.0, 1.0 - ndc.y) * 0.5 * (e_view.zw - e_view.xy);
}

float4 main(float4 pos : SV_Position) : SV_Target
{
	const float3 p = View_Position(pos.xy, fx_depth.Load(int3(pos.xy, 0)));
	float3 shift = 0.0;
	float gain = 0.0;
	const int count = (int)sk_info.x;
	for (int i = 0; i < count; ++i) {
		const float3 out_way = p - sk_pos[i].xyz;
		const float dist = length(out_way);
		const float t = (dist - sk_pos[i].w) * sk_shape[i].x;
		const float crest = saturate(1.0 - t * t);
		shift += out_way / max(dist, 1e-3) * (sk_shape[i].y * crest * crest);
		gain += sk_shape[i].z * crest * crest;
	}
	float2 at = pos.xy;
	if (any(shift != 0.0)) at += To_Pixel(p - shift) - To_Pixel(p);
	const float3 c = fx_src.SampleLevel(fx_linear, clamp(at, e_rect.xy + 0.5, e_rect.zw - 0.5) * e_source.xy, 0).rgb;
	return Fx_Scene_Out(float4(c * (1.0 + gain), 1.0));
}
