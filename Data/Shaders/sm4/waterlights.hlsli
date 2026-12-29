/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// waterlights.hlsli ------------------------------------------------------------------------------
//
// Explosions, fires, muzzle flashes and the lamps of the map as glints on the water surfaces (realwater.ps.hlsl,
// riverwater2.ps.hlsl): the sun's glint, computed for each light. The waves draw it out into a streak toward the
// camera. Nothing blocks these lights: the center of a fire lies inside the burning object. The including shader declares
// RenderWater2PS before.
// ------------------------------------------------------------------------------------------------

#ifndef WATERLIGHTS_HLSLI
#define WATERLIGHTS_HLSLI

#include "dynlights.hlsli"

static const float LIGHT_GLINT_SHARP = 80.0;	// sparkle points
static const float LIGHT_GLINT_BROAD = 9.0;		// shimmer around them, wider than the sun's: a fire is no point
static const float LIGHT_GLINT_KNEE  = 0.35;	// holds back flat views, where the Fresnel term would burn out the color

/// Light that the surface with the normal N mirrors toward the camera (V) at a point, all in camera space.
/// w2Wind2.w: strength, 0 = no lights bound.
float3 Light_Glints(float3 posView, float3 N, float3 V, float3 up)
{
	float3 sum = float3(0.0, 0.0, 0.0);
	[branch] if (w2Wind2.w > 0.0)
	{
		const int count = min((int)dl_info.x, DYN_LIGHT_MAX);
		[loop] for (int i = 0; i < count; ++i)
		{
			const float3 way = Dyn_Light_Way(i, posView);
			const float dist2 = dot(way, way);
			const float t = 1.0 - dist2 / (dl_pos[i].w * dl_pos[i].w);
			if (t <= 0.0) continue;
			float3 toLight = dl_pos[i].xyz - posView;
			float2 share = float2(1.0, 1.0);
			if (dl_axis[i].w > 0.0)
			{
				// A line light: the point on it that lies closest to the mirrored view ray.
				const float3 R = reflect(-V, N);
				const float3 axis = dl_axis[i].xyz;
				const float along = dot(R, axis);
				toLight += axis * saturate((along * dot(R, toLight) - dot(toLight, axis)) / max(1.0 / dl_axis[i].w - along * along, 1e-3));
				// Its brightness is spread along the line: each lobe only sees the part as wide as itself (2 * sqrt(2 / power)).
				const float2 lobe = float2(0.107, 0.338);
				share = lobe / (lobe + 0.5 * rsqrt(dl_axis[i].w * dot(toLight, toLight) + 1e-6));
			}
			const float3 L = toLight * rsqrt(dot(toLight, toLight) + 1e-4);
			const float3 H = normalize(L + V);
			const float nh = saturate(dot(N, H));
			const float fh = 1.0 - saturate(dot(H, V));
			const float fresnel = 0.02 + 0.98 * fh * fh * fh * fh * fh;
			const float spec = pow(nh, 700.0) * (LIGHT_GLINT_SHARP * share.x) + pow(nh, 70.0) * (LIGHT_GLINT_BROAD * share.y);
			sum += dl_color[i].rgb * (spec * fresnel * t * saturate(dot(L, up) * 10.0));
		}
		sum *= dl_info.y * w2Wind2.w;
		sum /= 1.0 + LIGHT_GLINT_KNEE * max(sum.r, max(sum.g, sum.b));
	}
	return sum;
}

#endif // WATERLIGHTS_HLSLI
