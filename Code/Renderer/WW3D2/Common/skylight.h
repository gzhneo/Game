/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// skylight.h -- the parts of the ray traced sky light that need no device: the directions of the rays.
#pragma once

/// A pixel shoots SKY_RAYS rays, the 16 pixels of a 4x4 block share all directions.
enum { SKY_RAYS = 2, SKY_DIRECTIONS = 16 * SKY_RAYS };

/// Unit vectors over the upper hemisphere (z up), as dense as the cosine to z: every ray counts the same. Ray r of the
/// pixel with pattern number k (0..15) is entry k * SKY_RAYS + r; w is 0.
void Sky_Directions(float (&out)[SKY_DIRECTIONS][4]);
