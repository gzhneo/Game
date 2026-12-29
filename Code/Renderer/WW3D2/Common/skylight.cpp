/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// skylight.cpp -- directions of the sky light rays (skylight.h).
#include "skylight.h"
#include <math.h>

void Sky_Directions(float (&out)[SKY_DIRECTIONS][4])
{
	for (int k = 0; k < 16; ++k) {
		for (int r = 0; r < SKY_RAYS; ++r) {
			// The rays of a pixel lie half the pattern apart, so a single pixel already sees low and high directions.
			const int j = ((k + r * 16 / SKY_RAYS) % 16) * SKY_RAYS + r;
			const float u = (static_cast<float>(j) + 0.5f) / static_cast<float>(SKY_DIRECTIONS);
			const float side = sqrtf(u), turn = static_cast<float>(j) * 2.3999632f;		// golden angle
			float (&d)[4] = out[k * SKY_RAYS + r];
			d[0] = side * cosf(turn);
			d[1] = side * sinf(turn);
			d[2] = sqrtf(1.0f - u);
			d[3] = 0.0f;
		}
	}
}
