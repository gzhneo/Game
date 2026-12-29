/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rockrays.ps.hlsl -------------------------------------------------------------------------------
//
// Ray traced light of the rock mantle, before the mantle is shaded. Full screen passes; the depth buffer holds the terrain
// and the mantle at that time.
//
//   ROCK_RAYQUERY  For every pixel where the mantle changed the depth: one ray into the cone of the sun and rr_coneU.w rays
//                  over the hemisphere around the surface, distributed by the cosine. A ray that leaves sees the sky; one
//                  that hits sees the ground there: its mean color (one texel per map cell) in the light of the sky and,
//                  if a second ray finds it free, of the sun. The rays of a 4x4 block of pixels form one even pattern.
//                  Output: rgb the indirect light, a = 0 no rock, otherwise (1 + 254 * share of the sun) / 255.
//   ROCK_BLUR      Average over 4x4 pixels (the pattern cancels), only over rock pixels near the plane of the surface.
//
// Ray queries need shader model 6.5, so the ray pass exists only under Vulkan.
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#include "rockrays.hlsli"

Texture2D<float>	fx_depth	: register(t1);		///< depth with the mantle

float3 Pos_At(int2 p)
{
	p = clamp(p, int2(e_rect.xy), int2(e_rect.zw) - 1);
	return View_Position(float2(p) + 0.5, fx_depth.Load(int3(p, 0)));
}

/// Normal in camera space from the neighbor pixels, toward the camera.
float3 Normal_At(int2 p, float3 P)
{
	const float3 dx = Neighbor_Step(P, Pos_At(p + int2(1, 0)), Pos_At(p - int2(1, 0)));
	const float3 dy = Neighbor_Step(P, Pos_At(p + int2(0, 1)), Pos_At(p - int2(0, 1)));
	const float3 n = normalize(cross(dx, dy));
	return (dot(n, P) > 0.0) ? -n : n;
}

#if ROCK_BLUR

Texture2D<float4>	rr_raw		: register(t0);		///< result of the ray pass

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	if (rr_raw.Load(int3(p, 0)).a <= 0.0) return float4(0.0, 0.0, 0.0, 0.0);
	const float3 P = Pos_At(p);
	const float3 n = Normal_At(p, P);
	const float width = 1.0 / (0.3 + 0.002 * abs(P.z));
	float4 sum = float4(0.0, 0.0, 0.0, 0.0);
	float weight = 0.0;
	[unroll]
	for (int y = -2; y < 2; ++y) {
		[unroll]
		for (int x = -2; x < 2; ++x) {
			const int2 q = clamp(p + int2(x, y), int2(e_rect.xy), int2(e_rect.zw) - 1);
			const float4 c = rr_raw.Load(int3(q, 0));
			const float g = (c.a > 0.0) ? 1.0 / (1.0 + abs(dot(n, Pos_At(q) - P)) * width) : 0.0;
			sum += c * g;
			weight += g;
		}
	}
	return sum / weight;
}

#elif ROCK_RAYQUERY

Texture2D<float>	rr_before	: register(t0);		///< depth before the mantle
Texture2D<float>	rr_heights	: register(t2);		///< height field of the map, one texel per grid point
Texture2D<float4>	rr_ground	: register(t3);		///< mean color of the ground per map cell

// instance masks: 2 terrain, 8 rock mantle
[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;

/// Distance to the hit along the ray, or -1.
float Trace(float3 origin, float3 direction, float reach)
{
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = direction;
	ray.TMin = 0.02;
	ray.TMax = reach;
	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, 0x0A, ray);
	while (query.Proceed()) {}
	return (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : -1.0;
}

bool Blocked(float3 origin, float3 direction)
{
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = direction;
	ray.TMin = 0.02;
	ray.TMax = rr_sun.w;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, 0x0A, ray);
	while (query.Proceed()) {}
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

float Height_At(int2 g)
{
	return rr_heights.Load(int3(clamp(g, int2(0, 0), int2(1.0 / rr_map.xy + 0.5) - 1), 0)) * rr_height.x;
}

/// Light the ground at a hit sends back.
float3 Ground_Light(float3 hit, float3 direction)
{
	const float2 at = hit.xy * rr_map.w + rr_map.z;
	const int2 g = int2(floor(at));
	const float2 f = at - float2(g);
	// normal of the cell, bilinear slope of its four corners
	const float h00 = Height_At(g), h10 = Height_At(g + int2(1, 0)), h01 = Height_At(g + int2(0, 1)), h11 = Height_At(g + int2(1, 1));
	const float3 n = normalize(float3(-lerp(h10 - h00, h11 - h01, f.y), -lerp(h01 - h00, h11 - h10, f.x), 1.0 / rr_map.w));
	const float3 color = rr_ground.Load(int3(clamp(g, int2(0, 0), int2(1.0 / rr_map.xy + 0.5) - 1), 0)).rgb;
	float sun = saturate(dot(n, rr_sun.xyz));
	[branch]
	if (sun > 0.0 && Blocked(hit - direction * 0.1 + n * 0.3, rr_sun.xyz)) sun = 0.0;
	return color * (rr_ambient.rgb * rr_ambient.w + rr_sunColor.rgb * sun);
}

static const float BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999 || d == rr_before.Load(int3(p, 0))) return float4(0.0, 0.0, 0.0, 0.0);
	const float3 P = Pos_At(p);
	const float3 view_n = Normal_At(p, P);
	const float3 n = mul(float4(view_n, 0.0), rr_viewToWorld).xyz;
	const float w = P.z * e_projB.y + e_projB.w;
	const float3 origin = mul(float4(P + view_n * (rr_gain.z + rr_gain.w * w), 1.0), rr_viewToWorld).xyz;
	const float cell = BAYER[(p.y & 3) * 4 + (p.x & 3)];

	// sun: the points of a 4x4 block fill the disk evenly
	float sun = 0.0;
	[branch]
	if (dot(n, rr_sun.xyz) > 0.0) {
		const float r = sqrt((cell + 0.5) / 16.0);
		const float a = cell * 2.39996323 + rr_coneV.w * 6.2831853;
		if (!Blocked(origin, normalize(rr_sun.xyz + (rr_coneU.xyz * cos(a) + rr_coneV.xyz * sin(a)) * r))) sun = 1.0;
	}

	// sky and ground
	const float3 helper = (abs(n.z) < 0.7) ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
	const float3 u = normalize(cross(helper, n));
	const float3 v = cross(n, u);
	const int count = int(rr_coneU.w + 0.5);
	float3 light = float3(0.0, 0.0, 0.0);
	[loop]
	for (int k = 0; k < count; ++k) {
		const float j = cell + 16.0 * (float)k;
		const float r2 = (j + 0.5) / (16.0 * (float)count);
		const float a = 6.2831853 * frac(j * 0.61803399 + rr_coneV.w);
		const float r = sqrt(r2);
		const float3 direction = normalize(u * (cos(a) * r) + v * (sin(a) * r) + n * sqrt(1.0 - r2));
		const float t = Trace(origin, direction, rr_sunColor.w);
		if (t < 0.0)
			light += float3(0.92, 0.98, 1.10) * rr_ambient.rgb * rr_gain.x;
		else
			light += Ground_Light(origin + direction * t, direction) * rr_gain.y;
	}
	return float4(saturate(light / (float)count), (1.0 + 254.0 * sun) / 255.0);
}

#else

float4 main(float4 pos : SV_Position) : SV_Target
{
	return float4(0.0, 0.0, 0.0, 0.0);
}

#endif
