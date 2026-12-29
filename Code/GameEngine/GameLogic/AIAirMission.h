/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AIAirMission.h: rules for the aircraft of the new AI, without engine objects so the unit tests can include them:
// what a flight costs against the known anti-air, which target pays, how many aircraft go, and the money for them.

#pragma once

#ifndef _AI_AIR_MISSION_H_
#define _AI_AIR_MISSION_H_

#include <algorithm>
#include <cmath>
#include <vector>

namespace AIAir
{

struct Point
{
	float x = 0.0f, y = 0.0f;
};

/// Known enemy that hits aircraft.
struct Flak
{
	Point pos;
	float reach = 0.0f;
	float dps = 0.0f;			///< against the aircraft in question
};

/// Length of the part of a-b that lies within reach of c.
inline float chord( const Point &a, const Point &b, const Point &c, float reach )
{
	const float dx = b.x - a.x, dy = b.y - a.y;
	const float length = std::sqrt( dx * dx + dy * dy );
	const float ox = a.x - c.x, oy = a.y - c.y;
	if (length <= 0.0f)
		return 0.0f;
	const float half = (ox * dx + oy * dy) / length;		// distance along the line, from its point closest to c
	const float gap = ox * ox + oy * oy - half * half;
	if (gap >= reach * reach)
		return 0.0f;
	const float r = std::sqrt( reach * reach - gap );
	return std::max( 0.0f, std::min( length, r - half ) - std::max( 0.0f, -r - half ) );
}

constexpr float OVER_TARGET_SECONDS = 4.0f;		///< firing and turning at the target

/// Damage a flight takes on its way to the target, over it and back.
inline float flightDamage( const std::vector<Flak> &flak, const Point &from, const Point &target, float speed )
{
	float sum = 0.0f;
	for (const Flak &f : flak)
	{
		const float dx = f.pos.x - target.x, dy = f.pos.y - target.y;
		float seconds = 2.0f * chord( from, target, f.pos, f.reach ) / std::max( speed, 1.0f );
		if (dx * dx + dy * dy <= f.reach * f.reach)
			seconds += OVER_TARGET_SECONDS;
		sum += f.dps * seconds;
	}
	return sum;
}

struct Target
{
	unsigned id = 0;
	Point pos;
	float worth = 0.0f;				///< build cost with the weight of its kind
	float health = 0.0f;
	float damage = 0.0f;			///< of one aircraft with its load against this target
};

struct Squadron
{
	Point base;
	int ready = 0;
	float health = 0.0f;			///< of one aircraft
	float cost = 0.0f;
	float speed = 0.0f;				///< world units per second
	float deficit = 0.0f;			///< recent value lost on missions beyond the value destroyed
};

struct Choice
{
	int index = -1;						///< of the target, -1 = none pays
	int aircraft = 0;
	float score = 0.0f;
	float lost = 0.0f;				///< aircraft expected to be shot down
};

constexpr float LOSS_WEIGHT = 1.5f;		///< a lost aircraft counts this much more than what it destroys
constexpr float MIN_SCORE = 250.0f;
constexpr float DEFICIT_WEIGHT = 0.4f;		///< the known anti-air fell short of the real one: after losses only better targets pay

/// The target with the best balance that the ready aircraft can destroy in one go. Aircraft that will be lost are sent on top.
inline Choice choose( const std::vector<Target> &targets, const std::vector<Flak> &flak, const Squadron &s )
{
	Choice best;
	const float wanted = MIN_SCORE + DEFICIT_WEIGHT * std::max( 0.0f, s.deficit );
	if (s.ready <= 0 || s.health <= 0.0f)
		return best;
	for (size_t i = 0; i < targets.size(); ++i)
	{
		const Target &t = targets[i];
		if (t.damage <= 0.0f || t.worth <= 0.0f || t.damage * static_cast<float>(s.ready) < t.health)
			continue;
		const float lost = flightDamage( flak, s.base, t.pos, s.speed ) / s.health;
		const int aircraft = std::max( 1, static_cast<int>( std::ceil( t.health / t.damage ) ) ) + static_cast<int>( std::ceil( lost - 0.25f ) );
		if (aircraft > s.ready)
			continue;
		const float score = t.worth - LOSS_WEIGHT * lost * s.cost;
		if (score < wanted)
			continue;
		if (best.index < 0 || score > best.score || (score == best.score && t.id < targets[static_cast<size_t>(best.index)].id))
		{
			best.index = static_cast<int>( i );
			best.aircraft = aircraft;
			best.score = score;
			best.lost = lost;
		}
	}
	return best;
}

/// Percent of the income for aircraft: more against an enemy with little anti-air, none against a dense one, half after a
/// bad record (value lost against value destroyed). Nothing known counts as average.
inline int incomeShare( float enemyValue, float antiAirValue, float lost, float destroyed )
{
	int share = 15;
	if (enemyValue > 0.0f)
	{
		const float density = antiAirValue / enemyValue;
		if (density >= 0.4f)
			return 0;
		share = density < 0.1f ? 35 : (density < 0.2f ? 25 : 15);
	}
	return (lost > 2000.0f && lost > 1.5f * destroyed) ? share / 2 : share;
}

/// Game time from which an airfield is ordered. level: 1 = medium, 2 = brutal and above.
constexpr int airfieldStartSeconds( int level ) { return level >= 2 ? 4 * 60 : 6 * 60; }

}  // namespace AIAir

#endif // _AI_AIR_MISSION_H_
