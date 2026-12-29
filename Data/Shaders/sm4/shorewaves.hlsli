/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// shorewaves.hlsli -------------------------------------------------------------------------------
//
// The waves that run toward the shore, shared by the water surface (realwater.ps.hlsl) and the wash on the beach
// (shorewash.ps.hlsl), so that a crest arriving at the waterline is the one that runs up the sand.
//
// The waves are counted: Shore_Phase is the number of waves that have passed a point; at the shore it grows by one
// per arriving wave, seaward it is ahead by the waves still on their way. Its fraction is the place within the wave,
// 0 at the crest and growing seaward behind it.
// ------------------------------------------------------------------------------------------------

#ifndef SHOREWAVES_HLSLI
#define SHOREWAVES_HLSLI

#include "slots.hlsli"

Texture2D		water_map  : register(SLOT_T_WATER_MAP);	///< Engine::ShoreField: distance, openness, wind, level
SamplerState	samp_map   : register(SLOT_S_WATER_MAP);

static const float SHORE_RANGE       = 64.0;	///< as in ShoreField.h
static const float SHORE_LEVEL_RANGE = 256.0;

/// x distance to the waterline (world units, positive on water), y openness 0..1, z wind 0..1, w level of the water
float4 Water_Map(float2 world, float4 uv)
{
	float4 m = water_map.SampleLevel(samp_map, world * uv.xy + uv.zw, 0);
	return float4((m.x * 2.0 - 1.0) * SHORE_RANGE, m.yz, m.w * SHORE_LEVEL_RANGE);
}

/// Waves do not arrive everywhere at once: offset in waves along the shore. Long swells only; finer noise would put
/// kinks into the crests.
float Shore_Offset(float2 world)
{
	const float4 s = sin(world.x * float4(0.0131, -0.0087, 0.0229, 0.0043) + world.y * float4(0.0062, 0.0149, 0.0171, -0.0287) + float4(0.7, 2.1, 4.4, 5.3));
	return 1.5 + dot(s, float4(0.55, 0.45, 0.25, 0.2));
}

/// params: x waves arrived so far (modulo 64), y spacing at the shore, z distance at which the spacing has doubled
float Shore_Phase(float dist, float offset, float4 params)
{
	return params.x + offset + params.z / params.y * log(1.0 + max(dist, 0.0) / params.z);
}

/// Size 0..1 of a wave: they come in sets, and a crest is not equally high along the shore.
float Shore_Wave_Size(float phase, Texture2D wind, SamplerState wrap, float2 world)
{
	const float n = floor(phase) - 64.0 * floor(phase / 64.0);
	const float h = frac(sin(n * 12.9898 + 4.1) * 437.585);
	const float along = wind.SampleLevel(wrap, world * (1.0 / 240.0) + float2(h, 0.73 * h), 0).b;
	return (0.5 + 0.5 * h) * lerp(0.35, 1.0, smoothstep(0.2, 0.6, along));
}

/// Share 0..1 of the surface that foam of the density amount covers at a point of its pattern: full foam is closed,
/// thin foam only its veins.
float Foam_Cover(float amount, float pattern)
{
	return smoothstep(1.0 - amount, 1.4 - amount, pattern) * saturate(amount * 1.6);
}

#endif // SHOREWAVES_HLSLI
