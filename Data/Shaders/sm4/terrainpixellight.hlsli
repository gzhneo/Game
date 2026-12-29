/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// terrainpixellight.hlsli --------------------------------------------------------------------------
//
// Terrain light per pixel, permutation TERRAIN_LIGHT of the terrain pixel shaders: the static prelighting and the
// dynamic lights of terrainlights.hlsli, evaluated with the terrain normal at the pixel instead of at the grid
// points. The normal is the bilinear interpolation of the grid point normals (central differences over two cells,
// sampled like the relief and the rock layer), so at the grid points the light equals the vertex light.
//
// With the relief layer (TERRAIN_NORMAL) the slope of the relief is added to the normal before the lights are summed
// (terrainnormal.hlsli, tn_slope), so Terrain_Normal must run before Terrain_Pixel_Light.
//
// The vertex shader gets the buffer of zeros for these draws (RenderCore::Tb_Bind): the vertex color carries
// only the tile color (white) and the blend weight in alpha. The 8-bit cut of the vertex color is left out.
//
// MANTLE_LIGHT (rock mantle with ray traced light): Mantle_Light replaces the ambient light and the sun by the light of the
// rays at the pixel; the other lights stay as they are. Toward the edge of the mantle it fades into the light of the
// terrain next to it, with the share of terrain shadow the shadow mask gives the terrain (the mask leaves the rock out).
// ------------------------------------------------------------------------------------------------

#ifndef TERRAIN_PIXEL_LIGHT_HLSLI
#define TERRAIN_PIXEL_LIGHT_HLSLI

// The rock layer and the relief declare the height field and its sampler already.
#if defined(TERRAIN_ROCK)
#define TL_HEIGHT tRockHeight
#define TL_HEIGHT_SAMPLER sRockHeight
#elif defined(TERRAIN_NORMAL)
#define TL_HEIGHT tNormalHeight
#define TL_HEIGHT_SAMPLER sNormalHeight
#endif

#include "terrainlights.hlsli"
#ifdef MANTLE_LIGHT
#include "rockrays.hlsli"
Texture2D		tRockLight	: register(SLOT_T_ROCK_LIGHT);	///< light of the rays (rockrays.ps.hlsl), scene pixels
#endif

#ifndef TL_HEIGHT_SAMPLER
SamplerState	sLightHeight	: register(SLOT_S_TERRAIN_HEIGHT);	///< CLAMP, linear
#define TL_HEIGHT_SAMPLER sLightHeight
#endif

float Tp_Height(float2 uv)
{
	return TL_HEIGHT.SampleLevel(TL_HEIGHT_SAMPLER, uv, 0).r * tl_map.z;
}

/// Terrain normal at world position p, interpolated between the grid points.
float3 Tp_Normal(float3 p)
{
	const float2 texel = 1.0 / float2(tl_size.xy);
	const float2 uv = (p.xy * tl_map.x + tl_map.y + 0.5) * texel;
	const float hx = Tp_Height(uv + float2(texel.x, 0)) - Tp_Height(uv - float2(texel.x, 0));
	const float hy = Tp_Height(uv + float2(0, texel.y)) - Tp_Height(uv - float2(0, texel.y));
	return normalize(float3(-hx, -hy, 2.0 / tl_map.x));
}

/// The dynamic lights added to the static prelighting sum, clamped like the vertex color.
float3 Tp_Dynamic(float3 p, float3 n, float3 sum)
{
	const int count = (int)tl_map.w;
	[loop] for (int k = 0; k < count; ++k) {
		float3 to_light;
		float factor;
		if (!Tl_Factor(p, tl_position[k], tl_range[k], to_light, factor)) continue;
		sum += saturate(dot(to_light, n) * factor) * tl_diffuse[k].rgb + factor * tl_ambient[k].rgb;
	}
	return saturate(sum);
}

/// Light of the terrain at world position p: static prelighting plus the dynamic lights, clamped like the vertex
/// color (prelighting first, then the sum).
float3 Terrain_Pixel_Light(float3 p)
{
#ifdef TERRAIN_MANTLE
	float3 n = tm_normal;
#else
	float3 n = Tp_Normal(p);
#endif
#ifdef TERRAIN_NORMAL
	n = normalize(n + tn_slope);
#endif
	return Tp_Dynamic(p, n, saturate(Tl_Static_Sum(p, n)));
}

#ifdef MANTLE_LIGHT
/// Light of the mantle at world position p and pixel of the scene target.
float3 Mantle_Light(float3 p, int2 pixel)
{
	const float3 plain = Terrain_Pixel_Light(p) * tm_ratio;
	const float4 rays = tRockLight.Load(int3(pixel, 0));
	[branch] if (rays.a <= 0.0)
		return plain;
	const float sun = saturate((rays.a * 255.0 - 1.0) / 254.0);
	const float3 edge = plain * (1.0 - rr_edge.rgb * (rr_edge.w * (1.0 - sun) * saturate(dot(tl_static_ray[0].xyz, tm_normal) * 4.0)));
	const float3 n = normalize(tm_normal + tm_bump * 0.55);
	const float3 direct = saturate(dot(tl_static_ray[0].xyz, n)) * tl_static_diffuse[0].rgb;
	const float3 others = max(Tl_Static_Sum(p, n) - tl_static_ambient.rgb - direct, 0.0);
	const float3 light = Tp_Dynamic(p, n, saturate(rays.rgb + direct * sun + others));
	return lerp(edge, light, smoothstep(0.0, 0.35, tm_share));
}
#endif

#endif // TERRAIN_PIXEL_LIGHT_HLSLI
