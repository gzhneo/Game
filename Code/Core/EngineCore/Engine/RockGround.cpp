/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockGround.cpp -- see RockGround.h.

#include "Engine/RockGround.h"

#include <algorithm>
#include <cstddef>
#include <limits>

namespace Engine
{
namespace
{

const int STEEP_STEP = 9;			///< height difference within a cell (bytes) from which it counts as a wall
const int STRAIGHT = 2, DIAGONAL = 3;	///< path lengths of the distance maps, in half cells

bool isSoil(std::uint8_t material)
{
	return (material >= ROCK_GROUND_GRASS && material <= ROCK_GROUND_SAND) || material == ROCK_GROUND_SNOW;
}

/// Distance of every cell to the nearest seed (distance 0 on entry) and that seed, in two passes over the map.
void spread(std::vector<int> &distance, std::vector<int> &source, int width, int height)
{
	const auto take = [&](int x, int y, int dx, int dy, int length) {
		const int nx = x + dx, ny = y + dy;
		if (nx < 0 || ny < 0 || nx >= width || ny >= height)
			return;
		const std::size_t i = static_cast<std::size_t>(y * width + x), n = static_cast<std::size_t>(ny * width + nx);
		if (source[n] >= 0 && distance[n] + length < distance[i])
		{
			distance[i] = distance[n] + length;
			source[i] = source[n];
		}
	};
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			take(x, y, -1, 0, STRAIGHT);
			take(x, y, -1, -1, DIAGONAL);
			take(x, y, 0, -1, STRAIGHT);
			take(x, y, 1, -1, DIAGONAL);
		}
	for (int y = height - 1; y >= 0; --y)
		for (int x = width - 1; x >= 0; --x)
		{
			take(x, y, 1, 0, STRAIGHT);
			take(x, y, 1, 1, DIAGONAL);
			take(x, y, 0, 1, STRAIGHT);
			take(x, y, -1, 1, DIAGONAL);
		}
}

/// 3 x 3 average of the colors, so that the borders between two nearest seeds do not show as edges.
void soften(std::vector<std::uint8_t> &rgba, int width, int height)
{
	const std::vector<std::uint8_t> from = rgba;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
			for (int k = 0; k < 3; ++k)
			{
				int sum = 0;
				for (int j = -1; j <= 1; ++j)
					for (int i = -1; i <= 1; ++i)
						sum += from[static_cast<std::size_t>((std::clamp(y + j, 0, height - 1) * width + std::clamp(x + i, 0, width - 1)) * 4 + k)];
				rgba[static_cast<std::size_t>((y * width + x) * 4 + k)] = static_cast<std::uint8_t>((sum + 4) / 9);
			}
}

} // namespace

void buildRockGround(const RockGroundCell *cells, const std::uint8_t *heights, int width, int height, RockGroundMaps &out)
{
	out.ground.clear();
	out.soil.clear();
	out.stone.clear();
	if (!cells || !heights || width < 2 || height < 2)
		return;
	const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
	out.ground.assign(count * 4, 0);
	out.soil.assign(count * 4, 0);
	out.stone.assign(count * 4, 0);

	const int FAR = std::numeric_limits<int>::max() / 2;
	std::vector<int> wall(count, FAR), wallSource(count, -1), soil(count, FAR), soilSource(count, -1), stone(count, FAR), stoneSource(count, -1);
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const std::size_t i = static_cast<std::size_t>(y * width + x);
			const int cx = std::min(x, width - 2), cy = std::min(y, height - 2);
			const int own = cy * width + cx;
			const RockGroundCell &cell = cells[own];
			const std::uint8_t *h = heights + own;
			const int highest = std::max({h[0], h[1], h[width], h[width + 1]}), lowest = std::min({h[0], h[1], h[width], h[width + 1]});
			const bool steep = highest - lowest >= STEEP_STEP;
			if (steep)
			{
				wall[i] = 0;
				wallSource[i] = own;
			}
			if (!cell.known)
				continue;
			out.ground[i * 4] = cell.r;
			out.ground[i * 4 + 1] = cell.g;
			out.ground[i * 4 + 2] = cell.b;
			if (isSoil(cell.material))
			{
				soil[i] = 0;
				soilSource[i] = own;
			}
			if (cell.material == ROCK_GROUND_ROCK)
			{
				stone[i] = 0;
				stoneSource[i] = own;
			}
		}
	spread(wall, wallSource, width, height);
	spread(soil, soilSource, width, height);
	spread(stone, stoneSource, width, height);

	for (std::size_t i = 0; i < count; ++i)
	{
		const int own = std::min(static_cast<int>(i) / width, height - 2) * width + std::min(static_cast<int>(i) % width, width - 2);
		const RockGroundCell &open = cells[soilSource[i] >= 0 ? soilSource[i] : own];
		// without painted rock on the map the walls carry the color of their own ground
		const RockGroundCell &rock = cells[stoneSource[i] >= 0 ? stoneSource[i] : (wallSource[i] >= 0 ? wallSource[i] : own)];
		out.soil[i * 4] = open.r;
		out.soil[i * 4 + 1] = open.g;
		out.soil[i * 4 + 2] = open.b;
		const int reach = STRAIGHT * ROCK_GROUND_REACH;
		out.soil[i * 4 + 3] = static_cast<std::uint8_t>(wall[i] >= reach ? 0 : 255 * (reach - wall[i]) / reach);
		out.stone[i * 4] = rock.r;
		out.stone[i * 4 + 1] = rock.g;
		out.stone[i * 4 + 2] = rock.b;
		out.stone[i * 4 + 3] = soilSource[i] >= 0 ? open.material : static_cast<std::uint8_t>(0);
	}
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			int rock = 0;
			for (int j = -1; j <= 1; ++j)
				for (int i = -1; i <= 1; ++i)
					rock += stone[static_cast<std::size_t>(std::clamp(y + j, 0, height - 1) * width + std::clamp(x + i, 0, width - 1))] == 0;
			out.ground[static_cast<std::size_t>((y * width + x) * 4 + 3)] = static_cast<std::uint8_t>(rock * 255 / 9);
		}
	soften(out.soil, width, height);
	soften(out.stone, width, height);
}

} // namespace Engine
