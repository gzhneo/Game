/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// thumbnail.ps.hlsl (SM 4.0) ---------------------------------------------------------------------
//
// Draws a texture into its cell of the thumbnail atlas for the ray traced reflections (reflection.hlsli). The cells lie
// on a grid of THUMBNAIL_EDGE pixels, so the position alone gives the coordinate; one draw per mip level of the atlas.
// ------------------------------------------------------------------------------------------------

#ifndef THUMBNAIL_EDGE
#define THUMBNAIL_EDGE 128
#endif

Texture2D    source       : register(t0);
SamplerState samp_linear  : register(s0);

float4 main(float4 pos : SV_Position) : SV_Target
{
	uint width, height, levels;
	source.GetDimensions(0, width, height, levels);
	const float level = max(log2((float)max(width, height) / (float)THUMBNAIL_EDGE), 0.0);
	return source.SampleLevel(samp_linear, frac(pos.xy / (float)THUMBNAIL_EDGE), level);
}
