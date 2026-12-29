/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// ShoreField.h -- the shore of a map as a texture: how far a point is from the waterline and how open the water is.
//
// Input are the height field of the terrain and the water areas (polygons with a level). The result does not depend on
// the camera, so a shore looks the same from everywhere, and it knows a lake from a sea even when the other shore is
// outside the picture. Display only.
//
// Depends on no engine header so it runs in unit tests without the game.

#pragma once

#ifndef ENGINE_SHOREFIELD_H
#define ENGINE_SHOREFIELD_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Engine
{

/// One water area: a closed polygon in world units; every point has its water level (rivers fall).
struct ShoreArea
{
	struct Point { float x, y, level; };
	std::vector<Point> points;
};

struct ShoreInput
{
	std::vector<std::uint8_t> heights;		///< one byte per grid point, row by row
	int width = 0, height = 0;				///< grid points
	int border = 0;							///< grid points before the world's origin
	float cell = 10.0f;						///< world units between grid points
	float heightScale = 1.0f;				///< world units per height step
	std::vector<ShoreArea> areas;
	float windX = 1.0f, windY = 0.0f;		///< direction the wind blows to
};

struct ShoreField
{
	int width = 0, height = 0;				///< texels
	float originX = 0.0f, originY = 0.0f;	///< world position of the corner of the first texel
	float texel = 0.0f;						///< world units per texel
	/// Four values of 16 bits per texel, row by row:
	///   0  distance to the waterline, positive on water: value / 65535 * 2 * SHORE_RANGE - SHORE_RANGE
	///   1  openness 0..1: 0 pond, 1 open sea (how far the water reaches, mean over all directions)
	///   2  wind 0..1: 0 directly behind land, 1 land upwind is farther than SHORE_LEE_RANGE
	///   3  level of the nearest water, value / 65535 * SHORE_LEVEL_RANGE
	std::vector<std::uint16_t> texels;
};

constexpr float SHORE_RANGE = 64.0f;
constexpr float SHORE_LEVEL_RANGE = 256.0f;
constexpr float SHORE_LEE_RANGE = 80.0f;
constexpr int SHORE_MAX_TEXELS = 1024;		///< edge length; finer than the grid only below it

/// FALSE without a usable height field or without a water area; `out` is then empty.
bool buildShoreField(const ShoreInput &in, ShoreField &out);

}	// namespace Engine

#endif	// ENGINE_SHOREFIELD_H
