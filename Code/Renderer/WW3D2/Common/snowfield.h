/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// snowfield.h ------------------------------------------------------------------------------------
//
// Numbers of the falling snow that the vertex shader builds (snowfall.vs.hlsl), without any device.
//
// The flakes fill three boxes around the view: a wide one down to the ground, a middle one and a small one right in front
// of the camera with large, blurred flakes. Every flake has a fixed place in a pattern that repeats with the size of its
// box; the box only selects which repetition is seen. So the flakes stay where they are in the world while the camera
// moves. Falling and wind move the whole pattern, in four classes of light and heavy flakes.
// ------------------------------------------------------------------------------------------------
#pragma once
#ifndef SNOWFIELD_H
#define SNOWFIELD_H

enum { SNOW_LAYERS = 3, SNOW_CLASSES = 4 };

struct SnowFieldConstants
{
	float	layer[SNOW_LAYERS][4];		///< x flakes up to and including this layer, y width of the box, z height, w flake size (world)
	float	center[SNOW_LAYERS][4];		///< xyz center of the box (world), w opacity
	float	look[SNOW_LAYERS][4];		///< x distance where the flakes appear, y 1/transition, z edge sharpness, w swirl (world)
	float	phase[SNOW_LAYERS * SNOW_CLASSES][4];	///< xyz offset of the pattern, share of the box 0..1
	float	swirl[4];					///< angles of the swirl (0..2 pi)
	unsigned	flakes;					///< all layers together
};

struct SnowFieldInput
{
	float		camera[3];				///< world
	float		forward[3];				///< view direction, normalized
	unsigned	milliseconds;			///< scene clock
	float		strength;				///< setting 0..2
	float		density;				///< of the map, 1 = usual
	float		velocity;				///< of the map, world units per second
	float		swirl;					///< of the map, world units
};

void Snow_Field_Constants(const SnowFieldInput& in, SnowFieldConstants& out);

/// Way of the wind since the start of the clock (world units): steady with gusts, never against its direction.
double Snow_Wind_Way(double seconds);

/// Center of the wide box; the map of what lies above the ground is laid around it.
void Snow_Wide_Center(const float (&camera)[3], const float (&forward)[3], float (&center)[3]);

const float SNOW_WIDE_BOX = 1024.0f;

#endif // SNOWFIELD_H
