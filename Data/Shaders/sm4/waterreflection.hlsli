/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// waterreflection.hlsli --------------------------------------------------------------------------
//
// What the water surfaces (realwater.ps.hlsl, riverwater2.ps.hlsl) mirror besides the sky:
//   - Search_Image: the reflected ray is marched through the depth copy; where it passes behind something, that gives its
//     color from the scene copy (SSR, w2Ssr),
//   - Trace_Water (REFLECTION_RAYQUERY): rays through the traced scene (reflection.hlsli); the search then only remains
//     for what is not in that scene (infantry).
// The including shader declares RenderWater2PS, texDepth, texScene and samp4, for the rays also shorewaves.hlsli
// and texShroud before.
// ------------------------------------------------------------------------------------------------

#ifndef WATERREFLECTION_HLSLI
#define WATERREFLECTION_HLSLI

static const float SSR_FLAT_COS     = 0.55;	// SSR only where cos(view, up) is below this (flat camera); fades out over 0.25
#if REFLECTION_RAYQUERY
static const int   REFLECTION_SIDE   = 1;		// rays to either side of the mirrored one
static const float REFLECTION_SPREAD = 0.09;	// step between them in the height of the direction, on rough water
static const float REFLECTION_SMOOTH = 0.75;	// share of the shortest waves left out of the mirror: they change from pixel to pixel
												// and would only add grain, the rays spread over them instead
static const float REFLECTION_BOUNCE = 0.25;	// rise of a ray after the next wave, as a share of its fall
static const float REFLECTION_LEAST  = 0.03;	// share of the reflection in the color from which on rays are worth it
#endif

/// How far a point (camera space) lies behind what the depth copy shows there; negative: in front of it. at: its place in
/// the copy, outside 0..1 where the image does not show it.
float Behind_Image(float3 p, float2 size, out float2 at)
{
	const float4 c = p.x * f_proj[0] + p.y * f_proj[1] + p.z * f_proj[2] + f_proj[3];
	at = float2(-1.0, -1.0);
	if (c.w <= 0.0) return -1.0;
	at = c.xy / c.w * w2Screen.xy + w2Screen.zw;
	const float d = texDepth.Load(int3(clamp(at * size, 0.0, size - 1.0), 0)).r;
	const float ndc = (d - f_depthRange.x) * f_depthRange.z;
	return (f_proj[3].z - ndc * f_proj[3].w) / (ndc * f_proj[2].w - f_proj[2].z) - p.z;
}

/// The sky, or what the image shows in the reflected direction R (camera space).
float3 Search_Image(float3 posView, float3 R, float3 sky)
{
	const float4 cSsr = w2Ssr;
	const float ssrView = 1.0 - smoothstep(SSR_FLAT_COS - 0.25, SSR_FLAT_COS, dot(normalize(-posView), f_view[2].xyz));
	if (cSsr.x > 0.0 && w2Env.w > 0.5 && ssrView > 0.0)
	{
		const float3 stepV = R * (cSsr.y / cSsr.z);
		// A ray that has just passed a surface lies less than a step behind it; farther behind it passes unseen.
		const float reach = 1.5 * cSsr.y / cSsr.z;
		float3 p = posView;
		uint dw, dh;
		texDepth.GetDimensions(dw, dh);
		const float2 size = float2(dw, dh);
		[loop] for (int s = 1; s <= 16; ++s)
		{
			if (s > (int)cSsr.z) break;
			p += stepV;
			float2 at;
			const float behind = Behind_Image(p, size, at);
			if (any(at < 0.0) || any(at > 1.0)) break;
			if (behind > 0.0 && behind < reach)
			{
				// halve the last step to the surface
				float3 before = p - stepV, after = p;
				float2 hitUv = at;
				[loop] for (int k = 0; k < 4; ++k)
				{
					const float3 middle = 0.5 * (before + after);
					if (Behind_Image(middle, size, at) > 0.0) { after = middle; hitUv = at; }
					else before = middle;
				}
				const float2 edge = saturate(min(hitUv, 1.0 - hitUv) * 12.0);
				const float share = (1.0 - (float)s / (cSsr.z + 1.0)) * edge.x * edge.y * cSsr.x * ssrView;	// fades to the end of the ray
				sky = lerp(sky, texScene.SampleLevel(samp4, hitUv, 0).rgb, share);
				break;
			}
		}
	}
	return sky;
}

#if REFLECTION_RAYQUERY
/// Adds the color of what the water mirrors at a point (camera space) to reflected and takes its share from missed.
/// slopeM: slope of the waves without the shortest ones, refl: share of the reflection in the color of the water.
void Trace_Water(float3 posView, float2 slopeM, float rough, float refl, bool haveCopy, float2 dsize,
				 inout float3 reflected, inout float missed)
{
	const float3 cAxisX = f_view[0].xyz, cAxisY = f_view[1].xyz, cUp = f_view[2].xyz;
	const float3 V = normalize(-posView);
	// Seen from above the water reflects next to nothing: no rays there.
	const float worth = smoothstep(REFLECTION_LEAST, REFLECTION_LEAST * 2.0, refl);
	[branch] if (worth > 0.0)
	{
		const float3 origin = mul(float4(posView, 1.0), rr_viewToWorld).xyz;
		const float spread = REFLECTION_SPREAD * (0.4 + 0.6 * saturate(rough));
		const float3 M = reflect(-V, normalize(cUp.xyz - slopeM.x * cAxisX.xyz - slopeM.y * cAxisY.xyz));
		const float3 mirrored = float3(dot(M, cAxisX.xyz), dot(M, cAxisY.xyz), dot(M, cUp.xyz));
		[loop] for (int k = -REFLECTION_SIDE; k <= REFLECTION_SIDE; ++k)
		{
			// Waves smaller than a pixel tilt the mirror mostly up and down.
			// Below the horizon it meets the next wave, which sends it on at a flat angle: turned up in full, it would
			// show the sky in the middle of a wave whose rim shows the shore.
			const float rise = mirrored.z + spread * (float)k;
			const float3 ray = normalize(float3(mirrored.xy, max(rise, -REFLECTION_BOUNCE * rise) + 0.002));
			const Reflected found = Trace_Reflection(origin, ray, length(posView));
			[branch] if (found.hit)
			{
				// Visible in the image: its color is there with every effect of the scene.
				float3 color = float3(0.0, 0.0, 0.0);
				float visible = 0.0;
				const float3 p = posView + (ray.x * cAxisX.xyz + ray.y * cAxisY.xyz + ray.z * cUp.xyz) * found.distance;
				float2 suv;
				const float behind = Behind_Image(p, dsize, suv);
				if (haveCopy && all(suv > 0.0) && all(suv < 1.0))
				{
					const float2 edge = saturate(min(suv, 1.0 - suv) * 12.0);
					const float same = 1.0 - smoothstep(0.5, 1.0, abs(behind) / (1.0 + 0.004 * abs(p.z)));
					visible = same * edge.x * edge.y;
					color = texScene.SampleLevel(samp4, suv, 0).rgb;
				}
				[branch] if (visible < 1.0)
				{
					float3 traced = Reflected_Color(found, ray, length(posView));
					if (rr_shroud.x != 0.0) traced *= texShroud.SampleLevel(samp_map, found.position.xy * rr_shroud.xy + rr_shroud.zw, 0).rgb;
					color = lerp(traced, color, visible);
				}
				const float share = worth * saturate((rr_ray.x - found.distance) / (0.2 * rr_ray.x)) / (2.0 * REFLECTION_SIDE + 1.0);
				reflected += color * share;
				missed -= share;
			}
		}
	}
}
#endif

#endif // WATERREFLECTION_HLSLI
