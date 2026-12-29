/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// cloudfield.hlsli -------------------------------------------------------------------------------
//
// Cloud field over the map: two layers of one tiling noise texture (evenly distributed values) at different scale and
// drift. A point is shaded by the cloud that lies toward the sun, so it is moved along the sun's direction up to the
// height of the clouds first. The constants come from Cloud_Field_Constants (WW3D2/cloudfield.h):
//   sun   xy horizontal way toward the sun per unit of height, z height of the clouds, w strength (0 = off)
//   shape x, y 1/period of the layers, z noise value where cloud begins, w 1/width of the transition
//   drift xy offset of the first layer, zw of the second
// ------------------------------------------------------------------------------------------------

#ifndef CLOUDFIELD_HLSLI
#define CLOUDFIELD_HLSLI

float Cloud_Cover(float a, float b, float4 shape)
{
	const float t = saturate((lerp(a, b, 0.35) - shape.z) * shape.w);
	return t * t * (3.0 - 2.0 * t);
}

/// Share of the sun light the clouds take at a world position: 0 in the gaps, sun.w under full cloud.
float Cloud_Shade(Texture2D<float> noise, SamplerState wrap, float3 world, float4 sun, float4 shape, float4 drift)
{
	const float2 at = world.xy + sun.xy * (sun.z - world.z);
	return sun.w * Cloud_Cover(noise.SampleLevel(wrap, at * shape.x + drift.xy, 0.0),
							   noise.SampleLevel(wrap, at * shape.y + drift.zw, 0.0), shape);
}

/// The same without a sampler (vertex shaders): bilinear over the tiling texture of 256 x 256 texels.
float Cloud_Noise_Load(Texture2D<float> noise, float2 uv)
{
	const float2 t = uv * 256.0 - 0.5;
	const float2 f = t - floor(t);
	const int2 i = int2(floor(t));
	const float n00 = noise.Load(int3(i & 255, 0));
	const float n10 = noise.Load(int3((i + int2(1, 0)) & 255, 0));
	const float n01 = noise.Load(int3((i + int2(0, 1)) & 255, 0));
	const float n11 = noise.Load(int3((i + int2(1, 1)) & 255, 0));
	return lerp(lerp(n00, n10, f.x), lerp(n01, n11, f.x), f.y);
}

float Cloud_Shade_Load(Texture2D<float> noise, float3 world, float4 sun, float4 shape, float4 drift)
{
	const float2 at = world.xy + sun.xy * (sun.z - world.z);
	return sun.w * Cloud_Cover(Cloud_Noise_Load(noise, at * shape.x + drift.xy), Cloud_Noise_Load(noise, at * shape.y + drift.zw), shape);
}

#endif // CLOUDFIELD_HLSLI
