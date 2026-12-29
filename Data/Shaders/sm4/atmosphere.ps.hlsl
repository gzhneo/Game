/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// atmosphere.ps.hlsl -----------------------------------------------------------------------------
//
// Mist near the ground with sun shafts, after the ambient occlusion. Two passes:
//
//   ATMO_PASS 0  March at half resolution. The steps lie only where the view ray crosses the layer above the ground
//                (from the camera's side down to the scene point); at the usual camera height that is a short piece at the
//                end of the ray. Each step takes the density (exponential over the smoothed ground height, broken up by
//                noise that drifts with the wind) and whether the sun reaches it: shadow map, terrain map, clouds and
//                with ATMO_RAYQUERY a ray, since ray traced casters are not in the maps.
//                Output: x scattered sun light (before color and phase), y optical depth, z distance of the scene point.
//   ATMO_PASS 1  Full resolution: average over 4x4 half resolution pixels guided by depth, which cancels the 4x4 pattern
//                of the step offsets, then blended over the scene as premultiplied color (ONE, INV_SRC_ALPHA) together
//                with the height fog in closed form (as shadowmask.ps.hlsl with ATMOSPHERE).
//
// sa_mistMove.w = 0: the medium only scatters and does not veil (sun shafts without mist).
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#if ATMO_PASS != 0
#define SA_SHROUD 1
#endif
#include "shadowapply.hlsli"
#include "cloudfield.hlsli"

Texture2D<float>		fx_depth   : register(t1);	///< depth copy of the opaque scene

#if ATMO_PASS == 0

Texture2D<float>		sh_map     : register(t2);	///< shadow map (light depth)
Texture2D<float>		sh_terrain : register(t3);	///< shadow map of the terrain casters
Texture2D<float>		cf_noise   : register(t4);	///< tiling noise of the clouds
Texture2D<float>		gm_ground  : register(t5);	///< smoothed ground height (world)
SamplerState			fx_linear  : register(s0);	///< clamp
SamplerComparisonState	sh_cmp     : register(s1);	///< LESS_EQUAL, bilinear, border = 1 (lit)
SamplerState			cf_wrap    : register(s2);

#if ATMO_RAYQUERY
[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;	///< ray traced casters (objects 1, terrain 2, rock mantle 8)

float Ray_Lit(float3 origin)
{
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = sa_sunWorld.xyz;
	ray.TMin = 0.0;
	ray.TMax = sa_sunWorld.w;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, 0x0B, ray);
	while (query.Proceed()) {}
	return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 0.0 : 1.0;
}
#endif

float Ground_Height(float2 world)
{
	if (sa_groundBase.x < 0.5) return sa_groundBase.y;
	return gm_ground.SampleLevel(fx_linear, world * sa_ground.xy + sa_ground.zw, 0.0);
}

static const int STEPS = 8;

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 h = int2(pos.xy);
	const int2 p = clamp(h * 2, int2(e_rect.xy), int2(e_rect.zw) - 1);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999) return float4(0.0, 0.0, 1e6, 0.0);		// sky/cleared
	const float3 V = View_Position(float2(p) + 0.5, d);
	const float w = Depth_To_W(d, e_depthRange, e_projB);
	const float3 eye = sa_viewToWorld[3].xyz;
	const float3 P = mul(float4(V, 1.0), sa_viewToWorld).xyz;
	const float len = length(P - eye);
	const float3 dir = (P - eye) / max(len, 1e-3);

	// Entry into the layer: from the ground below the scene point, once more from the ground below that entry.
	float top = Ground_Height(P.xy) + sa_mist.z;
	float s0 = 0.0;
	if (eye.z > top) {
		if (dir.z >= -1e-4) return float4(0.0, 0.0, w, 0.0);	// never comes down to it
		const float at = (eye.z - top) / -dir.z;
		top = max(top, Ground_Height(eye.xy + dir.xy * at) + sa_mist.z);
		s0 = max(eye.z - top, 0.0) / -dir.z;
	}
	if (s0 >= len) return float4(0.0, 0.0, w, 0.0);

	static const float BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	const float offset = (BAYER[(h.y & 3) * 4 + (h.x & 3)] + 0.5) / 16.0;
	const float ds = (len - s0) / STEPS;
	float scatter = 0.0, depth = 0.0;
	[loop]
	for (int k = 0; k < STEPS; ++k) {
		const float s = s0 + (k + offset) * ds;
		const float3 q = eye + dir * s;
		float rho = sa_mist.x * exp(-max(q.z - Ground_Height(q.xy), 0.0) * sa_mist.y);
		if (sa_mistMove.z > 0.0) {
			const float n = lerp(cf_noise.SampleLevel(cf_wrap, q.xy * sa_mist.w + sa_mistMove.xy, 0.0),
								 cf_noise.SampleLevel(cf_wrap, (q.xy + q.z) * (sa_mist.w * 3.1) - sa_mistMove.yx, 0.0), 0.35);
			rho *= 1.0 + sa_mistMove.z * (2.0 * n - 1.0);
		}
		const float4 lc = mul(float4(V * (s / max(len, 1e-3)), 1.0), sa_viewToLight);
		const float2 uv = float2(lc.x * 0.5 + 0.5, 0.5 - lc.y * 0.5);
		float lit = sh_map.SampleCmpLevelZero(sh_cmp, uv, lc.z - sa_color.w);
		if (sa_groundBase.z > 0.5) lit *= sh_terrain.SampleCmpLevelZero(sh_cmp, uv, lc.z - sa_color.w - sa_fade.z);
		if (sa_cloudSun.w > 0.0) lit *= 1.0 - Cloud_Shade(cf_noise, cf_wrap, q, sa_cloudSun, sa_cloudShape, sa_cloudDrift);
#if ATMO_RAYQUERY
		[branch]
		if (lit > 0.0) lit *= Ray_Lit(q);
#endif
		const float od = rho * ds;
		scatter += od * lit * exp(-(depth + 0.5 * od) * sa_mistMove.w);
		depth += od;
	}
	return float4(scatter, depth, w, 0.0);
}

#else // ATMO_PASS == 1

Texture2D<float4>		gm_half    : register(t0);	///< result of pass 0

/// Optical depth of the height fog along the ray from height hc (camera) to height hp over length len.
float Fog_Depth(float hc, float hp, float len)
{
	const float ec = exp(-(hc - sa_atmo.z) * sa_atmo.y);
	const float ep = exp(-(hp - sa_atmo.z) * sa_atmo.y);
	const float dh = hc - hp;
	return sa_atmo.x * len * ((abs(dh * sa_atmo.y) > 1e-3) ? (ep - ec) / (dh * sa_atmo.y) : ep);
}

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999) return float4(0.0, 0.0, 0.0, 0.0);		// sky/cleared: unchanged
	const float3 V = View_Position(float2(p) + 0.5, d);
	const float w = Depth_To_W(d, e_depthRange, e_projB);
	const float len = length(V);

	const int2 lo = int2(e_rect.xy) / 2, hi = (int2(e_rect.zw) + 1) / 2 - 1;
	const int2 h = p / 2;
	float2 sum = float2(0.0, 0.0);
	float weight = 0.0;
	[unroll]
	for (int y = -2; y < 2; ++y) {
		[unroll]
		for (int x = -2; x < 2; ++x) {
			const float3 t = gm_half.Load(int3(clamp(h + int2(x, y), lo, hi), 0)).xyz;
			const float g = 1.0 / (1.0 + abs(t.z - w) / (0.02 * w + 0.5));
			sum += t.xy * g;
			weight += g;
		}
	}
	sum /= weight;

	const float mist = (1.0 - exp(-sum.y)) * sa_mistMove.w;
	const float g = sa_sunColor.w;
	const float mu = dot(V / len, sa_sunView.xyz);
	const float phase = (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * mu, 1e-4), 1.5);
	const float3 light = sa_mistColor.rgb * mist + sa_sunColor.rgb * (sa_mistColor.w * sum.x * phase);

	const float fog = min(1.0 - exp(-Fog_Depth(sa_worldZ.w, dot(float4(V, 1.0), sa_worldZ), len)), sa_fogColor.w);
	const float3 seen = Shroud_Over(V);
	return float4((sa_fogColor.rgb * fog + light * (1.0 - fog)) * seen, (1.0 - (1.0 - fog) * (1.0 - mist)) * seen.g);
}

#endif
