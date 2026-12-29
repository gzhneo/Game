/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// lights.ps.hlsl ---------------------------------------------------------------------------------
//
// Dynamic lights on the opaque scene (rendercore_lights.cpp), before fog, water and particles. Two passes, selected
// by LIGHT_PASS:
//
//   0  One light into the light sum (additive, one rectangle per light from lights.vs.hlsl): camera space position
//      from the depth copy (t1), normal from the neighboring positions. No surface color here.
//   1  Light sum (t0) times the surface color, added to the scene; the scene before the lights (t1) gives the color.
//
// Ray traced shadows of the lights:
//   LIGHT_RAYQUERY  pass 0 with a second target, the light sum with shadows: per light and pixel the way from a
//                   point on the light's ball to the surface. The points of 4x4 pixels cover the ball evenly. A line
//                   light is a row of balls: the points also spread along the part of it that lights the surface.
//   LIGHT_BLUR      pass 1 averages both sums over those 4x4 pixels and scales the sharp sum by their ratio.
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#include "dynlights.hlsli"

#if LIGHT_PASS == 0

Texture2D<float> fx_depth : register(t1);

struct PS_IN
{
	float4					pos   : SV_Position;
	nointerpolation uint	light : LIGHT;
};

float3 Position_At(int2 p)
{
	p = clamp(p, int2(e_view.xy), int2(e_view.zw) - 1);
	return View_Position(float2(p) + 0.5, fx_depth.Load(int3(p, 0)));
}

#if LIGHT_RAYQUERY

[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;	///< instance mask 1 objects, 2 terrain, 8 rock mantle

// Share of a light that still reaches a point in its shadow, for the light other surfaces throw back.
static const float SHADOW_REST = 0.15;

// Parts of the unit that fires or burns lie close to its light: what lies entirely within this distance does not block
// (share of the light's radius, limits in world units).
static const float NEAR_SHARE = 0.25;
static const float NEAR_MIN = 4.0;
static const float NEAR_MAX = 16.0;

// Back faces do not block: the walls around a light inside a building or a wreck let it out, everything else blocks with the
// side that faces the light. Starts at the edge of the near zone.
bool Blocked(float3 edge, float3 to, uint mask)
{
	RayDesc ray;
	const float3 way = to - edge;
	ray.Origin = edge;
	ray.TMin = 0.0;
	ray.TMax = length(way);
	ray.Direction = way / max(ray.TMax, 1e-4);
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER |
			 RAY_FLAG_CULL_BACK_FACING_TRIANGLES> query;
	query.TraceRayInline(rt_scene, 0, mask, ray);
	while (query.Proceed()) {}
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// true if the edge of the near zone lies inside something the light is not inside of, such as the wall next to it: seen from
// there toward the light, the nearest face is a back face.
bool Edge_Blocked(float3 edge, float3 from, float near_zone)
{
	RayDesc ray;
	ray.Origin = edge;
	ray.Direction = (from - edge) / near_zone;
	ray.TMin = 0.0;
	ray.TMax = near_zone;
	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, 0x0Bu, ray);
	while (query.Proceed()) {}
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT && !query.CommittedTriangleFrontFace();
}

// Share of light i that reaches the camera space position pos with the normal n.
float Lit(int i, int2 p, float3 pos, float3 n)
{
	float4 ball = dl_source[i];
	if (ball.w <= 0.0) return 1.0;
	const float3 to = mul(float4(pos + n * (dl_ray.x + dl_ray.y * length(pos)), 1.0), dl_viewToWorld).xyz;

	// One of 16 points on the disk that the ball shows to the surface (golden angle spiral), a different one per pixel.
	static const uint BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	const float k = (float)((BAYER[(p.y & 3) * 4 + (p.x & 3)] + (uint)i * 5u) & 15u);
	if (dl_axis[i].w > 0.0) {
		const float3 way = Dyn_Light_Way(i, pos);
		const float reach = sqrt(max(dl_pos[i].w * dl_pos[i].w - dot(way, way), 0.0) * dl_axis[i].w);	// share of the line
		const float s = (float)(((uint)k * 7u) & 15u) * (1.0 / 15.0) - 0.5;
		ball.xyz += mul(float4(dl_axis[i].xyz, 0.0), dl_viewToWorld).xyz * saturate(Dyn_Light_Along(i, pos) + s * reach);
	}
	const float3 axis = normalize(to - ball.xyz + float3(0.0, 0.0, 1e-4));
	const float3 u = normalize(cross(axis, (abs(axis.z) < 0.9) ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0)));
	const float3 v = cross(axis, u);
	const float r = ball.w * sqrt((k + 0.5) / 16.0);
	const float a = k * 2.39996323;
	const float3 from = ball.xyz + (u * cos(a) + v * sin(a)) * r;

	const float near_zone = clamp(dl_pos[i].w * NEAR_SHARE, NEAR_MIN, NEAR_MAX);
	const float len = distance(from, to);
	if (len <= near_zone) return 1.0;
	const float3 edge = lerp(from, to, near_zone / len);

	const bool lifted = dl_ray.w > 0.5 && dl_ray.z > 0.0;		// the terrain needs a ray of its own, the rock mantle is in the scene as drawn
	bool blocked = Edge_Blocked(edge, from, near_zone);
	[branch]
	if (!blocked) blocked = Blocked(edge, to, lifted ? 0x09u : 0x0Bu);
	[branch]
	if (lifted && !blocked)
		blocked = Blocked(edge, to + mul(float4(n * dl_ray.z, 0.0), dl_viewToWorld).xyz, 2u);
	return blocked ? SHADOW_REST : 1.0;
}

struct PS_OUT
{
	float4 light    : SV_Target0;
	float4 shadowed : SV_Target1;
};
#define PS_RESULT PS_OUT
#else
#define PS_RESULT float4
#endif

PS_RESULT main(PS_IN i)
#if !LIGHT_RAYQUERY
	: SV_Target
#endif
{
	const int2 p = int2(i.pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.99999) discard;						// nothing drawn here (clear color)
	const float3 pos = View_Position(float2(p) + 0.5, d);
	const float radius = dl_pos[(int)i.light].w;
	const float3 to_light = Dyn_Light_Way((int)i.light, pos);
	if (dot(to_light, to_light) >= radius * radius) discard;	// before the reads for the normal

	// Per axis the neighbor with the smaller depth step, so edges keep the normal of their own surface.
	const float3 dx = Neighbor_Step(pos, Position_At(p + int2(1, 0)), Position_At(p - int2(1, 0)));
	const float3 dy = Neighbor_Step(pos, Position_At(p + int2(0, 1)), Position_At(p - int2(0, 1)));
	float3 n = normalize(cross(dx, dy) + 1e-9);
	if (dot(n, pos) > 0.0) n = -n;					// face the camera
#if LIGHT_RAYQUERY
	PS_OUT o;
	o.light = float4(Dyn_Light((int)i.light, pos, n), 0.0);
	o.shadowed = o.light * Lit((int)i.light, p, pos, n);
	return o;
#else
	return float4(Dyn_Light((int)i.light, pos, n), 0.0);
#endif
}

#else

Texture2D fx_light : register(t0);
Texture2D fx_scene : register(t1);
#if LIGHT_BLUR
Texture2D fx_shadowed : register(t2);			///< light sum with shadows
Texture2D<float> fx_depth : register(t3);

float W_At(int2 p)
{
	return Depth_To_W(fx_depth.Load(int3(p, 0)), e_depthRange, e_projB);
}

// Share of the light that is left after the shadows, averaged over the 4x4 pixels of the ray pattern; weighted by
// depth similarity so that the edges of objects stay sharp. Exactly 1 where no light is blocked.
float3 Shadow_Share(int2 p)
{
	const float w0 = W_At(p);
	float3 light = 0.0, shadowed = 0.0;
	[unroll]
	for (int y = -2; y < 2; ++y) {
		[unroll]
		for (int x = -2; x < 2; ++x) {
			const int2 q = clamp(p + int2(x, y), int2(e_view.xy), int2(e_view.zw) - 1);
			const float g = 1.0 / (1.0 + abs(W_At(q) - w0) / (0.02 * w0 + 0.5));
			light += fx_light.Load(int3(q, 0)).rgb * g;
			shadowed += fx_shadowed.Load(int3(q, 0)).rgb * g;
		}
	}
	return saturate(shadowed / max(light, 1e-9));
}
#endif

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int3 p = int3(int2(pos.xy), 0);
#if LIGHT_BLUR
	float3 light = fx_light.Load(p).rgb;
	if (all(light <= 0.0)) discard;
	light *= Shadow_Share(p.xy);
#else
	const float3 light = fx_light.Load(p).rgb;
	if (all(light <= 0.0)) discard;
#endif
	return float4(light * Dyn_Surface(max(fx_scene.Load(p).rgb, 0.0)) * dl_info.y, 0.0);
}

#endif
