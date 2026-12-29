/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// lightsources.h ---------------------------------------------------------------------------------
//
// Geometry for the choice of the dynamic lights (RenderDevice::Set_Dynamic_Lights): which part of a beam is in sight,
// several small lights as one, one wide cloud of particles as several lights. Plain arithmetic without the device, so the
// unit tests cover it.
// ------------------------------------------------------------------------------------------------

#pragma once

/// Longest run of true entries: first and last index. The first run wins among equal ones; false if there is none.
bool Light_Longest_Run(const bool* clear, unsigned count, unsigned& first, unsigned& last);

/// A small light: position and color times intensity.
struct LightSpot
{
	float	x, y, z;
	float	r, g, b;
	unsigned count;			///< how many lights it stands for (1 before Light_Merge_Spots)
};

/// Merges spots closer than reach to the first of a group, in place; returns how many are left. A group sits at the mean
/// position and grows with the square root of its size, at most limit times as bright as the mean of its members.
unsigned Light_Merge_Spots(LightSpot* spots, unsigned count, float reach, float limit);

/// Weighted points of a particle system.
struct LightPoint
{
	float	x, y, z;
	float	weight;
};

/// Number of lights a wide cloud is split into.
enum { LIGHT_CLOUD_PARTS = 4 };

/// Root mean square distance of the points from their weighted center; part[i] is the quarter (0..3) of point i, cut at the
/// center across the two axes along which the cloud is widest. 0 without weight.
float Light_Split_Cloud(const LightPoint* points, unsigned count, unsigned char* part);
