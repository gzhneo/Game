/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AIPowers.h: rules for superweapons and general powers of the new AI, without engine objects so the unit tests can
// include them: what a power is good for, how much a target must be worth, and which places were hit just now.

#pragma once

#ifndef _AI_POWERS_H_
#define _AI_POWERS_H_

#include <algorithm>
#include <vector>

#include "Common/SpecialPowerType.h"

namespace AIPowers
{

enum class Use
{
	SCRIPT,				///< left to the skirmish scripts
	SUPERWEAPON,	///< long flight or warning time: buildings, units count little
	AREA,					///< damage on a spot
	DISABLE,			///< stops armed enemies where the own force fights
	LANDING,			///< puts own troops down: valuable and weakly guarded
	REPAIR,				///< hurt own vehicles
	SUPPORT,			///< strengthens or hides own units in a fight
	SCOUT,				///< shows a spot
	INTELLIGENCE,	///< no target
	CASH					///< an enemy supply center
};

inline Use useOf( SpecialPowerType type )
{
	switch (type)
	{
		case SPECIAL_NEUTRON_MISSILE:
		case NUKE_SPECIAL_NEUTRON_MISSILE:
		case SUPW_SPECIAL_NEUTRON_MISSILE:
		case SPECIAL_SCUD_STORM:
		case SPECIAL_PARTICLE_UPLINK_CANNON:
		case SUPW_SPECIAL_PARTICLE_UPLINK_CANNON:
		case LAZR_SPECIAL_PARTICLE_UPLINK_CANNON:
		case SUPR_SPECIAL_CRUISE_MISSILE:
			return Use::SUPERWEAPON;
		case SPECIAL_DAISY_CUTTER:
		case AIRF_SPECIAL_DAISY_CUTTER:
		case SPECIAL_CARPET_BOMB:
		case SPECIAL_CHINA_CARPET_BOMB:
		case EARLY_SPECIAL_CHINA_CARPET_BOMB:
		case AIRF_SPECIAL_CARPET_BOMB:
		case SPECIAL_NAPALM_STRIKE:
		case SPECIAL_BLACK_MARKET_NUKE:
		case SPECIAL_ANTHRAX_BOMB:
		case SPECIAL_A10_THUNDERBOLT_STRIKE:
		case AIRF_SPECIAL_A10_THUNDERBOLT_STRIKE:
		case SPECIAL_ARTILLERY_BARRAGE:
		case SPECIAL_SPECTRE_GUNSHIP:
		case AIRF_SPECIAL_SPECTRE_GUNSHIP:
			return Use::AREA;
		case SPECIAL_EMP_PULSE:
		case SPECIAL_LEAFLET_DROP:
		case EARLY_SPECIAL_LEAFLET_DROP:
			return Use::DISABLE;
		case SPECIAL_PARADROP_AMERICA:
		case INFA_SPECIAL_PARADROP_AMERICA:
		case SPECIAL_TANK_PARADROP:
		case SPECIAL_AMBUSH:
			return Use::LANDING;
		case SPECIAL_REPAIR_VEHICLES:
		case EARLY_SPECIAL_REPAIR_VEHICLES:
			return Use::REPAIR;
		case SPECIAL_FRENZY:
		case EARLY_SPECIAL_FRENZY:
		case SPECIAL_GPS_SCRAMBLER:
		case SLTH_SPECIAL_GPS_SCRAMBLER:
			return Use::SUPPORT;
		case SPECIAL_SPY_SATELLITE:
		case SPECIAL_SPY_DRONE:
		case SPECIAL_RADAR_VAN_SCAN:
			return Use::SCOUT;
		case SPECIAL_CIA_INTELLIGENCE:
		case SPECIAL_COMMUNICATIONS_DOWNLOAD:
			return Use::INTELLIGENCE;
		case SPECIAL_CASH_HACK:
			return Use::CASH;
		default:
			return Use::SCRIPT;
	}
}

/// What a battle plan gives the army, factors as in the game data.
struct BattlePlan
{
	float damage = 1.0f;
	float rate = 1.0f;					///< shots per time
	float range = 1.0f;
	float damageTaken = 1.0f;
	bool detects = false;				///< its building sees stealthed units
};

/// Worth of a plan for the fight. Range counts more against a fortified enemy.
inline float planWorth( const BattlePlan &p, bool fortified, bool stealth )
{
	const float range = 1.0f + (fortified ? 1.5f : 0.5f) * (p.range - 1.0f);
	return p.damage * p.rate * range / std::max( p.damageTaken, 0.1f ) * ((stealth && p.detects) ? 1.1f : 1.0f);
}

constexpr float PLAN_MIN_SECONDS = 300.0f;		///< a plan stays at least this long

/// A change takes the bonus away for a while and paralyzes the own troops: only for a clear gain, in quiet and rarely.
inline bool changePlan( float current, float best, float secondsSinceChoice, bool quiet )
{
	return quiet && secondsSinceChoice >= PLAN_MIN_SECONDS && best > 1.05f * current;
}

/// Use whose blast or fire also hurts own units.
inline bool hurtsOwn( Use use )
{
	return use == Use::SUPERWEAPON || use == Use::AREA || use == Use::DISABLE;
}

constexpr float FLOOR_VALUE = 300.0f;		///< below this nothing is fired at

/// Value a target must have. Grows with the reload time (a rare shot must pay more) and the radius, sinks to a quarter
/// while the power stands ready and to FLOOR_VALUE after twice that time; half as much where the own attack strikes.
inline float wantedValue( Use use, float reloadSeconds, float radius, float heldSeconds, bool ownAttackThere )
{
	float perSecond = 0.0f, low = 0.0f, high = 0.0f;
	switch (use)
	{
		case Use::SUPERWEAPON:	perSecond = 12.0f;	low = 1500.0f;	high = 5000.0f;	break;
		case Use::AREA:					perSecond = 6.0f;		low = 700.0f;		high = 2500.0f;	break;
		case Use::DISABLE:			perSecond = 5.0f;		low = 700.0f;		high = 2000.0f;	break;
		case Use::LANDING:			perSecond = 4.0f;		low = 500.0f;		high = 1500.0f;	break;
		case Use::REPAIR:				perSecond = 3.0f;		low = 400.0f;		high = 1000.0f;	break;
		case Use::SUPPORT:			perSecond = 5.0f;		low = 1000.0f;	high = 2000.0f;	break;
		default:								return 0.0f;
	}
	const float full = std::clamp( perSecond * reloadSeconds, low, high ) * std::clamp( radius / 150.0f, 0.6f, 1.5f );
	const float hold = std::clamp( reloadSeconds * 0.4f, 20.0f, 90.0f );
	if (heldSeconds >= 2.0f * hold)
		return FLOOR_VALUE;
	const float value = full * (1.0f - 0.75f * std::min( 1.0f, heldSeconds / hold )) * (ownAttackThere ? 0.5f : 1.0f);
	return std::max( value, FLOOR_VALUE );
}

/// A place hit just now: what still stands there is probably about to go.
struct Hit
{
	float x = 0.0f, y = 0.0f;
	float radius = 0.0f;
	unsigned frame = 0;
};

constexpr float HIT_FACTOR = 0.25f;

/// Share of its value a target still has for the next strike.
inline float shareLeft( const std::vector<Hit> &hits, float x, float y )
{
	for (const Hit &h : hits)
	{
		const float dx = h.x - x, dy = h.y - y;
		if (dx * dx + dy * dy <= h.radius * h.radius)
			return HIT_FACTOR;
	}
	return 1.0f;
}

/// Superweapons the AI builds on its own. level: 0 = easy, 1 = medium, 2 = brutal and above; money = free money.
inline int superweaponsWanted( int level, int money, int cost )
{
	if (level <= 0)
		return 0;
	if (level == 1 || cost <= 0)
		return 1;
	return std::min( 3, 1 + money / (2 * cost) );
}

/// Game time from which the AI saves for its own superweapon: half as long when the price is there three times over.
inline bool mayWantSuperweapon( int level, int seconds, int money, int cost )
{
	const int start = level >= 2 ? 8 * 60 : 11 * 60;
	return level > 0 && (seconds >= start || (seconds >= start / 2 && cost > 0 && money >= 3 * cost));
}

/// Share of its income the AI puts aside for it.
constexpr int saveShareOf( int income ) { return income / 4; }

}  // namespace AIPowers

#endif // _AI_POWERS_H_
