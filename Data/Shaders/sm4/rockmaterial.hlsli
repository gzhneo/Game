/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rockmaterial.hlsli -----------------------------------------------------------------------------
//
// Material of the mountains with the rock mantle, included by terrain.ps.hlsl after terrainrock.hlsli:
//
//   TERRAIN_MANTLE  Rm_Rock: layers of stone in slightly different colors, streaks of run-off on steep faces, soil in the
//                   joints, and on the ledges what covers the open ground nearby (grass, earth, sand, snow). The mesh brings
//                   the color of the layer and how far a point stands out in its vertex color (Engine/RockMantle.h).
//   TERRAIN_FOOT    Rm_Foot, on the terrain near a wall: stones below the wall, and flat ground painted with rock breaks up
//                   into stones and open ground, so the squares of the painted cells do not show next to the mantle.
//
// What lies around comes from three maps with one texel per map cell (Engine/RockGround.h).
// ------------------------------------------------------------------------------------------------

#ifndef ROCKMATERIAL_HLSLI
#define ROCKMATERIAL_HLSLI

Texture2D	tRockSoil	: register(SLOT_T_ROCK_SOIL);	///< rgb color of the nearest open ground, a = closeness of a wall
Texture2D	tRockStone	: register(SLOT_T_ROCK_STONE);	///< rgb color of the nearest rock, a = material of the nearest open ground

Texture2D	tRockGround	: register(SLOT_T_ROCK_GROUND);	///< a = share of cells painted with rock around the cell

float2 Rm_Cell(float3 p)
{
	return p.xy * tr_map.w + (tr_map.z - 0.5);			// tr_map.z holds the border plus half a texel
}

/// Color of the open ground nearby with the structure of its ground detail; material = 0: there is none on the map.
float3 Rm_Soil(float3 p, float2 dx, float2 dy, out uint material, out float closeness)
{
	const float2 cell = Rm_Cell(p);
	const float4 soil = tRockSoil.SampleLevel(sRockHeight, cell * tr_map.xy, 0);
	material = (uint)(tRockStone.Load(int3(int2(cell), 0)).a * 255.0 + 0.5);
	closeness = soil.a;
	const float2 k = float2(p.x, -p.y) * 0.05;			// a detail tile covers two map cells
	const float d = Td_Sample(k, dx, dy, Td_WeightA(material) * td_strengthA, Td_WeightB(material) * td_strengthB);
	return soil.rgb * max(1.0 + 1.4 * d, 0.0);
}

/// 0 where the painted rock runs out: its border follows a noise (mean 0) instead of the cells.
float Rm_Painted(float3 p, float noise)
{
	return smoothstep(0.42, 0.68, tRockGround.SampleLevel(sRockHeight, Rm_Cell(p) * tr_map.xy, 0).a + noise);
}

#ifdef TERRAIN_MANTLE
/// rgb = color of the rock, look = vertex color (red, green: tint of the layer; blue: how far the point stands out),
/// height = height of the rock structure. bump is the slope of the structure and gets weaker under cover.
float3 Rm_Rock(float3 rgb, float share, float3 p, float3 n, float3 look, float height, inout float3 bump)
{
	// derivatives and samples outside the branch
	const float2 dx = ddx(float2(p.x, -p.y)) * 0.05, dy = ddy(float2(p.x, -p.y)) * 0.05;
	const float patches = tRockA.Sample(sRock, p.xy * (1.0 / 85.0)).a;
	const float streak_x = tRockB.Sample(sRock, float2(p.y * (1.0 / 40.0), p.z * (1.0 / 420.0))).a;
	const float streak_y = tRockB.Sample(sRock, float2(p.x * (1.0 / 40.0), p.z * (1.0 / 420.0))).a;
	const float t1 = look.r - 0.5, t2 = look.g - 0.5;
	float3 rock = rgb * (1.0 + float3(0.26, 0.24, 0.20) * t1 + float3(0.10, 0.02, -0.12) * t2);
	const float streak = lerp(streak_x, streak_y, n.y * n.y / max(n.x * n.x + n.y * n.y, 1e-4));
	rock *= 1.0 - 0.30 * smoothstep(0.50, 0.72, streak) * saturate(1.0 - n.z * 1.4);

	uint material;
	float closeness;
	const float3 soil = Rm_Soil(p, dx, dy, material, closeness);
	rock = lerp(rock, soil * float3(0.62, 0.58, 0.50), smoothstep(0.42, 0.12, look.b) * 0.55);
	// The cover stays a share: rock must remain readable as ground nothing can drive on. Only toward the edge of the mantle
	// it closes, so the painted squares of the cells below do not show there.
	const float inner = smoothstep(0.0, 0.6, tm_share);
	float ledge = smoothstep(0.74, 0.90, n.z + 0.20 * (height - 0.5) + 0.40 * (patches - 0.5) + 0.20 * (1.0 - inner));
	ledge = max(ledge, (1.0 - Rm_Painted(p, 1.1 * (patches - 0.5) + 0.3 * (height - 0.5))) * smoothstep(0.50, 0.78, n.z));
	ledge *= (material != 0) ? lerp(1.0, 0.75, inner) : 0.0;
	rock = lerp(rock, soil, ledge);
	bump *= 1.0 - 0.7 * ledge * share;
	return lerp(rgb, rock, max(share, ledge));
}
#endif

#ifdef TERRAIN_FOOT
/// rgb = color of the ground, uv0/uv1/a as in the base pass.
float3 Rm_Foot(float3 rgb, float3 p, float2 uv0, float2 uv1, float a)
{
	const float2 dx = ddx(float2(p.x, -p.y)) * 0.05, dy = ddy(float2(p.x, -p.y)) * 0.05;
	const float3 dpx = ddx(p), dpy = ddy(p);
	const float patches = tRockA.Sample(sRock, p.xy * (1.0 / 85.0)).a;
	const float grains = tRockB.Sample(sRock, p.yx * (1.0 / 31.0)).a;
	const float2 at = Rm_Cell(p) * tr_map.xy;
	const float near = tRockSoil.SampleLevel(sRockHeight, at, 0).a;
	[branch] if (near <= 0.0)
		return rgb;

	float2 k0, k1;
	const float painted = lerp((Td_Material(uv0, k0) == 6) ? 1.0 : 0.0, (Td_Material(uv1, k1) == 6) ? 1.0 : 0.0, a);
	const float3 n = Tr_Normal(p);
	const float3 face = cross(dpx, dpy);			// of the triangle: flat cells right above a wall count as flat
	const float level = 1.0 - smoothstep(0.12, 0.34, 1.0 - max(n.z, abs(face.z) / max(length(face), 1e-6)));
	// The wall stands above: the height two cells toward it.
	const float2 toward = float2(
		tRockSoil.SampleLevel(sRockHeight, at + float2(tr_map.x, 0), 0).a - tRockSoil.SampleLevel(sRockHeight, at - float2(tr_map.x, 0), 0).a,
		tRockSoil.SampleLevel(sRockHeight, at + float2(0, tr_map.y), 0).a - tRockSoil.SampleLevel(sRockHeight, at - float2(0, tr_map.y), 0).a);
	const float2 uvh = (p.xy * tr_map.w + tr_map.z) * tr_map.xy;
	const float2 step = toward / max(length(toward), 1e-4) * 2.0 * tr_map.xy;
	const float below = smoothstep(2.0, 9.0, Tr_Height(uvh + step) - Tr_Height(uvh));

	const float broken = 0.6 * patches + 0.4 * grains - 0.5;
	const float scree = smoothstep(0.50, 1.00, near + broken * 2.2) * below;
	const float open = painted * level * smoothstep(0.0, 0.3, near);
	// on slopes the painted rock stays, but ends in an irregular line
	const float border = painted * smoothstep(0.0, 0.3, near) * (1.0 - Rm_Painted(p, 1.6 * broken));
	[branch] if (max(max(scree, open), border) <= 0.0)
		return rgb;

	uint material;
	float closeness;
	const float3 soil = Rm_Soil(p, dx, dy, material, closeness);
	const float4 stones = Tr_Project(p.xy * 2.4, dpx.xy * 2.4, dpy.xy * 2.4);
	const float3 bump = float3(stones.yz, 0.0) * tr_light.x;
	float3 change = float3(0, 0, 0);
	[unroll] for (int k = 0; k < 3; ++k)
		change += f_sunRay[k].w * dot(f_sunRay[k].xyz, bump) * f_sunDiffuse[k].rgb;
	const float3 light = clamp(1.0 + change / max(Tr_Light(n), 0.05), tr_light.z, tr_light.w);
	const float3 stone = tRockStone.SampleLevel(sRockHeight, at, 0).rgb * float3(0.98, 0.95, 0.90) *
		pow(max(stones.x, 1e-3), 1.4) * light;

	// painted rock: open ground with stones showing through
	if (material != 0) {
		const float grown = smoothstep(0.38, 0.62, 0.5 - broken * 1.2 + 0.2 * (0.5 - stones.w));
		rgb = lerp(rgb, lerp(stone, soil, grown), open);
		rgb = lerp(rgb, soil, border);
	}
	return lerp(rgb, stone, scree * smoothstep(0.30, 0.60, stones.w + 0.35 * scree) * 0.9);
}
#endif

#endif // ROCKMATERIAL_HLSLI
