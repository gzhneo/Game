/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// smokerecord.h -- the smoke particles of one frame, collected per texture for the smoke map (rendercore_smoke.cpp). The map
// adds up densities, so the order of the particles does not matter and those of one texture become one draw. No device.
#pragma once

#include "renderbackend.h"

enum { SMOKE_MAX_PARTICLES = 8192, SMOKE_MAX_GROUPS = 64 };

struct SmokeGroup
{
	void*		texture;
	float		uv[4][2];
	unsigned	first;			///< set by Smoke_Sort
	unsigned	count;
};

struct SmokeRecord
{
	unsigned				groups;
	unsigned				count;
	SmokeGroup				group[SMOKE_MAX_GROUPS];
	RenderParticleInstance	particle[SMOKE_MAX_PARTICLES];
	unsigned char			group_of[SMOKE_MAX_PARTICLES];
};

/// Adds particles; those beyond the limits are left out. true: the texture opened a new group (the last one).
bool Smoke_Add(SmokeRecord& record, void* texture, const float (&uv)[4][2], const RenderParticleInstance* particles, unsigned count);

/// Writes the particles group by group to out (record.count entries) and sets SmokeGroup::first.
void Smoke_Sort(SmokeRecord& record, RenderParticleInstance* out);
