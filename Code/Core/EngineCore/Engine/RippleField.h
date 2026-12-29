/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RippleField.h -- waves that something makes on the water: the wake of a hull, the ring of an impact.
//
// A square of water around a point of interest is stepped through time. Long waves run faster than short ones as on deep
// water, so a moving hull draws the V of a ship by itself. A second channel holds the foam a hull leaves behind.
// Display only.
//
// Depends on no engine header so it runs in unit tests without the game.

#pragma once

#ifndef ENGINE_RIPPLEFIELD_H
#define ENGINE_RIPPLEFIELD_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Engine
{

constexpr int RIPPLE_SIZE = 384;				///< cells along the edge
constexpr float RIPPLE_CELL = 2.0f;				///< world units per cell
constexpr float RIPPLE_STEP = 1.0f / 30.0f;		///< seconds per step
constexpr float RIPPLE_SLOPE_RANGE = 1.0f;		///< stored slopes span +-1

/// Where a hull is: center, direction of its length (length 1).
struct RipplePose
{
	float x, y;
	float dirX, dirY;
};

/// A hull that moves from one pose to another during a step.
struct RippleHull
{
	RipplePose from, to;
	float halfLength, halfWidth;
	float push;									///< height of the water it pushes aside
	float foam;									///< foam it leaves, 0..1
};

/// Something that hits the water once.
struct RippleImpact
{
	float x, y;
	float radius;
	float height;								///< depth of the crater
};

class RippleField
{
public:
	RippleField();

	/// Flat water around a point.
	void clear(float x, float y);
	/// Moves the square after a point of interest; what stays inside keeps its place in the world.
	void follow(float x, float y);
	void hit(const RippleImpact &impact);
	/// One step of RIPPLE_STEP. part/parts: which piece of the way of the hulls belongs to it.
	void step(const std::vector<RippleHull> &hulls, int part, int parts);
	bool still() const { return m_still; }

	/// Four values of 16 bits per cell, row by row: slope along x and y (65535 = +RIPPLE_SLOPE_RANGE), foam, height
	/// (+-4). fraction: 0 the state before the last step, 1 after it. Fades to flat at the border.
	void write(float fraction, std::vector<std::uint16_t> &texels) const;

	float originX() const { return static_cast<float>(m_cellX) * RIPPLE_CELL; }	///< world position of the corner
	float originY() const { return static_cast<float>(m_cellY) * RIPPLE_CELL; }
	static constexpr float extent() { return static_cast<float>(RIPPLE_SIZE) * RIPPLE_CELL; }

	enum { REACH = 6 };							///< cells the restoring force looks around

private:
	void pushHull(const RippleHull &hull, const RipplePose &from, const RipplePose &to, float moved);
	void move(std::vector<float> &values, int dx, int dy) const;
	void markRows(int first, int last);

	int m_cellX, m_cellY;						///< of the corner, in cells of the world
	bool m_still;
	std::vector<float> m_height, m_before, m_next, m_foam, m_foamNext;
	std::vector<unsigned char> m_active;		///< rows that are not flat
	float m_kernel[REACH + 1][REACH + 1];		///< restoring force per cell offset, symmetric
	std::vector<float> m_border;				///< 0 at the border, 1 inside, by distance in cells
};

}	// namespace Engine

#endif	// ENGINE_RIPPLEFIELD_H
