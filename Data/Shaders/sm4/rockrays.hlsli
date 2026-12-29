/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// rockrays.hlsli ---------------------------------------------------------------------------------
//
// Constants of the ray traced light on the rock mantle, for the ray pass (rockrays.ps.hlsl) and the draws of the mantle
// (terrainpixellight.hlsli, MANTLE_LIGHT). The C++ counterpart is FFPRockRaysCB in WW3D2/rendercb.h.
// ------------------------------------------------------------------------------------------------

#ifndef ROCKRAYS_HLSLI
#define ROCKRAYS_HLSLI

#include "slots.hlsli"
cbuffer cbRockRays : register(SLOT_CB_ROCK_RAYS)
{
	row_major float4x4	rr_viewToWorld;		///< camera space -> world
	float4				rr_sun;				///< xyz direction to the sun (world), w ray length
	float4				rr_coneU;			///< xyz one axis of the sun's cone (as long as its radius), w hemisphere rays per pixel
	float4				rr_coneV;			///< xyz the other axis, w shift of the pattern (0..1)
	float4				rr_sunColor;		///< rgb sun light, w length of the hemisphere rays
	float4				rr_ambient;			///< rgb ambient light, w its share on the ground that is hit
	float4				rr_gain;			///< x sky light, y light from the ground, z/w start of a ray (world, share of the distance)
	float4				rr_map;				///< x 1/width, y 1/height of the map, z border (cells), w 1/cell
	float4				rr_edge;			///< rgb what a full shadow takes away, w share of terrain shadows on the terrain
	float4				rr_height;			///< x world height per value 1 of the height field
};

#endif // ROCKRAYS_HLSLI
