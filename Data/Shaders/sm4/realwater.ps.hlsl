/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// realwater.ps.hlsl (SM 4.0)
//
// Water surface with two modes. Mode 1 computes turbidity, Fresnel and refraction. Mode 2
// (W3DWater.cpp setupRealWater2) adds:
//   - waves from two counter-running layers of a slope map (sea spectrum, wellen.dds) at two scales, a third
//     rotated layer of the large waves, and large-scale variation against tiling; from quality level 2 on instead
//     waves that each run at the speed of their length (Engine::WaveField: swell, wind waves, short waves), with
//     whitecaps on the open sea,
//   - reflection of an environment map (CC0 HDRI per time of day, upper hemisphere stereographic, rotated to the
//     map's sun direction),
//   - sun glint from the map's light direction,
//   - surf that runs toward the shore and foam at the waterline from the water map (shorewaves.hlsli: distance to the
//     shore, open sea or lake, lee), foam around objects from the depth copy,
//   - from quality level 2 on, refraction and (level 2) screen space reflection (SSR) falling back to the
//     environment map.
// If w2Env.z = 0 (mode 2 not set up), the shader computes mode 1.
// SCENE_SHADOW (mode 2): the sun's shadow darkens the water color and the foam like the ground and takes the glint.
// REFLECTION_RAYQUERY (with SCENE_SHADOW): the reflected ray is traced through the scene (waterreflection.hlsli). What it hits
// takes its color from the image where it is visible there, else from its material; the search in the image only
// remains for what is not in the traced scene (trees, infantry).
// ------------------------------------------------------------------------------------------------

#include "common.hlsli"
#include "cloudfield.hlsli"
#include "shorewaves.hlsli"
#if SCENE_SHADOW
#include "sunshadow.hlsli"
#endif
#if REFLECTION_RAYQUERY
#include "reflection.hlsli"
#endif

// constants of water version 2 (renderpieces.h)
cbuffer RenderWater2PS : register(SLOT_CB_PIECE_PS)
{
	float4 w2Band[3];
	float4 w2WaveLight;
	float4 w2Ripple;
	float4 w2Cloud[4];
	float4 w2Screen;
	float4 w2Surface;
	float4 w2Sigma;
	float4 w2Scroll;
	float4 w2Wave;
	float4 w2Sky;
	float4 w2Sun;
	float4 w2SunColor;
	float4 w2Env;
	float4 w2Light;
	float4 w2Scale;
	float4 w2Move;
	float4 w2Move2;
	float4 w2Amp;
	float4 w2Foam;
	float4 w2Depth;
	float4 w2Ssr;
	float4 w2Shade;
	float4 w2DiagFlow;
	float4 w2Wind;
	float4 w2Wind2;
	float4 w2Map;
	float4 w2Surf;
};

Texture2D    texWater   : register(t0);
Texture2D    texFoam    : register(t1);		///< mode 1: sparkle; mode 2: schaum.dds (R, B foam; G variation)
Texture2D    texNoise   : register(t2);		///< mode 1: noise; mode 2: environment map (stereographic)
Texture2D    texShroud  : register(t3);
Texture2D    texScene   : register(t4);
Texture2D    texWaves   : register(t5);		///< mode 1: computed normals; mode 2: wellen.dds (slopes), or the short waves of WaveField
Texture2D    texWind    : register(t6);		///< mode 2: wind.dds (gusts, layer mix, ripple patches, color)
Texture2D    texDepth   : register(t7);		///< mode 2: scene depth copy (only if w2Env.w = 1)
BIND_T16 Texture2D<float> texClouds : register(SLOT_T_WATER_CLOUDS);
Texture2D    texSwell     : register(SLOT_T_WAVES_SWELL);	///< Engine::WaveField: slope (world), crest, height
Texture2D    texWindWaves : register(SLOT_T_WAVES_WIND);
SamplerState samp0 : register(s0);
SamplerState samp1 : register(s1);
SamplerState samp2 : register(s2);
SamplerState samp3 : register(s3);
SamplerState samp4 : register(s4);
SamplerState samp5 : register(s5);
SamplerState samp6 : register(s6);
#include "waterreflection.hlsli"
#include "waterlights.hlsli"
#include "waterripples.hlsli"

static const float PI2 = 6.2831853;

// Tuning of the rough-water and surf look (FINE_RIPPLE, FINE_RIPPLE_CALM, COLOR_DETAIL 0 and PAINT_ROUGH_KEEP 1 give the
// plain look).
static const float PAINT_ROUGH_KEEP = 0.55;	// share of the painted EA pattern kept in full gust fields (1 = unchanged)
static const float FINE_RIPPLE      = 0.30;	// fine procedural ripple on rough water, relative to the ripple layer
static const float FINE_RIPPLE_CALM = 0.50;	// share of the fine ripple that stays on calm water as well
static const float COLOR_DETAIL     = 1.0;	// fine structure of the water colour (detail layer of the same tile)
static const float SHADOW_WAVE      = 5.0;	// world units a wave slope of 1 moves the point that the shadow is looked up at
static const float WAVE_PAINT       = 0.45;	// share of the painted pattern that stays where the waves run: it does not move with them
static const float SHARP_CREST      = 0.38;	// crests are steeper than troughs, per standard deviation
static const float WHITECAP_START   = 1.7;	// sharpness of a crest (standard deviations) at which it begins to foam
static const float SURF_ZONE        = 46.0;	// distance to the waterline at which waves of the open sea begin to break
static const float SURF_HEIGHT      = 1.1;	// height of a breaking crest (world units; only for light and reflection)

/// A wave tile at a world position, in standard deviations (+-4 is stored as 0..1). band.xy: the tile's x axis / tile.
float4 Waves(Texture2D tile, float2 world, float4 band)
{
	return tile.Sample(samp5, float2(dot(world, band.xy), dot(world, float2(-band.y, band.x)))) * 8.0 - 4.0;
}

/// Water depth below point p (camera space) from the depth copy or the depth code in the scene copy alpha:
/// vertical distance from p to the ground the view ray through p hits; negative if the ray hits land or an
/// obstacle first (then roughly its height above the water).
float DepthAtSigned(float3 p, bool haveCopy, float2 dsize)
{
	const float4 cProj0 = f_proj[0], cProj1 = f_proj[1], cProj2 = f_proj[2], cProj3 = f_proj[3];
	const float4 cScreen = w2Screen, cUp = float4(f_view[2].xyz, w2Surface.x);
	const float4 cDepthP = float4(f_depthRange.x, f_depthRange.z, w2Depth.zw);
	float4 c = p.x * cProj0 + p.y * cProj1 + p.z * cProj2 + cProj3;
	float2 suv = c.xy / c.w * cScreen.xy + cScreen.zw;
	if (c.w <= 0.0 || any(suv < 0.0) || any(suv > 1.0))
		return 99.0;
	if (haveCopy)
	{
		float d = texDepth.Load(int3(min(suv * dsize, dsize - 1.0), 0)).r;
		float ndc = (d - cDepthP.x) * cDepthP.y;
		float zg = (cProj3.z - ndc * cProj3.w) / (ndc * cProj2.w - cProj2.z);
		return (zg / p.z - 1.0) * dot(p, -cUp.xyz);
	}
	return texScene.SampleLevel(samp4, suv, 0).a * w2Surface.z;
}

float DepthAt(float3 p, bool haveCopy, float2 dsize) { return max(DepthAtSigned(p, haveCopy, dsize), 0.0); }

/// For the foam around objects: depth below p, but what stands more than 2.5 units above the water there (piers,
/// bridges, buildings) does not count -- no foam fringe forms under a pier.
float ShoreDepthAt(float3 p, float2 dsize)
{
	float d = DepthAtSigned(p, true, dsize);
	return (d < -2.5) ? 99.0 : max(d, 0.0);
}

float4 main(VS_OUT i) : SV_Target
{
	const float4 cProj0  = f_proj[0];
	const float4 cProj1  = f_proj[1];
	const float4 cProj2  = f_proj[2];
	const float4 cProj3  = f_proj[3];
	const float4 cScreen = w2Screen;
	const float4 cUp     = float4(f_view[2].xyz, w2Surface.x);	// world axes in camera space (view matrix rows)
	const float4 cAxisX  = float4(f_view[0].xyz, w2Surface.y);
	const float4 cAxisY  = float4(f_view[1].xyz, w2Surface.z);
	const float4 cSigma  = w2Sigma;
	const float4 cScroll = w2Scroll;
	const float4 cWave   = w2Wave;
	const float4 cSky    = w2Sky;
	const float3 posView = i.uv1.xyz;

	float4 t0 = texWater.Sample(samp0, i.uv0.xy);
	float4 t3 = texShroud.Sample(samp3, i.uv3.xy);
	float3 V = normalize(-posView);

	// screen position of this pixel in the scene copy
	float4 clip = posView.x * cProj0 + posView.y * cProj1 + posView.z * cProj2 + cProj3;
	float2 uv = clip.xy / clip.w * cScreen.xy + cScreen.zw;
	float4 ground0 = texScene.Sample(samp4, uv);

	if (w2Env.z < 0.5)
	{
		// ---------------- mode 1 ----------------
		float4 t1 = texFoam.Sample(samp1, i.uv0.xy);
		float4 t2 = texNoise.Sample(samp2, i.uv2.xy);
		float2 n1 = texWaves.Sample(samp5, i.uv2.xy * cWave.x + cScroll.xy).rg;
		float2 n2 = texWaves.Sample(samp5, i.uv2.xy * cWave.y + cScroll.zw).rg;
		float2 wave = (n1 + n2 - 1.0) * cWave.z;
		float3 N = normalize(cUp.xyz + wave.x * cAxisX.xyz + wave.y * cAxisY.xyz);
		float cosT = saturate(dot(N, V));
		float f = 1.0 - cosT;
		float f2 = f * f;
		float fresnel = cUp.w + (1.0 - cUp.w) * f2 * f2 * f;
		float2 uvR = uv + wave * (cAxisX.w * saturate(ground0.a * 4.0));
		float4 ground = texScene.Sample(samp4, uvR);
		if (ground.a < 0.003)
			ground = ground0;
		float depth = ground.a * cAxisY.w;
		float cosR = sqrt(1.0 - (1.0 - cosT * cosT) * 0.5653);
		float3 T = exp(-cSigma.rgb * (depth * (1.0 + 1.0 / cosR)));
		float3 body = i.color0.rgb * t0.rgb * cSky.w;
		float3 under = ground.rgb * T + body * (1.0 - T);
		float refl = fresnel * cSigma.w * saturate(depth * cWave.w);
		float3 col = lerp(under, cSky.rgb, refl);
		col = t1.rgb * t2.rgb + col;
		col *= t3.rgb;
		return Scene_Out(float4(col, 1.0));
	}

	// ---------------- mode 2 ----------------
	const float4 cSun    = w2Sun;	// xyz direction to the sun (camera space), w glint strength
	const float4 cSunCol = w2SunColor;	// rgb sun color, w share of the broad glint
	const float4 cEnv    = w2Env;	// xy cos/sin of the sun direction (sky rotation), z = 1, w depth copy valid
	const float4 cLight  = w2Light;	// rgb sky tint (map light, brightness included), w foam strength
	const float4 cScale  = w2Scale;	// uv per world unit: x layer A, y layer B, z layer A rotated, w variation
	const float4 cMove   = w2Move;	// offset: xy layer A, zw layer B
	const float4 cMove2  = w2Move2;	// xy layer A rotated, z offset of uv2
	const float4 cAmp    = w2Amp;	// slope: x layer A, y layer B, z layer A rotated, w variation (0..1)
	const float4 cFoamP  = w2Foam;	// foam (horizontal, world units): x fringe width, w pattern uv per world unit
	const float4 cDepthP = float4(f_depthRange.x, f_depthRange.z, w2Depth.zw);	// x MinZ, y 1/(MaxZ-MinZ), zw foam pattern offset
	const float4 cSsr    = w2Ssr;	// x strength (0 = off), y length in world units, z steps, w reflection gain
	const float4 cShade  = w2Shade;	// x darkening with depth, y fade glint at the shore (world units), z sky mip
									// level, w share of the painted pattern of the EA water texture

	// world position (stage 2 carries world / 16 + clock, W3DWater setupFlatWaterShader)
	float2 world = (i.uv2.xy - cMove2.z) * 16.0;

	const float4 cWind   = w2Wind;	// xy wind direction (world), z uv per world unit of the wind fields, w roughness in calm
	const float4 cWind2  = w2Wind2;	// xy wind field drift, z ripple patch strength

	// Water depth: from the depth copy (exact, also at steep shores, rocks and objects in the water), else from
	// the depth code in the target alpha (linear per tile corner; far too shallow at steep shores).
	uint dw, dh;
	texDepth.GetDimensions(dw, dh);
	const float2 dsize = float2(dw, dh);
	const bool haveCopy = cEnv.w > 0.5;
	float depthF = haveCopy ? DepthAt(posView, true, dsize) : ground0.a * cAxisY.w;

	// Wind: real water does not move evenly. Gust fields (elongated in the wind direction, drifting with it)
	// alternate with almost mirror-smooth streaks, plus fine ripple patches; it is calm in the lee of shores and
	// islands and in shallow water.
	float4 wf = texWind.Sample(samp6, world * cWind.z + cWind2.xy);
	float4 wf2 = texWind.Sample(samp6, world * (cWind.z * 2.7) - cWind2.xy * 1.9 + 0.37);
	float gust = smoothstep(0.2, 0.85, saturate(0.5 + (wf.r - 0.5) * 2.4 + (wf2.r - 0.5) * 1.3));
	float paws = smoothstep(0.52, 0.78, texWind.Sample(samp6, world * (cWind.z * 6.1) + cWind2.xy * 3.3).b) * cWind2.z;
	// Shore from the water map; without a map a lake in the open.
	const float4 shoreMap = (w2Map.x > 0.0) ? Water_Map(world, w2Map) : float4(SHORE_RANGE, 0.0, 1.0, 0.0);
	const float openSea = shoreMap.y;
	const float lee = lerp(0.2, 1.0, smoothstep(0.0, 1.0, shoreMap.z));
	float shallowK = lerp(0.3, 1.0, saturate(depthF / 6.0));
	float rough = max(lerp(cWind.w, 1.3, gust), paws) * lee * shallowK;
	float var = wf.a;								// large-scale color variation

	const float roughF = saturate((rough - 0.5) * 2.0);
	const float mixA = smoothstep(0.3, 0.7, wf.g);
	float2 slope;
	float2 slopeFine = float2(0.0, 0.0);			// share of the shortest waves in it
	float whitecap = 0.0;
	const bool running = w2Band[0].z > 0.0;
	[branch] if (running)
	{
		// Swell needs the open sea and runs through calm patches as well; near the shore it turns into the surf. The wind
		// raises the shorter waves where it blows; on closed water they stay low.
		const float4 swell = Waves(texSwell, world, w2Band[0]);
		const float4 wind = Waves(texWindWaves, world, w2Band[1]);
		const float4 fine = Waves(texWaves, world, w2Band[2]);
		const float2 ripple = Waves(texWaves, world * 2.9 + 11.0, w2Band[2]).xy * 3.0;
		const float swellK = openSea * lee * shallowK * lerp(0.35, 1.0, smoothstep(0.35 * SURF_ZONE, SURF_ZONE, shoreMap.x));
		const float windK = rough * lerp(0.6, 1.0, openSea) * (1.2 - 0.4 * mixA);
		slopeFine = fine.xy * (w2Band[2].z * (0.25 + rough)) + ripple * (w2Band[2].z * FINE_RIPPLE * max(roughF, FINE_RIPPLE_CALM));
		slope = swell.xy * (w2Band[0].z * swellK * (1.0 + SHARP_CREST * clamp(swell.z, -1.5, 2.5)))
			  + wind.xy * (w2Band[1].z * windK * (1.0 + SHARP_CREST * clamp(wind.z, -1.5, 2.5)))
			  + fine.xy * (w2Band[2].z * (0.25 + rough))
			  + ripple * (w2Band[2].z * FINE_RIPPLE * max(roughF, FINE_RIPPLE_CALM));
		// the highest crests in gusts break
		whitecap = smoothstep(WHITECAP_START, WHITECAP_START + 1.3, wind.z * 0.75 + swell.z * 0.55) * roughF * openSea;
	}
	else
	{
		// Waves: layer A (wind waves) and layer B (ripples) run against each other, plus layer A rotated by 37 degrees
		// at another scale. Which layer dominates changes over large areas (direction and scale vary). Slopes in units
		// of the standard deviation (map: +-3 mapped to 0..1).
		float2 wA = (texWaves.Sample(samp5, world * cScale.x + cMove.xy).rg - 0.5) * 6.0;
		float2 wB = (texWaves.Sample(samp5, world * cScale.y + cMove.zw).ba - 0.5) * 6.0;
		const float2x2 rot = float2x2(0.7986, -0.6018, 0.6018, 0.7986);
		float2 wA2 = mul(rot, (texWaves.Sample(samp5, mul(world, rot) * cScale.z + cMove2.xy).rg - 0.5) * 6.0);
		slope = (wA * cAmp.x * (1.25 - mixA) + wA2 * cAmp.z * (0.4 + 1.2 * mixA)) * rough + wB * cAmp.y * (0.25 + rough);
		// fine ripple mostly in rough fields: replaces the coarse look of the painted pattern there
		float2 wC = (texWaves.Sample(samp5, world * (cScale.y * 2.9) - cMove.zw * 1.7 + 0.21).ba - 0.5) * 6.0;
		slope += wC * cAmp.y * FINE_RIPPLE * max(roughF, FINE_RIPPLE_CALM);
	}

	// Wakes and rings; they run out in shallow water.
	const float3 ripples = Water_Ripples(world);
	slope = slope * (1.0 - 0.45 * ripples.z) + ripples.xy * saturate(depthF * 0.7);	// churned water has no swell of its own

	// Horizontal distance to the waterline: from the map; right at the edge, where a texel is too coarse, depth divided
	// by the ground slope (from the derivatives of depth over world position).
	float2 wdx = ddx(world), wdy = ddy(world);
	float gdx = ddx(depthF), gdy = ddy(depthF);
	float wdet = wdx.x * wdy.y - wdx.y * wdy.x;
	float2 grad = (abs(wdet) > 1e-6) ? float2(gdx * wdy.y - gdy * wdx.y, wdx.x * gdy - wdy.x * gdx) / wdet : float2(0.0, 0.0);
	const float edgeDist = depthF / clamp(length(grad), 0.08, 1.5);
	const float shoreD = lerp(max(shoreMap.x, 0.0), min(edgeDist, max(shoreMap.x, 0.0) + 4.0), saturate(1.0 - depthF / 0.8));

	// Surf: crests of the open sea run toward the shore, break in shallow water and trail foam seaward. Where the ground
	// falls off steeply they do not break but hit the rock.
	const float surfOffset = Shore_Offset(world);
	const float2 surfUv = world * (1.0 / 21.0);
	const float ragged = texFoam.SampleLevel(samp1, surfUv * 0.6 + cDepthP.wz, 3.0).g - 0.5;	// frays the line of the crest
	// from the map alone: the distance by derivatives steps in blocks of 2x2 pixels, which would show along the crest
	const float surfPhase = Shore_Phase(shoreMap.x, surfOffset + ragged * 0.09, w2Surf);
	const float surfAt = frac(surfPhase);
	float surf = openSea * smoothstep(SURF_ZONE, 0.45 * SURF_ZONE, shoreD) * saturate(1.7 - depthF / 3.5);
	float surfCrest = 0.0, surfTrail = 0.0;
	float2 surfSlope = float2(0.0, 0.0);
	[branch] if (surf > 0.01)
	{
		surf *= Shore_Wave_Size(surfPhase, texWind, samp6, world);
		const float lip = 1.0 - smoothstep(0.96, 1.0, surfAt);		// in front of the crest the water is smooth
		surfCrest = surf * exp(-surfAt * 11.0) * lip;
		surfTrail = surf * exp(-surfAt * 3.2) * lip;
		// slope of the crest across the shore: gentle behind it, steep in front
		const float2 stepUv = 5.0 * w2Map.xy;
		const float2 uvM = world * w2Map.xy + w2Map.zw;
		float2 seaward = float2(water_map.SampleLevel(samp_map, uvM + float2(stepUv.x, 0.0), 0).r - water_map.SampleLevel(samp_map, uvM - float2(stepUv.x, 0.0), 0).r,
								water_map.SampleLevel(samp_map, uvM + float2(0.0, stepUv.y), 0).r - water_map.SampleLevel(samp_map, uvM - float2(0.0, stepUv.y), 0).r);
		seaward /= max(length(seaward), 1e-4);
		const float perWave = 1.0 / (w2Surf.y * (1.0 + shoreD / w2Surf.z));
		const float rise = smoothstep(0.86, 0.94, surfAt) * lip * 4.0 - 2.5 * exp(-surfAt * 4.0) * smoothstep(0.0, 0.06, surfAt);
		surfSlope = seaward * clamp(rise * SURF_HEIGHT * surf * perWave, -0.9, 0.9);
	}

	const float2 slopeN = slope + surfSlope;
	float3 N = normalize(cUp.xyz - slopeN.x * cAxisX.xyz - slopeN.y * cAxisY.xyz);
	float cosT = saturate(dot(N, V));
	float f = 1.0 - cosT;
	float f2 = f * f;
	float fresnel = cUp.w + (1.0 - cUp.w) * f2 * f2 * f;

	// Refraction (level 2: cAxisX.w > 0): offset by the wave slope, less in shallow water. If the offset point lies
	// above water (land, object), the unoffset one is used.
	float2 uvR = uv + slope * (cAxisX.w * saturate(depthF / cAxisY.w * 4.0));
	float4 ground = texScene.Sample(samp4, uvR);
	float depth;
	if (haveCopy)
	{
		float d = texDepth.Load(int3(clamp(uvR * dsize, 0.0, dsize - 1.0), 0)).r;
		float ndc = (d - cDepthP.x) * cDepthP.y;
		float zg = (cProj3.z - ndc * cProj3.w) / (ndc * cProj2.w - cProj2.z);
		depth = (zg / posView.z - 1.0) * dot(posView, -cUp.xyz);
		if (depth < 0.02)
		{	ground = ground0;
			depth = depthF;
		}
	}
	else
	{
		if (ground.a < 0.003)
			ground = ground0;
		depth = ground.a * cAxisY.w;
	}

	// Sun shadow: shade for what the map light brightens (water body, foam), lit for the direct sun. The ground seen
	// through the water has its shadow already.
	float lit = 1.0;
	float3 shade = float3(1.0, 1.0, 1.0);
#if SCENE_SHADOW
	const float shadow = Sun_Shadow(posView + (slope.x * cAxisX.xyz + slope.y * cAxisY.xyz) * SHADOW_WAVE, clip.w, cUp.xyz, int2(i.pos.xy));
	lit = 1.0 - shadow;
	shade = lerp(float3(1.0, 1.0, 1.0), sa_color.rgb, shadow);
#endif

	float cosR = sqrt(1.0 - (1.0 - cosT * cosT) * 0.5653);	// 1 / 1.33^2
	float3 T = exp(-cSigma.rgb * (depth * (1.0 + 1.0 / cosR)));

	// Water color: the painted wave pattern of the EA texture is partly replaced by its mean (smallest mip) since
	// the waves come from the normals; plus light on the wave flanks (brighter toward the sun, darker away, equal
	// on average), deep water slightly darker, large-scale variation.
	float3 t0avg = texWater.SampleLevel(samp0, i.uv0.xy, 12.0).rgb;
	float3 tex = lerp(t0avg, t0.rgb, cShade.w * lerp(1.0, PAINT_ROUGH_KEEP, roughF) * (running ? WAVE_PAINT : 1.0));
	{
		// Detail layer: up close the colour tile (150 world units) is magnified and soft. The same tile 4.3 times
		// smaller and turned adds its fine structure (sample minus a blurred sample) as a brightness factor, so the
		// hue and the large shapes stay.
		const float2x2 rotD = float2x2(0.8480, -0.5299, 0.5299, 0.8480);
		float2 uvD = mul(rotD, i.uv0.xy) * 4.3 + 0.31;
		float lFine = dot(texWater.Sample(samp0, uvD).rgb, float3(0.2126, 0.7152, 0.0722));
		float lBlur = dot(texWater.SampleBias(samp0, uvD, 2.5).rgb, float3(0.2126, 0.7152, 0.0722));
		float lAvg = max(dot(t0avg, float3(0.2126, 0.7152, 0.0722)), 0.02);
		tex *= clamp(1.0 + COLOR_DETAIL * (running ? 0.5 : 1.0) * (lFine - lBlur) / lAvg, running ? 0.85 : 0.5, 1.6);
	}
	float flank = dot(N, w2WaveLight.xyz) - dot(cUp.xyz, w2WaveLight.xyz);
	flank = running ? flank / (1.0 + 3.0 * abs(flank)) : clamp(flank, -0.12, 0.12);
	float deep = saturate(depth / cAxisY.w * 2.0);
	float3 body = i.color0.rgb * tex * cSky.w * (1.0 - cShade.x * deep) * (0.9 + 0.2 * var) * (1.0 + cSunCol.w * 4.5 * flank * lit) * shade;
	body = lerp(body, body * float3(0.97, 1.04, 0.86), saturate((var - 0.45) * 3.0));	// olive green in places (turbidity)
	// Clouds: share of the sun light they take here, and the factor on what the sun lights.
	const float cloud = (w2Cloud[0].w > 0.0) ? Cloud_Shade(texClouds, samp5, i.fog.yzw, w2Cloud[0], w2Cloud[1], w2Cloud[2]) : 0.0;
	const float3 cloudLight = lerp(float3(1.0, 1.0, 1.0), w2Cloud[3].rgb, cloud);
	body *= cloudLight;
	float3 under = ground.rgb * T + body * (1.0 - T);

	// Reflection: environment map in the reflected view direction, rotated to the map's sun direction
	float3 R = reflect(-V, N);
	float3 Rw = float3(dot(R, cAxisX.xyz), dot(R, cAxisY.xyz), dot(R, cUp.xyz));
	// Off the far side of a wave the ray goes down and meets the next wave, which reflects it up again.
	Rw.z = running ? sqrt(Rw.z * Rw.z + 0.0004) : max(Rw.z, 0.02);
	Rw = normalize(Rw);
	// Upper hemisphere stereographic, rotated to the map's sun direction (cEnv.xy = cos, sin)
	float2 Rr = float2(cEnv.x * Rw.x + cEnv.y * Rw.y, cEnv.x * Rw.y - cEnv.y * Rw.x);
	float2 uvE = Rr / (1.0 + Rw.z) * 0.5 + 0.5;
	float3 sky = texNoise.SampleLevel(samp2, uvE, cShade.z * saturate(0.3 + rough)).rgb * 2.0 * cLight.rgb;

	float shore = saturate(depthF * cWave.w);				// fade the reflection in softly at the shore
	float calm = saturate(1.0 - rough);
	float refl = saturate((fresnel * cSsr.w + 0.10 * calm * calm) * cSigma.w * shore);
	float missed = 1.0;			// share of the reflection that the rays leave to the image and the sky
	float3 reflected = float3(0.0, 0.0, 0.0);
#if REFLECTION_RAYQUERY
	Trace_Water(posView, slopeN - REFLECTION_SMOOTH * slopeFine, rough, refl, haveCopy, dsize, reflected, missed);
#endif
	if (missed > 0.01) sky = Search_Image(posView, R, sky);

	under *= 1.0 - 0.07 * saturate(rough - 0.3);
	float3 col = lerp(under, reflected + sky * missed, refl);

	// Sun glint: sharp sparkle points and a broad shimmer, weighted by Fresnel
	float3 L = cSun.xyz;
	float3 H = normalize(L + V);
	float nh = saturate(dot(N, H));
	float fh = 1.0 - saturate(dot(H, V));
	float fH = 0.02 + 0.98 * fh * fh * fh * fh * fh;
	float spec = (pow(nh, 900.0) * 115.0 + pow(nh, 90.0) * 12.0 * cSunCol.w) * fH;
	col += cSunCol.rgb * (lit * spec * cSun.w * (1.0 - cloud) * saturate(depthF / cShade.y) * saturate(0.35 + rough));
	col += Light_Glints(posView, N, V, cUp.xyz) * saturate(depthF / cShade.y);
	// Sparkle on rough water (bright points on wave crests in gust fields, none on smooth water): fine pattern,
	// only in gusts and nearby; stronger toward the sun. Used instead of the evenly spread sparkle of the EA
	// texture.
	float glit = smoothstep(0.90, 0.985, texFoam.Sample(samp1, world * 0.21 + cMove.zw * 3.0).b);
	glit *= saturate(rough - 0.45) * (0.5 + 2.0 * pow(nh, 12.0)) * saturate(depthF - 0.5);
	col += glit * (1.0 - cloud) * saturate(cSunCol.rgb * (0.7 * lit) + cLight.rgb * 0.5) * 0.55;
	float foamDiag = 0.0, nearDiag = 99.0;

	// Foam: the breaking crests with their trail, a fringe at the waterline that swells with every wave, spray where the
	// open sea hits rock. On closed water only a thin, faint lapping. Objects in the water are not in the map: two
	// rings of four points in the depth copy find them.
	if (cLight.w > 0.0)
	{
		float nearD = shoreD;
		[branch] if (haveCopy)
		{
			const float radius[2] = { 0.35, 0.8 };
			float prevR = 0.0, prevM = depthF;
			bool done = false;
			[unroll] for (int r = 0; r < 2; ++r)
			{
				float m = 99.0;
				const float rr = radius[r] * cFoamP.x;
				[unroll] for (int k = 0; k < 4; ++k)
				{
					const float a = (k + 0.5 * r) * 1.5707963;
					m = min(m, ShoreDepthAt(posView + (cos(a) * cAxisX.xyz + sin(a) * cAxisY.xyz) * rr, dsize));
				}
				if (!done && m < 0.4)
				{
					nearD = min(nearD, lerp(prevR, rr, saturate((prevM - 0.4) / max(prevM - m, 1e-3))));
					done = true;
				}
				prevR = rr;
				prevM = m;
			}
		}
		const float swell = exp(-frac(Shore_Phase(0.0, surfOffset, w2Surf)) * 3.0);	// rises when a wave arrives at the shore
		const float steep = saturate((depthF / max(nearD, 0.5) - 0.35) * 1.8);
		const float fringe = saturate(1.0 - nearD / (cFoamP.x * lerp(0.35, 0.75, openSea))) * lerp(0.38, 0.6 + 0.3 * swell, openSea);
		const float spray = saturate(1.0 - nearD / (cFoamP.x * 1.3)) * steep * openSea * (0.45 + 0.55 * swell);
		const float breaking = saturate(surfCrest * 0.8 + surfTrail * 0.7);
		// closed water: streaks along the wind with large gaps, never a solid fringe
		float2 fw = float2(dot(world, cWind.xy) * 0.45, dot(world, float2(-cWind.y, cWind.x))) * (1.6 * cFoamP.w);
		float pat = texFoam.Sample(samp1, fw + cDepthP.zw).r * 0.6 + texFoam.Sample(samp1, fw * 2.3 - cDepthP.zw * 0.6).b * 0.4;
		pat *= smoothstep(0.35, 0.65, wf2.b);
		const float lapping = smoothstep(0.9 - fringe, 1.25 - fringe, pat) * (1.0 - openSea) * (1.0 - openSea);
		// open sea: closed foam on the crest that tears into veins, over a milky veil of air bubbles
		const float patSurf = texFoam.Sample(samp1, surfUv + cDepthP.wz).r * 0.6 + texFoam.Sample(samp1, surfUv * 2.6 - cDepthP.zw).b * 0.4;
		const float rush = max(max(max(breaking, spray), fringe * openSea), whitecap * 0.8 * saturate(depthF - 1.0));
		float foam = max(lapping, max(Foam_Cover(rush, patSurf), 0.22 * rush));
		[branch] if (ripples.z > 0.0)
		{
			const float2 wakeUv = world * (1.7 * cFoamP.w);
			const float patWake = texFoam.SampleLevel(samp1, wakeUv + cDepthP.wz, 0).r * 0.6 + texFoam.SampleLevel(samp1, wakeUv * 2.6 - cDepthP.zw, 0).b * 0.4;
			foam = max(foam, max(Foam_Cover(ripples.z, patWake), 0.32 * ripples.z));
		}
		foam *= cLight.w;
		foam *= saturate(depthF * 6.0);						// only on water, fading out at the waterline
		// color: white at the brightness of the map light, only a quarter of the sun color (else pink in the morning)
		float lumSun = dot(cSunCol.rgb, float3(0.2126, 0.7152, 0.0722));
		float lumSky = dot(cLight.rgb, float3(0.2126, 0.7152, 0.0722));
		float3 foamCol = saturate(lerp(float3(lumSun, lumSun, lumSun), cSunCol.rgb, 0.25) * 0.62 + lumSky * 0.45) * float3(0.96, 0.98, 1.0) * shade;
		col = lerp(col, foamCol * cloudLight, foam);
		foamDiag = foam;
		nearDiag = nearD;
	}

	col *= t3.rgb;				// Shroud
	if (w2DiagFlow.x > 0.5)		// diagnostics (CNC_WASSER_FASSUNG=9): depths as color
		return Scene_Out((w2DiagFlow.x > 1.5) ? float4(foamDiag, saturate(nearDiag / 8.0), saturate(depth / 8.0), 1.0)
								  : float4(saturate(depthF / 8.0), saturate(depth / cAxisY.w), cEnv.w, 1.0));
	return Scene_Out(float4(col, 1.0));
}
