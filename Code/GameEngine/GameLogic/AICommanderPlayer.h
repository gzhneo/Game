/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AICommanderPlayer.h: the selectable computer AI.
//
// It is the classic skirmish AI (AISkirmishPlayer with the EA scripts for building, teams and
// waves) plus a command layer on top. The command layer has its own picture of the situation and
// gives units orders the scripts do not know:
//   Assist allies: if an allied player (AI or human) is attacked at its base or economy, the AI
//       sends available forces as far as its own defence allows.
//   Common enemy: the new AIs of an alliance hunt the same enemy (the alliance leader chooses,
//       the others follow) and switch when another enemy presses the alliance. The EA scripts
//       refer to "<This Player's Enemy>", so waves, attack paths and superweapons follow the
//       common enemy. Attack missions use a pincer: idle units gather at the edge of the own
//       base, wait for the ally and strike together from both bases. The planner picks the
//       target (value, defenders, threat on the way), the force sets out alone only if the
//       forecast against the defenders is not clearly lost, and retreats when the fight on site is.
//   Late game: from minute 6 the command layer spends money above 2000 itself on player
//       upgrades and ground units in idle factories: those the planner ranks best against the
//       seen enemy mix (counter production), otherwise the strongest of the side.
//   Sustainable economy: measure the remaining value of the own supply depots, open up new
//       depots in time and build permanent income (drop zone, black market, hackers and
//       internet center); the hacker target follows time, depots and supply centers, and
//       supply trucks are topped up. The depots' remaining time is forecast from the gather
//       rate; permanent income and hackers start early enough (hackers rank up only by hacking,
//       so they need a lead time read from their data to pay at the elite rank in time).
//   Planner: every second a copy of what the player knows goes to a job on a worker thread; the
//       result is taken over half a second later on every machine (AIPlanner). It forecasts
//       the own army against the enemy's and ranks the buildable units against his mix.
//   Raids: a fast transport whose riders fire from inside (the Humvee with rocket soldiers, read
//       from the data: transport containers that let passengers fire) strikes the enemy's
//       harvesters, dozers and supply centres chosen by the planner and falls back when the
//       transport is damaged or the forecast on site turns; the squad is kept for the next raid.
//   Fight control for the units of the own missions (attack, assist), twice a second: focus fire
//       on the enemy that hurts most per point of health, without overkill; long-ranged units step
//       back from short-ranged threats; a clumped group spreads out against area damage or when
//       an enemy superweapon is (nearly) ready. Units of the EA script teams are left alone:
//       a direct order would end their hunt or guard state.
//   Superweapons and general powers: the target is the spot with the highest value of known
//       enemy objects within the radius -- an army approaching the own base and the defences of
//       the own attack target count more, superweapon buildings double, own and allied objects
//       in the radius count against it. The enemy's superweapon is a priority attack target.
//   Difficulty: Brutal is the tuning above; Easy and Medium run the same layer with throttled
//       parameters (reaction time, share held at home, attack size and pause, late game start
//       and units per pass, concurrent missions, economy investment), see Pace in the source.
// The new AI is chosen per skirmish slot (GameSlot::getAIKind, "CHN" in the replay header);
// the classic AI (AISkirmishPlayer) stays unchanged and is the default.
//
// Determinism: decisions only from the game state, order only from the game logic object list,
// player index and ObjectID; no pointer or address order, no real time; randomness only through
// GameLogicRandomValue. Work on other threads only through AIPlanner (copied input, fixed
// take-over frame).

#pragma once

#ifndef _AI_COMMANDER_PLAYER_H_
#define _AI_COMMANDER_PLAYER_H_

#include "GameLogic/AIAirMission.h"
#include "GameLogic/AICombined.h"
#include "GameLogic/AIPlanner.h"
#include "GameLogic/AIRoles.h"
#include "GameLogic/AIPosts.h"
#include "GameLogic/AIPowers.h"
#include "GameLogic/AISquad.h"
#include "GameLogic/AITier.h"
#include "GameLogic/AISkirmishPlayer.h"

#include <vector>

/// Phase of the attack mission; saved as Int.
enum class CommanderAttackPhase : Int
{
	NONE = 0,			///< no attack
	GATHER = 1,		///< units gather at the edge of the own base
	ATTACK = 2,		///< on the way to or fighting the common enemy
	RETREAT = 3		///< broken off, falling back together
};

/// How far the force of an attack is on its way; saved as Int.
enum class CommanderMarch : Int
{
	NONE = 0,			///< free movement, fighting at the target
	LEGS = 1,			///< marching from halt to halt
	FORM_UP = 2		///< at the last halt outside the defences
};

/// Phase of the raid; saved as Int.
enum class CommanderRaidPhase : Int
{
	NONE = 0,			///< no raid (a squad may wait at home)
	ASSEMBLE = 1,	///< transport and riders are built and board
	RAID = 2,			///< on the way to or fighting at the target
	RETURN = 3		///< back home
};

class CommandButton;
class LocomotorSet;
class SpecialPowerTemplate;

class AICommanderPlayer : public AISkirmishPlayer
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( AICommanderPlayer, "AICommanderPlayer" )

public:
	AICommanderPlayer( Player *p );
	void setPersonality( Int personality );			///< AIPersonality
	void setTier( Int tier );										///< AITier (Brutal only)
	Int getTier( void ) const { return m_tier; }

	virtual void update() override;			///< classic AI, then the command layer

	/// Enemy choice within the alliance instead of the classic spread (acquireEnemy).
	virtual Player *getAiEnemy( void ) override;

	/// Superweapon and general power target: the richest known spot within the radius.
	virtual Bool computeSuperweaponTarget( const SpecialPowerTemplate *power, Coord3D *pos, Int playerNdx, Real weaponRadius ) override;
	virtual Bool leadsSpecialPower( const SpecialPowerTemplate *power ) const override;

	/// The new AI of a player, otherwise nullptr (human player or classic AI).
	static AICommanderPlayer *commanderOf( Player *p );

	// Read by allies to coordinate the pincer: state only, no side effects.
	CommanderAttackPhase getAttackPhase( void ) const { return m_attackPhase; }
	Int getAttackEnemyIndex( void ) const { return m_attackEnemy; }
	UnsignedInt getAttackPhaseFrame( void ) const { return m_attackPhaseFrame; }
	Bool isGatherReady( void ) const { return m_gatherReady; }
	UnsignedInt getStrikeFrame( const Coord3D &target ) const;	///< when a strike before its assault hits there, 0 = none
	Real marchSecondsLeft( void ) const;	///< until the force forms up, 0 = formed up, < 0 = not on the march
	/// The unit is on a mission of the command layer (attack, help, raid, scout) right now; for the loss log.
	Bool isInMission( ObjectID id ) const { return isOnMission( id ); }
	/// The skirmish scripts' sell-off of every building is skipped while the AI still has a factory or combat units.
	Bool refusesSellOff( void ) const;
	/// Exercise scenes: the units go into an attack on the nearest valid enemy right away, as if gathered and launched.
	void adoptSceneForce( const std::vector<Object *> &units );

protected:
	// snapshot methods
	virtual void crc( Xfer *xfer ) override;
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess( void ) override;

private:
	/// Part of the new AI switched off with -aiOff, for all or for the slot of this player.
	Bool partOff( UnsignedInt64 part ) const { return (m_partsOff & part) != 0; }
	UnsignedInt64 m_partsOff;									///< AIPart bits, fixed when the player is created

	// Assist allies
	void updateAllyAssist( void );
	void defendOwnBase( void );

	// Reconnaissance and memory: the AI knows of its enemies only what it (or an ally) has seen.
	struct KnownObject
	{
		ObjectID id;
		Int owner;						///< player index
		Coord3D pos;
		UnsignedInt frame;		///< last seen
		Real value;						///< build cost (combat value for units)
		Bool structure;
		AsciiString tmpl;			///< template name, for the planner (units)
		Int health;						///< health in per mille at the last sighting
		UnsignedInt seen;			///< last in sight, 0 = never; differs from frame where the map knowledge shows a building
		Bool parked;					///< an aircraft on the ground at the last sighting
	};
	/// An enemy unit once seen and still alive, wherever it is now: the known part of the enemy army.
	struct SeenUnit
	{
		Int owner = -1;				///< player index
		Coord3D pos = {};			///< where it was last seen
		UnsignedInt frame = 0;
		Real value = 0.0f;
		AsciiString tmpl;
		Int health = 0;				///< per mille at the last sighting
		Bool parked = FALSE;	///< an aircraft on the ground at the last sighting
	};
	struct Fallen
	{
		Int owner = -1;
		UnsignedInt frame = 0;
		Real value = 0.0f;
	};
	std::map<ObjectID, SeenUnit> m_seenArmy;
	/// The best look at the surroundings of an enemy base that still counts.
	struct Look
	{
		Real covered = 0.0f;	///< share of the places that were in sight at once
		UnsignedInt frame = 0;
		Real peak = 0.0f;			///< most of his army known at once
		UnsignedInt peakFrame = 0;
		UnsignedInt shownFrame = 0;	///< when he last had a force in sight
	};
	std::map<Int, Look> m_looks;					///< by player index
	UnsignedInt m_superiorSince = 0;			///< 0 = not superior
	std::vector<Fallen> m_fallen;					///< known enemy units destroyed lately
	Real m_wavePeak = 0.0f;								///< greatest threat to the own base since it was last quiet
	UnsignedInt m_waveFrame = 0;					///< when that wave began
	UnsignedInt m_counterUntil = 0;				///< counterattack: easier start until then
	UnsignedInt m_lastAttackFrame = 0;		///< end of the last attack that set out; the wait for a good chance counts from it
	Bool m_finishing = FALSE;							///< far superior: bring the game to its end
	Bool m_opening = FALSE;								///< the running attack is for an outpost, not for the base
	Int m_sweepCell = -1;									///< search for the last enemies: current map cell, -1 = none
	UnsignedInt m_sweepFrame = 0;
	Coord3D m_sweepPos = {};
	/// Single units that search other cells at the same time.
	struct Searcher
	{
		ObjectID id = INVALID_ID;
		Int cell = -1;
		UnsignedInt frame = 0;
		Coord3D pos = {};
	};
	std::vector<Searcher> m_searchers;
	Bool leadsBy( UnsignedInt64 part ) const { return !partOff( part ) && getAIDifficulty() != DIFFICULTY_EASY; }
	void updateSeenArmy( void );
	void updateOutlook( void );
	void updateSweep( void );
	void updateSearchers( Bool search );
	Bool isSearcher( ObjectID id ) const;
	Bool nextSweepCell( Int last, Bool gaveUp, const Coord3D &from, const Object *walker, Int *cell, Coord3D *pos ) const;
	Player *nextEnemy( const Coord3D &from ) const;
	void updateLook( Int owner );
	Real ownArmyValue( void ) const;
	Bool enemyHome( Int owner, Coord3D *home ) const;
	Real unseenArmy( Int owner, float prior, Real ownArmy, Real *seen ) const;
	void expectedDefenders( Int owner, const Coord3D &objective, std::vector<AICombat::Group> *defenders, Bool *covered ) const;
	Real neededLaunchRatio( void ) const;
	Bool findOpening( const Player *enemy, const std::vector<Object *> &force, Coord3D *pos, ObjectID *id ) const;
	void updateMemory( void );
	void collectRememberedUnits( std::vector<AIPlanObject> *out ) const;
	void updateScouting( void );
	Bool isSeenNow( const Coord3D *pos ) const;
	Bool nextScoutTarget( const Coord3D &from, Coord3D *target ) const;
	Int  knowledgeAge( const Coord3D &pos ) const;	///< seconds since something of the enemy was last seen there, -1 = never
	Bool rescoutTarget( Coord3D *target ) const;

	// General sciences: the list of the side that fits the enemy and the own army
	virtual void selectSkillset( Int skillset ) override;
	Bool leadsSkills( void ) const;
	void chooseSkillset( void );
	Real scienceWorth( ScienceType science, const AICombined::Situation &situation ) const;
	const std::vector<std::pair<Int, Coord3D>> &startPositions( void ) const;

	// Enemy model: patterns of the enemies from the memory, recomputed every pass.
	void updateEnemyModel( void );
	Real reserveFraction( void ) const;
	Bool hitsAir( const ThingTemplate *t ) const;
	const ThingTemplate *findConstructableDetector( void ) const;
	static Bool isDetectorTemplate( const ThingTemplate *t );
	void updateDetector( void );
	void updateDefences( void );
	Bool defenceSiteHeld( const Coord3D &site ) const;
	void noteOwnOrder( const BuildListInfo *headBefore );
	void updateOwnOrders( void );
	Bool hasHumanPartner( void ) const;
	void updatePartner( void );
	enum OwnBeaconKind { OWN_BEACON_ATTACK = 0, OWN_BEACON_HELP, OWN_BEACON_RETREAT, OWN_BEACON_COMING };
	void placeOwnBeacon( const Coord3D &pos, Int kind, UnsignedInt until = 0 );
	void removeOwnBeacon( const char *reason );
	Bool findMarkObjective( const Player *enemy, Coord3D *pos, ObjectID *id ) const;
	Bool findAttackObjective( const Player *enemy, const Coord3D &from, Coord3D *pos, ObjectID *id ) const;
	void updateSuperweaponGuard( void );
	Bool isSuperweaponGuard( ObjectID id ) const;
	Bool isHelpableAlly( Player *p ) const;
	Bool findAllyEmergency( Int *allyIndex, Coord3D *hotspot, Coord3D *anchor, Real *threat ) const;
	Real enemyStrengthNear( const Player *victim, const Coord3D *pos, Real radius, Coord3D *centroid ) const;
	Real ownBaseThreat( void ) const;
	/// Enemies that threaten the base: armed units within reach of its edge, armed buildings in it.
	struct BaseThreat
	{
		Object *obj;
		Coord3D pos;
		Real value;
	};
	struct ThreatCluster
	{
		Coord3D centre;
		Real value;
		std::vector<size_t> members;	///< indices into the threat list
	};
	void collectBaseThreats( std::vector<BaseThreat> *out ) const;
	void clusterThreats( const std::vector<BaseThreat> &threats, std::vector<ThreatCluster> *out ) const;
	void evadeWorkers( const std::vector<ThreatCluster> &clusters );
	/// The enemies in the base are an emergency: worth the minimum threat and not beaten by the defenders at home.
	Bool baseUnderThreat( void );
	Bool findBaseUnderThreat( void ) const;	///< the same without the cache
	Bool homeDefendersWin( void ) const;
	Bool isHelperCandidate( Object *obj ) const;
	Bool isHelper( ObjectID id ) const;
	Bool isOnMission( ObjectID id ) const;		///< helper or attacker
	Real missionValue( const std::vector<ObjectID> &ids ) const;
	void startAssist( Int allyIndex, const Coord3D &hotspot, const Coord3D &anchor, Real threat );
	Int  sendHelpers( const Coord3D &hotspot, Real needed, Real minimum, Real *sentValue, AsciiString *why = nullptr,
		Real *available = nullptr, Bool dryRun = FALSE );
	void continueAssist( void );
	void endAssist( const char *reason );
	Object *findOwnUnit( ObjectID id ) const;		///< NULL if gone, dead or in other hands
	void pruneUnits( std::vector<ObjectID> *list ) const;
	void pruneHelpers( void );
	void pruneMissions( void );

	// Common enemy
	Bool isValidEnemy( Player *p ) const;
	Bool isAllianceMember( Player *p ) const;
	AICommanderPlayer *allianceLeader( void ) const;
	void chooseCommonEnemy( void );
	void setEnemy( Player *enemy, const char *reason, Real score );

	// Attack mission with pincer
	void updateAttack( void );
	Int  collectIdleForce( std::vector<Object *> *chosen, Real budget, Real *chosenValue, Real *sendable ) const;
	/// Replaces the chosen units by the squad composed for the target (false: not sendable, the missing roles become a want).
	Bool composeAttackSquad( std::vector<Object *> *chosen, const Coord3D &objective, Bool invited, Real minValue, Int minUnits, Real *value );
	void takeIntoMission( const std::vector<Object *> &units, std::vector<ObjectID> *list, const Coord3D &pos );
	Bool startGather( void );
	void continueGather( void );
	void launchAttack( const char *reason );
	void continueAttack( void );
	void endAttack( const char *reason );
	void logAttackSite( const char *reason ) const;	///< who stands where an attack ended (measurement only)
	// Marching together, reinforcements in waves, falling back together, repair
	Bool startMarch( const Coord3D &from );
	void continueMarch( void );
	void startAssault( void );
	// The moment of the assault: powers and jets strike first, the wave behind and an ally arrive with the force
	Int  combinedLevel( void ) const;
	Bool isZeroHour( void ) const { return m_zeroFrame != 0; }
	Bool holdsForZeroHour( void ) const;
	Bool zeroHourReached( const Coord3D &formUp );
	void noteZeroStrike( Real impactSeconds );
	Bool strikeArmsReady( Real *powerIn ) const;
	void orderDepartures( const std::vector<ObjectID> &ids, const Coord3D &goal, Real maxDelay, Bool assault );
	void runDepartures( void );
	void releaseStuck( const Coord3D &goal );
	Bool isDeparting( ObjectID id ) const;
	Bool marchContact( Real value );
	Bool holdsAtFormUp( const Coord3D &centre ) const;
	void knownDefenders( const Coord3D &objective, std::vector<AICombat::Group> *defenders, Bool *covered ) const;
	void knownReinforcements( const Coord3D &objective, std::vector<AICombat::Group> *defenders ) const;
	AICombat::Outcome forecastForce( const std::vector<ObjectID> &ids, const Coord3D &centre, Real radius, const std::vector<AICombat::Group> &defenders ) const;
	void collectSiteTargets( const Coord3D &centre, std::vector<Object *> *out ) const;
	void sendFollowers( Real value );
	void continueFollowers( void );
	void joinFollowers( const char *reason );
	void startRetreat( const Coord3D &from );
	void continueRetreat( void );
	void updateRepairs( void );
	Bool findObjective( const Player *enemy, const Coord3D &from, Coord3D *pos, ObjectID *id ) const;
	Real forceCentroid( const std::vector<ObjectID> &ids, Coord3D *centroid, const Coord3D *nearPos, Real radius, Real *valueNear ) const;
	void releaseUnits( std::vector<ObjectID> *list );
	const AIPlanResult *planFor( UnsignedInt since ) const;

	// Superweapons and general powers fired by the command layer itself, own superweapon buildings
	struct OwnPower
	{
		AsciiString name;							///< special power template
		UnsignedInt readySince = 0;		///< 0 = not ready
		UnsignedInt checkedFrame = 0;	///< last search for a target
		UnsignedInt firedFrame = 0;
	};
	void updatePowers( void );
	Bool usesPower( Object *obj, const SpecialPowerModuleInterface *module ) const;
	Bool tryPower( Object *source, SpecialPowerModuleInterface *module, OwnPower *power );
	void collectPowerTargets( AIPowers::Use use, std::vector<AICombat::StrikePoint> *out ) const;
	Bool isKnownTarget( const Object *obj ) const;
	Bool findScanTarget( Coord3D *pos ) const;
	Object *findCashTarget( const Object *source, const SpecialPowerTemplate *power ) const;
	void updateOwnSuperweapon( void );
	void updateBattlePlan( void );
	const ThingTemplate *findSuperweapon( void ) const;
	Bool armyIsBehind( void ) const;

	// Aircraft: jets fly missions from the airfield, helicopters go with the attack
	struct AirMission
	{
		Bool intercept = FALSE;
		Bool recalled = FALSE;
		ObjectID target = INVALID_ID;	///< INVALID_ID once it is gone
		UnsignedInt start = 0;
		Real worth = 0.0f;
		Real each = 0.0f;							///< value of one aircraft
		std::vector<ObjectID> ids;
	};
	void updateAir( void );
	void adoptAircraft( void );
	void continueAirMissions( void );
	Bool startAirMission( const std::vector<Object *> &ready );
	Bool startIntercept( const std::vector<Object *> &ready );
	void launchAirMission( const std::vector<Object *> &ready, Int count, Object *target, Real worth, Real lost, Bool intercept );
	void escortAttack( const std::vector<Object *> &helicopters );
	void collectFlak( Int aircraftProfile, std::vector<AIAir::Flak> *out ) const;
	Real airWorth( const KnownObject &k, const Object *target ) const;
	Bool isOwnAircraft( const Object *obj ) const;
	Bool isOnAirMission( ObjectID id ) const;
	void updateAirForce( void );
	const ThingTemplate *findAirfield( void ) const;
	Bool isAircraftTemplate( const ThingTemplate *t ) const;
	Int  airReserve( void ) const { return m_airFundFree ? 0 : m_airFund; }

	// Fight control (micro)
	void updateMicro( void );
	Bool isKnownEnemy( const Object *obj, Player *enemyOf ) const;

	// Raids with transports
	void updateRaid( void );
	Bool startRaidProduction( void );
	void continueRaidAssemble( void );
	Bool restartRaid( void );
	Bool startRaidNow( UnsignedInt now );
	Bool orderMissingRiders( Int missing );
	void continueRaid( void );
	void continueRaidReturn( void );
	void returnRaid( const char *reason );
	void endRaid( const char *reason );
	Bool findRaidTemplates( const ThingTemplate **transport, Object **transportFactory, const ThingTemplate **rider,
		Object **riderFactory, Int *riders ) const;
	Bool isRaider( ObjectID id ) const;
	Int  ridersAboard( void ) const;

	// Late game: the army keeps growing, upgrades
	void updateLateGame( void );
	void updateFactories( void );
	AITierRules::Pressure latePressure( void ) const;
	Bool buyUpgrade( void );
	Int  produceUnits( void );
	void collectArmyCandidates( std::vector<AIPlanCandidate> *out ) const;
	Bool isButtonAllowed( const CommandButton *button, Object *obj ) const;
	Bool isArmyTemplate( const ThingTemplate *t ) const;

	// Sustainable economy
	void updateEconomy( void );
	Real supplyReserve( Int *centers, Int *depots = nullptr ) const;
	const ThingTemplate *findConstructable( KindOfType kind ) const;
	Int  countOwnOrPlanned( const ThingTemplate *t ) const;
	Bool queueBaseBuilding( const ThingTemplate *t, Coord3D *site = nullptr );
	Int  manageHackers( Int wanted );
	Real forecastSupplies( Real reserve, UnsignedInt now );
	const ThingTemplate *findHackerTemplate( void ) const;
	Int  manageSupplyTrucks( Int centers, Int depots );
	Int  queueEconomyUnit( Bool (*match)( const ThingTemplate * ), const char *what, Int have, Int wanted );
	Int  baseReserve( void ) const;
	Int  freeMoney( void ) const;
	Bool growthBuildPending( void ) const;
	const BuildListInfo *growthBuildHolder( void ) const;		///< the open priority build that holds growth back, or nullptr
	const ThingTemplate *findOwnTemplate( KindOfType kind ) const;	///< template of an own building of this kind that may be built again
	const ThingTemplate *findListTemplate( KindOfType kind ) const;	///< template of a build list entry of this kind that may be built
	Bool buildListHas( const ThingTemplate *t ) const;			///< an unfinished build list entry of this template (priority or automatic)

	// Energy: a power plant before the consumer that would tip the balance
	Int  energyBalance( const ThingTemplate *waiting = nullptr ) const;	///< waiting: its own open order does not count
	const ThingTemplate *findPowerPlant( void );
	Bool energyAllows( const ThingTemplate *t );
	void updateEnergy( const ThingTemplate *waiting = nullptr );
	Bool powerPlantOrdered( void ) const;
	void logPowerBlock( const ThingTemplate *t );

	// Lists filled once per logic frame: the own mobile combat units, and the mobile combat units in sight of the
	// command layer (any owner; the callers filter by relationship). Queries read them instead of walking the object list.
	struct PassLists
	{
		Bool valid;
		UnsignedInt frame;
		std::vector<Object *> own;
		std::vector<Object *> seen;
	};
	const PassLists &passLists( void ) const;
	void payIncomeBonus( void );
	Bool mapKnowledge( void ) const;		///< Brutal++: enemy buildings are known without scouting
	/// Real-time cost of the command layer (measurement only, not part of the game state): the steps of one pass.
	enum { TIMED_STEPS = 8 };
	void logCommandTimes( void );
	/// Counts per gate in updateFactories (measurement only, logged with -aiStats).
	enum FactoryGate
	{
		FG_OFF = 0,
		FG_GRACE,
		FG_NO_TEMPLATE,
		FG_HAVE_ZERO,
		FG_HAVE_ENOUGH,
		FG_THREAT,
		FG_PENDING,
		FG_MONEY,
		FG_NO_SITE,
		FG_QUEUED,
		FG_EARLY,				///< before the second war factory is due (counted apart from FG_OFF)
		FG_STUCK,				///< a priority build held growth for longer than FACTORY_PENDING_PATIENCE and was ignored
		FG_OWN_TEMPLATE,	///< template taken from an own building because no dozer button offered one
		FG_LIST_TEMPLATE,	///< template taken from the build list because neither a dozer button nor an own building offered one
		FG_NT_NO_DOZER,		///< why no template (inside FG_NO_TEMPLATE): the player has no dozer
		FG_NT_NO_BUTTON,	///< ... a dozer, but no build button of the kind
		FG_NT_PREREQ,		///< ... a button, but science or prerequisites are missing
		FG_COUNT
	};
	FactoryGate explainNoTemplate( KindOfType kind, AsciiString *blocked ) const;	///< the reason findConstructable finds nothing; blocked = template of the first button of the kind
	void logFactoryGates( void );
	enum SpendKind { SPEND_UNIT, SPEND_UPGRADE, SPEND_DEFENCE, SPEND_FACTORY, SPEND_ECONOMY, SPEND_WORKER, SPEND_COUNT };
	void noteSpend( SpendKind kind, Int cost ) { m_spent[kind] += cost; }

	// Unit mix: roles of the units and the gap to the wanted shares
	unsigned unitRoles( const ThingTemplate *t ) const;
	void currentShares( float shares[AIRoles::SHARE_ROLES] ) const;
	void collectRoleValues( float have[AIRoles::SHARE_ROLES] ) const;
	void logRoles( const ThingTemplate *t );
	void logMix( void );
	void logThreat( void );
	/// Counts why no attack started (measurement); one line every minute.
	Bool attackGate( Int reason );
	void logGate( void );

	// Posts: idle units guard a post (front posts towards the enemies, object posts at outlying economy buildings)
	void updatePosts( void );
	Bool isPosted( ObjectID id ) const;
	void makeWalkable( const LocomotorSet &locomotors, AIPosts::Point *post ) const;
	Bool isOwnTaskTeam( Team *team ) const;
	Bool producesArmy( Object *factory ) const;
	void unpost( ObjectID id );
	/// Idle or standing guard at its post: free for missions.
	Bool isAvailable( Object *obj ) const;
	void logPower( void );
	virtual Bool allowBaseBuilding( const ThingTemplate *t ) override;
	virtual Bool allowBaseBuildingAt( const ThingTemplate *t, const Coord3D *site ) override;
	virtual Bool skipsBuildListEntry( const ThingTemplate *t ) override;
	virtual Int classicReserve( void ) const override;

	// Measurement for the runner log (only with -aiStats); reads the game state, changes nothing, is not saved
	void logMarch( void );
	void logAircraft( void );
	void logPowers( void );

	// Workers, headquarters, guarding the workers
	void updateWorkers( void );
	Int  countWorkers( Int *queued, Object **idle ) const;
	Int  wantedWorkers( void ) const;
	Bool orderWorker( const char *why );
	void startParallelBuild( void );
	void updateHeadquarters( void );
	Bool headquartersMissing( const ThingTemplate **t, Coord3D *oldSite, Real *angle ) const;
	Bool headquartersOrdered( void ) const;
	void protectWorkers( void );
	Bool enemyNear( const Coord3D &pos, Real radius, Coord3D *where ) const;
	virtual void takeOverTeam( Team *team ) override;
	virtual void doUpgradesAndSkills( void ) override;
	void updateTechCapture( void );
	const CommandButton *findCaptureButton( Object *unit, Bool *allowed ) const;

	// Assist allies
	Int							m_assistAlly;							///< player index of the ally being helped (-1 = no mission)
	Coord3D					m_assistPos;							///< hotspot of the mission (centroid of the attackers)
	Coord3D					m_assistAnchor;						///< attacked spot of the ally; the hotspot stays near it
	UnsignedInt			m_lastReinforceFrame;			///< last reinforcement (do not send in small portions)
	Real						m_assistThreat;						///< threat at the last check (sum of build costs)
	UnsignedInt			m_assistStartFrame;				///< start of the mission
	UnsignedInt			m_assistLastThreatFrame;	///< last frame with enemies at the hotspot
	UnsignedInt			m_nextAssistCheckFrame;		///< next situation check
	UnsignedInt			m_assistCooldownFrame;		///< no new mission before this frame
	std::vector<ObjectID> m_helpers;					///< units sent, in dispatch order
	std::vector<KnownObject> m_known;					///< seen enemy buildings and combat units
	ObjectID				m_scout;									///< unit exploring the start positions
	Coord3D					m_scoutTarget;
	UnsignedInt			m_scoutFrame;							///< when the scout got its target
	UnsignedInt			m_startsSeen;							///< bit n: start position n+1 was in sight once
	mutable std::vector<std::pair<Int, Coord3D>> m_startPositions;	///< map start waypoints (slot, place), read once, not saved
	mutable Bool		m_startPositionsRead;
	UnsignedInt			m_rushSeenFrame;					///< last frame enemy combat units were seen in the base early
	UnsignedInt			m_turtleSeenFrame;				///< last frame the fortified pattern held
	UnsignedInt			m_airSeenFrame;						///< last frame the air pattern held
	UnsignedInt			m_stealthSeenFrame;				///< last frame stealthed enemy units were known
	std::vector<OwnPower> m_ownPowers;
	std::vector<AIPowers::Hit> m_hits;				///< places the own powers hit just now
	UnsignedInt			m_nextPowerFrame;
	Int							m_superweaponFund;				///< money put aside for the own superweapon
	Bool						m_superweaponFundFree;		///< the fund may be spent (threat, or the building does not get started)
	UnsignedInt			m_superweaponIncomeMark;	///< Money::totalDeposited at the last payment into the fund
	UnsignedInt			m_superweaponOpenFrame;		///< a superweapon is ordered and not started since this frame (0 = none)
	std::vector<AirMission> m_airMissions;
	std::vector<std::pair<ObjectID, UnsignedInt>> m_airIdle;	///< aircraft of script teams parked idle, since when
	std::vector<ObjectID> m_airHurt;					///< helicopters on their way to the repair at the airfield
	Bool						m_escorting;							///< the helicopters are with the attack
	Coord3D					m_escortPos;
	Real						m_airLost, m_airDestroyed;	///< value lost on missions and value of the targets destroyed, fading with time
	Int							m_airFund;								///< money put aside for the airfield and the aircraft
	Bool						m_airFundFree;
	UnsignedInt			m_airIncomeMark;
	UnsignedInt			m_airOpenFrame;						///< the airfield is ordered and not started since this frame (0 = none)
	std::map<Int, UnsignedInt>	m_strikeHeldSince;	///< ready superweapons that wait: special power type, since this frame
	Int							m_personality;						///< AIPersonality
	Int							m_tier;										///< AITier
	UnsignedInt			m_nextBonusFrame;					///< next income bonus of Brutal++
	UnsignedInt			m_nextTimingLogFrame;
	mutable PassLists m_lists;								///< not saved
	long long				m_stepMicros[TIMED_STEPS];	///< not saved
	long long				m_stepMax[TIMED_STEPS];
	long long				m_passMicros, m_passMax;
	Int							m_timedPasses;
	struct DefenceSite
	{
		Coord3D pos;
		UnsignedInt frame;		///< ordered at
	};
	std::vector<DefenceSite> m_defenceSites;		///< base defences the turtle ordered itself
	struct OwnOrder
	{
		AsciiString name;			///< template
		Coord3D pos;					///< build list location
		UnsignedInt frame;		///< waiting since (money there)
	};
	std::vector<OwnOrder> m_ownOrders;					///< priority builds the command layer queued, not yet started
	ObjectID				m_markSeen;								///< newest beacon of a human partner already handled
	ObjectID				m_markBeacon;							///< the partner beacon that marks the attack target (INVALID_ID: none)
	Coord3D					m_markPos;
	UnsignedInt			m_markFrame;							///< frame the attack mark was set (0: none)
	Int							m_markEnemy;							///< player index of the enemy at the mark (-1: none known there)
	ObjectID				m_ownBeacon;							///< own beacon for the human partners (INVALID_ID: none)
	Int							m_ownBeaconKind;					///< OwnBeaconKind of the own beacon
	UnsignedInt			m_ownBeaconUntil;					///< frame the own beacon is taken away (0: with its cause)
	Bool						m_modelRush;							///< derived each pass, not saved
	Bool						m_modelTurtle;
	Bool						m_modelAir;
	Bool						m_modelStealth;
	Real						m_enemyAirShare;					///< air value / army value of the remembered enemies
	Int							m_loggedModel;						///< for the log only, not saved
	std::vector<ObjectID> m_superweaponGuards;	///< recomputed every pass from the game state, not saved
	Int							m_loggedGuardCount;				///< for the log only, not saved
	Bool						m_openingLogged;					///< for the log only, not saved
	Int							m_assistMissions;					///< number of missions (log)

	// Common enemy
	UnsignedInt			m_enemyChosenFrame;				///< since when the current enemy applies (hold time)

	// Attack mission
	CommanderAttackPhase m_attackPhase;
	std::vector<ObjectID> m_attackers;				///< units of the attack, in the order they joined
	Int							m_attackEnemy;						///< player index of the attack target (-1 = none)
	Coord3D					m_stagePos;								///< staging point at the edge of the own base
	Coord3D					m_objectivePos;						///< current target (enemy building)
	ObjectID				m_objectiveID;						///< target building (INVALID_ID = position)
	UnsignedInt			m_attackPhaseFrame;				///< start of the current phase
	Real						m_attackStartValue;				///< combat value when setting out
	UnsignedInt			m_attackReinforceFrame;		///< last reinforcement of the attack
	UnsignedInt			m_attackCooldownFrame;		///< no new attack before this frame
	Bool						m_gatherReady;						///< gathering finished (visible to the ally)
	Int							m_attackMissions;					///< number of attacks (log)
	CommanderMarch	m_march;
	std::vector<Coord3D> m_legs;							///< halts of the march, the last one is where the force forms up
	Int							m_leg;										///< halt the force is heading for
	UnsignedInt			m_legFrame;								///< start of the leg
	UnsignedInt			m_legArrivedFrame;				///< the first ones reached the halt (0 = not yet)
	Coord3D					m_marchTarget;						///< target the legs were laid for
	UnsignedInt			m_zeroFrame;							///< the force formed up for a combined assault (0 = not)
	UnsignedInt			m_zeroImpact;							///< the last strike for it hits about then (0 = none)
	Int							m_zeroPowers, m_zeroFlights;	///< strikes for it
	UnsignedInt			m_rescoutFrame;						///< no further look at known places before this
	UnsignedInt			m_nextSkillFrame;					///< next look at the science lists
	UnsignedInt			m_planFrame;							///< last choice of a battle plan
	Coord3D					m_rallyPos;								///< last halt passed: reinforcements go there
	std::vector<std::pair<ObjectID, UnsignedInt>> m_departures;	///< units that leave later, and when
	Coord3D					m_departGoal;
	struct Standing
	{
		ObjectID			id = INVALID_ID;
		Coord3D				pos = {};
		UnsignedInt		since = 0;
	};
	std::vector<Standing>	m_standing;			///< attackers under way: where each last made headway, and when
	UnsignedInt			m_contactFrame;						///< last order because of a contact on the way
	UnsignedInt			m_fallBackUntil;					///< the front falls back to the main force, no fight control meanwhile
	std::vector<ObjectID> m_followers;				///< reinforcements on their way to the force
	Bool						m_followersSet;						///< gathered at home, on the way to the rally point
	UnsignedInt			m_followersFrame;
	Coord3D					m_followersPos;
	Bool						m_retreatHome;						///< second half of the retreat: from the rally point home
	Int							m_reattacks;							///< renewed attacks of this mission
	UnsignedInt			m_nextRepairFrame;
	std::vector<ObjectID> m_repairing;				///< units sent to a repair pad

	// Late game
	Int							m_unitsBuilt;						///< units ordered by the command layer (log)
	Int							m_upgradesBought;					///< upgrades bought by the command layer (log)

	AIPlanner				m_planner;

	// Sustainable economy
	UnsignedInt			m_nextEconomyFrame;				///< next economy check
	UnsignedInt			m_nextExpandFrame;				///< earliest next expansion to a new depot
	UnsignedInt			m_nextEconomyReportFrame;	///< next status report (log)
	Int							m_economyOrders;					///< economy orders (log)
	Int							m_economyNeed;						///< build cost of planned, not yet started economy buildings
	// Energy (measurement and caches only, not part of the game state)
	const ThingTemplate	*m_powerPlant;					///< power plant the dozers can build, looked up at most every few seconds
	UnsignedInt			m_powerPlantFrame;				///< frame of that lookup
	UnsignedInt			m_underpoweredFrames;			///< frames without sufficient power (log)
	UnsignedInt			m_lastPowerSampleFrame;
	UnsignedInt			m_nextPowerLogFrame;
	struct PowerBlock
	{
		const ThingTemplate *thing;
		UnsignedInt nextLog;
	};
	std::vector<PowerBlock> m_powerBlocks;		///< consumers that waited for energy (log)

	// Measurement, not saved
	struct MarchUnit
	{
		ObjectID id;
		Real value;
	};
	UnsignedInt			m_marchMission;						///< start frame of the attack the march figures belong to
	UnsignedInt			m_marchContactFrame;			///< first contact of that attack, 0 = none yet
	std::vector<MarchUnit> m_marchUnits;			///< the force at the first contact
	std::vector<ObjectID> m_airborne;					///< own aircraft in the air at the last check
	Int							m_sorties;								///< take-offs since the last AIAIR line
	UnsignedInt			m_nextAirLogFrame;
	struct PowerWatch
	{
		const SpecialPowerTemplate *power;
		UnsignedInt readySince;		///< 0 = not ready
		UnsignedInt readyFrames;	///< since the last line
		Int fired;								///< since the last line
	};
	std::vector<PowerWatch> m_powerWatch;
	UnsignedInt			m_lastPowersSample;
	UnsignedInt			m_nextPowersLogFrame;
	UnsignedInt			m_nextFundLogFrame;
	UnsignedInt			m_nextMixLogFrame;
	UnsignedInt			m_nextPostFrame;
	std::vector<std::pair<ObjectID, UnsignedInt>> m_idleSince;	///< units of script teams standing idle at home, since when (not saved)
	Int							m_scriptLogPass;
	std::vector<ObjectID> m_posted;						///< units that stand guard at their post
	UnsignedInt			m_nextThreatLogFrame;
	UnsignedInt			m_threatCacheFrame;
	Bool				m_threatCache;
	UnsignedInt			m_heldFrames;				///< frames a threat below HELD_LOG_THREAT halted the leadership (log)
	UnsignedInt			m_lastThreatSampleFrame;
	std::vector<Int>		m_rolesLogged;				///< combat table rows whose roles are in the log
	ObjectID				m_captureUnit;						///< unit currently capturing a tech building
	ObjectID				m_captureTarget;					///< the tech building
	UnsignedInt			m_captureFrame;						///< start of the capture
	Int							m_captures;							///< captured tech buildings (log)
	Real						m_reserveMark;						///< supply reserve at the start of the rate measurement
	UnsignedInt			m_reserveMarkFrame;
	Real						m_gatherRate;							///< money gathered from the depots per minute (smoothed)
	Bool						m_hackerLead;							///< lead-time hackers are being built
	Int							m_unitReserve;						///< money queueEconomyUnit leaves untouched (set only around one call)
	UnsignedInt			m_objectiveFrame;					///< when the current attack target was chosen
	UnsignedInt			m_forecastPlanFrame;			///< plan last counted for the retreat forecast
	Int							m_forecastBad;						///< plans in a row that forecast a lost fight on site
	Real						m_regrowValue;						///< the next attack needs this combat value ...
	UnsignedInt			m_regrowUntil;						///< ... until this frame
	UnsignedInt			m_squadWant;							///< AIRoles bits the last squad lacked; the production favours them
	UnsignedInt			m_squadWantFrame;
	Int							m_squadFail;							///< gate reason of the last squad that was not sendable
	Int							m_gateCount[16];						///< checks per reason that no attack started (measurement, not saved)
	Real						m_gateValue, m_gateNeeded;	///< force value available and wanted at the last check of the force size
	Int							m_gateUnits, m_gateNeededUnits;
	UnsignedInt			m_nextGateLogFrame;
	Int							m_factoryGate[FG_COUNT];		///< updateFactories checks per gate (measurement, not saved)
	Int							m_factoryLastHave;
	Int							m_factoryLastWanted;
	Int							m_factoryLastFree;
	UnsignedInt			m_nextFactoryLogFrame;
	AsciiString			m_holderName;								///< priority build that currently holds growth back (saved)
	UnsignedInt			m_holderSince;							///< since when the priority builds hold growth back without a break (saved)
	Int							m_factoryReserve;						///< money kept back for the next war factory while the late pressure waits for it (saved)
	Int							m_spent[SPEND_COUNT];			///< money committed per purpose since the last AIMONEY line (measurement, not saved)
	Int							m_moneyMark;						///< balance at the last AIMONEY line (measurement, not saved)
	UnsignedInt			m_withdrawnMark;			///< Money::totalWithdrawn at the last AIMONEY line (measurement, not saved)
	UnsignedInt			m_depositedMark;			///< Money::totalDeposited at the last AIMONEY line (measurement, not saved)
	AsciiString			m_blockedName;							///< first war factory button without the prerequisites (measurement, not saved)
	UnsignedInt			m_phaseFrames[3];						///< frames spent without a mission, gathering, attacking since the last gate line
	UnsignedInt			m_lastPhaseSample;
	std::vector<AICombat::FocusAssignment> m_focusPrevious;	///< last focus fire assignment
	UnsignedInt			m_nextSquadLogFrame;
	std::vector<ObjectID> m_squadHome;				///< damaged and slow units that stay home during this gather

	// Workers and headquarters (the timers and the state of the command center are saved, the log timer and the counters are not)
	UnsignedInt			m_nextWorkerFrame;
	UnsignedInt			m_nextParallelFrame;
	UnsignedInt			m_nextWorkerLogFrame;
	UnsignedInt			m_nextGuardFrame;
	UnsignedInt			m_headquartersLostFrame;			///< since when no command center stands (0: one stands)
	Bool						m_headquartersWait;						///< the command center is ordered and the money is short: unit purchases wait
	Int							m_workersLast;								///< living workers at the last check
	Int							m_workersOrdered;
	Int							m_workersLost;
	Int							m_headquartersOrders;
	Int							m_guardOrders;

	// Fight control
	UnsignedInt			m_nextMicroFrame;
	UnsignedInt			m_nextSpreadFrame;
	Int							m_microFocus, m_microKite, m_microSpread;	///< orders since the last report (log)
	UnsignedInt			m_nextMicroReportFrame;

	// Raid
	CommanderRaidPhase m_raidPhase;
	ObjectID				m_raidTransport;
	std::vector<ObjectID> m_raiders;						///< riders of the transport
	ObjectID				m_raidTarget;
	UnsignedInt			m_raidPhaseFrame;
	UnsignedInt			m_raidCooldownFrame;
	UnsignedInt			m_raidTargetFrame;					///< when the current raid target was chosen
	Int							m_raidRidersWanted;
	Int							m_raidRepairHealth;				///< transport health in per mille when the wait began
	UnsignedInt			m_raidRepairSince;				///< frame the squad started waiting for its repair, 0 = not waiting
	AsciiString			m_raidTransportName;				///< templates ordered for the squad
	AsciiString			m_raidRiderName;
	Int							m_raids;										///< raids started (log)
};

#endif // _AI_COMMANDER_PLAYER_H_
