/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// smokemap.vs.hlsl -------------------------------------------------------------------------------
//
// Smoke particles seen from the sun, for the smoke map (smokefield.hlsli). Same instances and corner table as
// particles.vs.hlsl; the quad faces the sun instead of the camera.
// ------------------------------------------------------------------------------------------------

#include "slots.hlsli"
cbuffer cbSmokeMap : register(SLOT_CB_SMOKE_MAP)
{
	row_major float4x4	sm_worldToLight;	///< world -> light clip of the shadow map
	float4				sm_scale;			///< x light clip units per world unit, y light depth per world unit times the thickness of a puff
	float4				sm_uv01;			///< UV of corners 0 and 1
	float4				sm_uv23;			///< UV of corners 2 and 3
};
cbuffer cbParticleTable : register(SLOT_CB_PARTICLE_TABLE)
{
	float4	pa_corner[512];	///< orientation o, corner k in [o * 2 + k / 2], xy or zw
	float4	pa_ground[256];
};

struct VS_IN
{
	float4	pos_size : POSITION;	///< xyz = world position, w = size
	float4	color    : COLOR0;
	uint4	of       : TEXCOORD0;	///< x = orientation 0..255
	uint	vid      : SV_VertexID;
};

struct SMOKE_OUT
{
	float4	pos  : SV_Position;
	float4	uv_a : TEXCOORD0;		///< xy UV, z alpha of the particle
	float2	depth : TEXCOORD1;		///< x light depth, y half thickness (light depth)
};

SMOKE_OUT main(VS_IN v)
{
	const uint corners[6] = { 0, 1, 2, 2, 3, 0 };
	const uint corner = corners[v.vid % 6u];
	const float4 pair = pa_corner[(v.of.x & 255u) * 2u + corner / 2u];
	float2 offset = pair.xy;
	if ((corner & 1u) != 0u) offset = pair.zw;
	const float3 at = mul(float4(v.pos_size.xyz, 1.0), sm_worldToLight).xyz;

	SMOKE_OUT o;
	// The depth goes along as a value: smoke in front of the near plane of the shadow map still counts.
	o.pos = float4(at.xy + offset * (v.pos_size.w * sm_scale.x), 0.5, 1.0);
	float2 uv = sm_uv01.xy;
	if (corner == 1u) uv = sm_uv01.zw;
	if (corner == 2u) uv = sm_uv23.xy;
	if (corner == 3u) uv = sm_uv23.zw;
	o.uv_a = float4(uv, v.color.a, 0.0);
	o.depth = float2(at.z, v.pos_size.w * sm_scale.y);
	return o;
}
