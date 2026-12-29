/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// shorewash.ps.hlsl (SM 4.0)
//
// The land side of the shore: ground that is wet from the waves, and the thin sheet of water with its line of foam
// that every wave pushes up the beach and that runs back. A pass over the opaque scene with the depth copy, before
// shadows and water; blending: source + (1 - alpha) * dest, so the ground keeps its light and the shroud on it. Heights above the water decide, not distances: the line follows every hollow of the ground.
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#include "shorewaves.hlsli"

cbuffer cbShoreWash : register(SLOT_CB_SHORE_WASH)
{
	row_major float4x4	sw_viewToWorld;
	float4				sw_uv;		///< world position to water map: xy scale, zw offset
	float4				sw_waves;	///< Shore_Phase parameters
	float4				sw_wash;	///< x run-up height at the open sea, y at closed water, z darkening of wet ground, w foam strength
	float4				sw_shroud;	///< world position to shroud: xy scale, zw offset; all 0: none
	float4				sw_foam_color;
	float4				sw_jitter;	///< xy sub-pixel offset the depth was drawn with (pixels)
};

Texture2D<float>	fx_depth  : register(t1);
Texture2D			sw_foam   : register(t2);
Texture2D			sw_wind   : register(t3);
Texture2D			sw_shroud_map : register(t4);
SamplerState		samp_clamp : register(s0);
SamplerState		samp_wrap : register(s1);

static const float WASH_RISE = 0.3;		///< share of a wave's time that the sheet runs up
static const float WET_ABOVE = 1.25;	///< ground is wet up to this multiple of the run-up of a large wave
static const float WET_UNDER = 3.0;		///< depth at which the ground under water looks as always

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999) discard;
	// The depth was drawn shifted by the jitter; without taking it back the height, and with it the edge of the
	// wet ground, moves from frame to frame on flat beaches.
	const float3 world = mul(float4(View_Position(float2(p) + 0.5 - sw_jitter.xy, d), 1.0), sw_viewToWorld).xyz;
	const float4 map = Water_Map(world.xy, sw_uv);
	const float run_up = lerp(sw_wash.y, sw_wash.x, map.y);
	const float above = world.z - map.w;
	const float wet_top = run_up * WET_ABOVE;
	if (abs(map.x) > 0.75 * SHORE_RANGE || above > wet_top * 1.1 || above < -WET_UNDER) discard;

	// Above the water but out on it by the map: the wall of a rock or building standing in the water, not the shore.
	const float ashore = (above > 0.0) ? smoothstep(5.0, 1.5, map.x) : 1.0;
	if (ashore <= 0.0) discard;

	// The place of the ground on the slope, broken up so that the line is not a contour of the height field.
	const float ragged = (sw_foam.SampleLevel(samp_wrap, world.xy * (1.0 / 47.0), 2.0).g - 0.5) * 0.35;
	const float place = above / run_up + ragged * saturate(above / run_up * 3.0);

	const float phase = Shore_Phase(0.0, Shore_Offset(world.xy), sw_waves);
	const float size = lerp(0.6, Shore_Wave_Size(phase, sw_wind, samp_wrap, world.xy), map.y);
	const float t = frac(phase);
	const float back = saturate((t - WASH_RISE) / (1.0 - WASH_RISE));
	const float front = size * ((t < WASH_RISE) ? sin(t / WASH_RISE * 1.5707963) : 1.0 - back * back * (3.0 - 2.0 * back));

	// wet ground: dark up to the height that large waves reach, softly dry above; the sheet itself a little darker
	const float under = saturate(1.0 + above / WET_UNDER);
	const float wet = (1.0 - smoothstep(0.5 * WET_ABOVE, WET_ABOVE, place)) * under;
	const float sheet = smoothstep(0.0, 0.08, front - place) * saturate(1.0 + above * 1.5);
	const float dark = saturate(sw_wash.z * wet + 0.07 * sheet) * ashore;

	// foam: the leading edge while the sheet runs up, then the line it leaves behind and shreds on the sheet
	const float pat = sw_foam.SampleLevel(samp_wrap, world.xy * (1.0 / 21.0), 0.0).r * 0.6 + sw_foam.SampleLevel(samp_wrap, world.xy * (1.0 / 8.0) + 0.3, 0.0).b * 0.4;
	const float edge = saturate(1.0 - abs(front - place - 0.05) / 0.16) * (1.0 - 0.8 * back);
	const float left = saturate(1.0 - abs(size - place) / 0.09) * step(WASH_RISE, t) * (1.0 - back) * 0.65;
	const float shreds = sheet * (1.0 - back) * 0.45;
	const float amount = max(max(edge, left), shreds) * (0.3 + 0.7 * map.y);
	const float foam = Foam_Cover(amount, pat) * sw_wash.w * saturate(1.0 + above * 4.0) * ashore;
	const float seen = (sw_shroud.x > 0.0) ? sw_shroud_map.SampleLevel(samp_clamp, world.xy * sw_shroud.xy + sw_shroud.zw, 0.0).g : 1.0;
	return float4(sw_foam_color.rgb * (foam * seen), 1.0 - (1.0 - dark) * (1.0 - foam));
}
