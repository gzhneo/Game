/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// smokefield.hlsli -------------------------------------------------------------------------------
//
// Reads the smoke map ("smokeshadows"): the smoke of the frame before, drawn from the sun in the light clip space of the
// shadow map (smokemap.vs.hlsl, smokemap.ps.hlsl). Per texel:
//   r  optical depth of all smoke along the ray of the sun
//   g  the same times light depth: g / r is the mean depth of the smoke
//   a  1 - light depth of the smoke nearest to the sun (0 = no smoke)
// The smoke counts as spread evenly around its mean depth, from the nearest point on. What lies above it stays lit, what
// lies inside gets the share in front of it, so smoke shades itself and not only the ground.
// Constants: x density factor, y least half thickness (light depth), z largest share of the sun it takes.
// ------------------------------------------------------------------------------------------------

#ifndef SMOKEFIELD_HLSLI
#define SMOKEFIELD_HLSLI

/// Share of the sun light the smoke takes at light depth z, m = texel of the smoke map.
float Smoke_Shade(float4 m, float z, float3 field)
{
	if (m.r < 0.001) return 0.0;
	const float mean = m.g / m.r;
	const float half_thickness = max(mean - (1.0 - m.a), field.y);
	const float before = saturate((z - mean + half_thickness) / (2.0 * half_thickness));
	return field.z * (1.0 - exp(-m.r * before * field.x));
}

/// Texel of the map without a sampler (vertex shaders): bilinear.
float4 Smoke_Load(Texture2D<float4> map, float2 uv, float size)
{
	const float2 t = uv * size - 0.5;
	const float2 f = t - floor(t);
	const int2 i = int2(floor(t));
	const int last = int(size) - 1;
	const float4 m00 = map.Load(int3(clamp(i, 0, last), 0));
	const float4 m10 = map.Load(int3(clamp(i + int2(1, 0), 0, last), 0));
	const float4 m01 = map.Load(int3(clamp(i + int2(0, 1), 0, last), 0));
	const float4 m11 = map.Load(int3(clamp(i + int2(1, 1), 0, last), 0));
	return lerp(lerp(m00, m10, f.x), lerp(m01, m11, f.x), f.y);
}

#endif // SMOKEFIELD_HLSLI
