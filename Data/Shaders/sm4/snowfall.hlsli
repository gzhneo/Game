/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowfall.hlsli ---------------------------------------------------------------------------------
//
// Constants and interpolants of the falling snow (snowfall.vs.hlsl, snowfall.ps.hlsl). The C++ side is FFPSnowCB in
// WW3D2/rendercb.h; the layers come from Snow_Field_Constants (WW3D2/snowfield.h).
// ------------------------------------------------------------------------------------------------

#ifndef SNOWFALL_HLSLI
#define SNOWFALL_HLSLI

#include "slots.hlsli"
#define SN_LIGHT_MAX 16
cbuffer cbSnow : register(SLOT_CB_SNOW)
{
	row_major float4x4	sn_viewProj;
	float4				sn_right;		///< xyz camera right (world), w pixels per world unit at distance 1
	float4				sn_up;			///< xyz camera up (world), w 1 = dynamic lights (cbTerrainLights bound)
	float4				sn_layer[3];	///< x flakes up to this layer, y width of the box, z height, w flake size
	float4				sn_center[3];	///< xyz center of the box (world), w opacity
	float4				sn_look[3];		///< x distance where the flakes appear, y 1/transition, z edge sharpness, w swirl
	float4				sn_phase[12];	///< xyz offset of the pattern per layer and class (share of the box)
	float4				sn_swirl;		///< angles
	float4				sn_ambient;		///< rgb light from all around
	float4				sn_sun;			///< rgb sun light on a flake, the clouds take it away
	float4				sn_cloud[3];	///< cloud field: sun, shape, drift (cloudfield.hlsli), sun.w = 0: none
	float4				sn_cover;		///< map of what lies above: xy world origin, z 1/edge length (world), w texels per edge, 0 = none
	float4				sn_coverRange;	///< x world height at depth 0, y height of the depth range, z sheltered depth below a cover
	float4				sn_shroud;		///< shroud texture: xy texels per world unit, zw offset (texels)
	float4				sn_flags;		///< x 1 = shroud bound, y 1/fade distance in front of the scene (0 = no depth copy), z entries of sn_light, w 1 = they replace the light pulses
	float4				sn_light[SN_LIGHT_MAX];			///< xyz world position, w radius
	float4				sn_lightColor[SN_LIGHT_MAX];	///< rgb color times intensity
	float4				sn_lightAxis[SN_LIGHT_MAX];		///< xyz to the other end of a line light, w 1 / length squared (0 = point)
};

struct SN_OUT
{
	float4	pos   : SV_Position;
	float4	color : COLOR0;			///< light on the flake, opacity
	float4	shape : TEXCOORD0;		///< xy -1..1 over the quad, z edge sharpness, w distance along the view axis
};

#endif // SNOWFALL_HLSLI
