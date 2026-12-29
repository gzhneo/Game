/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// particles.vs.hlsl ------------------------------------------------------------------------------
//
// Particle quads built on the GPU (instancing): one instance per particle, six vertices per quad
// (SV_VertexID, triangles 0-1-2 and 2-3-0 as the quad index buffer of PointGroupClass). The same
// computation as PointGroupClass::Update_Arrays for QUADS with size and orientation:
//   billboard: corner = view space position + rotated unit corner * size (in the view plane)
//   ground:    corner = world position + (+-X +-Y ground vector of the orientation) * size, then view
// The corner and ground tables are the CPU's own (PointGroupClass, cbParticleTable) and are interpolated
// the same way, so the corners are the ones the CPU computed. The output matches ffp.vs.hlsl for an unlit draw with vertex
// color (PRELIT_DIFFUSE) and UV set 0, so every pixel shader of the fixed-function path fits.
//
// Optional (cbParticle flags):
//   terrain floor: a billboard centre below the terrain (drifting into a slope) is lifted onto it; the
//     height follows the two terrain triangles of the cell (diagonal top left - bottom right).
//   lighting (smoke, dust): color * lerp(1, time of day light + dynamic lights, strength). The time of
//     day light is relative to the afternoon, so the authored daylight look stays; the dynamic lights
//     (cbTerrainLights) add factor * (diffuse / 2 + ambient), a billboard has no normal.
//   sun shadows (smoke, dust): per corner, from the shadow map and the smoke map; a cloud gets a lit and a dark side.
//   lights of the light pass (pa_smoke.w): explosions, fire, muzzle flashes and beams from cbParticleLights, per corner,
//     so the side of a puff next to the light is the brighter one. The light pulses among them stand at the end of the
//     list in cbTerrainLights and are left out there.
//   PARTICLE_RAYQUERY: rays toward the sun darken smoke and dust in the shadow of objects and mountains, by the same
//     factor as the ground there. Three rays per corner between it and the centre, so a shadow edge moves softly
//     through the cloud.
//   dense smoke (pa_smoke.x > 1): one instance draws 6 * pa_smoke.x vertices; each group of six is a smaller quad
//     of the same particle, shifted by a hash of the particle's seed and the quad number (no state, no readback).
//     The shift scales with the particle's size, so a growing cloud spreads out; the alpha of the quads is
//     lowered so that their sum stays close to the single quad's.
// ------------------------------------------------------------------------------------------------

#include "common.hlsli"
#include "terrainlights.hlsli"
#include "cloudfield.hlsli"
#include "smokefield.hlsli"

#include "slots.hlsli"
cbuffer cbParticle : register(SLOT_CB_PARTICLE)
{
	float4	pa_flags;		///< x = 1 billboard, 0 ground aligned; y = 1 lit; z = 1 terrain floor; w = 1 dynamic lights
	float4	pa_uv01;		///< UV of corners 0 and 1 (frame of the point group)
	float4	pa_uv23;		///< UV of corners 2 and 3
	float4	pa_light;		///< xyz = light of the time of day relative to the afternoon, w = strength
	float4	pa_smoke;		///< x = quads per particle (1 = one), y = spread (share of the size), z = alpha of each quad, w = 1 lights of cbParticleLights
	float4	pa_cloud[4];	///< cloud field: sun, shape, drift, color (cloudfield.hlsli), all zero while it is off
	row_major float4x4 pa_worldToLight;	///< sun shadows on smoke: world -> light clip of the shadow map and the smoke map
	float4	pa_smokeField;	///< smokefield.hlsli, x = 0: no smoke map
	float4	pa_shadeColor;	///< rgb = factor in full shadow, w = how far the smoke goes toward it (0 = no shadows)
	float4	pa_shadeMap;	///< x = edge of the smoke map, y = edge of the shadow map (texels), z = depth bias, w = uv per world unit
};

#define PARTICLE_LIGHT_MAX 32

cbuffer cbParticleLights : register(SLOT_CB_PARTICLE_LIGHTS)
{
	float4	pl_info;						///< x = count, y = strength
	float4	pl_sun;							///< xyz = direction to the sun, w = ray length
	float4	pl_shadow;						///< rgb = factor in full shadow, w = 1 keep the start of a ray above the terrain
	float4	pl_pos[PARTICLE_LIGHT_MAX];		///< xyz = world position, w = radius
	float4	pl_color[PARTICLE_LIGHT_MAX];
	float4	pl_axis[PARTICLE_LIGHT_MAX];	///< xyz = to the other end of a line light, w = 1 / length squared (0 = point)
};
Texture2D<float> pa_clouds : register(SLOT_T_CLOUDS);
Texture2D<float4> pa_smokeMap : register(SLOT_T_SMOKE);
Texture2D<float> pa_shadowMap : register(SLOT_T_SMOKE_SHADOW);

cbuffer cbParticleTable : register(SLOT_CB_PARTICLE_TABLE)
{
	float4	pa_corner[512];	///< _QuadVertexLocationOrientationTable: orientation o, corner k in [o * 2 + k / 2], xy or zw
	float4	pa_ground[256];	///< xy = rotated ground X vector, zw = rotated ground Y vector
};

struct VS_IN
{
	float4	pos_size : POSITION;	///< xyz = world position, w = size
	float4	color    : COLOR0;		///< D3DCOLOR, swizzled below as in ffp.vs.hlsl
	uint4	of       : TEXCOORD0;	///< y = orientation (table entry), x = 1/256 of the way to the next one, zw = seed
	uint	vid      : SV_VertexID;
};

// Corner of the quad for vertex 0..5 (triangles 0-1-2 and 2-3-0).
uint Quad_Corner(uint vid)
{
	if (vid < 3) return vid;
	if (vid == 3) return 2;
	if (vid == 4) return 3;
	return 0;
}

// Integer hash (PCG) of the particle seed and the quad number.
uint Pa_Hash(uint x)
{
	x = x * 747796405u + 2891336453u;
	const uint w = ((x >> ((x >> 28u) + 4u)) ^ x) * 277803737u;
	return (w >> 22u) ^ w;
}

// Three numbers in -1..1 for quad `child` of the particle with `seed`.
float3 Pa_Scatter(uint seed, uint child)
{
	const uint h0 = Pa_Hash(seed * 31u + child * 7919u + 1u);
	const uint h1 = Pa_Hash(h0 ^ 0x9E3779B9u);
	const uint h2 = Pa_Hash(h1 ^ 0x85EBCA6Bu);
	return float3(h0 & 65535u, h1 & 65535u, h2 & 65535u) * (2.0 / 65535.0) - 1.0;
}

// Terrain height at world position p (the two triangles of the cell, as the terrain tiles draw them).
float Pa_Terrain_Height(float2 p)
{
	const float2 g = p * tl_map.x + tl_map.yy;
	const int2 i = int2(floor(g));
	const float2 f = g - floor(g);
	const float h00 = Tl_Height(i);
	const float h10 = Tl_Height(i + int2(1, 0));
	const float h01 = Tl_Height(i + int2(0, 1));
	const float h11 = Tl_Height(i + int2(1, 1));
	if (f.x >= f.y) return h00 + f.x * (h10 - h00) + f.y * (h11 - h10);
	return h00 + f.y * (h01 - h00) + f.x * (h11 - h01);
}

// Lights of the light pass on the corner at p of a particle, out = from the centre to that corner. The falloff is the one of
// Dyn_Light; the side of the puff that faces the light gets more.
float3 Pa_Glow(float3 p, float3 out_dir)
{
	float3 sum = float3(0, 0, 0);
	const int count = (int)pl_info.x;
	[loop] for (int k = 0; k < count; ++k) {
		const float along = saturate(dot(p - pl_pos[k].xyz, pl_axis[k].xyz) * pl_axis[k].w);
		const float3 to_light = pl_pos[k].xyz + pl_axis[k].xyz * along - p;
		const float dist2 = dot(to_light, to_light);
		const float r2 = pl_pos[k].w * pl_pos[k].w;
		if (dist2 >= r2) continue;
		const float t = 1.0 - dist2 / r2;
		sum += pl_color[k].rgb * (t * t * (0.675 + 0.325 * dot(out_dir, to_light * rsqrt(dist2 + 1.0))));
	}
	return sum * pl_info.y;
}

#if PARTICLE_RAYQUERY
[[vk::binding(48, 0)]] RaytracingAccelerationStructure rt_scene;	///< instance mask 1 objects, 2 terrain, 8 rock mantle

// Share of the sun that reaches a corner of the particle. Back faces do not block: smoke that starts inside a chimney or a
// burning vehicle is not in the shadow of its own source.
float Pa_Sun(float3 center, float3 offset)
{
	float open = 0.0;
	[loop] for (int k = 0; k < 3; ++k) {
		RayDesc ray;
		ray.Origin = center + offset * (0.15 + 0.35 * (float)k);
		if (pl_shadow.w != 0.0) ray.Origin.z = max(ray.Origin.z, Pa_Terrain_Height(ray.Origin.xy) + 1.0);
		ray.Direction = pl_sun.xyz;
		ray.TMin = 0.0;
		ray.TMax = pl_sun.w;
		RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER |
				 RAY_FLAG_CULL_BACK_FACING_TRIANGLES> query;
		query.TraceRayInline(rt_scene, 0, 0x0Bu, ray);
		while (query.Proceed()) {}
		if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) open += 1.0 / 3.0;
	}
	return open;
}
#endif

// Light on a lit particle at world position p; offset = from there to the corner.
float3 Pa_Light(float3 p, float3 offset)
{
	float3 light = pa_light.xyz;
	if (pa_cloud[0].w > 0.0)
		light *= lerp(float3(1, 1, 1), pa_cloud[3].rgb, Cloud_Shade_Load(pa_clouds, p, pa_cloud[0], pa_cloud[1], pa_cloud[2]));
#if PARTICLE_RAYQUERY
	light *= lerp(pl_shadow.rgb, float3(1, 1, 1), Pa_Sun(p, offset));
#endif
	if (pa_smoke.w != 0.0) light += Pa_Glow(p + offset, offset * rsqrt(dot(offset, offset) + 1e-4));
	if (pa_flags.w != 0.0) {
		const int count = (pa_smoke.w != 0.0) ? (int)tl_map.w : tl_size.z;
		[loop] for (int k = 0; k < count; ++k) {
			float3 to_light;
			float factor;
			if (!Tl_Factor(p, tl_position[k], tl_range[k], to_light, factor)) continue;
			light += factor * (0.5 * tl_diffuse[k].rgb + tl_ambient[k].rgb);
		}
	}
	return lerp(float3(1, 1, 1), light, pa_light.w);
}

// Share of the sun that casters and the smoke in front take at world position p of a particle.
float Pa_Sun_Shade(float3 p, float size)
{
	const float3 lc = mul(float4(p, 1.0), pa_worldToLight).xyz;
	const float2 uv = float2(lc.x * 0.5 + 0.5, 0.5 - lc.y * 0.5);
	const float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
	if (edge <= 0.0) return 0.0;
	float smoke = 0.0;
	if (pa_smokeField.x > 0.0) smoke = Smoke_Shade(Smoke_Load(pa_smokeMap, uv, pa_shadeMap.x), lc.z, pa_smokeField.xyz);
#if PARTICLE_RAYQUERY
	return smoke * saturate(edge * 20.0);			// the rays of Pa_Sun see the casters
#else
	// 3x3 compares over half the particle: a puff goes into the shadow of a building bit by bit.
	const float spread = max(0.25 * size * pa_shadeMap.w, 1.0 / pa_shadeMap.y);
	const int last = int(pa_shadeMap.y) - 1;
	float blocked = 0.0;
	[loop] for (int k = 0; k < 9; ++k) {
		const float2 at = uv + float2(k % 3 - 1, k / 3 - 1) * spread;
		const float d = pa_shadowMap.Load(int3(clamp(int2(at * pa_shadeMap.y), 0, last), 0));
		if (d < lc.z - pa_shadeMap.z) blocked += 1.0 / 9.0;
	}
	return (1.0 - (1.0 - smoke) * (1.0 - blocked)) * saturate(edge * 20.0);
#endif
}

VS_OUT main(VS_IN v)
{
	const uint quad = v.vid / 6u;
	const uint corner = Quad_Corner(v.vid - quad * 6u);
	const uint orient = v.of.y & 255u;
	const uint orient_next = (orient + 1u) & 255u;
	const float orient_part = (float)(v.of.x & 255u) / 256.0;
	float size = v.pos_size.w;
	float3 view_pos;
	float3 center_pos = v.pos_size.xyz;
	float alpha_scale = 1.0;
	if (pa_smoke.x > 1.0) {
		// Quad 0 stays at the centre; the others scatter around it inside a flattened ball.
		if (quad > 0u) {
			const uint seed = (v.of.z & 255u) | ((v.of.w & 255u) << 8u);
			const float3 r = Pa_Scatter(seed, quad);
			center_pos += r * float3(1.0, 1.0, 0.6) * (size * pa_smoke.y);
		}
		size *= 0.7;
		alpha_scale = pa_smoke.z;
	}
	if (pa_flags.z != 0.0) center_pos.z = max(center_pos.z, Pa_Terrain_Height(center_pos.xy));
	float3 world_pos = center_pos;
	float3 to_corner;			// from the centre, world space

	if (pa_flags.x != 0.0) {
		const float4 pair = lerp(pa_corner[orient * 2u + corner / 2u], pa_corner[orient_next * 2u + corner / 2u], orient_part);
		float2 offset = pair.xy;
		if ((corner & 1u) != 0u) offset = pair.zw;
		const float3 center = mul(float4(center_pos, 1.0), f_view).xyz;
		view_pos = center + float3(offset, 0.0) * size;
		to_corner = (float3(f_view[0][0], f_view[1][0], f_view[2][0]) * offset.x + float3(f_view[0][1], f_view[1][1], f_view[2][1]) * offset.y) * size;
	}
	else {
		// Corners 0..3: +X+Y, +X-Y, -X-Y, -X+Y (Update_Arrays, ground aligned)
		const float4 g = lerp(pa_ground[orient], pa_ground[orient_next], orient_part);
		float sx = 1.0;
		float sy = 1.0;
		if (corner >= 2u) sx = -1.0;
		if (corner == 1u || corner == 2u) sy = -1.0;
		world_pos.xy += (sx * g.xy + sy * g.zw) * size;
		view_pos = mul(float4(world_pos, 1.0), f_view).xyz;
		to_corner = world_pos - center_pos;
	}

	VS_OUT o;
	o.pos = mul(float4(view_pos, 1.0), f_proj);
	o.color0 = v.color.bgra;
	o.color0.a *= alpha_scale;
	if (pa_flags.y != 0.0) o.color0.rgb = saturate(o.color0.rgb * Pa_Light(center_pos, to_corner));
	if (pa_shadeColor.w > 0.0)
		o.color0.rgb *= lerp(float3(1, 1, 1), pa_shadeColor.rgb, pa_shadeColor.w * Pa_Sun_Shade(center_pos + to_corner, size));
	o.color1 = float4(0, 0, 0, 0);
	float2 uv = pa_uv01.xy;
	if (corner == 1u) uv = pa_uv01.zw;
	if (corner == 2u) uv = pa_uv23.xy;
	if (corner == 3u) uv = pa_uv23.zw;
	o.uv0 = float4(uv, 0.0, 1.0);
	o.uv1 = float4(0, 0, 0, 1);
	o.uv2 = float4(0, 0, 0, 1);
	o.uv3 = float4(0, 0, 0, 1);

	float fog_factor = 1.0;
	if (f_fogParams.z != 0.0) {
		const float d = -view_pos.z;
		fog_factor = saturate((f_fogParams.y - d) / max(f_fogParams.y - f_fogParams.x, 1e-6));
	}
	o.fog = float4(fog_factor, world_pos);
	return o;
}
