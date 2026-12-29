// Copyright (C) 2026 GZH Neo
// Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
// (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

// Pixel shader of the ray query probe (rayquery_probe.cpp): one ray per pixel of a 64x64 target,
// from (u, v, 1) straight down to z = 0. Red = 1 where the ray hits a triangle of the scene.
// Compiled as ps_6_5 with the same DXC switches as the game shaders; the top-level acceleration
// structure sits at binding 48 of set 0.
[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;

cbuffer ProbeCB : register(b0)
{
	uint ray_mask;
	uint3 probe_pad;
};

float4 main(float4 pos : SV_Position) : SV_Target
{
	RayDesc ray;
	ray.Origin = float3(pos.xy / 64.0, 1.0);
	ray.Direction = float3(0.0, 0.0, -1.0);
	ray.TMin = 0.0;
	ray.TMax = 10.0;

	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
	query.TraceRayInline(rt_scene, 0, ray_mask, ray);
	while (query.Proceed()) {}
	return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? float4(1.0, 0.0, 0.0, 1.0) : float4(0.0, 0.0, 0.0, 1.0);
}
