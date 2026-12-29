/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockMantle.h -- mesh of the rock mantle: ledges, blocks and gullies over the steep parts of the height field.
//
// The height field has one point every 10 world units, so a cliff is a smooth ramp. The mantle subdivides the steep
// cells and moves the points along a direction between the terrain normal and the horizontal. It is drawn on
// top of the terrain, which stays as it is; the game logic never sees it. Around the steep parts the mantle dips below
// the terrain, so its edge is the line where the two surfaces cross.
//
// The displacement of a point depends only on its world position, the heights around it and the mask. Two tiles
// therefore compute the same position and normal on their common edge, and a tile can be built on any thread.
// ------------------------------------------------------------------------------------------------

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Engine
{

enum
{
	ROCK_MANTLE_TILE_CELLS = 16,		///< largest edge length of a tile in cells
	ROCK_MANTLE_SUBDIVISION = 8,		///< pieces per cell edge
	ROCK_MANTLE_CELL_VERTICES = (ROCK_MANTLE_SUBDIVISION + 1) * (ROCK_MANTLE_SUBDIVISION + 1),
	ROCK_MANTLE_CELL_INDICES = ROCK_MANTLE_SUBDIVISION * ROCK_MANTLE_SUBDIVISION * 6,
	ROCK_MANTLE_REACH = 4				///< grid points around a tile whose height or mask can change it
};

/// The whole map, one byte per grid point, row by row. Only read.
struct RockMantleField
{
	const std::uint8_t *heights = nullptr;
	const std::uint8_t *mask = nullptr;		///< 255 = full displacement, 0 = none; may be missing
	int width = 0;							///< grid points
	int height = 0;
	int border = 0;							///< grid point 0 lies border cells before the world origin
};

/// Texture coordinates of a map cell for its corners (0,0), (1,0), (1,1), (0,1), as the terrain tiles use them.
struct RockMantleCell
{
	float u0[4], v0[4];
	float u1[4], v1[4];
	std::uint8_t alpha[4];
	bool flip;								///< the diagonal runs from (1,0) to (0,1)
};

/// Fills the data of the cell at grid point (x, y). Called from the thread that builds the tile.
typedef void (*RockMantleCellSource)(void *user, int x, int y, RockMantleCell &cell);

struct RockMantleVertex
{
	float x, y, z;
	std::uint32_t color;					///< alpha = blend weight of the second texture; red, green = tint of the rock layer
											///< (mean 128), blue = how far the point stands out (0: in a joint)
	float u0, v0, nx, ny;					///< first texture, normal
	float u1, v1, nz, share;				///< second texture, normal, how much of the mantle is in effect (0..1)
};
static_assert(sizeof(RockMantleVertex) == 48, "vertex format of the draws");

struct RockMantleTile
{
	std::vector<RockMantleVertex> vertices;	///< ROCK_MANTLE_CELL_VERTICES per drawn cell
	int cells = 0;							///< drawn cells
	float lo[3] = {0.0f, 0.0f, 0.0f};		///< bounds, only with cells
	float hi[3] = {0.0f, 0.0f, 0.0f};
};

/// Builds the cells [firstX, firstX + cellsX) x [firstY, firstY + cellsY) of the map (grid indices). strength scales
/// the displacement (1 = tuned default).
void buildRockMantleTile(const RockMantleField &field, int firstX, int firstY, int cellsX, int cellsY, float strength,
	RockMantleCellSource source, void *user, RockMantleTile &out);

/// Indices of cells consecutive cells; the same for every tile.
void fillRockMantleIndices(std::uint16_t *indices, int cells);

/// Largest distance between a mantle point and the terrain below it at this strength.
float rockMantleReach(float strength);

} // namespace Engine
