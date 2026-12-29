/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RockMantle.cpp -- see RockMantle.h.

#include "Engine/RockMantle.h"

#include <algorithm>
#include <cmath>

namespace Engine
{
namespace
{

const float CELL_SIZE = 10.0f;				///< world units per cell
const float HEIGHT_SCALE = 0.625f;			///< world units per height value
const int CLIFF_STEP = 16;					///< height difference within a cell from which nothing can drive over it (9.8 world units)
const float FINE_STEP = CELL_SIZE / static_cast<float>(ROCK_MANTLE_SUBDIVISION);
const float PASSABLE_SHARE = 0.35f;			///< displacement where units can drive
const float SLOPE_BEGIN = 0.10f;			///< slope (1 - n.z) where the mantle starts and where it has its full strength
const float SLOPE_FULL = 0.30f;
const float SLOPE_JITTER = 0.14f;			///< irregular edge
const float SLOPE_NEVER = SLOPE_BEGIN - 0.5f * SLOPE_JITTER;	///< no mantle below, whatever the noise says
const float LEDGE_HEIGHT = 13.0f;			///< thickness of the rock layers
const float DIP = 0.9f;						///< depth below the terrain outside the steep parts
const float SOFT_LIMIT = 6.0f;				///< larger displacements are compressed
const float HARD_LIMIT = 9.0f;
const float SPIKE_LIMIT = 0.8f;				///< a point may leave the range of its neighbors by this much

struct Vec
{
	float x, y, z;
};
inline Vec operator+(Vec a, Vec b) { return Vec{a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return Vec{a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float s) { return Vec{a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return Vec{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec normalized(Vec a)
{
	const float length = std::sqrt(dot(a, a));
	return (length > 1e-6f) ? a * (1.0f / length) : Vec{0.0f, 0.0f, 1.0f};
}
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth(float from, float to, float v)
{
	const float t = std::clamp((v - from) / (to - from), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

/// Pseudo random number 0..1 of a lattice point.
inline float lattice(int x, int y, int z)
{
	std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u +
		static_cast<std::uint32_t>(z) * 2147483647u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return static_cast<float>(h & 0xFFFFFFu) / 16777216.0f;
}

float valueNoise(Vec p)
{
	const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
	const int x = static_cast<int>(fx), y = static_cast<int>(fy), z = static_cast<int>(fz);
	const float a = smooth(0.0f, 1.0f, p.x - fx), b = smooth(0.0f, 1.0f, p.y - fy), c = smooth(0.0f, 1.0f, p.z - fz);
	const float low = mix(mix(lattice(x, y, z), lattice(x + 1, y, z), a), mix(lattice(x, y + 1, z), lattice(x + 1, y + 1, z), a), b);
	const float high = mix(mix(lattice(x, y, z + 1), lattice(x + 1, y, z + 1), a),
		mix(lattice(x, y + 1, z + 1), lattice(x + 1, y + 1, z + 1), a), b);
	return mix(low, high, c);
}

/// Sum of octaves, normalized to 0..1.
float fractalNoise(Vec p, int octaves)
{
	float sum = 0.0f, weight = 0.5f, total = 0.0f;
	for (int i = 0; i < octaves; ++i)
	{
		sum += weight * valueNoise(p);
		total += weight;
		weight *= 0.5f;
		p = p * 2.03f + Vec{17.1f, 3.7f, 9.2f};
	}
	return sum / total;
}

/// Broken blocks: every cell of a random cell pattern has its own height and tilt. crack = 0 on the joints.
float blockNoise(Vec p, float &crack)
{
	const int x = static_cast<int>(std::floor(p.x)), y = static_cast<int>(std::floor(p.y)), z = static_cast<int>(std::floor(p.z));
	float nearest = 9.0f, second = 9.0f;
	Vec toCenter = {0.0f, 0.0f, 0.0f};
	int bx = 0, by = 0, bz = 0;
	for (int k = z - 1; k <= z + 1; ++k)
		for (int j = y - 1; j <= y + 1; ++j)
			for (int i = x - 1; i <= x + 1; ++i)
			{
				const Vec center = {static_cast<float>(i) + lattice(i, j, k), static_cast<float>(j) + lattice(i + 71, j, k),
					static_cast<float>(k) + lattice(i, j + 37, k)};
				const Vec d = center - p;
				const float distance = dot(d, d);
				if (distance < nearest)
				{
					second = nearest;
					nearest = distance;
					toCenter = d;
					bx = i;
					by = j;
					bz = k;
				}
				else if (distance < second)
					second = distance;
			}
	crack = std::sqrt(second) - std::sqrt(nearest);
	const Vec tilt = {lattice(bx, by, bz + 5) - 0.5f, lattice(bx, by + 5, bz) - 0.5f, lattice(bx + 5, by, bz) - 0.5f};
	return lattice(bx + 9, by + 9, bz + 9) + 0.9f * dot(tilt, toCenter);
}

struct Rock
{
	float offset;			///< displacement at full strength
	float tint[2];			///< color of the layer, 0..1
	float exposure;			///< 0 in a joint or a hollow, 1 on what stands out
};

/// The full strength rock at p. spacing = distance of the mesh points on the surface: shapes the mesh cannot carry fade
/// out, they would only leave single points standing out.
Rock rockShape(Vec p, float spacing)
{
	Rock rock;
	const Vec q = p + Vec{fractalNoise(p * (1.0f / 30.0f), 3) - 0.5f,
		fractalNoise(p * (1.0f / 30.0f) + Vec{50.0f, 0.0f, 0.0f}, 3) - 0.5f, 0.0f} * 14.0f;
	// gullies run down the slope
	const float gully = fractalNoise(Vec{q.x / 26.0f, q.y / 26.0f, q.z / 95.0f}, 3);
	// layers of different hardness, slightly bent
	const float z = p.z + 10.0f * (fractalNoise(Vec{p.x / 70.0f, p.y / 70.0f, 0.0f}, 2) - 0.5f) +
		3.0f * (fractalNoise(p * (1.0f / 12.0f), 2) - 0.5f);
	const float layer = std::floor(z / LEDGE_HEIGHT);
	const float within = z / LEDGE_HEIGHT - layer;
	const int index = static_cast<int>(layer);
	const float next = smooth(0.80f, 1.0f, within);
	const float bench = mix(lattice(index, 3, 1), lattice(index + 1, 3, 1), next);
	rock.tint[0] = bench;
	rock.tint[1] = mix(lattice(index, 8, 2), lattice(index + 1, 8, 2), next);
	float joint = 1.0f;
	const float lip = smooth(0.0f, 0.12f, within) * (1.0f - 0.55f * within);
	float d = 5.0f * (gully - 0.35f) + (2.6f * bench + 1.3f * lip) * (1.0f - 0.6f * smooth(6.0f, 13.0f, spacing));
	const float large = 1.0f - smooth(7.0f, 14.0f, spacing);
	if (large > 0.0f)
	{
		float crack;
		const float block = blockNoise(Vec{q.x / 17.0f, q.y / 17.0f, z / LEDGE_HEIGHT * 0.9f}, crack);
		d += large * (3.6f * (block - 0.3f) - 1.5f * (1.0f - smooth(0.0f, 0.10f, crack)));
		joint = std::min(joint, mix(1.0f, smooth(0.0f, 0.16f, crack), large));
	}
	const float small = 1.0f - smooth(3.0f, 6.0f, spacing);
	if (small > 0.0f)
	{
		float crack;
		const float block = blockNoise(q * (1.0f / 6.5f), crack);
		d += small * (1.3f * (block - 0.4f) - 0.5f * (1.0f - smooth(0.0f, 0.10f, crack)) +
			1.6f * (fractalNoise(q * (1.0f / 5.0f), 2) - 0.5f));
		joint = std::min(joint, mix(1.0f, 0.4f + 0.6f * smooth(0.0f, 0.16f, crack), small));
	}
	d = std::max(d + 1.7f, 0.1f);
	if (d > SOFT_LIMIT)
		d = std::min(SOFT_LIMIT + (d - SOFT_LIMIT) * 0.5f, HARD_LIMIT);
	rock.offset = d;
	rock.exposure = std::clamp(d / 5.0f, 0.0f, 1.0f) * joint;
	return rock;
}

struct Point
{
	Vec base;			///< on the terrain
	Vec direction;		///< of the displacement
	float offset;
	float share;
	std::uint32_t look;		///< RockMantleVertex::color without alpha
};

inline std::uint32_t toByte(float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

class TileBuilder
{
public:
	TileBuilder(const RockMantleField &field, int firstX, int firstY, int cellsX, int cellsY, float strength,
		RockMantleCellSource source, void *user)
		: m_field(field), m_firstX(firstX), m_firstY(firstY), m_cellsX(cellsX), m_cellsY(cellsY), m_strength(strength),
		  m_source(source), m_user(user),
		  m_columns(cellsX * SUB + 1 + 2 * RING), m_rows(cellsY * SUB + 1 + 2 * RING)
	{
	}

	void build(RockMantleTile &out);

private:
	enum { SUB = ROCK_MANTLE_SUBDIVISION, RING = 2 };	///< fine points around the tile: neighbors for spikes and normals

	struct GridPoint
	{
		float z;
		float slopeX, slopeY;		///< height change per world unit, central differences like the terrain shaders
		float weight;				///< mask times the share of passable ground
	};

	int height(int x, int y) const
	{
		x = std::clamp(x, 0, m_field.width - 1);
		y = std::clamp(y, 0, m_field.height - 1);
		return m_field.heights[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_field.width) + static_cast<std::size_t>(x)];
	}
	bool isCliff(int x, int y) const
	{
		const int a = height(x, y), b = height(x + 1, y), c = height(x, y + 1), d = height(x + 1, y + 1);
		return std::max({a, b, c, d}) - std::min({a, b, c, d}) >= CLIFF_STEP;
	}
	const GridPoint &grid(int x, int y) const { return m_grid[static_cast<std::size_t>((y - m_gridY) * m_gridColumns + (x - m_gridX))]; }
	Point &point(int column, int row) { return m_points[static_cast<std::size_t>((row + RING) * m_columns + column + RING)]; }
	Vec &moved(int column, int row) { return m_moved[static_cast<std::size_t>((row + RING) * m_columns + column + RING)]; }

	bool readGrid();				///< false: nothing steep in reach
	bool canBeSteep(int x, int y) const;
	void makePoint(int column, int row);

	const RockMantleField &m_field;
	const int m_firstX, m_firstY, m_cellsX, m_cellsY;
	const float m_strength;
	const RockMantleCellSource m_source;
	void *const m_user;
	const int m_columns, m_rows;
	int m_gridX = 0, m_gridY = 0, m_gridColumns = 0, m_gridRows = 0;
	std::vector<GridPoint> m_grid;
	std::vector<Point> m_points;
	std::vector<Vec> m_moved;
};

bool TileBuilder::readGrid()
{
	m_gridX = m_firstX - 1;
	m_gridY = m_firstY - 1;
	m_gridColumns = m_cellsX + 4;
	m_gridRows = m_cellsY + 4;
	m_grid.resize(static_cast<std::size_t>(m_gridColumns) * static_cast<std::size_t>(m_gridRows));
	const float limit = 1.0f / ((1.0f - SLOPE_NEVER) * (1.0f - SLOPE_NEVER)) - 1.0f;
	bool steep = false;
	for (int row = 0; row < m_gridRows; ++row)
		for (int column = 0; column < m_gridColumns; ++column)
		{
			const int x = m_gridX + column, y = m_gridY + row;
			GridPoint &g = m_grid[static_cast<std::size_t>(row * m_gridColumns + column)];
			const float toSlope = HEIGHT_SCALE / (2.0f * CELL_SIZE);
			g.z = static_cast<float>(height(x, y)) * HEIGHT_SCALE;
			g.slopeX = static_cast<float>(height(x + 1, y) - height(x - 1, y)) * toSlope;
			g.slopeY = static_cast<float>(height(x, y + 1) - height(x, y - 1)) * toSlope;
			const bool cliff = isCliff(x, y) || isCliff(x - 1, y) || isCliff(x, y - 1) || isCliff(x - 1, y - 1);
			g.weight = cliff ? 1.0f : PASSABLE_SHARE;
			if (m_field.mask)
			{
				const int mx = std::clamp(x, 0, m_field.width - 1), my = std::clamp(y, 0, m_field.height - 1);
				g.weight *= static_cast<float>(m_field.mask[static_cast<std::size_t>(my) * static_cast<std::size_t>(m_field.width) +
					static_cast<std::size_t>(mx)]) / 255.0f;
			}
			if (g.weight > 0.0f && g.slopeX * g.slopeX + g.slopeY * g.slopeY > limit)
				steep = true;
		}
	return steep;
}

/// The slope between the grid points is interpolated, so it is largest at one of the corners.
bool TileBuilder::canBeSteep(int x, int y) const
{
	const float limit = 1.0f / ((1.0f - SLOPE_NEVER) * (1.0f - SLOPE_NEVER)) - 1.0f;
	float largest = 0.0f, weight = 0.0f;
	for (int k = 0; k < 4; ++k)
	{
		const GridPoint &g = grid(x + (k & 1), y + (k >> 1));
		largest = std::max(largest, g.slopeX * g.slopeX + g.slopeY * g.slopeY);
		weight = std::max(weight, g.weight);
	}
	return weight > 0.0f && largest > limit;
}

void TileBuilder::makePoint(int column, int row)
{
	// Every point belongs to the cell to its upper right, also on the edge of a tile: neighbors compute the same.
	const int fineX = m_firstX * SUB + column, fineY = m_firstY * SUB + row;
	const int x = (fineX >= 0) ? fineX / SUB : -((-fineX + SUB - 1) / SUB);
	const int y = (fineY >= 0) ? fineY / SUB : -((-fineY + SUB - 1) / SUB);
	const float toCell = 1.0f / static_cast<float>(SUB);
	const float fx = static_cast<float>(fineX - x * SUB) * toCell, fy = static_cast<float>(fineY - y * SUB) * toCell;
	const GridPoint &a = grid(x, y), &b = grid(x + 1, y), &c = grid(x + 1, y + 1), &d = grid(x, y + 1);

	Point &p = point(column, row);
	p.base.x = (static_cast<float>(fineX) - static_cast<float>(m_field.border * SUB)) * FINE_STEP;
	p.base.y = (static_cast<float>(fineY) - static_cast<float>(m_field.border * SUB)) * FINE_STEP;
	const bool steep = canBeSteep(x, y);
	bool flip = false;
	if (steep && fx > 0.0f && fy > 0.0f && x >= 0 && y >= 0 && x < m_field.width - 1 && y < m_field.height - 1)
	{
		RockMantleCell cell;
		m_source(m_user, x, y, cell);
		flip = cell.flip;
	}
	if (flip)
		p.base.z = (fx + fy <= 1.0f) ? a.z + (b.z - a.z) * fx + (d.z - a.z) * fy : c.z + (d.z - c.z) * (1.0f - fx) + (b.z - c.z) * (1.0f - fy);
	else
		p.base.z = (fy <= fx) ? a.z + (b.z - a.z) * fx + (c.z - b.z) * fy : a.z + (d.z - a.z) * fy + (c.z - d.z) * fx;

	const float slopeX = mix(mix(a.slopeX, b.slopeX, fx), mix(d.slopeX, c.slopeX, fx), fy);
	const float slopeY = mix(mix(a.slopeY, b.slopeY, fx), mix(d.slopeY, c.slopeY, fx), fy);
	const Vec normal = normalized(Vec{-slopeX, -slopeY, 1.0f});
	p.direction = normalized(Vec{normal.x, normal.y, normal.z * 0.55f});
	p.share = 0.0f;
	p.offset = -DIP;
	p.look = 0x008080FFu;
	if (!steep)
		return;
	const float weight = mix(mix(a.weight, b.weight, fx), mix(d.weight, c.weight, fx), fy);
	const float jitter = fractalNoise(p.base * (1.0f / 18.0f), 3) - 0.5f;
	const float slope = smooth(SLOPE_BEGIN, SLOPE_FULL, 1.0f - normal.z + jitter * SLOPE_JITTER);
	// the mask lowers the mantle below the ground, the passable share only flattens it
	const float open = std::min(weight / PASSABLE_SHARE, 1.0f);
	p.share = slope * open;
	if (p.share <= 0.0f)
		return;
	const float rise = std::pow(p.share, 1.6f) * std::max(weight, PASSABLE_SHARE * open);
	const Rock rock = rockShape(p.base, FINE_STEP / std::max(normal.z, 0.15f));
	p.offset = rock.offset * rise * m_strength - DIP * (1.0f - smooth(0.0f, 0.25f, p.share));
	p.look = (toByte(rock.tint[0]) << 16) | (toByte(rock.tint[1]) << 8) | toByte(rock.exposure);
}

void TileBuilder::build(RockMantleTile &out)
{
	out.vertices.clear();
	out.cells = 0;
	if (!m_field.heights || m_field.width < 2 || m_field.height < 2 || m_cellsX <= 0 || m_cellsY <= 0 || !readGrid())
		return;

	m_points.resize(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_rows));
	m_moved.resize(m_points.size());
	for (int row = -RING; row < m_rows - RING; ++row)
		for (int column = -RING; column < m_columns - RING; ++column)
			makePoint(column, row);

	// One ring less: a displacement outside the range of the four neighbors would stand out as a spike.
	for (int row = 1 - RING; row < m_rows - RING - 1; ++row)
		for (int column = 1 - RING; column < m_columns - RING - 1; ++column)
		{
			const Point &p = point(column, row);
			const float left = point(column - 1, row).offset, right = point(column + 1, row).offset;
			const float below = point(column, row - 1).offset, above = point(column, row + 1).offset;
			const float lowest = std::min(std::min(left, right), std::min(below, above));
			const float highest = std::max(std::max(left, right), std::max(below, above));
			moved(column, row) = p.base + p.direction * std::clamp(p.offset, lowest - SPIKE_LIMIT, highest + SPIKE_LIMIT);
		}

	for (int cellY = 0; cellY < m_cellsY; ++cellY)
		for (int cellX = 0; cellX < m_cellsX; ++cellX)
		{
			const int x = m_firstX + cellX, y = m_firstY + cellY;
			if (x < 0 || y < 0 || x >= m_field.width - 1 || y >= m_field.height - 1)
				continue;
			bool above = false;
			for (int row = 0; row <= SUB && !above; ++row)
				for (int column = 0; column <= SUB && !above; ++column)
					above = point(cellX * SUB + column, cellY * SUB + row).share > 0.0f;
			if (!above)
				continue;		// everything below the terrain

			RockMantleCell cell;
			m_source(m_user, x, y, cell);
			for (int b = 0; b <= SUB; ++b)
				for (int a = 0; a <= SUB; ++a)
				{
					// A flipped cell is turned by a quarter, which turns the diagonals and keeps the winding.
					const int column = cell.flip ? SUB - b : a;
					const int row = cell.flip ? a : b;
					const float fx = static_cast<float>(column) / static_cast<float>(SUB), fy = static_cast<float>(row) / static_cast<float>(SUB);
					float w[4];
					if (cell.flip)
					{
						if (fx + fy <= 1.0f) { w[0] = 1.0f - fx - fy; w[1] = fx; w[2] = 0.0f; w[3] = fy; }
						else { w[0] = 0.0f; w[1] = 1.0f - fy; w[2] = fx + fy - 1.0f; w[3] = 1.0f - fx; }
					}
					else
					{
						if (fy <= fx) { w[0] = 1.0f - fx; w[1] = fx - fy; w[2] = fy; w[3] = 0.0f; }
						else { w[0] = 1.0f - fy; w[1] = 0.0f; w[2] = fx; w[3] = fy - fx; }
					}
					const int c = cellX * SUB + column, r = cellY * SUB + row;
					const Vec position = moved(c, r);
					const Vec normal = normalized(cross(moved(c + 1, r) - moved(c - 1, r), moved(c, r + 1) - moved(c, r - 1)));
					RockMantleVertex v;
					v.x = position.x;
					v.y = position.y;
					v.z = position.z;
					v.nx = normal.x;
					v.ny = normal.y;
					v.nz = normal.z;
					v.share = point(c, r).share;
					v.u0 = v.v0 = v.u1 = v.v1 = 0.0f;
					float alpha = 0.0f;
					for (int k = 0; k < 4; ++k)
					{
						v.u0 += w[k] * cell.u0[k];
						v.v0 += w[k] * cell.v0[k];
						v.u1 += w[k] * cell.u1[k];
						v.v1 += w[k] * cell.v1[k];
						alpha += w[k] * static_cast<float>(cell.alpha[k]);
					}
					v.color = (static_cast<std::uint32_t>(std::clamp(alpha + 0.5f, 0.0f, 255.0f)) << 24) | point(c, r).look;
					const float xyz[3] = {v.x, v.y, v.z};
					for (int k = 0; k < 3; ++k)
					{
						const bool first = out.vertices.empty();
						out.lo[k] = first ? xyz[k] : std::min(out.lo[k], xyz[k]);
						out.hi[k] = first ? xyz[k] : std::max(out.hi[k], xyz[k]);
					}
					out.vertices.push_back(v);
				}
			++out.cells;
		}
}

} // namespace

void buildRockMantleTile(const RockMantleField &field, int firstX, int firstY, int cellsX, int cellsY, float strength,
	RockMantleCellSource source, void *user, RockMantleTile &out)
{
	TileBuilder(field, firstX, firstY, std::min<int>(cellsX, ROCK_MANTLE_TILE_CELLS), std::min<int>(cellsY, ROCK_MANTLE_TILE_CELLS),
		strength, source, user).build(out);
}

void fillRockMantleIndices(std::uint16_t *indices, int cells)
{
	const int side = ROCK_MANTLE_SUBDIVISION + 1;
	for (int cell = 0; cell < cells; ++cell)
		for (int b = 0; b < ROCK_MANTLE_SUBDIVISION; ++b)
			for (int a = 0; a < ROCK_MANTLE_SUBDIVISION; ++a)
			{
				// the two triangles of a terrain cell (HeightMapRenderObjClass): corners 0, 2, 3 and 0, 1, 2
				const int corner = cell * ROCK_MANTLE_CELL_VERTICES + b * side + a;
				const int order[6] = {corner, corner + side + 1, corner + side, corner, corner + 1, corner + side + 1};
				for (int k = 0; k < 6; ++k)
					*indices++ = static_cast<std::uint16_t>(order[k]);
			}
}

float rockMantleReach(float strength)
{
	return HARD_LIMIT * std::max(strength, 0.0f) + DIP;
}

} // namespace Engine
