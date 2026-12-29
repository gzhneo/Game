/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockGround.h -- what lies around the rock: maps with one texel per map cell for the material of the mountains.
//
// The rock mantle and the ground at its foot need to know what grows or lies next to a wall: grass, sand or snow on the
// ledges, and stones of the wall on the ground below it. Both come from the nearest cell of that kind. The rays that light
// the rock need the color of the ground they hit.
// ------------------------------------------------------------------------------------------------

#pragma once

#include <cstdint>
#include <vector>

namespace Engine
{

/// Ground materials of the terrain detail layer, 0 = unknown.
enum RockGroundMaterial
{
	ROCK_GROUND_UNKNOWN = 0, ROCK_GROUND_GRASS = 1, ROCK_GROUND_DRY_GRASS = 2, ROCK_GROUND_EARTH = 3, ROCK_GROUND_GRAVEL = 4,
	ROCK_GROUND_SAND = 5, ROCK_GROUND_ROCK = 6, ROCK_GROUND_SNOW = 7, ROCK_GROUND_PAVED = 8
};

/// Mean color and material of the texture painted on a map cell.
struct RockGroundCell
{
	std::uint8_t r = 0, g = 0, b = 0;
	std::uint8_t material = ROCK_GROUND_UNKNOWN;
	bool known = false;						///< the color is known
};

struct RockGroundMaps
{
	std::vector<std::uint8_t> ground;		///< RGBA per cell: color, a = share of cells painted with rock around it (3 x 3)
	std::vector<std::uint8_t> soil;			///< color of the nearest open ground (grass, earth, sand, snow), a = closeness of a wall
	std::vector<std::uint8_t> stone;		///< color of the nearest rock, a = material of the nearest open ground (0: none on the map)
};

/// cells and heights have width x height entries (heights: grid points; the last row and column of cells do not exist and
/// repeat their neighbors). The closeness of a wall is 255 on steep cells and falls to 0 over ROCK_GROUND_REACH cells.
enum { ROCK_GROUND_REACH = 5 };
void buildRockGround(const RockGroundCell *cells, const std::uint8_t *heights, int width, int height, RockGroundMaps &out);

} // namespace Engine
