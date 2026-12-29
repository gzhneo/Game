/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AICombined.h: rules for the combined attack of the new AI and for its choice of general sciences, without engine objects
// so the unit tests can include them.
//
// The force forms up outside the known defences. There powers and jets strike the target first, and the assault starts
// so that the force gets there after the blast. level: 0 = off, 1 = medium (keeps loaded powers on the
// march, strikes with what is ready), 2 = brutal (keeps them from the gathering on, waits for a power that is nearly loaded,
// for the wave behind and for an ally).

#pragma once

#ifndef _AI_COMBINED_H_
#define _AI_COMBINED_H_

#include <algorithm>
#include <vector>

#include "GameLogic/AIPowers.h"

namespace AICombined
{

constexpr float SETTLE_SECONDS = 4.0f;			///< powers and jets that are ready get this long to find a target
constexpr float IMPACT_MAX = 25.0f;					///< nobody waits longer for a blast

constexpr float LIMIT_SECONDS = 45.0f;				///< and nobody stands there longer than this, even if strikes keep coming

constexpr float maxWait( int level ) { return level >= 2 ? 20.0f : 10.0f; }

/// Seconds from the order to the blast, rough: only the order of the arrivals depends on it.
inline float impactSeconds( AIPowers::Use use )
{
	switch (use)
	{
		case AIPowers::Use::SUPERWEAPON:	return 15.0f;
		case AIPowers::Use::AREA:					return 8.0f;
		case AIPowers::Use::DISABLE:			return 5.0f;
		default:													return 0.0f;
	}
}

struct Moment
{
	int level = 0;
	float waited = 0.0f;			///< seconds since the force formed up
	float impactIn = 0.0f;		///< seconds to the last blast under way, <= 0 = none
	float travel = 0.0f;			///< seconds until the first unit gets near the blast
	bool armsReady = false;		///< a power or a jet stands ready
	float supportIn = -1.0f;	///< seconds until the next support is there (power, wave, ally), < 0 = none expected
};

/// The assault starts. Not into a blast under way; otherwise the wait has a shorter limit whatever is still to come.
inline bool assaultNow( const Moment &m )
{
	if (m.waited >= LIMIT_SECONDS)
		return true;
	if (m.impactIn > 0.0f && m.impactIn > m.travel)
		return false;
	if (m.waited >= maxWait( m.level ))
		return true;
	if (m.armsReady && m.waited < SETTLE_SECONDS)
		return false;
	return m.level < 2 || m.supportIn < 0.0f || m.waited + m.supportIn > maxWait( m.level );
}

// ------------------------------------------------------------------------------------------------
// General sciences: which of the lists of the side fits the situation

/// Shares of the seen enemy value and of the own army value, each 0 to 1.
struct Situation
{
	bool known = false;							///< enough of the enemy was seen
	float enemyBuildings = 0.0f;
	float enemyDefences = 0.0f;			///< armed buildings, also part of the buildings
	float enemyVehicles = 0.0f;
	float enemyAntiAir = 0.0f;
	float ownVehicles = 0.0f;
	float ownInfantry = 0.0f;
};

inline float powerWorth( AIPowers::Use use, const Situation &s )
{
	switch (use)
	{
		case AIPowers::Use::SUPERWEAPON:	return 1.5f;
		case AIPowers::Use::AREA:					return 0.8f + 0.4f * s.enemyBuildings + 0.8f * s.enemyDefences;
		case AIPowers::Use::DISABLE:			return 0.4f + 1.0f * s.enemyVehicles + 0.6f * s.enemyDefences;
		case AIPowers::Use::LANDING:			return std::max( 0.2f, 1.1f - 2.0f * s.enemyAntiAir - 0.5f * s.enemyDefences );
		case AIPowers::Use::REPAIR:				return 0.2f + 0.9f * s.ownVehicles;
		case AIPowers::Use::SUPPORT:			return 0.4f + 0.4f * (s.ownVehicles + s.ownInfantry);
		case AIPowers::Use::CASH:					return 0.7f;
		default:													return 0.3f;
	}
}

constexpr float OTHER_SCIENCE_WORTH = 0.5f;		///< training and the like

/// Worth of a list: its open entries in the order of purchase, the next ones count most. entries: worth per point.
inline float listWorth( const std::vector<float> &entries )
{
	float sum = 0.0f, weights = 0.0f, weight = 1.0f;
	for (float e : entries)
	{
		sum += weight * e;
		weights += weight;
		weight *= 0.8f;
	}
	return weights > 0.0f ? sum / weights : 0.0f;
}

constexpr float SWITCH_FACTOR = 1.15f;				///< another list must be this much better than the current one

/// Best list, -1 = no reason to choose. worths: 0 or less = nothing left to buy. current: -1 = none yet.
inline int chooseList( const std::vector<float> &worths, int current )
{
	int best = -1;
	float low = 0.0f;
	for (size_t i = 0; i < worths.size(); ++i)
	{
		if (worths[i] <= 0.0f)
			continue;
		low = (best < 0) ? worths[i] : std::min( low, worths[i] );
		if (best < 0 || worths[i] > worths[static_cast<size_t>( best )])
			best = static_cast<int>( i );
	}
	if (best < 0)
		return current;
	const float top = worths[static_cast<size_t>( best )];
	if (current >= 0 && current < static_cast<int>( worths.size() ) && worths[static_cast<size_t>( current )] > 0.0f)
		return top > SWITCH_FACTOR * worths[static_cast<size_t>( current )] ? best : current;
	return (current < 0 && top <= low * 1.02f) ? -1 : best;
}

}  // namespace AICombined

#endif // _AI_COMBINED_H_
