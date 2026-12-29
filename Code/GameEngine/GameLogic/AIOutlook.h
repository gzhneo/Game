/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AIOutlook.h: how strong an enemy probably is, although only a part of him was seen, and what follows for attacks.
//
// What was never seen is not nothing: without fresh reconnaissance the enemy is taken to have an army in proportion to the
// own one. The less of the surroundings of his base was seen and the longer ago, the more of that estimate counts; what was
// destroyed lately is deducted. Only
// standard library types and basic arithmetic, so the unit tests can include it without the engine and every machine gets
// the same result.

#pragma once

#ifndef _AI_OUTLOOK_H_
#define _AI_OUTLOOK_H_

#include <algorithm>

namespace AIOutlook
{

// Army of an enemy nobody has looked at: a share of the own army, but no more than UNKNOWN_ARMY. An estimate that grew
// without limit with the own army would keep the AI at home the longer the more superior it is.
// An enemy that shows no force for minutes probably has little: the estimate falls from QUIET_FROM to QUIET_TO seconds.
constexpr float PRIOR_ATTACK = 0.5f;
constexpr float PRIOR_FINISH = 0.8f;			///< more careful: to be superior by far takes evidence
constexpr float UNKNOWN_ARMY = 8000.0f;
constexpr float QUIET_FROM = 120.0f, QUIET_TO = 600.0f, QUIET_LEAST = 0.25f;
constexpr float SHOWN_FORCE = 1500.0f;		///< units in sight at once that are more than a stray one
constexpr float PEAK_SECONDS = 600.0f;		///< the most ever seen of an army counts less and less over this time
constexpr float GUARD_SHARE = 0.5f;				///< an attack meets only a part of the armed buildings at once
constexpr float STALE_SECONDS = 180.0f;		///< a sight of the base this old says nothing about the units there any more
constexpr float KILL_SECONDS = 150.0f;		///< the enemy needs about this long to replace a loss

/// What a look at the share `covered` (0 to 1) of the surroundings of the base is still worth after that time.
inline float lookWorth( float covered, float ageSeconds )
{
	return covered * std::max( 0.0f, 1.0f - ageSeconds / STALE_SECONDS );
}

/// What a loss `ageSeconds` ago still takes off the estimate (share of its value).
inline float killWeight( float ageSeconds )
{
	return std::max( 0.0f, 1.0f - ageSeconds / KILL_SECONDS );
}

/// What the greatest army seen of an enemy still tells after that time.
inline float peakWorth( float peak, float ageSeconds )
{
	return peak * std::max( 0.0f, 1.0f - ageSeconds / PEAK_SECONDS );
}

/// Army of an enemy nobody looks at, `quietSeconds` after he last showed a force.
inline float unknownArmy( float prior, float ownArmy, float quietSeconds )
{
	const float quiet = std::clamp( (quietSeconds - QUIET_FROM) / (QUIET_TO - QUIET_FROM), 0.0f, 1.0f );
	return std::min( prior * ownArmy, UNKNOWN_ARMY ) * (1.0f - (1.0f - QUIET_LEAST) * quiet);
}

/// Value of the units an enemy probably has beyond those known (`seen`); `peak` = the most of his army seen lately.
inline float unseenValue( float unknown, float peak, float seen, float killed, float stale )
{
	const float army = std::max( peak, unknown );
	return stale * std::max( 0.0f, army - seen - killed );
}

/// Share of the enemy army that fights for a target this far from the middle of his buildings.
inline float helpShare( float distance )
{
	constexpr float ALL_WITHIN = 1200.0f, FEW_FROM = 3000.0f, FEW = 0.25f;
	if (distance <= ALL_WITHIN)
		return 1.0f;
	if (distance >= FEW_FROM)
		return FEW;
	return 1.0f - (1.0f - FEW) * (distance - ALL_WITHIN) / (FEW_FROM - ALL_WITHIN);
}

/// Forecast ratio an attack needs. It falls the longer none was made: the estimate may be wrong, and waiting wins nothing.
inline float neededRatio( float full, float secondsSinceLast )
{
	constexpr float PATIENT = 60.0f, IMPATIENT = 240.0f, LEAST = 0.5f;
	if (secondsSinceLast <= PATIENT)
		return full;
	return full * std::max( LEAST, 1.0f - (1.0f - LEAST) * (secondsSinceLast - PATIENT) / (IMPATIENT - PATIENT) );
}

/// The own army is so superior that the game is to be brought to its end; stays so until the lead has clearly shrunk.
inline bool finishes( bool before, float ownArmy, float enemyArmy, float minArmy )
{
	return ownArmy >= minArmy && ownArmy >= (before ? 1.4f : 2.0f) * enemyArmy;
}

/// A wave on the own base was beaten: nothing of it is left there and at least half of it was destroyed.
inline bool waveBeaten( float peak, float threatNow, float destroyed, float minWave )
{
	return peak >= minWave && threatNow <= 0.0f && destroyed >= 0.5f * peak;
}

} // namespace AIOutlook

#endif
