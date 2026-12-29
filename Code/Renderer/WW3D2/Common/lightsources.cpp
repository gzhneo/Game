/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// lightsources.cpp -- see lightsources.h.

#include "lightsources.h"
#include <math.h>

bool Light_Longest_Run(const bool* clear, unsigned count, unsigned& first, unsigned& last)
{
	unsigned best = 0;
	for (unsigned i = 0; i < count; ) {
		if (!clear[i]) { ++i; continue; }
		unsigned end = i;
		while (end < count && clear[end]) ++end;
		if (end - i > best) {
			best = end - i;
			first = i;
			last = end - 1;
		}
		i = end;
	}
	return best > 0;
}

unsigned Light_Merge_Spots(LightSpot* spots, unsigned count, float reach, float limit)
{
	// While merging, a group keeps the sums in place and is compared at its mean.
	unsigned groups = 0;
	for (unsigned i = 0; i < count; ++i) {
		const LightSpot spot = spots[i];
		unsigned g = 0;
		for (; g < groups; ++g) {
			const float inv = 1.0f / (float)spots[g].count;
			const float dx = spots[g].x * inv - spot.x, dy = spots[g].y * inv - spot.y, dz = spots[g].z * inv - spot.z;
			if (dx * dx + dy * dy + dz * dz < reach * reach) break;
		}
		if (g == groups) {
			spots[groups] = spot;
			spots[groups++].count = 1;
			continue;
		}
		LightSpot& into = spots[g];
		into.x += spot.x;  into.y += spot.y;  into.z += spot.z;
		into.r += spot.r;  into.g += spot.g;  into.b += spot.b;
		++into.count;
	}
	for (unsigned g = 0; g < groups; ++g) {
		LightSpot& s = spots[g];
		const float inv = 1.0f / (float)s.count;
		float gain = sqrtf((float)s.count);
		if (gain > limit) gain = limit;
		s.x *= inv;  s.y *= inv;  s.z *= inv;
		s.r *= inv * gain;  s.g *= inv * gain;  s.b *= inv * gain;
	}
	return groups;
}

float Light_Split_Cloud(const LightPoint* points, unsigned count, unsigned char* part)
{
	float center[3] = { 0.0f, 0.0f, 0.0f }, weight = 0.0f;
	for (unsigned i = 0; i < count; ++i) {
		const LightPoint& p = points[i];
		center[0] += p.x * p.weight;  center[1] += p.y * p.weight;  center[2] += p.z * p.weight;
		weight += p.weight;
		part[i] = 0;
	}
	if (!(weight > 0.0f)) return 0.0f;
	for (int k = 0; k < 3; ++k) center[k] /= weight;
	float spread[3] = { 0.0f, 0.0f, 0.0f };
	for (unsigned i = 0; i < count; ++i) {
		const float d[3] = { points[i].x - center[0], points[i].y - center[1], points[i].z - center[2] };
		for (int k = 0; k < 3; ++k) spread[k] += d[k] * d[k] * points[i].weight;
	}
	int narrow = 2;							// ties leave the ground plane
	for (int k = 0; k < 2; ++k)
		if (spread[k] < spread[narrow]) narrow = k;
	const int a = (narrow == 0) ? 1 : 0, b = (narrow == 2) ? 1 : 2;
	for (unsigned i = 0; i < count; ++i) {
		const float d[3] = { points[i].x - center[0], points[i].y - center[1], points[i].z - center[2] };
		part[i] = (unsigned char)((d[a] >= 0.0f ? 1 : 0) + (d[b] >= 0.0f ? 2 : 0));
	}
	return sqrtf((spread[0] + spread[1] + spread[2]) / weight);
}
