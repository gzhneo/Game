/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowfall.ps.hlsl -------------------------------------------------------------------------------
//
// One flake of the falling snow: a round spot with a soft edge, fading out where it dips into the scene. The color is
// premultiplied with the opacity.
// ------------------------------------------------------------------------------------------------

#include "snowfall.hlsli"
#include "effects.hlsli"

Texture2D<float> sn_tDepth : register(SLOT_T_SCENE_DEPTH);

float4 main(SN_OUT i) : SV_Target
{
	const float edge = saturate((1.0 - length(i.shape.xy)) * i.shape.z);
	float alpha = i.color.a * edge * edge * (3.0 - 2.0 * edge);
	if (sn_flags.y > 0.0) {
		const float scene_w = Depth_To_W(sn_tDepth.Load(int3(int2(i.pos.xy), 0)), e_depthRange, e_projB);
		alpha *= saturate((scene_w - i.shape.w) * sn_flags.y);
	}
	return float4(i.color.rgb * alpha, alpha);
}
