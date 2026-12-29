/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// shadowapply.hlsli ------------------------------------------------------------------------------
//
// Constants of the shaders that read the shadow maps: shadowmask.ps.hlsl, atmosphere.ps.hlsl and the water (through
// sunshadow.hlsli). The C++ side is FFPShadowApplyCB in WW3D2/rendercb.h (static_assert on the size).
// ------------------------------------------------------------------------------------------------

#ifndef SHADOWAPPLY_HLSLI
#define SHADOWAPPLY_HLSLI

#include "slots.hlsli"
cbuffer cbShadowApply : register(SLOT_CB_SHADOW_APPLY)
{
	row_major float4x4	sa_viewToLight;		///< camera space -> light clip (x, y in -1..1, z in 0..1)
	float4				sa_sunView;			///< xyz: direction to the sun in camera space, w: normal offset (world)
	float4				sa_color;			///< rgb: factor in full shadow, w: depth bias (light depth 0..1)
	float4				sa_map;				///< x: 1/edge length, y: PCF tap spacing (texels), z: edge fade (uv),
											///< w: N.L from which far-side surfaces are in full self shadow
	float4				sa_fade;			///< x: range (distance to the camera), y: 1/fade distance, z: extra depth bias of
											///< the terrain map (tessellated terrain lies off its untessellated casters),
											///< w: soft shadows: largest depth bias per texel of tap offset (sloped receivers)
	float4				sa_terrain;			///< terrain shadows: x share of terrain shadow on terrain,
											///< y 1 = terrain separate (t3/t4 bound), z/w tolerance (world, share)
	float4				sa_soft;			///< soft shadows: x penumbra texels per light depth unit, y/z min/max penumbra
											///< (texels), w 1 = on
	float4				sa_contact;			///< contact shadows: x ray length, y thickness (world), z depth bias (share of
											///< the distance), w strength (0 = off)
	float4				sa_cascade;			///< near cascade: x scale, y/z offset (far light clip -> near), w edge band (0 = off)
	float4				sa_worldZ;			///< ATMOSPHERE: world height = dot(float4(camera space position, 1), sa_worldZ)
	float4				sa_atmo;			///< ATMOSPHERE: x fog density at the base, y 1/scale height, z base height (world),
											///< w sun shaft strength (0 = off)
	float4				sa_fogColor;		///< ATMOSPHERE: rgb fog color, w largest fog share
	float4				sa_sunColor;		///< ATMOSPHERE: rgb sun light, w Henyey-Greenstein g
	float4				sa_shroud;			///< ATMOSPHERE: world position to the shroud texture, xy scale, zw offset (0 = none)
	row_major float4x4	sa_viewToWorld;		///< SHADOW_RAYQUERY: camera space -> world
	float4				sa_sunWorld;		///< SHADOW_RAYQUERY: xyz direction to the sun (world), w ray length (world)
	float4				sa_ray;				///< SHADOW_RAYQUERY: x shortest ray length (world), y extra lift of the terrain ray
											///< above the surface (world), z 1 = the scene holds terrain
	float4				sa_rock;			///< SHADOW_RAYQUERY: rock mantle: x 1 = its pixels are known (t0, t4 of the mask), y 1 = it has
											///< ray traced light, z/w start of its rays (world, share of the distance)
	float4				sa_coneU;			///< xyz one axis of the sun's cone (world, as long as its radius), w number of rays
	float4				sa_coneV;			///< xyz the other axis
	float4				sa_conePoints[4];	///< points in the unit disk, two per vector (xy, zw)
	float4				sa_cloudSun;		///< cloud field (cloudfield.hlsli), w = 0: none
	float4				sa_cloudShape;
	float4				sa_cloudDrift;
	float4				sa_mist;			///< atmosphere.ps.hlsl: x density at the ground, y 1/scale height, z thickness of
											///< the layer (world), w noise uv per world unit
	float4				sa_mistMove;		///< xy drift of the noise (uv), z strength of the swathes, w 1 = the medium also veils
	float4				sa_mistColor;		///< rgb color of the mist in the shade, w gain of the scattered sun light
	float4				sa_ground;			///< smoothed ground: xy uv per world unit, zw uv offset
	float4				sa_groundBase;		///< x 1 = ground texture bound, y ground height without it, z 1 = terrain map bound
	float4				sa_smoke;			///< CLOUDS: smoke map (smokefield.hlsli), x = 0: none
};

#if SA_SHROUD
Texture2D<float4>	sa_tShroud : register(SLOT_T_ATMO_SHROUD);	///< brightness of the shroud, black = never seen

/// Shroud over the camera space point P (bilinear by hand: not every pass has a clamping sampler). Fog and shafts are
/// scaled by it, else they would show the shape of ground that was never seen.
float3 Shroud_Over(float3 P)
{
	if (sa_shroud.x <= 0.0) return float3(1.0, 1.0, 1.0);
	float width, height;
	sa_tShroud.GetDimensions(width, height);
	const float2 world = mul(float4(P, 1.0), sa_viewToWorld).xy;
	const float2 at = (world * sa_shroud.xy + sa_shroud.zw) * float2(width, height) - 0.5;
	const float2 f = frac(at);
	const int2 limit = int2(width, height) - 1;
	const int2 a = clamp(int2(floor(at)), int2(0, 0), limit), b = clamp(int2(floor(at)) + 1, int2(0, 0), limit);
	const float3 low = lerp(sa_tShroud.Load(int3(a, 0)).rgb, sa_tShroud.Load(int3(b.x, a.y, 0)).rgb, f.x);
	const float3 high = lerp(sa_tShroud.Load(int3(a.x, b.y, 0)).rgb, sa_tShroud.Load(int3(b, 0)).rgb, f.x);
	return lerp(low, high, f.y);
}
#endif

#endif // SHADOWAPPLY_HLSLI
