/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// smokemap.ps.hlsl -------------------------------------------------------------------------------
//
// Optical depth of a smoke particle for the smoke map (smokefield.hlsli). Blended rgb ADD, a MAX.
// ------------------------------------------------------------------------------------------------

Texture2D    sm_texture : register(t0);
SamplerState sm_sampler : register(s0);

struct SMOKE_OUT
{
	float4	pos  : SV_Position;
	float4	uv_a : TEXCOORD0;
	float2	depth : TEXCOORD1;
};

float4 main(SMOKE_OUT i) : SV_Target
{
	const float a = sm_texture.Sample(sm_sampler, i.uv_a.xy).a * i.uv_a.z;
	clip(a - 0.02);			// the empty corners of a quad must not count as its nearest point
	const float depth = -log(1.0 - min(a, 0.95));
	return float4(depth, depth * i.depth.x, 0.0, 1.0 - (i.depth.x - i.depth.y));
}
