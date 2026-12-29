/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// dynlights.hlsli --------------------------------------------------------------------------------
//
// Point and line lights from explosions, fire, muzzle flashes and beams (RENDER_EFFECT_LIGHTS), shared by the light pass on the
// opaque scene (lights.vs.hlsl, lights.ps.hlsl), by the variant in the post-processing (post.ps.hlsl, DO_LIGHTS)
// and by the water shaders, which mirror them (waterlights.hlsli).
// The C++ counterpart is FFPDynLightsCB in WW3D2/rendercb.h.
// ------------------------------------------------------------------------------------------------

#ifndef DYNLIGHTS_HLSLI
#define DYNLIGHTS_HLSLI

#include "slots.hlsli"

#define DYN_LIGHT_MAX 32

cbuffer cbDynLights : register(SLOT_CB_DYN_LIGHTS)
{
	float4	dl_info;				///< x = count, y = strength
	float4	dl_pos[DYN_LIGHT_MAX];	///< xyz camera space position, w = radius
	float4	dl_color[DYN_LIGHT_MAX];///< rgb color times intensity
	float4	dl_rect[DYN_LIGHT_MAX];	///< clip space rectangle around the light's sphere: left, top, right, bottom
	float4	dl_axis[DYN_LIGHT_MAX];	///< camera space, xyz from the position to the other end of a line light, w = 1 / length squared (0 = point)
#if LIGHT_RAYQUERY
	float4	dl_source[DYN_LIGHT_MAX];	///< xyz world space position, w = radius of the emitting ball (0 = no shadow)
	row_major float4x4	dl_viewToWorld;
	float4	dl_ray;					///< end of a ray above the surface: x fixed, y per camera distance, z extra over terrain; w 1 = the scene holds terrain
#endif
};

/// Where on the line light i the point next to pos lies: 0 at its position, 1 at its other end; 0 for a point light.
float Dyn_Light_Along(int i, float3 pos)
{
	return saturate(dot(pos - dl_pos[i].xyz, dl_axis[i].xyz) * dl_axis[i].w);
}

/// From pos to the nearest point of light i.
float3 Dyn_Light_Way(int i, float3 pos)
{
	return dl_pos[i].xyz + dl_axis[i].xyz * Dyn_Light_Along(i, pos) - pos;
}

/// Light i at the camera space position pos with the normal n, without the surface color.
float3 Dyn_Light(int i, float3 pos, float3 n)
{
	const float3 to_light = Dyn_Light_Way(i, pos);
	const float dist2 = dot(to_light, to_light);
	const float radius = dl_pos[i].w;
	if (dist2 >= radius * radius) return 0.0;
	const float t = 1.0 - dist2 / (radius * radius);
	// Soft falloff; the normal term is wrapped so walls and slopes facing away still get some light.
	const float ndl = 0.35 + 0.65 * saturate(dot(n, to_light * rsqrt(dist2 + 1e-4)));
	return dl_color[i].rgb * (t * t * ndl);
}

/// The color in the image stands in for the surface color (dark ground stays darker than bright sand). Black
/// (shrouded) pixels stay black.
float3 Dyn_Surface(float3 c)
{
	const float peak = max(c.r, max(c.g, c.b));
	return (0.35 + 0.65 * (c / max(peak, 0.15))) * saturate(peak * 40.0);
}

#endif // DYNLIGHTS_HLSLI
