/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// teamcolor.hlsli --------------------------------------------------------------------------------
//
// Team colour of a ZHCA texture: a texel that is not fully opaque takes the side's hue, its saturation is scaled by
// the side's, its value stays; every texel becomes opaque. The same rule as W3DAssetManager's CPU recolouring
// (RGB_To_HSV / HSV_To_RGB of colorspace.h), applied after filtering.
//   hue in degrees (-1: grey), saturation 0..1
// ------------------------------------------------------------------------------------------------

#ifndef TEAMCOLOR_HLSLI
#define TEAMCOLOR_HLSLI

float4 Team_Color(float4 tex, float hue, float saturation)
{
	if (tex.a < 1.0) {
		const float v = max(tex.r, max(tex.g, tex.b));
		const float s = ((v != 0.0) ? (v - min(tex.r, min(tex.g, tex.b))) / v : 0.0) * saturation;
		if (s == 0.0 || hue < 0.0) {
			tex.rgb = v;
		} else {
			const float h = ((hue >= 360.0) ? 0.0 : hue) / 60.0;
			const float k = floor(h);
			const float f = h - k;
			const float p = v * (1.0 - s);
			const float q = v * (1.0 - s * f);
			const float t = v * (1.0 - s * (1.0 - f));
			tex.rgb = (k < 1.0) ? float3(v, t, p) : (k < 2.0) ? float3(q, v, p) : (k < 3.0) ? float3(p, v, t)
					: (k < 4.0) ? float3(p, q, v) : (k < 5.0) ? float3(t, p, v) : float3(v, p, q);
		}
	}
	tex.a = 1.0;
	return tex;
}

#endif // TEAMCOLOR_HLSLI
