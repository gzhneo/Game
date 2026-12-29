/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// reflection.hlsli -------------------------------------------------------------------------------
//
// Ray traced reflections (REFLECTION_RAYQUERY, only on a device with ray queries): what a ray through the traced scene of
// this scene pass hits, and its color. The scene holds triangles only, so the hit reads the rest itself:
//   - rr_table is the address of one record per instance: where its vertices and indices are, where the texture
//     coordinate and the vertex color lie in a vertex, and the light its draw had,
//   - the texture is a small copy in the thumbnail atlas (RenderCore::Rr_Thumbnail); the waves blur more than it does,
//   - trees and fences are cutouts: the alpha of that copy decides at each of their triangles whether the ray is stopped,
//   - the ground takes its color from a map of the terrain's mean colors, kept in a corner of the atlas.
// The light is that of the scene: ambient and sun with the shadow of a second ray.
// ------------------------------------------------------------------------------------------------

#ifndef REFLECTION_HLSLI
#define REFLECTION_HLSLI

#include "teamcolor.hlsli"

cbuffer cbReflection : register(SLOT_CB_REFLECTION)
{
	row_major float4x4	rr_viewToWorld;
	uint4				rr_table;		///< xy address of the instance records, z their number
	float4				rr_ray;			///< x length of the rays, y distance at which they start (world), z angle of a pixel
	float4				rr_ground;		///< xy scale, zw offset: world position to the map of ground colors (0..1)
	float4				rr_shroud;		///< xy scale, zw offset: world position to the shroud texture (all 0: none)
	float4				rr_atlas;		///< x edge of a thumbnail (texels), y thumbnails per row, z 1/edge of the atlas, w edge of the ground map (texels)
	float4				rr_shadow;		///< rgb factor in full shadow
};

Texture2D rr_thumbnails : register(SLOT_T_REFLECTION);

static const uint RR_GROUND = 1;		// flags of a record
static const uint RR_TEAM   = 2;
static const uint RR_LARGE  = 4;		// the thumbnail is four cells wide
static const uint RR_NONE   = 0xFFFF;	// no such vertex element, no thumbnail

uint64_t Rr_Address(uint2 a) { return (uint64_t)a.x | ((uint64_t)a.y << 32); }

uint Rr_Index(uint64_t indices, uint n)
{
	if (indices == 0) return n;
	const uint64_t at = indices + n * 2;
	const uint pair = vk::RawBufferLoad<uint>(at & ~(uint64_t)3, 4);
	return ((uint)at & 2) ? (pair >> 16) : (pair & 0xFFFF);
}

struct Reflected
{
	bool	hit;
	float	distance;
	float3	position;		///< world
	uint	instance;
	uint	primitive;
	float2	barycentrics;
	float3x4 toWorld;
};

struct Rr_Triangle
{
	uint64_t	corner[3];		///< addresses of the vertices
	float3		p[3];			///< their positions (object space)
};

Rr_Triangle Rr_Fetch(uint4 where, uint stride, uint primitive)
{
	Rr_Triangle t;
	const uint64_t vertices = Rr_Address(where.xy), indices = Rr_Address(where.zw);
	[unroll] for (uint k = 0; k < 3; ++k) {
		t.corner[k] = vertices + (uint64_t)Rr_Index(indices, primitive * 3 + k) * stride;
		t.p[k] = vk::RawBufferLoad<float3>(t.corner[k], 4);
	}
	return t;
}

// The thumbnail at a point of the triangle. w: barycentric weights, size: twice the area of the triangle, distance: from the
// camera along the ray, for the mip level: the size of a pixel there against that of a texel.
float4 Rr_Texel(Rr_Triangle t, uint4 layout, float3 w, float size, float distance, out float level)
{
	const uint uv_at = layout.y & 0xFFFF;
	const float2 uv0 = vk::RawBufferLoad<float2>(t.corner[0] + uv_at, 4);
	const float2 uv1 = vk::RawBufferLoad<float2>(t.corner[1] + uv_at, 4);
	const float2 uv2 = vk::RawBufferLoad<float2>(t.corner[2] + uv_at, 4);
	const float edge = (layout.w & RR_LARGE) ? rr_atlas.x * 4.0 : rr_atlas.x;
	const float2 du = uv1 - uv0, dv = uv2 - uv0;
	const float texels = edge * sqrt(abs(du.x * dv.y - du.y * dv.x) / size);
	level = clamp(log2(max(texels * distance * rr_ray.z, 1e-6)), 0.0, 3.0);
	const float inset = 0.5 * exp2(ceil(level));		// the filter must not reach the neighbor
	const float2 inside = clamp(frac(uv0 * w.x + uv1 * w.y + uv2 * w.z) * edge, inset, edge - inset);
	const uint row = (uint)rr_atlas.y;
	const float2 cell = float2(layout.z % row, layout.z / row) * rr_atlas.x;
	return rr_thumbnails.SampleLevel(samp_map, (cell + inside) * rr_atlas.z, level);
}

// A cutout stops the ray where its draw would pass the alpha test.
bool Rr_Stops(uint instance, uint primitive, float2 b, float distance)
{
	if (instance >= rr_table.z) return false;
	const uint64_t record = Rr_Address(rr_table.xy) + instance * 64;
	const uint4 where  = vk::RawBufferLoad<uint4>(record, 4);
	const uint4 layout = vk::RawBufferLoad<uint4>(record + 16, 4);
	if (layout.z == RR_NONE || (layout.y & 0xFFFF) == RR_NONE) return false;
	const Rr_Triangle t = Rr_Fetch(where, layout.x, primitive);
	const float size = max(length(cross(t.p[1] - t.p[0], t.p[2] - t.p[0])), 1e-8);
	float level;
	const float alpha = Rr_Texel(t, layout, float3(1.0 - b.x - b.y, b.x, b.y), size, distance, level).a;
	// Averaging thins out leaves and wires: the smaller levels ask for less.
	return alpha * 255.0 >= (float)((layout.w >> 8) & 0xFF) * (1.0 - 0.15 * level);
}

// The surface that a ray from the point (world) in the direction (world, unit length) meets first. eye: distance from the
// camera to the point.
Reflected Trace_Reflection(float3 origin, float3 direction, float eye)
{
	Reflected result = (Reflected)0;

	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = direction;
	ray.TMin = rr_ray.y;
	ray.TMax = rr_ray.x;
	RayQuery<RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> query;
	query.TraceRayInline(rt_scene, 0, 0x0F, ray);		// objects, ground, cutouts, rock mantle; only the cutouts stop for a look
	while (query.Proceed()) {
		// Two branches: && evaluates both sides, and without a candidate there is nothing to read.
		[branch] if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
			[branch] if (Rr_Stops(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics(), eye + query.CandidateTriangleRayT()))
				query.CommitNonOpaqueTriangleHit();
		}
	}
	if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return result;
	result.instance = query.CommittedInstanceID();
	if (result.instance >= rr_table.z) return result;
	result.hit = true;
	result.distance = query.CommittedRayT();
	result.position = origin + direction * result.distance;
	result.primitive = query.CommittedPrimitiveIndex();
	result.barycentrics = query.CommittedTriangleBarycentrics();
	result.toWorld = query.CommittedObjectToWorld3x4();
	return result;
}

// The color of such a surface. eye: distance from the camera to the start of the ray, for the size of a pixel at the hit.
float3 Reflected_Color(Reflected hit, float3 direction, float eye)
{
	const uint64_t record = Rr_Address(rr_table.xy) + hit.instance * 64;
	const uint4 where  = vk::RawBufferLoad<uint4>(record, 4);				// vertices, indices
	const uint4 layout = vk::RawBufferLoad<uint4>(record + 16, 4);			// stride, uv | color << 16, thumbnail, flags
	const float4 ambient = vk::RawBufferLoad<float4>(record + 32, 4);		// w hue
	const float4 diffuse = vk::RawBufferLoad<float4>(record + 48, 4);		// w saturation

	// The triangle
	const Rr_Triangle t = Rr_Fetch(where, layout.x, hit.primitive);
	const float3 area = cross(mul(hit.toWorld, float4(t.p[1] - t.p[0], 0.0)), mul(hit.toWorld, float4(t.p[2] - t.p[0], 0.0)));
	const float size = max(length(area), 1e-8);
	float3 n = area / size;
	if (dot(n, direction) > 0.0) n = -n;
	const float2 b = hit.barycentrics;
	const float3 w = float3(1.0 - b.x - b.y, b.x, b.y);

	// Its color
	float3 color = float3(1.0, 1.0, 1.0), light;
	const float3 sun = normalize(f_sunRay[0].xyz);
	const float ndl = saturate(dot(n, sun)) * f_sunRay[0].w;
	if (layout.w & RR_GROUND) {
		const float2 at = saturate(hit.position.xy * rr_ground.xy + rr_ground.zw) * (rr_atlas.w - 1.0) + 0.5;
		color = rr_thumbnails.SampleLevel(samp_map, at * rr_atlas.z, 0).rgb;
		light = f_ambient.rgb + f_sunDiffuse[0].rgb * ndl;
		[unroll] for (uint s = 1; s < 3; ++s)
			light += f_sunDiffuse[s].rgb * (saturate(dot(n, f_sunRay[s].xyz / max(length(f_sunRay[s].xyz), 1e-6))) * f_sunRay[s].w);
	}
	else {
		const uint uv_at = layout.y & 0xFFFF, color_at = layout.y >> 16;
		if (layout.z != RR_NONE && uv_at != RR_NONE) {
			float level;
			float4 texel = Rr_Texel(t, layout, w, size, eye + hit.distance, level);
			if (layout.w & RR_TEAM) texel = Team_Color(texel, ambient.w, diffuse.w);
			color = texel.rgb;
		}
		if (color_at != RR_NONE) {
			float3 vertex = float3(0.0, 0.0, 0.0);
			[unroll] for (uint c = 0; c < 3; ++c) {
				const uint bgra = vk::RawBufferLoad<uint>(t.corner[c] + color_at, 4);
				vertex += w[c] * float3((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF) / 255.0;
			}
			color *= vertex;
		}
		light = ambient.rgb + diffuse.rgb * ndl;
	}
	color *= saturate(light);

	// Its shadow: applied to the whole color, as the scene does it
	[branch] if (ndl > 0.0) {
		RayDesc up;
		up.Origin = hit.position + n * 0.5;
		up.Direction = sun;
		up.TMin = 0.0;
		up.TMax = rr_ray.x;
		RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_CLOSEST_HIT_SHADER> blocked;
		blocked.TraceRayInline(rt_scene, 0, 0x0B, up);
		while (blocked.Proceed()) {}
		if (blocked.CommittedStatus() == COMMITTED_TRIANGLE_HIT) color *= lerp(float3(1.0, 1.0, 1.0), rr_shadow.rgb, saturate(ndl * 4.0));
	}
	return color;
}

#endif // REFLECTION_HLSLI
