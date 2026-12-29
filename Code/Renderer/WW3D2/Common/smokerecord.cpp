/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
**	Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// smokerecord.cpp -- collecting the smoke particles of a frame (smokerecord.h).
#include "smokerecord.h"
#include <string.h>

bool Smoke_Add(SmokeRecord& record, void* texture, const float (&uv)[4][2], const RenderParticleInstance* particles, unsigned count)
{
	const unsigned room = SMOKE_MAX_PARTICLES - record.count;
	if (count > room) count = room;
	if (!texture || !particles || !count) return false;
	// Consecutive runs mostly share the texture: search from the last group.
	unsigned g = record.groups;
	while (g > 0 && (record.group[g - 1].texture != texture || ::memcmp(record.group[g - 1].uv, uv, sizeof(uv)) != 0)) --g;
	const bool opened = g == 0;
	if (opened) {
		if (record.groups >= SMOKE_MAX_GROUPS) return false;
		SmokeGroup& fresh = record.group[record.groups++];
		fresh.texture = texture;
		::memcpy(fresh.uv, uv, sizeof(uv));
		fresh.first = 0;
		fresh.count = 0;
		g = record.groups;
	}
	record.group[g - 1].count += count;
	::memcpy(record.particle + record.count, particles, count * sizeof(RenderParticleInstance));
	::memset(record.group_of + record.count, static_cast<int>(g - 1), count);
	record.count += count;
	return opened;
}

void Smoke_Sort(SmokeRecord& record, RenderParticleInstance* out)
{
	unsigned next[SMOKE_MAX_GROUPS] = {};
	unsigned first = 0;
	for (unsigned g = 0; g < record.groups; ++g) {
		record.group[g].first = next[g] = first;
		first += record.group[g].count;
	}
	for (unsigned i = 0; i < record.count; ++i) out[next[record.group_of[i]]++] = record.particle[i];
}
