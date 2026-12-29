/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Wakes and rings on the water around the camera (Engine::RippleField), for the water shaders. w2Ripple.w = 0: none.

#ifndef WATERRIPPLES_HLSLI
#define WATERRIPPLES_HLSLI

Texture2D		texRipples : register(SLOT_T_WATER_RIPPLES);
#ifndef SHOREWAVES_HLSLI		// declares the same sampler
SamplerState	samp_map   : register(SLOT_S_WATER_MAP);
#endif

static const float RIPPLE_CREST = 0.34;		// slope at which a wave of a wake begins to foam

/// xy slope (world), z foam 0..1
float3 Water_Ripples(float2 world)
{
	const float2 uv = world * w2Ripple.x + w2Ripple.yz;
	if (w2Ripple.w <= 0.0 || any(uv <= 0.0) || any(uv >= 1.0))
		return float3(0.0, 0.0, 0.0);
	const float3 r = texRipples.SampleLevel(samp_map, uv, 0).xyz;
	const float2 slope = (r.xy * 2.0 - 1.0) * w2Ripple.w;
	return float3(slope, saturate(r.z + 0.55 * smoothstep(RIPPLE_CREST, RIPPLE_CREST * 2.2, length(slope))));
}

#endif // WATERRIPPLES_HLSLI
