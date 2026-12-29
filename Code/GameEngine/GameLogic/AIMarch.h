/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AIMarch.h: how a force of different speeds stays together on its way, and how far it is strung out.
//
// Units of different speed that all drive at full speed arrive one after another. The share of the value close to the
// foremost unit says how much of the force can fight at the first contact. The way is cut into legs that end outside
// the reach of the known defences, and on each leg the fast units leave later so that all arrive together. Only standard
// library types, so the unit tests can include it without the engine; the functions are pure and deterministic (square
// roots only, no other library mathematics).

#pragma once

#ifndef _AI_MARCH_H_
#define _AI_MARCH_H_

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace AIMarch
{

struct Unit
{
	float x = 0.0f, y = 0.0f;
	float value = 0.0f;
};

struct Shape
{
	float value = 0.0f;
	float nearShare = 0.0f;				///< share of the value within the radius around the foremost unit
	float spread = 0.0f;					///< distance to the target: last quarter minus first quarter of the units
	float frontDistance = 0.0f;		///< distance of the foremost unit to the target
};

inline float distance( float ax, float ay, float bx, float by )
{
	return std::sqrt( (ax - bx) * (ax - bx) + (ay - by) * (ay - by) );
}

struct Point
{
	float x = 0.0f, y = 0.0f;
};

/// Halts on the way along `path` (first point: the force, last point: the target), at most legLength apart. The last one
/// is where the force forms up: the last place before `safe` fails for the first time, at least minGap from the target.
/// Empty if the force already stands about there.
inline std::vector<Point> legsOf( const std::vector<Point> &path, float legLength, float minGap, const std::function<bool( const Point & )> &safe )
{
	static constexpr float STEP = 50.0f;
	std::vector<Point> legs;
	if (path.size() < 2 || legLength < STEP)
		return legs;
	const Point target = path.back();
	std::vector<Point> steps;
	bool open = true;
	float carry = 0.0f;		// way since the last step
	for (size_t i = 1; i < path.size() && open; ++i)
	{
		const Point &a = path[i - 1], &b = path[i];
		const float length = distance( a.x, a.y, b.x, b.y );
		float at = STEP - carry;
		for (; at <= length && open; at += STEP)
		{
			Point p;
			p.x = a.x + (b.x - a.x) * at / length;
			p.y = a.y + (b.y - a.y) * at / length;
			open = distance( p.x, p.y, target.x, target.y ) >= minGap && safe( p );
			if (open)
				steps.push_back( p );
		}
		carry = length - (at - STEP);
	}
	const size_t perLeg = static_cast<size_t>( legLength / STEP );
	if (steps.size() < perLeg / 2)
		return legs;
	const size_t count = (steps.size() + perLeg - 1) / perLeg;
	for (size_t k = 1; k <= count; ++k)
		legs.push_back( steps[steps.size() * k / count - 1] );
	return legs;
}

struct Mover
{
	float x = 0.0f, y = 0.0f;
	float value = 0.0f;
	float speed = 0.0f;		///< per second, 0 = unknown
	bool rear = false;		///< goes behind the others (siege, anti-air)
};

/// Seconds each unit waits before it leaves, so that they arrive together. The pace is set by the time in which 80 % of the
/// value gets there: a few slow units come later instead of holding up all. Nobody waits longer than maxDelay for
/// that; units of the rear leave rearDelay later on top.
inline std::vector<float> departures( const std::vector<Mover> &units, float targetX, float targetY, float maxDelay, float rearDelay )
{
	std::vector<std::pair<float, float>> times;		// travel time, value
	std::vector<float> delay( units.size(), 0.0f );
	float total = 0.0f;
	for (const Mover &u : units)
	{
		const float t = (u.speed > 0.0f) ? distance( u.x, u.y, targetX, targetY ) / u.speed : 0.0f;
		times.push_back( std::make_pair( t, u.value ) );
		total += u.value;
	}
	std::vector<std::pair<float, float>> sorted = times;
	std::sort( sorted.begin(), sorted.end() );
	float pace = 0.0f, sum = 0.0f;
	for (size_t i = 0; i < sorted.size(); ++i)
	{
		pace = sorted[i].first;
		sum += sorted[i].second;
		if (sum >= 0.8f * total)
			break;
	}
	for (size_t i = 0; i < units.size(); ++i)
	{
		if (units[i].speed > 0.0f && pace > times[i].first)
			delay[i] = pace - times[i].first;
		delay[i] = std::min( delay[i], maxDelay );
		if (units[i].rear)
			delay[i] += rearDelay;
	}
	return delay;
}

/// The halt is over: enough of the value has arrived, or the first ones have waited long enough, or the leg takes too long.
inline bool haltDone( float nearShare, float secondsSinceArrival, float secondsOnLeg, float maxWait, float maxLeg )
{
	return nearShare >= 0.8f || secondsSinceArrival >= maxWait || secondsOnLeg >= maxLeg;
}

/// What the force does when its front meets enemies on the way.
enum class Contact
{
	NONE,				///< go on
	CLOSE_UP,		///< the front holds, the others come up to it
	FALL_BACK		///< the front is outnumbered and most of the force is behind: back to it
};

inline Contact onContact( float enemyValue, float nearValue, float totalValue, float odds )
{
	if (enemyValue <= 0.0f)
		return Contact::NONE;
	return (enemyValue > odds * nearValue && nearValue < 0.6f * totalValue) ? Contact::FALL_BACK : Contact::CLOSE_UP;
}

inline Shape shapeOf( const std::vector<Unit> &units, float targetX, float targetY, float radius )
{
	Shape s;
	if (units.empty())
		return s;
	std::vector<float> away;
	size_t front = 0;
	for (size_t i = 0; i < units.size(); ++i)
	{
		away.push_back( distance( units[i].x, units[i].y, targetX, targetY ) );
		if (away[i] < away[front])
			front = i;
	}
	float close = 0.0f;
	for (const Unit &u : units)
	{
		s.value += u.value;
		if (distance( u.x, u.y, units[front].x, units[front].y ) <= radius)
			close += u.value;
	}
	s.nearShare = (s.value > 0.0f) ? close / s.value : 0.0f;
	s.frontDistance = away[front];
	std::sort( away.begin(), away.end() );
	const size_t last = away.size() - 1;
	s.spread = away[last - last / 4] - away[last / 4];
	return s;
}

}  // namespace AIMarch

#endif // _AI_MARCH_H_
