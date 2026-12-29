/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// renderslots.h -- register slots of the D3D11 shaders, C++ side of Data/Shaders/sm4/slots.hlsli
// (same names without the RENDER_ prefix). tools/render/plaetze_pruefen.py checks both files.
//
// D3D11 has 14 constant buffer slots per stage and all are used, so some slots carry two or three
// buffers that never meet: on different stages or in passes of their own (comments). Textures and
// samplers 0..7 are the fixed-function stages; only the slots with a fixed role are named here.
#pragma once
#ifndef RENDERSLOTS_H
#define RENDERSLOTS_H

enum RenderSlot : unsigned
{
	// Constant buffers
	RENDER_SLOT_CB_FRAME			= 0,	///< all stages
	RENDER_SLOT_CB_OBJECT			= 1,	///< VS, PS
	RENDER_SLOT_CB_PIECE_VS			= 2,	///< VS, layout of the drawing piece (renderpieces.h)
	RENDER_SLOT_CB_PIECE_PS			= 3,	///< PS, layout of the drawing piece (renderpieces.h)
	RENDER_SLOT_CB_EFFECTS			= 4,	///< PS
	RENDER_SLOT_CB_SHADOW_DRAW		= 5,	///< VS, PS: shadow map pass only
	RENDER_SLOT_CB_SHADOW_APPLY		= 5,	///< PS: shadow mask pass, water with SCENE_SHADOW
	RENDER_SLOT_CB_UPSCALE			= 5,	///< PS: upscale pass only
	RENDER_SLOT_CB_TAA				= 5,	///< PS: TAA pass only
	RENDER_SLOT_CB_ROCK_RAYS		= 5,	///< PS: rays of the rock mantle and its draws
	RENDER_SLOT_CB_SKY_LIGHT		= 5,	///< PS: sky light passes only
	RENDER_SLOT_CB_SHORE_WASH		= 5,	///< PS: shore wash pass only
	RENDER_SLOT_CB_SHOCK_WAVES		= 5,	///< PS: shock wave pass only
	RENDER_SLOT_CB_TERRAIN_DETAIL	= 6,	///< PS
	RENDER_SLOT_CB_TERRAIN_ROCK		= 7,	///< PS
	RENDER_SLOT_CB_TERRAIN_LIGHTS	= 8,	///< VS
	RENDER_SLOT_CB_DYN_LIGHTS		= 8,	///< VS, PS: light pass, post-processing pass, water
	RENDER_SLOT_CB_SKIN				= 9,	///< VS
	RENDER_SLOT_CB_LYING_SNOW		= 9,	///< PS: snow on models, glitter pass
	RENDER_SLOT_CB_PARTICLE			= 10,	///< VS
	RENDER_SLOT_CB_SNOW				= 10,	///< VS, PS: falling snow only
	RENDER_SLOT_CB_SMOKE_MAP			= 10,	///< VS: smoke map pass only
	RENDER_SLOT_CB_REFLECTION		= 10,	///< PS: ray traced reflections on water
	RENDER_SLOT_CB_PARTICLE_TABLE	= 11,	///< VS
	RENDER_SLOT_CB_INSTANCES		= 12,	///< VS
	RENDER_SLOT_CB_TERRAIN_NORMAL	= 12,	///< PS
	RENDER_SLOT_CB_TERRAIN_TESS		= 13,	///< HS, DS
	RENDER_SLOT_CB_PARTICLE_LIGHTS	= 13,	///< VS

	// Textures with a fixed role
	RENDER_SLOT_T_ROCK_LIGHT		= 4,	///< terrain draws around the rock mantle: stages they do not use
	RENDER_SLOT_T_ROCK_SOIL			= 5,
	RENDER_SLOT_T_ROCK_STONE		= 6,
	RENDER_SLOT_T_ROCK_GROUND		= 7,
	RENDER_SLOT_T_SCENE_DEPTH		= 8,
	RENDER_SLOT_T_DETAIL_A			= 9,
	RENDER_SLOT_T_DETAIL_B			= 10,
	RENDER_SLOT_T_SNOW_COVER		= 9,	///< height map from above: VS of the falling snow, PS of models with lying snow
	RENDER_SLOT_T_SMOKE					= 9,	///< VS: smoke map, particles only
	RENDER_SLOT_T_SNOW_SHROUD		= 10,	///< VS: shroud, falling snow only
	RENDER_SLOT_T_SMOKE_SHADOW			= 10,	///< VS: shadow map, particles only
	RENDER_SLOT_T_TERRAIN_HEIGHT	= 11,	///< PS and VS
	RENDER_SLOT_T_SUN_MAP			= 9,	///< PS, SCENE_SHADOW (water)
	RENDER_SLOT_T_SUN_NEAR			= 10,
	RENDER_SLOT_T_SUN_TERRAIN		= 11,
	RENDER_SLOT_T_ROCK_A			= 12,
	RENDER_SLOT_T_WATER_MAP			= 12,	///< PS, water shaders and shore wash pass
	RENDER_SLOT_T_WATER_RIPPLES		= 8,	///< PS, water shaders
	RENDER_SLOT_T_ATMO_SHROUD		= 8,	///< PS, height fog, sun shafts and mist: shroud over the scene
	RENDER_SLOT_T_WAVES_SWELL		= 13,	///< PS, standing water
	RENDER_SLOT_T_WAVES_WIND		= 14,
	RENDER_SLOT_T_ROCK_B			= 13,
	RENDER_SLOT_T_CLOUDS			= 13,	///< cloud noise: VS of the particles and the snow
	RENDER_SLOT_T_RIVER_SHROUD		= 13,	///< PS, river with REFLECTION_RAYQUERY: shroud over what the rays hit
	RENDER_SLOT_T_RELIEF			= 14,
	RENDER_SLOT_T_MODEL_NORMAL		= 14,	///< PS, model draws lit per pixel
	RENDER_SLOT_T_SCENE_ALPHA		= 15,	///< destination alpha of a scene target without alpha
	RENDER_SLOT_T_REFLECTION		= 15,	///< PS, REFLECTION_RAYQUERY (water): thumbnails and ground colors
	RENDER_SLOT_T_WATER_CLOUDS		= 16,	///< PS, water shaders: cloud noise (the others are all taken there)

	// Samplers with a fixed role
	RENDER_SLOT_S_DETAIL			= 9,
	RENDER_SLOT_S_SUN_COMPARE		= 9,	///< PS, SCENE_SHADOW (water)
	RENDER_SLOT_S_ROCK				= 10,
	RENDER_SLOT_S_WATER_MAP			= 10,	///< PS, water shaders and shore wash pass
	RENDER_SLOT_S_TERRAIN_HEIGHT	= 11,
};

#endif // RENDERSLOTS_H
