/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowfall.vs.hlsl -------------------------------------------------------------------------------
//
// Falling snow without any vertex buffer: six vertices per flake, everything follows from the number of the flake and
// the clock. A flake has a fixed place in a pattern that repeats with the box of its layer; the repetition nearest to
// the center of the box is drawn, so the flakes keep their place in the world while the camera moves.
//
// Light: the light from all around plus the sun behind the clouds plus the lights of the terrain (explosions, map lights).
// Shelter: a depth map from above holds the highest surface; just below it (roofs, bridges, trees) no snow falls.
// Deep below it falls again, so an aircraft does not drag a column without snow along.
// ------------------------------------------------------------------------------------------------

#include "snowfall.hlsli"
#include "terrainlights.hlsli"
#include "cloudfield.hlsli"

Texture2D<float> sn_tCover  : register(SLOT_T_SNOW_COVER);
Texture2D<float> sn_tClouds : register(SLOT_T_CLOUDS);
Texture2D        sn_tShroud : register(SLOT_T_SNOW_SHROUD);

// Flakes smaller than this many pixels are drawn larger and more transparent instead (no flicker).
static const float SMALLEST = 1.7;
static const float PALE = 0.4;		///< share of gray in the light on a flake

uint Sn_Hash(uint x)
{
	x = x * 747796405u + 2891336453u;
	const uint w = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
	return (w >> 22u) ^ w;
}

/// Share of a flake that is sheltered at world position p.
float Sn_Shelter(float3 p)
{
	const float2 uv = (p.xy - sn_cover.xy) * sn_cover.z;
	if (any(uv < 0.0) || any(uv >= 1.0)) return 0.0;
	const float d = sn_tCover.Load(int3(int2(float2(uv.x, 1.0 - uv.y) * sn_cover.w), 0));
	if (d >= 1.0) return 0.0;
	const float below = sn_coverRange.x - d * sn_coverRange.y - p.z;
	return smoothstep(0.5, 3.0, below) * (1.0 - smoothstep(0.8 * sn_coverRange.z, sn_coverRange.z, below));
}

/// Shroud at world position p, 0 = hidden (bilinear by hand: the vertex stage has no sampler).
float Sn_Visible(float2 p)
{
	uint width, height;
	sn_tShroud.GetDimensions(width, height);
	const float2 at = p * sn_shroud.xy + sn_shroud.zw - 0.5;
	const float2 f = at - floor(at);
	const int2 last = int2(width, height) - 1;
	const int2 a = clamp(int2(floor(at)), int2(0, 0), last);
	const int2 b = clamp(int2(floor(at)) + 1, int2(0, 0), last);
	const float3 low = lerp(sn_tShroud.Load(int3(a, 0)).rgb, sn_tShroud.Load(int3(b.x, a.y, 0)).rgb, f.x);
	const float3 high = lerp(sn_tShroud.Load(int3(a.x, b.y, 0)).rgb, sn_tShroud.Load(int3(b, 0)).rgb, f.x);
	return dot(lerp(low, high, f.y), float3(0.3333, 0.3334, 0.3333));
}

float3 Sn_Light(float3 p)
{
	float3 sun = sn_sun.rgb;
	if (sn_cloud[0].w > 0.0) sun *= 1.0 - Cloud_Shade_Load(sn_tClouds, p, sn_cloud[0], sn_cloud[1], sn_cloud[2]);
	float3 light = sn_ambient.rgb + sun;
	if (sn_up.w != 0.0) {
		const int count = (sn_flags.w != 0.0) ? (int)tl_map.w : tl_size.z;
		[loop] for (int k = 0; k < count; ++k) {
			float3 to_light;
			float factor;
			if (!Tl_Factor(p, tl_position[k], tl_range[k], to_light, factor)) continue;
			light += factor * (0.5 * tl_diffuse[k].rgb + tl_ambient[k].rgb);
		}
		const int fixed_count = (int)tl_static.z;
		[loop] for (int m = 0; m < fixed_count; ++m) {
			float3 to_light;
			float factor;
			if (!Tl_Factor(p, tl_scene_position[m], tl_scene_range[m], to_light, factor)) continue;
			light += factor * (0.5 * tl_scene_diffuse[m].rgb + tl_scene_ambient[m].rgb);
		}
	}
	// The strongest lights of the light pass, which lit the scene before the snow. A flake has no side facing away.
	const int near_count = min((int)sn_flags.z, SN_LIGHT_MAX);
	[loop] for (int n = 0; n < near_count; ++n) {
		const float along = saturate(dot(p - sn_light[n].xyz, sn_lightAxis[n].xyz) * sn_lightAxis[n].w);
		const float3 way = sn_light[n].xyz + sn_lightAxis[n].xyz * along - p;
		const float t = saturate(1.0 - dot(way, way) / (sn_light[n].w * sn_light[n].w));
		light += (0.7 * t * t) * sn_lightColor[n].rgb;
	}
	// Snow scatters many times over and looks paler than the light it gets.
	return saturate(lerp(light, dot(light, float3(0.299, 0.587, 0.114)), PALE));
}

SN_OUT main(uint vid : SV_VertexID)
{
	const uint flake = vid / 6u;
	const uint vertex_no = vid - flake * 6u;
	uint l = 0u;
	if ((float)flake >= sn_layer[0].x) l = 1u;
	if ((float)flake >= sn_layer[1].x) l = 2u;
	const float3 box = sn_layer[l].yyz;

	const uint h0 = Sn_Hash(flake + 1u);
	const uint h1 = Sn_Hash(h0 ^ 0x9E3779B9u);
	const uint h2 = Sn_Hash(h1 ^ 0x85EBCA6Bu);
	const float4 r = float4(h0 & 65535u, h0 >> 16u, h1 & 65535u, h1 >> 16u) * (1.0 / 65536.0);
	const uint flake_class = h2 & 3u;

	// Place in the box, -0.5..0.5, then in the world.
	const float3 rel = frac(r.xyz + sn_phase[l * 4u + flake_class].xyz - sn_center[l].xyz / box + 0.5) - 0.5;
	float3 p = sn_center[l].xyz + rel * box;
	const float3 turn = r.zxw * 6.2832;
	const float swirl = sn_look[l].w;
	p.x += swirl * (0.7 * sin(sn_swirl.x + turn.x + p.y * 0.02) + 0.3 * sin(sn_swirl.z + turn.y));
	p.y += swirl * (0.7 * cos(sn_swirl.y + turn.y + p.x * 0.02) + 0.3 * cos(sn_swirl.w + turn.z));

	SN_OUT o;
	o.pos = float4(0.0, 0.0, 2.0, 1.0);			// behind the far plane: nothing is drawn
	o.color = float4(0, 0, 0, 0);
	o.shape = float4(0, 0, 0, 1);

	const float4 clip = mul(float4(p, 1.0), sn_viewProj);
	const float w = clip.w;
	// Flakes fade in at the edges of their box and in front of the camera.
	const float3 edge = saturate((0.5 - abs(rel)) * 12.0);
	float alpha = sn_center[l].w * edge.x * edge.y * edge.z * saturate((w - sn_look[l].x) * sn_look[l].y);
	const float around = w * 1.02 + 2.0;
	if (alpha <= 0.002 || w <= 1.0 || abs(clip.x) > around * 1.05 || abs(clip.y) > around * 1.05) return o;

	if (sn_cover.w > 0.0) alpha *= 1.0 - Sn_Shelter(p);
	if (sn_flags.x != 0.0) alpha *= Sn_Visible(p.xy);
	if (alpha <= 0.002) return o;

	float size = sn_layer[l].w * (0.6 + 0.8 * r.w);
	const float pixels = size * sn_right.w / w;
	if (pixels < SMALLEST) {
		const float share = pixels / SMALLEST;
		alpha *= share * share;
		size /= share;
	}

	// Triangles 0-1-2 and 2-1-3 of the corners (-1,-1), (1,-1), (-1,1), (1,1).
	uint corner = vertex_no;
	if (vertex_no == 3u) corner = 2u;
	if (vertex_no == 4u) corner = 1u;
	if (vertex_no == 5u) corner = 3u;
	const float2 q = float2((corner & 1u) != 0u ? 1.0 : -1.0, corner >= 2u ? 1.0 : -1.0);
	const float3 at = p + (sn_right.xyz * q.x + sn_up.xyz * q.y) * (0.5 * size);
	o.pos = mul(float4(at, 1.0), sn_viewProj);
	o.color = float4(Sn_Light(p), alpha);
	o.shape = float4(q, sn_look[l].z, w);
	return o;
}
