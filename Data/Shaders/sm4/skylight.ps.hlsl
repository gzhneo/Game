/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// skylight.ps.hlsl -------------------------------------------------------------------------------
//
// Ray traced sky light with color bleeding (skylight), in place of the ambient occlusion. The engine lights every surface
// with the same ambient light; here rays over the surface find out how much of it is sky and what the rest looks like.
// Three passes:
//
//   SKY_PASS 0  Half resolution. Two rays per pixel over the hemisphere of the surface; a 4x4 block covers 32 directions. A
//               ray that hits nothing brings the ambient light, one that hits brings the color of the scene there. One more
//               ray toward the sun. Result: rgb light from all around, a share of the sun.
//   SKY_PASS 1  Half resolution. Average over 7x7 pixels of the same plane, which cancels the pattern.
//   SKY_PASS 2  Full resolution. Factor new light / old light; the sun stays as it is, so sunlit surfaces change
//               little and shadows most. Blended as ONE, INV_SRC_ALPHA: alpha darkens, rgb adds what lies above 1.
//
// Color of a hit: the scene copy where the hit is visible. A hidden face lies behind the surface seen at its pixel, mostly
// of the same object: that color, darker. Outside the screen a gray.
//
// The ray traced scene holds no infantry and no trees: the first steps of a ray also look at the depth copy, which gives them
// their contact with the ground.
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"

#define SKY_RAYS 2
cbuffer cbSkyLight : register(SLOT_CB_SKY_LIGHT)
{
	row_major float4x4	sk_viewToWorld;
	float4	sk_ambient;			///< rgb ambient light of the scene, w strength
	float4	sk_sun;				///< rgb light of the sun, w length of the ray toward it (world)
	float4	sk_sunWorld;		///< xyz direction to the sun (world), w length of the sky rays (world)
	float4	sk_sunView;			///< xyz direction to the sun (camera space), w lift of the receiver (world)
	float4	sk_tint;			///< rgb color of the sky light in the shadow, w length of the steps through the depth copy (world)
	float4	sk_directions[16 * SKY_RAYS];	///< xyz over the hemisphere, z up
};

Texture2D        fx_scene : register(t0);	///< copy of the scene
Texture2D<float> fx_depth : register(t1);	///< depth copy of the opaque scene

static const float3 LUMA = float3(0.299, 0.587, 0.114);

/// The full resolution pixel a half resolution pixel stands for.
int2 Full_Pixel(int2 h)
{
	return clamp(h * 2, int2(e_rect.xy), int2(e_rect.zw) - 1);
}

float3 Pos_At(int2 p)
{
	p = clamp(p, int2(e_rect.xy), int2(e_rect.zw) - 1);
	return View_Position(float2(p) + 0.5, fx_depth.Load(int3(p, 0)));
}

/// Normal from the neighbors toward the camera; per axis the side with the smaller depth step.
float3 Normal_At(int2 p, float3 P)
{
	const float3 dx = Neighbor_Step(P, Pos_At(p + int2(1, 0)), Pos_At(p - int2(1, 0)));
	const float3 dy = Neighbor_Step(P, Pos_At(p + int2(0, 1)), Pos_At(p - int2(0, 1)));
	const float3 n = normalize(cross(dx, dy) + 1e-9);
	return (dot(n, P) > 0.0) ? -n : n;
}

#if SKY_PASS == 0

[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;	///< ray traced casters (objects 1, terrain 2, rock mantle 8)

static const float BOUNCE = 0.7;		///< share of the color of a hit that comes back: less than all, corners keep their depth
static const float HIDDEN = 0.5;		///< brightness of a hidden face against the visible surface in front of it
static const float OFF_SCREEN = 0.4;	///< the same against the ambient light, outside the screen
static const int STEPS = 4;

/// Camera space position -> pixel, w distance along the view axis.
int2 Pixel_Of(float3 p, out float w)
{
	w = p.z * e_projB.y + e_projB.w;
	const float2 ndc = float2(p.x * e_projA.x + p.z * e_projA.z, p.y * e_projA.y + p.z * e_projA.w) / max(w, 1e-3);
	return int2(floor(e_view.xy + float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) * (e_view.zw - e_view.xy)));
}

bool On_Screen(int2 p)
{
	return all(p >= int2(e_rect.xy)) && all(p < int2(e_rect.zw));
}

float Scene_W(int2 p)
{
	return Depth_To_W(fx_depth.Load(int3(p, 0)), e_depthRange, e_projB);
}

/// Light that comes back from camera space position p.
float3 Light_Of(float3 p)
{
	float w;
	const int2 q = Pixel_Of(p, w);
	if (w <= 1.0 || !On_Screen(q)) return OFF_SCREEN * sk_ambient.rgb;
	const float behind = w - Scene_W(q);
	return fx_scene.Load(int3(q, 0)).rgb * ((behind > 1.0 + 0.004 * w) ? HIDDEN : 1.0);
}

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 h = int2(pos.xy);
	const int2 p = Full_Pixel(h);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.99999) return float4(sk_ambient.rgb, 0.0);
	const float3 P = View_Position(float2(p) + 0.5, d);
	const float3 n = Normal_At(p, P);
	const float w = Depth_To_W(d, e_depthRange, e_projB);

	// Off the surface: against its own triangles and against the relief of the tessellated ground.
	const float3 from = P + n * (0.3 + 0.0015 * w + sk_sunView.w);
	RayDesc ray;
	ray.Origin = mul(float4(from, 1.0), sk_viewToWorld).xyz;
	ray.TMin = 0.0;

	float sun = saturate(dot(n, sk_sunView.xyz));
	if (sun > 0.0) {
		ray.Direction = sk_sunWorld.xyz;
		ray.TMax = sk_sun.w;
		RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
		query.TraceRayInline(rt_scene, 0, 0x0B, ray);
		while (query.Proceed()) {}
		if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) sun = 0.0;
	}

	static const float BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	const int k = (int)BAYER[(h.y & 3) * 4 + (h.x & 3)];
	const float3 side = normalize(cross(n, (abs(n.x) < 0.7) ? float3(1, 0, 0) : float3(0, 1, 0)));
	const float3 up = cross(n, side);
	const float3 sky = sk_ambient.rgb * lerp(sk_tint.rgb, 1.0, saturate(2.0 * sun));
	const float ambient_luma = dot(sk_ambient.rgb, LUMA);
	float3 sum = 0.0;
	[loop]
	for (int r = 0; r < SKY_RAYS; ++r) {
		const float3 local = sk_directions[k * SKY_RAYS + r].xyz;
		const float3 dir = side * local.x + up * local.y + n * local.z;
		const float3 world = mul(dir, (float3x3)sk_viewToWorld);
		float share = 0.0;				// of the ray that does not come from the sky
		float3 light = 0.0;

		// Close by through the depth copy.
		[loop]
		for (int i = 0; i < STEPS; ++i) {
			const float3 at = from + dir * (sk_tint.w * (i + (k + 0.5) / 16.0) / STEPS);
			float at_w;
			const int2 q = Pixel_Of(at, at_w);
			if (!On_Screen(q)) break;
			const float behind = at_w - Scene_W(q);
			if (behind > 0.5 + 0.002 * at_w && behind < 6.0) {
				share = 1.0;
				light = fx_scene.Load(int3(q, 0)).rgb;
				break;
			}
		}
		if (share == 0.0) {
			ray.Direction = world;
			ray.TMax = sk_sunWorld.w;
			RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
			query.TraceRayInline(rt_scene, 0, 0x0B, ray);
			while (query.Proceed()) {}
			if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
				const float t = query.CommittedRayT();
				// Only casters near the screen are in the scene: far hits fade out, or they would pop in at its edge.
				share = saturate(2.0 - 2.0 * t / sk_sunWorld.w);
				light = Light_Of(from + dir * t);
			}
		}
		// The ambient light of the engine is that of a surface over open ground: ground below a wall keeps most of its
		// brightness and only brings its color. Half of what is missing is neutral, or dark grass would paint every wall green.
		if (world.z < 0.0) {
			const float missing = max(0.8 * ambient_luma - dot(light, LUMA), 0.0);
			light += 0.5 * missing * (light / max(dot(light, LUMA), 0.02) + sk_ambient.rgb / ambient_luma);
		} else {
			light *= BOUNCE;
		}
		sum += lerp(sky, light, share);
	}
	return float4(sum / SKY_RAYS, sun);
}

#else // SKY_PASS 1, 2

Texture2D fx_light : register(t2);			///< result of the pass before, half resolution

/// Weight of a half resolution pixel for the plane through P with normal n.
float Plane_Weight(int2 h, float3 P, float3 n, float tolerance)
{
	const float off = abs(dot(Pos_At(Full_Pixel(h)) - P, n)) / tolerance;
	return 1.0 / (1.0 + off * off * off * off);
}

#if SKY_PASS == 1
float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 h = int2(pos.xy);
	const int2 p = Full_Pixel(h);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.99999) return float4(sk_ambient.rgb, 0.0);
	const float3 P = View_Position(float2(p) + 0.5, d);
	const float3 n = Normal_At(p, P);
	const float tolerance = 0.5 + 0.003 * Depth_To_W(d, e_depthRange, e_projB);
	const int2 first = int2(e_rect.xy) / 2, last = (int2(e_rect.zw) - 1) / 2;
	// A 4x4 box and a 4x4 box again: every direction of the pattern keeps the same weight.
	static const float TENT[7] = { 1, 2, 3, 4, 3, 2, 1 };
	float4 sum = 0.0;
	float weight = 0.0;
	[loop]
	for (int y = -3; y <= 3; ++y) {
		[loop]
		for (int x = -3; x <= 3; ++x) {
			const int2 q = clamp(h + int2(x, y), first, last);
			const float g = TENT[x + 3] * TENT[y + 3] * Plane_Weight(q, P, n, tolerance);
			sum += fx_light.Load(int3(q, 0)) * g;
			weight += g;
		}
	}
	return sum / weight;
}
#else
float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.99999) return 0.0;				// nothing drawn here (clear color)
	const float3 P = View_Position(float2(p) + 0.5, d);
	const float3 n = Normal_At(p, P);
	const float tolerance = 0.25 + 0.0015 * Depth_To_W(d, e_depthRange, e_projB);
	const int2 h = p / 2, last = (int2(e_rect.zw) - 1) / 2;
	const float2 f = float2(p & 1) * 0.5;
	float4 light = 0.0;
	float weight = 0.0;
	[unroll]
	for (int i = 0; i < 4; ++i) {
		const int2 o = int2(i & 1, i >> 1);
		const int2 q = min(h + o, last);
		const float2 b = lerp(1.0 - f, f, float2(o));
		const float g = b.x * b.y * (Plane_Weight(q, P, n, tolerance) + 1e-4);
		light += fx_light.Load(int3(q, 0)) * g;
		weight += g;
	}
	light /= weight;
	const float3 sun = sk_sun.rgb * light.a;
	const float3 around = max(lerp(sk_ambient.rgb, light.rgb, sk_ambient.w), 0.0);
	const float3 factor = clamp((around + sun) / (sk_ambient.rgb + sun), 0.35, 1.6);
	const float keep = min(1.0, min(factor.r, min(factor.g, factor.b)));
	return float4(fx_scene.Load(int3(p, 0)).rgb * (factor - keep), 1.0 - keep);
}
#endif
#endif
