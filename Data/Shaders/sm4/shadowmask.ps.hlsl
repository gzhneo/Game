/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// shadowmask.ps.hlsl -----------------------------------------------------------------------------
//
// Applies sun shadows to the image, after the opaque part of the scene and before water, transparent
// objects and particles (like ambient occlusion). Per pixel:
//
//   1. Camera space position from the depth copy (t1), normal from the neighbor pixels (as ssao.ps.hlsl).
//   2. Offset by a fraction of a shadow texel along the normal (against shadow acne) into light space,
//      compared with the shadow map (t2): 3x3 bilinear compares (PCF), i.e. a soft edge over about four
//      texels.
//   3. Output is multiplied into the scene target: in full shadow the map's shadow color -- the same factor
//      the stencil shadows darken with --, faded out at the map edge and at the end of the range.
//      At the terminator (N.L around 0) the shadow fades to zero on both sides: on the lit side over
//      N.L 0..0.25, on the far side over N.L 0..-sa_map.w (self shadow like the stencil volumes, which also
//      darkened the far sides of their casters; terrain facing slightly away stays almost untouched).
//   4. Separate terrain shadows: if enabled (sa_terrain.y), the terrain casters are in their own map (t3),
//      the rest in t2. The terrain is prelit (sun N.L in the vertex color), so slopes facing away are already
//      dark. On terrain pixels -- where the scene depth still equals the depth right after the terrain (t4) --
//      facing away gets no sun shadow (prelighting already removed the sun there), lit terrain gets object
//      shadows fully and terrain shadow only by the share sa_terrain.x. Shadows on objects are unaffected;
//      both shares combine like two darkenings in series.
//   5. Soft shadows (sa_soft.w): instead of the fixed 3x3 PCF a blocker search estimates the distance to the caster;
//      the penumbra grows with it (sa_soft.x texels per light depth unit, clamped to sa_soft.y..z texels) and a 5x5
//      PCF covers it -- sharp at the foot of a caster, soft far from it. The depth bias of a tap follows the
//      plane of the receiver and is at most sa_fade.w per texel, else a receiver sloped in light space would find itself
//      as blocker.
//   6. Contact shadows (sa_contact.w): a short ray toward the sun through the depth copy catches what the map
//      cannot resolve (small details, the gap the bias leaves at the foot of a caster). On terrain only objects
//      count as occluders when the terrain depth is known, so the prelit terrain does not darken itself again.
//   7. Cascades (sa_cascade.w): a near map (t5) with finer texels covers the near part of the range; its light clip
//      coordinates follow from the far map's by a scale and an offset. Where a point lies in the near map its object
//      shadows come from there, faded into the far map over the edge band sa_cascade.w (uv). Terrain shadows stay in
//      the far terrain map.
//
//   8. SHADOW_RAYQUERY (ray traced shadows): opaque triangle lists (objects, terrain, dynamic geometry) are not in the
//      shadow maps but in a ray tracing scene (binding 48); objects have instance mask 1, terrain mask 2, the rock mantle mask 8. A ray from the
//      point of step 2 toward the sun that hits an object shadows the pixel fully; the range fade, terminator and terrain
//      rules of steps 3 and 4 apply as for the maps, and the pixel counts as in shadow where either the maps or the ray
//      say so. A second ray for the terrain (only if the scene holds terrain) takes the place of the terrain map: with
//      separate terrain shadows its hit counts like a hit in the terrain map (share on terrain, full on objects), without
//      them like an object hit. Pixels of the rock mantle are known from two depth copies (sa_rock): their rays start
//      right above the surface, and with ray traced light (rockrays.ps.hlsl) they take no terrain shadow here.
//   9. SHADOW_RAYQUERY=2 (several rays per pixel, soft edges): instead of one ray toward the sun every pixel shoots
//      sa_coneU.w rays into the cone of the sun (its axes sa_coneU/sa_coneV, the points of the rays in sa_conePoints), the
//      points turned by an angle from the pixel position (4x4 pattern, the same image every time). The share of rays that
//      hit scales the shadow like the hit of the single ray. The result is not applied but written as a shadow share (0..1,
//      R8) that the SHADOW_BLUR variant averages over 4x4 pixels, guided by depth (the pattern cancels), and then applies.
//      Terrain and objects share one query where they are treated alike (no separate terrain shadows, no terrain lift).
//  10. CLOUDS: the cloud field (cloudfield.hlsli) takes a further share of the sun, on every pixel up to the horizon, not
//      only inside the range of the shadow map. Both shares combine like two darkenings in series; surfaces facing away
//      from the sun get none (as step 3). The same variant holds the smoke map (smokefield.hlsli), inside the range.
//
// The target has 8 bits per channel; a factor of 1 leaves the pixel unchanged.
//
// ATMOSPHERE: a second pass after the ambient occlusion, blended as premultiplied color (ONE, INV_SRC_ALPHA):
//   - height fog: density d0 * exp(-(h - base) / H) over world height h, integrated in closed form along the view ray
//     from the camera to the scene point; the fog takes the scene light (ambient plus a share of the sun).
//   - sun shafts: 16 steps along the view ray (up to the shadow range, per pixel offset by a fixed pattern) compare
//     the shadow map; lit steps scatter sun light by the same density, weighted toward the sun (Henyey-Greenstein).
// ------------------------------------------------------------------------------------------------

#include "effects.hlsli"
#ifdef ATMOSPHERE
#define SA_SHROUD 1
#endif

#define SUN_CMP_SLOT s1
#include "sunshadow.hlsli"
#if CLOUDS
#include "cloudfield.hlsli"
#include "smokefield.hlsli"
#endif

Texture2D<float>		fx_depth : register(t1);	///< depth copy of the opaque scene
Texture2D<float>		sh_map   : register(t2);	///< shadow map (light depth)
Texture2D<float>		sh_terrain       : register(t3);	///< terrain shadows: shadow map of the terrain casters only
Texture2D<float>		fx_terrain_depth : register(t4);	///< terrain shadows: depth copy right after the terrain
Texture2D<float>		sh_near          : register(t5);	///< near cascade (object casters)
#if CLOUDS
Texture2D<float>		cf_noise : register(t6);	///< tiling cloud noise
SamplerState			cf_wrap  : register(s2);
Texture2D<float4>		ss_smoke : register(t7);	///< smoke map, light clip of sh_map
#endif
#if SHADOW_RAYQUERY
Texture2D<float>		fx_mantle_depth : register(t0);	///< depth copy before the rock mantle

// The pixel shows the rock mantle: it changed the depth between its two copies, and nothing was drawn in front of it later.
bool Is_Rock(int2 p, float w)
{
	[branch]
	if (sa_rock.x < 0.5) return false;
	const float after = fx_terrain_depth.Load(int3(p, 0));
	if (after == fx_mantle_depth.Load(int3(p, 0))) return false;
	return abs(Depth_To_W(after, e_depthRange, e_projB) - w) <= 0.02 + 0.0005 * w;
}
#endif

// Camera space position -> pixel position in the scene target (inverse of View_Position) and w.
float3 Pixel_Of(float3 V)
{
	const float w = V.z * e_projB.y + e_projB.w;
	const float2 ndc = float2(V.x * e_projA.x + V.z * e_projA.z, V.y * e_projA.y + V.z * e_projA.w) / w;
	const float2 size = e_view.zw - e_view.xy;
	return float3(e_view.x + (ndc.x * 0.5 + 0.5) * size.x, e_view.y + (0.5 - ndc.y * 0.5) * size.y, w);
}

// Contact shadow: march toward the sun through the depth copy; 0..1 occlusion.
float Contact_Shadow(float3 P, float w, bool ground)
{
	const float3 start = Pixel_Of(P);
	const float bias = sa_contact.z * w;
	float hit = 0.0;
	[loop]
	for (int i = 1; i <= 16; ++i) {
		const float f = i * (1.0 / 16.0);
		const float3 q = Pixel_Of(P + sa_sunView.xyz * (sa_contact.x * f));
		if (any(q.xy < e_rect.xy) || any(q.xy >= e_rect.zw) || q.z <= 0.0) break;
		const int2 qp = int2(q.xy);
		if (all(qp == int2(start.xy))) continue;
		const float scene_w = Depth_To_W(fx_depth.Load(int3(qp, 0)), e_depthRange, e_projB);
		const float in_front = q.z - scene_w;
		if (in_front > bias && in_front < sa_contact.y) {
			// On terrain only objects occlude: the occluding pixel must lie in front of the terrain there.
			bool counts = true;
			if (ground) {
				const float wt = Depth_To_W(fx_terrain_depth.Load(int3(qp, 0)), e_depthRange, e_projB);
				counts = (wt - scene_w > sa_terrain.z + sa_terrain.w * scene_w);
			}
			if (counts) {
				hit = 1.0 - f * f;				// nearer hits count fully, the far end fades out
				break;
			}
		}
	}
	return hit;
}

float3 Pos_At(int2 p)
{
	p = clamp(p, int2(e_rect.xy), int2(e_rect.zw) - 1);
	return View_Position(float2(p) + 0.5, fx_depth.Load(int3(p, 0)));
}

#if SHADOW_BLUR
Texture2D<float> sh_raw : register(t0);		///< shadow share written by the SHADOW_RAYQUERY=2 variant

float W_At(int2 p)
{
	p = clamp(p, int2(e_rect.xy), int2(e_rect.zw) - 1);
	return Depth_To_W(fx_depth.Load(int3(p, 0)), e_depthRange, e_projB);
}

// Average of the shadow share over 4x4 pixels (the rays' 4x4 turning pattern), weighted by depth similarity so that
// edges of casters and receivers stay sharp; then applied like the plain variant.
float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	if (fx_depth.Load(int3(p, 0)) >= 0.999999) return float4(1.0, 1.0, 1.0, 1.0);		// sky/cleared
	const float w0 = W_At(p);
	float sum = 0.0, weight = 0.0;
	[unroll]
	for (int y = -2; y < 2; ++y) {
		[unroll]
		for (int x = -2; x < 2; ++x) {
			const int2 q = clamp(p + int2(x, y), int2(e_rect.xy), int2(e_rect.zw) - 1);
			const float g = 1.0 / (1.0 + abs(W_At(q) - w0) / (0.02 * w0 + 0.5));
			sum += sh_raw.Load(int3(q, 0)) * g;
			weight += g;
		}
	}
	return float4(lerp(float3(1.0, 1.0, 1.0), sa_color.rgb, sum / weight), 1.0);
}
#elif defined(ATMOSPHERE)
/// Optical depth of the height fog along the ray from height hc (camera) to height hp over length len.
float Fog_Depth(float hc, float hp, float len)
{
	const float ec = exp(-(hc - sa_atmo.z) * sa_atmo.y);
	const float ep = exp(-(hp - sa_atmo.z) * sa_atmo.y);
	const float dh = hc - hp;
	return sa_atmo.x * len * ((abs(dh * sa_atmo.y) > 1e-3) ? (ep - ec) / (dh * sa_atmo.y) : ep);
}

float4 main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999) return float4(0.0, 0.0, 0.0, 0.0);		// sky/cleared: unchanged
	const float3 P = View_Position(float2(p) + 0.5, d);
	const float len = length(P);
	const float hc = sa_worldZ.w;
	const float hp = dot(float4(P, 1.0), sa_worldZ);
	const float fog = min(1.0 - exp(-Fog_Depth(hc, hp, len)), sa_fogColor.w);
	float3 light = sa_fogColor.rgb * fog;

	[branch] if (sa_atmo.w > 0.0) {
		// fixed per pixel offset of the steps (interleaved gradient noise): no visible bands, reproducible images
		const float jitter = frac(52.9829189 * frac(dot(float2(p), float2(0.06711056, 0.00583715))));
		const float reach = min(len, sa_fade.x);
		const float ds = reach / 16.0;
		float scatter = 0.0;
		[loop] for (int k = 0; k < 16; ++k) {
			const float s = (k + jitter) * ds;
			const float3 V = P * (s / len);
			const float4 lc = mul(float4(V, 1.0), sa_viewToLight);
			const float2 uv = float2(lc.x * 0.5 + 0.5, 0.5 - lc.y * 0.5);
			float lit = sh_map.SampleCmpLevelZero(sh_cmp, uv, lc.z - sa_color.w);
			// mountains break the shafts too when the terrain has a map of its own
			if (sa_terrain.y > 0.5) lit = min(lit, sh_terrain.SampleCmpLevelZero(sh_cmp, uv, lc.z - sa_fade.z - sa_color.w));
			const float h = dot(float4(V, 1.0), sa_worldZ);
			scatter += lit * exp(-(h - sa_atmo.z) * sa_atmo.y);
		}
		const float g = sa_sunColor.w;
		const float mu = dot(P / len, sa_sunView.xyz);
		const float phase = (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * mu, 1e-4), 1.5);
		light += sa_sunColor.rgb * (sa_atmo.w * sa_atmo.x * ds * scatter * phase * (1.0 - fog));
	}
	const float3 seen = Shroud_Over(P);
	return float4(light * seen, fog * seen.g);
}
#else
#if SHADOW_RAYQUERY == 2
#define MASK_OUT	float		// the shadow share (0 = lit) for the SHADOW_BLUR pass
#define MASK_NONE	0.0
#else
#define MASK_OUT	float4
#define MASK_NONE	float4(1.0, 1.0, 1.0, 1.0)
#endif

// The shadow share as this variant puts it out.
MASK_OUT Mask_Out(float shadow)
{
#if SHADOW_RAYQUERY == 2
	return shadow;
#else
	return float4(lerp(float3(1.0, 1.0, 1.0), sa_color.rgb, shadow), 1.0);
#endif
}

// Pixels the maps and rays say nothing about: only the clouds, if any.
#if CLOUDS
#define MASK_REST	Mask_Out(cloud)
#else
#define MASK_REST	MASK_NONE
#endif

MASK_OUT main(float4 pos : SV_Position) : SV_Target
{
	const int2 p = int2(pos.xy);
	const float d = fx_depth.Load(int3(p, 0));
	if (d >= 0.999999) return MASK_NONE;		// sky/cleared
	const float w = Depth_To_W(d, e_depthRange, e_projB);
#if !CLOUDS
	if (w >= sa_fade.x) return MASK_NONE;
#endif

	// Normal from the neighbors; per axis the side with the smaller depth step (edges).
	const float3 P  = Pos_At(p);
	const float3 Pr = Pos_At(p + int2(1, 0)), Pl = Pos_At(p - int2(1, 0));
	const float3 Pd = Pos_At(p + int2(0, 1)), Pu = Pos_At(p - int2(0, 1));
	const float3 dx = Neighbor_Step(P, Pr, Pl);
	const float3 dy = Neighbor_Step(P, Pd, Pu);
	float3 n = normalize(cross(dx, dy));
	if (dot(n, P) > 0.0) n = -n;			// toward the camera (origin)

	const float ndl = dot(n, sa_sunView.xyz);
#if CLOUDS
	const float cloud = saturate(ndl * 4.0) *
		Cloud_Shade(cf_noise, cf_wrap, mul(float4(P, 1.0), sa_viewToWorld).xyz, sa_cloudSun, sa_cloudShape, sa_cloudDrift);
	if (w >= sa_fade.x) return MASK_REST;
#endif

	// Normal offset: grazing sun angles need more (acne), surfaces lit head-on barely any.
	const float3 Q = P + n * (sa_sunView.w * (1.0 + 2.0 * saturate(1.0 - ndl)));
	const float4 lc = mul(float4(Q, 1.0), sa_viewToLight);
	const float2 uv = float2(lc.x * 0.5 + 0.5, 0.5 - lc.y * 0.5);
	const float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
	if (edge <= 0.0) return MASK_REST;
	const float z = lc.z - sa_color.w;
#if CLOUDS
	float smoke = 0.0;
	[branch]
	if (sa_smoke.x > 0.0)
		smoke = Smoke_Shade(ss_smoke.SampleLevel(cf_wrap, uv, 0.0), lc.z, sa_smoke.xyz) * saturate(ndl * 4.0) * saturate(edge / sa_map.z) *
			saturate((sa_fade.x - w) * sa_fade.y);
#endif

	const float spacing = sa_map.x * sa_map.y;
	const float3 plane = Receiver_Plane(n, ndl);
	// Object casters: the near cascade where the point lies in it, faded into the far map at its edge (step 7).
	float near_weight = 0.0;
	float shadow_near = 0.0;
	[branch]
	if (sa_cascade.w > 0.0) {
		const float2 nc = lc.xy * sa_cascade.x + sa_cascade.yz;
		const float2 nuv = float2(nc.x * 0.5 + 0.5, 0.5 - nc.y * 0.5);
		const float nedge = min(min(nuv.x, 1.0 - nuv.x), min(nuv.y, 1.0 - nuv.y));
		near_weight = saturate(nedge / sa_cascade.w);
		if (near_weight > 0.0) shadow_near = 1.0 - Lit_Map(sh_near, nuv, z, spacing, sa_cascade.x, plane);
	}
	float shadow = 0.0;
	[branch]
	if (near_weight < 1.0) shadow = (1.0 - Lit_Map(sh_map, uv, z, spacing, 1.0, plane)) * saturate(edge / sa_map.z);	// map edge
	shadow = lerp(shadow, shadow_near, near_weight);

	shadow *= saturate((sa_fade.x - w) * sa_fade.y);			// end of range
#if SHADOW_RAYQUERY
	// The rock mantle is in the scene as it is drawn: its rays start right above the surface. With ray traced light it has
	// its terrain shadow already.
	const bool rock = Is_Rock(p, w);
	const bool rock_lit = rock && sa_rock.y > 0.5;
	const float3 ray_start = rock ? P + n * (sa_rock.z + sa_rock.w * w) : Q;
	const float ray_lift = rock ? 0.0 : sa_ray.y;
	const bool terrain_rays = sa_ray.z > 0.5 && !rock_lit;
#endif
#if SHADOW_RAYQUERY == 2
	// Several rays into the cone of the sun. The share of rays that hit takes the place of the single ray's 0 or 1.
	const float ray_range = saturate((sa_fade.x - w) * sa_fade.y);
	const bool ray_separate = sa_terrain.y > 0.5;
	const bool ray_merged = !ray_separate && terrain_rays && ray_lift <= 0.0;		// one query serves objects and terrain
	const float3 ray_origin = mul(float4(ray_start, 1.0), sa_viewToWorld).xyz;
	const float3 ray_origin_terrain = mul(float4(ray_start + n * ray_lift, 1.0), sa_viewToWorld).xyz;
	static const float BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
	const float turn = BAYER[(p.y & 3) * 4 + (p.x & 3)] * (6.2831853 / 16.0);
	const float2 turn_cs = float2(cos(turn), sin(turn));
	const int ray_count = int(sa_coneU.w + 0.5);
	float hits_objects = 0.0, hits_terrain = 0.0;
	[loop]
	for (int i = 0; i < ray_count; ++i) {
		const float4 two = sa_conePoints[i >> 1];
		const float2 point_i = (i & 1) ? two.zw : two.xy;
		const float2 r = float2(turn_cs.x * point_i.x - turn_cs.y * point_i.y, turn_cs.y * point_i.x + turn_cs.x * point_i.y);
		const float3 dir = normalize(sa_sunWorld.xyz + sa_coneU.xyz * r.x + sa_coneV.xyz * r.y);
		if (ray_merged) {
			hits_objects += Ray_Shadow_Dir(ray_origin, dir, 0x0B);
		}
		else {
			const bool hit = Ray_Shadow_Dir(ray_origin, dir, 0x01) > 0.5;
			bool hit_terrain = false;
			[branch]
			if (terrain_rays && (ray_separate || !hit))
				hit_terrain = Ray_Shadow_Dir(ray_origin_terrain, dir, 0x0A) > 0.5;
			if (ray_separate) {
				hits_objects += hit ? 1.0 : 0.0;
				hits_terrain += hit_terrain ? 1.0 : 0.0;
			}
			else
				hits_objects += (hit || hit_terrain) ? 1.0 : 0.0;
		}
	}
	const float ray_share = hits_objects / (float)ray_count;
	const float ray_share_terrain = hits_terrain / (float)ray_count;
	shadow = max(shadow, ray_share * ray_range);
	const bool ray_shaded = ray_share > 0.0 || (ray_share_terrain > 0.0 && !ray_separate);
#elif SHADOW_RAYQUERY
	// Ray traced casters are not in the maps: their shadow comes from the rays; the lighter of the two lit shares goes.
	const float ray_range = saturate((sa_fade.x - w) * sa_fade.y);
	const bool ray_blocked = Ray_Shadow(ray_start, 0x01) > 0.5;
	if (ray_blocked) shadow = max(shadow, ray_range);
	// Terrain: without a map of its own it is an occluder like an object; with one (sa_terrain.y) it is applied below as
	// the terrain map's shadow. Where an object already blocks, the terrain ray only matters with the separate terrain.
	bool ray_terrain = false;
	[branch]
	if (terrain_rays && (sa_terrain.y > 0.5 || !ray_blocked))
		ray_terrain = Ray_Shadow(ray_start + n * ray_lift, 0x0A) > 0.5;
	if (ray_terrain && sa_terrain.y < 0.5) shadow = max(shadow, ray_range);
	const bool ray_shaded = ray_blocked || (ray_terrain && sa_terrain.y < 0.5);
#endif
	// Terminator: fade in over N.L 0..0.25 on the lit side, over 0..-sa_map.w on the far side.
	const float lit_side = saturate(ndl * 4.0);
	const float terminator = (ndl >= 0.0) ? lit_side : saturate(-ndl / sa_map.w);
	bool ground = false;					// known only with separate terrain shadows
	[branch]
	if (sa_terrain.y > 0.5) {
		// Separate terrain casters (step 4). The receiver is terrain if nothing was drawn in front of it after the
		// terrain (with a tolerance for later draws at the same depth).
		float shadowT = 1.0 - Lit_Map(sh_terrain, uv, z - sa_fade.z, spacing, 1.0, plane);
		shadowT *= saturate(edge / sa_map.z) * saturate((sa_fade.x - w) * sa_fade.y);
#if SHADOW_RAYQUERY == 2
		shadowT = max(shadowT, ray_share_terrain * ray_range);
#elif SHADOW_RAYQUERY
		if (ray_terrain) shadowT = max(shadowT, ray_range);
#endif
		const float wt = Depth_To_W(fx_terrain_depth.Load(int3(p, 0)), e_depthRange, e_projB);
		ground = (wt - w <= sa_terrain.z + sa_terrain.w * w);
#if SHADOW_RAYQUERY
		if (rock) ground = true;
		if (rock_lit) shadowT = 0.0;
#endif
		shadowT *= ground ? sa_terrain.x * lit_side : terminator;
		shadow = 1.0 - (1.0 - shadow * (ground ? lit_side : terminator)) * (1.0 - shadowT);
	}
	else
		shadow *= terminator;
	[branch]
	if (sa_contact.w > 0.0 && lit_side > 0.0
#if SHADOW_RAYQUERY
		&& !ray_shaded		// the ray already shades the pixel
#endif
		) {
		const float contact = Contact_Shadow(P, w, ground) * sa_contact.w * lit_side * saturate((sa_fade.x - w) * sa_fade.y);
		shadow = max(shadow, contact);
	}
#if CLOUDS
	shadow = 1.0 - (1.0 - shadow) * (1.0 - cloud) * (1.0 - smoke);
#endif
	return Mask_Out(shadow);
}
#endif // SHADOW_BLUR, ATMOSPHERE
