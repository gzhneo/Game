/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef DRAW_PIECES_H
#define DRAW_PIECES_H

// Splits a run of triangles into pieces of at most max_triangles. The index buffers hold 16 bit indices, so
// one pass of the sorting renderer takes only that many triangles; the counts and start positions of the
// calls are 32 bit and pass 65535 freely. piece(start_index, triangle_count) is called in drawing order.
template <class Piece>
inline void For_Each_Triangle_Piece(unsigned start_index, unsigned triangle_count, unsigned max_triangles, Piece&& piece)
{
	while (triangle_count > 0) {
		const unsigned n = (triangle_count > max_triangles) ? max_triangles : triangle_count;
		piece(start_index, n);
		start_index += n * 3u;
		triangle_count -= n;
	}
}

#endif
