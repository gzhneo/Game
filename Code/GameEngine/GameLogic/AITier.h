/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AITier.h: the tiers above Brutal and the pressure of the late game, without engine types so the unit tests can
// include them.
//
// Tier 1 (Brutal+) decides faster and earlier: shorter reaction time and more fight control, a smaller reserve at home,
// smaller and more frequent attacks, more investment in the economy. Tier 2 (Brutal++) adds the map knowledge the
// classic AI has (enemy buildings are known without scouting) and a steady income bonus.
// Late pressure applies to every Brutal AI: after minute 20 money does not lie around (more war factories, deeper
// production queues) and the attack waves come smaller and more often.

#pragma once

#ifndef _AI_TIER_H_
#define _AI_TIER_H_

namespace AITierRules
{

/// Logic frames per second the frame counts below are given in.
constexpr int FRAMES_PER_SECOND = 30;

struct TierPace
{
	int checkInterval;			///< frames between two passes of the command layer
	int microInterval;			///< frames between two fight control passes
	float reserveDelta;			///< added to the share of the army that stays home
	float attackScale;			///< multiplies the minimum value and unit count of an attack
	float cooldownScale;		///< multiplies the pause after a mission
	float economyScale;			///< multiplies the hacker target
	bool mapKnowledge;			///< enemy buildings are known without having been seen
	int incomeBonusPerMinute;	///< money added to the account per minute
};

/// Pace of a tier (0 = plain Brutal, 1, 2); out-of-range values count as the nearest one.
inline TierPace tierPace( int tier )
{
	static const TierPace brutal = { 2 * FRAMES_PER_SECOND, FRAMES_PER_SECOND / 2, 0.0f, 1.0f, 1.0f, 1.0f, false, 0 };
	static const TierPace plus = { FRAMES_PER_SECOND, FRAMES_PER_SECOND / 3, -0.1f, 0.85f, 0.75f, 1.25f, false, 0 };
	static const TierPace plusPlus = { FRAMES_PER_SECOND / 2, FRAMES_PER_SECOND / 5, -0.15f, 0.75f, 0.5f, 1.5f, true, 600 };
	if (tier <= 0)
		return brutal;
	return tier == 1 ? plus : plusPlus;
}

/// The late game pressure starts at this minute.
constexpr int PRESSURE_START_MINUTE = 20;

struct Pressure
{
	int factoriesWanted;		///< war factories the base should have
	int queueDepth;			///< units queued per factory at most
	float attackScale;			///< multiplies the minimum value and unit count of an attack
	float cooldownScale;		///< multiplies the pause after a mission
};

/// Pressure of the late game. money = free money, produceMoney = the balance from which the command layer buys units,
/// baseFactories = war factories wanted before the late game. Before minute 20 nothing changes.
inline Pressure latePressure( int nowSeconds, int money, int produceMoney, int tier, int baseFactories )
{
	Pressure p = { baseFactories, 1, 1.0f, 1.0f };
	if (nowSeconds < PRESSURE_START_MINUTE * 60)
		return p;
	p.attackScale = 0.85f;
	p.cooldownScale = 0.75f;
	const bool floating = produceMoney > 0 && money >= 2 * produceMoney;
	p.factoriesWanted = baseFactories + (floating ? 1 : 0) + (tier > 0 ? 1 : 0);
	if (p.factoriesWanted > 5)
		p.factoriesWanted = 5;
	p.queueDepth = floating ? (money >= 4 * produceMoney ? 3 : 2) : 1;
	return p;
}

/// Money to add each time the bonus is paid (every bonusStepSeconds); 0 for tiers without a bonus.
constexpr int BONUS_STEP_SECONDS = 5;
inline int incomeBonusPerStep( int tier )
{
	return tierPace( tier ).incomeBonusPerMinute * BONUS_STEP_SECONDS / 60;
}

}  // namespace AITierRules

#endif // _AI_TIER_H_
