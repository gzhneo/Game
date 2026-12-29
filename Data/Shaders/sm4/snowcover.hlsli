/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowcover.hlsli --------------------------------------------------------------------------------
//
// Lying snow (snowcover): constants shared by the snow on models (ffp.ps.hlsl, SNOW_COVER) and the glitter of sunlit snow
// (snowglitter.ps.hlsl) and the ruts of vehicles (snowtracks.ps.hlsl). The C++ side is FFPLyingSnowCB in WW3D2/rendercb.h.
// ------------------------------------------------------------------------------------------------

#ifndef SNOWCOVER_HLSLI
#define SNOWCOVER_HLSLI

#include "slots.hlsli"
cbuffer cbLyingSnow : register(SLOT_CB_LYING_SNOW)
{
	float4				ls_color;		///< rgb color of the snow, w strength
	float4				ls_cover;		///< map of what lies above: xy world origin, z 1/edge length (world), w texels per edge, 0 = none
	float4				ls_coverRange;	///< x world height at depth 0, y height of the depth range
	float4				ls_glitter;		///< x strength, y world size of a pixel at distance 1, z luma of the snow on the ground
	float4				ls_ambient;		///< rgb light from all around
	float4				ls_sunRay[3];	///< xyz direction to the light (world), w 1 = active; the first is the sun
	float4				ls_sunColor[3];
	row_major float4x4	ls_viewToWorld;
	float4				ls_tracks;		///< x depth of the ruts of vehicles
};

uint Ls_Hash(uint2 v)
{
	uint h = v.x * 747796405u + v.y * 2891336453u + 1013904223u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	return (h >> 22u) ^ h;
}

#ifdef SNOW_COVER

Texture2D<float> ls_tCover : register(SLOT_T_SNOW_COVER);

/// 1 where nothing lies above world position p, 0 below roofs and bridges (bilinear by hand over the compares).
float Ls_Open(float3 p)
{
	const float2 uv = (p.xy - ls_cover.xy) * ls_cover.z;
	if (ls_cover.w <= 0.0 || any(uv <= 0.0) || any(uv >= 1.0)) return 1.0;
	const float2 at = float2(uv.x, 1.0 - uv.y) * ls_cover.w - 0.5;
	const float2 f = at - floor(at);
	const int2 a = int2(floor(at));
	const int2 last = int2(ls_cover.ww) - 1;
	const int2 a0 = clamp(a, 0, last), a1 = clamp(a + 1, 0, last);
	const float4 d = float4(ls_tCover.Load(int3(a0, 0)), ls_tCover.Load(int3(a1.x, a0.y, 0)),
							ls_tCover.Load(int3(a0.x, a1.y, 0)), ls_tCover.Load(int3(a1, 0)));
	// The surface itself is in the map as well: on a slope the texel next to it lies a little higher.
	const float4 above = ls_coverRange.x - d * ls_coverRange.y - p.z;
	const float4 open = 1.0 - smoothstep(2.5, 5.0, above) * step(d, 0.9999);
	return lerp(lerp(open.x, open.y, f.x), lerp(open.z, open.w, f.x), f.y);
}

float Ls_Value(float2 p)
{
	const float2 c = floor(p);
	float2 f = p - c;
	f = f * f * (3.0 - 2.0 * f);
	const uint2 i = uint2(int2(c));
	const float4 h = float4(Ls_Hash(i) & 65535u, Ls_Hash(i + uint2(1, 0)) & 65535u,
							Ls_Hash(i + uint2(0, 1)) & 65535u, Ls_Hash(i + uint2(1, 1)) & 65535u) / 65535.0;
	return lerp(lerp(h.x, h.y, f.x), lerp(h.z, h.w, f.x), f.y);
}

/// Share of snow on a surface at world position p; flat = height of its normal (1 = lies flat). grain = structure 0..1.
float Ls_Share(float3 p, float flat, out float grain)
{
	const float coarse = Ls_Value(p.xy * 0.11);
	const float fine = Ls_Value(p.xy * 0.37 + 17.0);
	grain = 0.6 * coarse + 0.4 * fine;
	// Slides off steep roofs along an irregular edge, thinner in patches.
	const float lies = smoothstep(0.62, 0.84, flat + (grain - 0.5) * 0.3);
	[branch] if (lies <= 0.0) return 0.0;
	return lies * lerp(0.72, 0.97, smoothstep(0.2, 0.5, grain)) * Ls_Open(p);
}

#endif // SNOW_COVER

#endif // SNOWCOVER_HLSLI
