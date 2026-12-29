/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rtselftest.ps.hlsl -----------------------------------------------------------------------------
//
// Ray query self-test of the render core: one ray per pixel of a 16x16 target, from (u, v, -1) along +z.
// RAYQUERY_SELFTEST selects the picture:
//   1  the left half uses ray mask 1, the right half mask 2. Hit: red, green = instance id; miss: blue
//   2  the nearest hit among many instances: red = upper, green = lower 8 bits of its id; miss: blue
//   3  the color of the hit as the water reflects it (reflection.hlsli): cutouts, records read by address, thumbnails,
//      ground colors. Miss: black
// The ray query code is behind RAYQUERY_SELFTEST: the variants are ray query shaders (ps_6_5 on Vulkan) and
// must not be compiled without a device that offers ray queries; without the macro the file only holds an
// empty pixel shader, so tools that compile every file stay happy. The top-level structure sits at binding 48
// of the pixel stage's descriptor set.
// ------------------------------------------------------------------------------------------------

#if RAYQUERY_SELFTEST

[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;

#if RAYQUERY_SELFTEST == 3

#include "slots.hlsli"

SamplerState samp_map : register(s0);

// The light of the scene that reflection.hlsli expects from the frame constants: white ambient, no sun.
static const float4 f_ambient = float4(1.0, 1.0, 1.0, 0.0);
static const float4 f_sunRay[3] = { float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 1.0, 0.0) };
static const float4 f_sunDiffuse[3] = { float4(0.0, 0.0, 0.0, 0.0), float4(0.0, 0.0, 0.0, 0.0), float4(0.0, 0.0, 0.0, 0.0) };

#include "reflection.hlsli"

float4 main(float4 pos : SV_Position) : SV_Target
{
	const float3 direction = float3(0.0, 0.0, 1.0);
	const Reflected hit = Trace_Reflection(float3(pos.xy / 16.0, -1.0), direction, 0.0);
	if (!hit.hit) return float4(0.0, 0.0, 0.0, 1.0);
	return float4(Reflected_Color(hit, direction, 0.0), 1.0);
}

#else

float4 main(float4 pos : SV_Position) : SV_Target
{
	RayDesc ray;
	ray.Origin = float3(pos.xy / 16.0, -1.0);
	ray.Direction = float3(0.0, 0.0, 1.0);
	ray.TMin = 0.0;
	ray.TMax = 10.0;

#if RAYQUERY_SELFTEST == 2
	RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
	query.TraceRayInline(rt_scene, 0, 0xFF, ray);
	while (query.Proceed()) {}
	if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
		const uint id = query.CommittedInstanceID();
		return float4(float(id >> 8) / 255.0, float(id & 0xFF) / 255.0, 0.0, 1.0);
	}
#else
	const uint ray_mask = pos.x < 8.0 ? 1u : 2u;
	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
	query.TraceRayInline(rt_scene, 0, ray_mask, ray);
	while (query.Proceed()) {}
	if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
		return float4(1.0, float(query.CommittedInstanceID()) / 255.0, 0.0, 1.0);
#endif
	return float4(0.0, 0.0, 1.0, 1.0);
}

#endif

#else

float4 main(float4 pos : SV_Position) : SV_Target
{
	return float4(0.0, 0.0, 0.0, 0.0);
}

#endif
