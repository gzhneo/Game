/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// GridLine.h -- the cells of a line on a grid, without gaps.
//
// Bresenham's walk, but a change of row (or column) is a step of its own: consecutive cells always
// share an edge, so nothing slips through a diagonal gap. The walk begins at the start cell and ends
// at the end cell; it never leaves the rectangle the two span.
//
// No engine header: tested by EngineTests. The step is a template argument so that it is inlined.

#pragma once

#ifndef ENGINE_GRIDLINE_H
#define ENGINE_GRIDLINE_H

#include <cstdlib>

namespace Engine
{

/// Calls visit(x, y) for every cell from start to end, both included, until it returns false.
template <class Visit>
void walkGridLine(int startX, int startY, int endX, int endY, Visit visit)
{
	const int deltaX = std::abs(endX - startX);
	const int deltaY = std::abs(endY - startY);
	const int signX = (endX >= startX) ? 1 : -1;
	const int signY = (endY >= startY) ? 1 : -1;
	const bool alongX = deltaX >= deltaY;
	const int length = alongX ? deltaX : deltaY;
	const int across = alongX ? deltaY : deltaX;

	int x = startX;
	int y = startY;
	int numerator = length / 2;
	for (int i = 0; ; ++i)
	{
		if (!visit(x, y))
			return;
		// The side step belongs to the way to the next cell, and the end cell has none.
		if (i == length)
			return;
		numerator += across;
		if (numerator >= length)
		{
			numerator -= length;
			if (alongX)
				y += signY;
			else
				x += signX;
			if (!visit(x, y))
				return;
		}
		if (alongX)
			x += signX;
		else
			y += signY;
	}
}

}	// namespace Engine

#endif
