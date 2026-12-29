/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// sunshadow.hlsli --------------------------------------------------------------------------------
//
// The sun's shadow from the shadow maps and the ray traced scene of this scene pass: constants, map lookups and
// rays, shared by the shadow mask (shadowmask.ps.hlsl, all opaque pixels at once) and by surfaces drawn after it
// that ask per pixel (SCENE_SHADOW: water, Sun_Shadow below). Such a shader has the maps on slots of their own.
//   SHADOW_RAYQUERY	1 one ray per point, 2 rays into the cone of the sun
//   SUN_CMP_SLOT		register of the comparison sampler; without it the slot of the receivers
// ------------------------------------------------------------------------------------------------

#ifndef SUNSHADOW_HLSLI
#define SUNSHADOW_HLSLI

#include "slots.hlsli"
#ifndef SUN_CMP_SLOT
#define SUN_CMP_SLOT SLOT_S_SUN_COMPARE
#endif

#include "shadowapply.hlsli"

SamplerComparisonState	sh_cmp   : register(SUN_CMP_SLOT);	///< LESS_EQUAL, bilinear, border = 1 (lit)
#if SHADOW_RAYQUERY || REFLECTION_RAYQUERY
[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;	///< ray traced casters (instance mask 1 objects, 2 terrain, 4 cutouts, 8 rock mantle)
#endif
#if SHADOW_RAYQUERY

// 1 if the ray from the point (camera space) toward the sun hits a ray traced instance of the mask.
float Ray_Shadow(float3 origin, uint mask)
{
	RayDesc ray;
	ray.Origin = mul(float4(origin, 1.0), sa_viewToWorld).xyz;
	ray.Direction = sa_sunWorld.xyz;
	ray.TMin = sa_ray.x;
	ray.TMax = sa_sunWorld.w;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, mask, ray);
	while (query.Proceed()) {}
	return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 1.0 : 0.0;
}

#if SHADOW_RAYQUERY == 2
// The same for a ray from a world space origin in the given direction.
float Ray_Shadow_Dir(float3 origin, float3 direction, uint mask)
{
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = direction;
	ray.TMin = sa_ray.x;
	ray.TMax = sa_sunWorld.w;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, mask, ray);
	while (query.Proceed()) {}
	return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? 1.0 : 0.0;
}
#endif
#endif

// 3x3 bilinear compares (PCF): lit fraction 0..1.
float Lit_PCF(Texture2D<float> map, float2 uv, float z, float spacing)
{
	float lit = 0.0;
	[unroll]
	for (int y = -1; y <= 1; ++y) {
		[unroll]
		for (int x = -1; x <= 1; ++x) {
			lit += map.SampleCmpLevelZero(sh_cmp, uv + float2(x, y) * spacing, z);
		}
	}
	return lit * (1.0 / 9.0);
}

// Light depth of the receiver's plane per uv of the far map (xy) for a surface with the normal n (camera space); z is the
// share of the full slope bias that every tap keeps. Surfaces facing away from the sun keep the full bias.
#define SOFT_SLACK	0.25
float3 Receiver_Plane(float3 n, float ndl)
{
	if (ndl <= 0.02) return float3(0.0, 0.0, 1.0);
	// The columns of the matrix are the light's axes in camera space, at right angles to each other.
	const float3 ax = float3(sa_viewToLight._m00, sa_viewToLight._m10, sa_viewToLight._m20);
	const float3 ay = float3(sa_viewToLight._m01, sa_viewToLight._m11, sa_viewToLight._m21);
	const float3 az = float3(sa_viewToLight._m02, sa_viewToLight._m12, sa_viewToLight._m22);
	const float nz = dot(n, az) / dot(az, az);
	const float2 clip = -float2(dot(n, ax) / dot(ax, ax), dot(n, ay) / dot(ay, ay)) / nz;
	return float3(clip.x * 2.0, clip.y * -2.0, SOFT_SLACK);
}

// Depth bias of a tap that lies off (texels) beside the point: as far as the receiver's own plane comes toward the light
// there, plus the slack for bent surfaces and the texel grid; at most the full bias (slope per texel). The full bias
// everywhere would swallow narrow shadows close to their caster when the texels are large.
float Tap_Bias(float2 off, float2 plane_texel, float slack, float slope)
{
	const float full = length(off) * slope;
	return min(max(-dot(plane_texel, off), 0.0) + full * slack, full);
}

// Blocker search and PCF over the estimated penumbra: lit fraction 0..1. The search taps lie on a golden-angle
// spiral that fills the disk evenly (computed, no constant table).
float Lit_Soft(Texture2D<float> map, float2 uv, float z, float scale, float3 plane)
{
	// scale: texels of this map per texel of the far map (near cascade), so penumbrae keep their width in the world.
	const float size = 1.0 / sa_map.x;
	const float widest = min(sa_soft.z * scale, 32.0);
	const float slope = sa_fade.w / scale;
	const float2 plane_texel = plane.xy * (sa_map.x / scale);
	float blockers = 0.0, depth_sum = 0.0;
	// The point itself first: the innermost tap of the spiral lies several texels out, a narrow shadow would fall
	// between the taps.
	const float here = map.Load(int3(clamp(int2(uv * size), 0, int(size) - 1), 0));
	if (here < z) { blockers = 1.0; depth_sum = here; }
	[unroll]
	for (int i = 0; i < 16; ++i) {
		const float a = (float)i * 2.39996323;
		const float r = sqrt(((float)i + 0.5) / 16.0) * widest;
		const float2 off = float2(cos(a), sin(a)) * r;
		const float2 t = uv + off * sa_map.x;
		const float d = map.Load(int3(clamp(int2(t * size), 0, int(size) - 1), 0));
		if (d < z - Tap_Bias(off, plane_texel, plane.z, slope)) { blockers += 1.0; depth_sum += d; }
	}
	if (blockers < 0.5) return 1.0;
	const float penumbra = clamp((z - depth_sum / blockers) * sa_soft.x * scale, sa_soft.y, widest);
	const float step = penumbra * 0.25;			// texels; 5x5 taps over -2..2 steps: the full penumbra
	float lit = 0.0;
	[unroll]
	for (int y = -2; y <= 2; ++y) {
		[unroll]
		for (int x = -2; x <= 2; ++x) {
			const float2 tap = float2(x, y) * step;
			lit += map.SampleCmpLevelZero(sh_cmp, uv + tap * sa_map.x, z - Tap_Bias(tap, plane_texel, plane.z, slope));
		}
	}
	return lit * (1.0 / 25.0);
}

float Lit_Map(Texture2D<float> map, float2 uv, float z, float spacing, float scale, float3 plane)
{
	[branch]
	if (sa_soft.w > 0.5) return Lit_Soft(map, uv, z, scale, plane);
	return Lit_PCF(map, uv, z, spacing);
}

#if SCENE_SHADOW
Texture2D<float>		sun_map     : register(SLOT_T_SUN_MAP);		///< shadow map (light depth)
Texture2D<float>		sun_near    : register(SLOT_T_SUN_NEAR);	///< near cascade (object casters)
Texture2D<float>		sun_terrain : register(SLOT_T_SUN_TERRAIN);	///< shadow map of the terrain casters only

// Shadow 0..1 at the point P (camera space, distance w along the view axis) of a surface with the normal n that is
// drawn after the shadow mask. Every caster counts fully, terrain too: nothing of such a surface is prelit. The maps
// are read as in shadowmask.ps.hlsl; pixel turns the rays of the sun's cone.
float Sun_Shadow(float3 P, float w, float3 n, int2 pixel)
{
	const float ndl = dot(n, sa_sunView.xyz);
	if (w >= sa_fade.x || ndl <= 0.0) return 0.0;
	const float3 Q = P + n * (sa_sunView.w * (1.0 + 2.0 * saturate(1.0 - ndl)));
	const float4 lc = mul(float4(Q, 1.0), sa_viewToLight);
	const float2 uv = float2(lc.x * 0.5 + 0.5, 0.5 - lc.y * 0.5);
	const float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
	if (edge <= 0.0) return 0.0;
	const float z = lc.z - sa_color.w;
	const float spacing = sa_map.x * sa_map.y;
	const float map_edge = saturate(edge / sa_map.z);
	const float3 plane = Receiver_Plane(n, ndl);

	float near_weight = 0.0;
	float shadow_near = 0.0;
	[branch]
	if (sa_cascade.w > 0.0) {
		const float2 nc = lc.xy * sa_cascade.x + sa_cascade.yz;
		const float2 nuv = float2(nc.x * 0.5 + 0.5, 0.5 - nc.y * 0.5);
		const float nedge = min(min(nuv.x, 1.0 - nuv.x), min(nuv.y, 1.0 - nuv.y));
		near_weight = saturate(nedge / sa_cascade.w);
		if (near_weight > 0.0) shadow_near = 1.0 - Lit_Map(sun_near, nuv, z, spacing, sa_cascade.x, plane);
	}
	float shadow = 0.0;
	[branch]
	if (near_weight < 1.0) shadow = (1.0 - Lit_Map(sun_map, uv, z, spacing, 1.0, plane)) * map_edge;
	shadow = lerp(shadow, shadow_near, near_weight);
	[branch]
	if (sa_terrain.y > 0.5)
		shadow = max(shadow, (1.0 - Lit_Map(sun_terrain, uv, z - sa_fade.z, spacing, 1.0, plane)) * map_edge);
#if SHADOW_RAYQUERY == 2
	// Without the average over neighbours that the mask takes, so few rays leave a fine pattern on soft edges; the
	// moving waves hide it.
	const float3 origin = mul(float4(Q, 1.0), sa_viewToWorld).xyz;
	const int rays = max(int(sa_coneU.w + 0.5), 1);
	const float turn = frac(52.9829189 * frac(dot(float2(pixel), float2(0.06711056, 0.00583715)))) * 6.2831853;
	const float2 cs = float2(cos(turn), sin(turn));
	float hits = 0.0;
	[loop]
	for (int i = 0; i < rays; ++i) {
		const float4 two = sa_conePoints[i >> 1];
		const float2 q = (sa_coneU.w > 0.5) ? ((i & 1) ? two.zw : two.xy) : float2(0.0, 0.0);
		const float2 r = float2(cs.x * q.x - cs.y * q.y, cs.y * q.x + cs.x * q.y);
		hits += Ray_Shadow_Dir(origin, normalize(sa_sunWorld.xyz + sa_coneU.xyz * r.x + sa_coneV.xyz * r.y), 0x0B);
	}
	shadow = max(shadow, hits / (float)rays);
#endif
	return shadow * saturate((sa_fade.x - w) * sa_fade.y) * saturate(ndl * 4.0);
}
#endif // SCENE_SHADOW

#endif // SUNSHADOW_HLSLI
