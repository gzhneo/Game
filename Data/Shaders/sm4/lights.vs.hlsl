/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// lights.vs.hlsl ---------------------------------------------------------------------------------
//
// One rectangle per dynamic light (six vertices each, no vertex buffer), just large enough for the light's reach on
// the screen (dl_rect, computed by RenderCore::Lt_Build). The pixel shader is pass 0 of lights.ps.hlsl.
// ------------------------------------------------------------------------------------------------

#include "dynlights.hlsli"

struct VS_OUT
{
	float4					pos   : SV_Position;
	nointerpolation uint	light : LIGHT;
};

VS_OUT main(uint id : SV_VertexID)
{
	const uint light = id / 6u;
	const uint corner = id - light * 6u;
	const float x = (corner == 1u || corner == 4u || corner == 5u) ? 1.0 : 0.0;
	const float y = (corner == 2u || corner == 3u || corner == 5u) ? 1.0 : 0.0;
	const float4 r = dl_rect[light];
	VS_OUT o;
	o.pos = float4(lerp(r.x, r.z, x), lerp(r.y, r.w, y), 0.0, 1.0);
	o.light = light;
	return o;
}
