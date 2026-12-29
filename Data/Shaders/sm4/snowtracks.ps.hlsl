/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowtracks.ps.hlsl -----------------------------------------------------------------------------
//
// Track marks of vehicles, on snow as ruts pressed into it ("snowtracks"). Drawn on the strips of
// W3DTerrainTracks with the vertex shader of the fixed function; uv1.x is the share of snow on the ground, uv0.x runs
// a little past 0..1 for the snow pushed up beside the ruts.
//
// Blend: color + scene * alpha. Without snow that gives the plain mark (texture over the ground). On snow the scene is
// multiplied by the light of the rut against the light of the flat ground; what is brighter than the ground comes as color.
//
// The depth of a rut follows the alpha of the mark, blurred to the width of a shoulder and taken against its mean, since the
// marks of the vehicles differ in strength. The vertex alpha (age, end of the strip) fills the ruts up again.
// ------------------------------------------------------------------------------------------------

#include "common.hlsli"
#include "snowcover.hlsli"

Texture2D    tr_mark : register(t0);
SamplerState tr_samp : register(s0);

static const float DEPTH = 0.6; 		///< of a fresh rut (world)
static const float SHOULDER = 0.5;		///< width of its slope (world)
static const float BERM = 0.35;		///< snow pushed up, against the depth
static const float BARS = 0.35;			///< relief of the tread inside the rut, against the depth
static const float SCATTER = 0.4;		///< light snow passes on into its shaded side
static const float MARGIN = 0.12;		///< the strip reaches this far past the mark (W3DTerrainTracks.cpp)
static const float3 PRESSED = float3(0.87, 0.90, 0.94);	///< color of pressed snow against loose snow

/// Alpha of the mark; along the track the segments mirror each other, beside it there is nothing.
float Mark(float2 uv, float level)
{
	const float v = 1.0 - abs(1.0 - abs(uv.y));
	const float beside = max(-uv.x, uv.x - 1.0);
	return tr_mark.SampleLevel(tr_samp, float2(clamp(uv.x, 0.01, 0.99), v), level).a * saturate(1.0 - beside * 40.0);
}

struct Rut
{
	float soft;		///< mip level of the shoulders
	float sharp;	///< mip level of the tread
	float scale;	///< 1 / alpha of a full mark
};

float Pressed(float2 uv, Rut r)
{
	return smoothstep(0.1, 0.8, Mark(uv, r.soft) * r.scale);
}

/// Height against the ground, in depths of a rut.
float Height(float2 uv, Rut r)
{
	const float pressed = Pressed(uv, r);
	const float around = saturate(Mark(float2(clamp(uv.x, 0.0, 1.0), uv.y), r.soft + 1.5) * r.scale);
	// Runs out level at the end of the strip, which must not show.
	const float beside = 1.0 - smoothstep(-0.05, 0.9 * MARGIN, max(-uv.x, uv.x - 1.0));
	const float bars = clamp(2.0 * (Mark(uv, r.sharp) - Mark(uv, r.soft)) * r.scale, -0.6, 0.6);
	return BERM * around * (1.0 - pressed) * beside - pressed * (1.0 + BARS * bars);
}

float3 Snow_Light(float3 n, float open, float sun)
{
	float3 l = ls_ambient.rgb * open;
	[unroll] for (int k = 0; k < 3; ++k)
		l += ls_sunRay[k].w * saturate(dot(n, ls_sunRay[k].xyz)) * ((k == 0) ? sun : open) * ls_sunColor[k].rgb;
	return saturate(l);
}

float4 main(VS_OUT i) : SV_Target
{
	const float2 uv = i.uv0.xy;
	const float3 p = i.fog.yzw;
	// derivatives and the plain sample outside the branch
	const float3 px = ddx(p), py = ddy(p);
	const float2 ux = ddx(uv), uy = ddy(uv);
	const float4 mark = tr_mark.Sample(tr_samp, uv) * i.color0;
	const float inside = (uv.x >= 0.0 && uv.x <= 1.0) ? 1.0 : 0.0;
	const float plain = saturate(mark.a) * inside;
	float4 result = float4(mark.rgb * plain, 1.0 - plain);

	const float share = saturate(i.uv1.x);
	const float fresh = saturate(i.color0.a);
	const float det = px.x * py.y - px.y * py.x;
	[branch] if (share > 0.0 && fresh > 0.0 && abs(det) > 1e-9) {
		// How u and v change along the world axes, and the slope of the ground.
		const float2 gu = float2(ux.x * py.y - uy.x * px.y, uy.x * px.x - ux.x * py.x) / det;
		const float2 gv = float2(ux.y * py.y - uy.y * px.y, uy.y * px.x - ux.y * py.x) / det;
		float3 face = cross(px, py);
		face *= ((face.z < 0.0) ? -1.0 : 1.0) / max(length(face), 1e-9);
		const float2 ground = -face.xy / max(face.z, 0.2);

		uint w, h, levels;
		tr_mark.GetDimensions(0, w, h, levels);
		const float2 size = float2(w, h);
		const float2 texels = float2(length(gu), length(gv)) * size;	// per world unit
		const float pixel = sqrt(max(dot(px.xy, px.xy), dot(py.xy, py.xy)));
		Rut r;
		r.sharp = log2(max(max(texels.x, texels.y) * pixel, 1.0));
		r.soft = max(log2(max(texels.x * SHOULDER, 1.0)) + 1.5 * (1.0 - fresh), r.sharp);
		// About half of a mark is covered: twice its mean is a full mark.
		const float mean = (levels > 1) ? tr_mark.SampleLevel(tr_samp, float2(0.5, 0.5), float(levels - 1)).a : 0.35;
		r.scale = 1.0 / max(2.0 * mean, 0.05);

		const float depth = DEPTH * fresh * ls_tracks.x;
		const float reach = max(0.5 * SHOULDER, pixel);
		const float2 du = float2(reach * length(gu), 0.0), dv = float2(0.0, reach * length(gv));
		const float2 rise = float2(Height(uv + du, r) - Height(uv - du, r), Height(uv + dv, r) - Height(uv - dv, r)) /
			max(2.0 * float2(du.x, dv.y), 1e-6);
		const float2 slope = ground + depth * (rise.x * gu + rise.y * gv);

		// The edge toward the sun shades the bottom.
		const float here = Height(uv, r);
		const float3 ray = ls_sunRay[0].xyz;
		const float flat_length = max(length(ray.xy), 1e-4);
		float shade = 0.0;
		[unroll] for (int k = 1; k <= 3; ++k) {
			const float way = 0.45 * k;
			const float2 q = ray.xy / flat_length * way;
			const float over = depth * (Height(uv + float2(dot(gu, q), dot(gv, q)), r) - here) - way * (ray.z / flat_length - dot(ground, q) / way);
			shade = max(shade, saturate(over / 0.2));
		}

		const float pressed = Pressed(uv, r) * fresh;
		const float3 flat_light = max(Snow_Light(normalize(float3(-ground, 1.0)), 1.0, 1.0), 0.02);
		const float3 light = Snow_Light(normalize(float3(-slope, 1.0)), 1.0 - 0.3 * pressed * saturate(ls_tracks.x), 1.0 - shade);
		const float3 ratio = lerp(light / flat_light, 1.0, SCATTER) * lerp(1.0, PRESSED, pressed * saturate(ls_tracks.x));
		const float keep = min(min(ratio.r, min(ratio.g, ratio.b)), 1.0);
		const float4 rut = float4((ratio - keep) * ls_glitter.z * flat_light, keep);
		result = lerp(result, rut, share);
	}

	if (f_fogParams.z != 0.0) result.rgb = lerp(f_fogColor.rgb * (1.0 - result.a), result.rgb, saturate(i.fog.x));
	return Scene_Out(result, i.pos);
}
