/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowglitter.ps.hlsl ----------------------------------------------------------------------------
//
// Glitter of sunlit snow, added to the opaque scene after shadows and ambient occlusion. Snow is found by what the scene
// shows: a surface that lies rather flat, is nearly white and as bright as snow in the sun is at that slope. So it works on
// the ground, on lying snow and on models with snow in their texture, and shadows of any kind (buildings, clouds, smoke)
// take the glitter away.
//
// Every cell of a world space grid holds one crystal at a random place. It flashes for a narrow range of view directions,
// so the glitter runs over the snow as the camera moves and stands still when the camera does. The cells grow with the
// distance: always a few pixels wide, the crystal about one.
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#include "snowcover.hlsli"

Texture2D        fx_scene : register(t0);	///< copy of the scene
Texture2D<float> fx_depth : register(t1);	///< depth copy of the opaque scene

static const float3 LUMA = float3(0.299, 0.587, 0.114);
static const float SMALLEST_CELL = 0.25;	///< world
static const float CELL_PIXELS = 4.0;		///< least width of a cell
static const float FLASHES = 0.025;			///< share of the crystals that flash at the same time

float3 Pos_At(int2 p)
{
	p = clamp(p, int2(e_rect.xy), int2(e_rect.zw) - 1);
	return View_Position(float2(p) + 0.5, fx_depth.Load(int3(p, 0)));
}

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.99999) return 0.0;
	const float3 P = View_Position(float2(p) + 0.5, d);
	const float3 dx = Neighbor_Step(P, Pos_At(p + int2(1, 0)), Pos_At(p - int2(1, 0)));
	const float3 dy = Neighbor_Step(P, Pos_At(p + int2(0, 1)), Pos_At(p - int2(0, 1)));
	float3 n = normalize(cross(dx, dy) + 1e-9);
	if (dot(n, P) > 0.0) n = -n;
	n = mul(n, (float3x3)ls_viewToWorld);
	const float ndl = ls_sunRay[0].w * dot(n, ls_sunRay[0].xyz);
	[branch] if (n.z < 0.5 || ndl <= 0.05) return 0.0;

	// What snow in the sun would look like here.
	float3 light = ls_ambient.rgb;
	[unroll] for (int k = 0; k < 3; ++k) light += ls_sunRay[k].w * saturate(dot(n, ls_sunRay[k].xyz)) * ls_sunColor[k].rgb;
	light = max(saturate(light), 0.02);
	const float3 c = fx_scene.Load(int3(p, 0)).rgb;
	const float3 surface = c / light;
	const float high = max(surface.r, max(surface.g, surface.b));
	const float colored = (high - min(surface.r, min(surface.g, surface.b))) / max(high, 0.01);
	const float snow = smoothstep(0.76, 0.9, dot(c, LUMA) / (dot(light, LUMA) * ls_glitter.z)) *
		(1.0 - smoothstep(0.16, 0.3, colored)) * smoothstep(0.5, 0.75, n.z);
	[branch] if (snow <= 0.0) return 0.0;

	const float3 world = mul(float4(P, 1.0), ls_viewToWorld).xyz;
	const float3 view = normalize(mul(P, (float3x3)ls_viewToWorld));
	const float pixel = Depth_To_W(d, e_depthRange, e_projB) * ls_glitter.y;
	const float level = max(ceil(log2(pixel * CELL_PIXELS / SMALLEST_CELL)), 0.0);
	const float size = SMALLEST_CELL * exp2(level);
	const float2 cell = floor(world.xy / size);
	const uint h0 = Ls_Hash(uint2(int2(cell)) + uint2(level, 0) * 7919u);
	const uint h1 = Ls_Hash(uint2(h0, 0x9E3779B9u));
	const float2 place = float2(h0 & 65535u, h0 >> 16u) / 65535.0;
	const float3 facet = float3(h1 & 1023u, (h1 >> 10u) & 1023u, h1 >> 22u) / 1023.0;

	// Distance to the crystal in pixels; the ground is seen at a slant and shortened along the view.
	const float2 away = world.xy - (cell + 0.25 + 0.5 * place) * size;
	const float2 ahead = normalize(view.xy + 1e-5);
	const float2 off = float2(dot(away, float2(-ahead.y, ahead.x)), dot(away, ahead) * max(abs(view.z), 0.2)) / pixel;
	const float spot = saturate(1.3 - length(off));

	const float phase = frac(facet.x + place.y + dot(view, facet * 24.0 - 12.0));
	const float flash = saturate(1.0 - abs(phase - 0.5) * 2.0 / FLASHES);
	return Fx_Scene_Out(float4(ls_sunColor[0].rgb * (ls_glitter.x * snow * spot * flash * saturate(4.0 * ndl)), 0.0));
}
