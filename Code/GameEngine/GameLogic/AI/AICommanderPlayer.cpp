/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AICommanderPlayer.cpp: selectable computer AI, a command layer on top of the classic skirmish AI.
// Behaviours: assist allies, common enemy and pincer attack, late game spending, sustainable
// economy. Overview in AICommanderPlayer.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "formatinto.h"

#include <algorithm>
#include <chrono>

#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/GameEngine.h"
#include "Common/GameMemory.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "Common/Xfer.h"
#include "Common/PlayerTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AICombatModel.h"
#include "GameLogic/AIEconomy.h"
#include "GameLogic/AIMarch.h"
#include "GameLogic/AIOutlook.h"
#include "GameLogic/AICommanderPlayer.h"
#include "GameLogic/AITier.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BattlePlanUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/Module/HackInternetAIUpdate.h"
#include "GameLogic/Module/JetAIUpdate.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/SupplyWarehouseDockUpdate.h"
#include "GameLogic/Module/TransportContain.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/GameInfo.h"
#include "LogicMath/LogicMath.h"

namespace
{
	// Tuning for "assist allies". Distances are world units (10 per pathfinding cell), values are
	// build costs; a Crusader costs 900.
	constexpr UnsignedInt CHECK_INTERVAL			= 2 * LOGICFRAMES_PER_SECOND;		///< situation check every 2 s
	constexpr UnsignedInt ATTACK_RECENT				= 4 * LOGICFRAMES_PER_SECOND;		///< damage counts as recent for 4 s
	constexpr UnsignedInt THREAT_CLEAR				= 12 * LOGICFRAMES_PER_SECOND;	///< 12 s without enemies = repelled
	constexpr UnsignedInt MISSION_TIMEOUT			= 150 * LOGICFRAMES_PER_SECOND;	///< longest mission
	constexpr UnsignedInt COOLDOWN						= 6 * LOGICFRAMES_PER_SECOND;		///< pause after a mission
	constexpr Real HOTSPOT_RADIUS							= 400.0f;		///< radius in which attackers count
	constexpr Real MAX_HELP_DISTANCE					= 2400.0f;	///< units farther away would arrive too late
	constexpr Real OWN_BASE_MARGIN						= 400.0f;		///< own base: build list radius plus this margin
	constexpr Real MIN_THREAT									= 600.0f;		///< below this it is harassment, not an emergency
	constexpr Real POST_RADIUS								= 300.0f;		///< a unit this close to its post counts as being there
	constexpr UnsignedInt POST_INTERVAL				= 30 * LOGICFRAMES_PER_SECOND;
	constexpr Int  POST_MAX_FRONT							= 3;
	constexpr Real THREAT_CLUSTER_RADIUS			= 600.0f;		///< enemies closer than this belong to one group
	constexpr Real THREAT_MAX_REACH						= 600.0f;		///< a long-range enemy counts from this far at most
	constexpr Int  THREAT_MAX_CLUSTERS				= 3;
	constexpr Real EVADE_RADIUS								= 500.0f;		///< workers this close to a threat group fall back
	constexpr Real MICRO_KITE_MARGIN					= 60.0f;		///< a spot to step back to must stay this far outside the reach of other enemies
	constexpr Int  TAKEOVER_MAX_UNITS					= 60;				///< no more script teams are taken over from this many own units on
	enum AttackGate { GATE_COOLDOWN, GATE_ASSIST, GATE_GRACE, GATE_THREAT, GATE_NO_ENEMY, GATE_NO_TARGET, GATE_SQUAD_RATIO, GATE_SQUAD_SHARES, GATE_SMALL_FORCE, GATE_REGROW, GATE_STARTED, GATE_COUNT };
	constexpr UnsignedInt RELEASE_IDLE				= 60 * LOGICFRAMES_PER_SECOND;	///< a script unit idle at home this long goes to the command layer
	constexpr Real HANDLED_RATIO							= 1.5f;			///< the home defenders count as winning from this strength ratio
	constexpr Real HELD_LOG_THREAT						= 1500.0f;	///< threats below this should not halt the leadership (log)
	constexpr Real HELP_FACTOR								= 1.5f;			///< send 1.5 times the threat ...
	constexpr Real MIN_SEND_FACTOR						= 0.6f;			///< ... but at least 60 %, otherwise nothing
	constexpr Real RESERVE_FRACTION						= 0.3f;			///< 30 % of the own army always stays home
	constexpr Int  MAX_HELPERS								= 40;
	// Keep helpers near the attacked spot instead of chasing the attackers' centroid into their base,
	// and send reinforcements in batches instead of one by one.
	constexpr Real ANCHOR_RADIUS							= 600.0f;		///< hotspot stays at most this far from the attacked spot
	constexpr Real MIN_REINFORCE							= 1500.0f;	///< reinforcements only in batches of at least this value ...
	constexpr UnsignedInt REINFORCE_INTERVAL	= 10 * LOGICFRAMES_PER_SECOND;	///< ... and at most every 10 s
	constexpr Real HOPELESS_FACTOR						= 2.0f;			///< threat > 2 x (helpers + available): give up

	// "Common enemy". The choice is a cost in world units: mean distance from the alliance's
	// bases, a surcharge for strong enemies, a discount for whoever is pressing the alliance.
	constexpr UnsignedInt ENEMY_CHECK_INTERVAL = 5 * LOGICFRAMES_PER_SECOND;	///< like the classic AI
	constexpr UnsignedInt ENEMY_HOLD					= 45 * LOGICFRAMES_PER_SECOND;	///< minimum time to keep an enemy
	constexpr Real STRENGTH_WEIGHT						= 1500.0f;	///< surcharge per "average strength army"
	constexpr Real PRESSURE_WEIGHT						= 3000.0f;	///< largest discount for pressure
	constexpr Real PRESSURE_HALF							= 2000.0f;	///< pressure at which half the discount applies
	constexpr Real PRESSURE_RADIUS						= 450.0f;		///< an enemy this close to an alliance building counts as pressure
	constexpr Real SWITCH_MARGIN							= 1000.0f;	///< switch only if the new enemy is this much cheaper
	constexpr Real URGENT_PRESSURE						= 2000.0f;	///< from this pressure on, switch before the hold time ends

	// Attack mission with pincer.
	constexpr Real ATTACK_MIN_VALUE						= 5000.0f;	///< idle combat value an attack needs ...
	constexpr Int  ATTACK_MIN_UNITS						= 6;				///< ... and this many units
	constexpr Real JOIN_MIN_VALUE							= 2000.0f;	///< if an ally is already gathering, this much is enough ...
	constexpr Int  JOIN_MIN_UNITS							= 3;				///< ... and this many units
	constexpr Int  MAX_ATTACKERS							= 80;
	constexpr Real QUIET_RESERVE							= 0.3f;			///< share of the usual reserve that stays home while no enemy is near the base
	constexpr Real HOME_RADIUS_MARGIN					= 1200.0f;	///< units within base radius plus this margin count as "at home"
	constexpr Real STAGE_MARGIN								= 250.0f;		///< staging point: this far beyond the edge of the build list
	constexpr Real GATHER_RADIUS							= 450.0f;		///< arrived at the staging point
	constexpr Real GATHER_READY_FRACTION			= 0.7f;			///< share (by value) that must have arrived
	constexpr Real GATHER_MIN_FRACTION				= 0.5f;			///< after GATHER_MAX the force sets out with at least this share arrived
	constexpr UnsignedInt GATHER_HARD_MAX			= 120 * LOGICFRAMES_PER_SECOND;	///< the force sets out after this whatever has arrived
	constexpr Real STAGE_SAFE_MARGIN					= 300.0f;		///< the staging point stays this far outside the reach of known armed buildings
	constexpr UnsignedInt GATHER_MAX					= 40 * LOGICFRAMES_PER_SECOND;	///< longest gathering without an ally
	constexpr UnsignedInt GATHER_SYNC_MAX			= 75 * LOGICFRAMES_PER_SECOND;	///< longest wait for the ally
	constexpr UnsignedInt JOIN_WINDOW					= 40 * LOGICFRAMES_PER_SECOND;	///< ally set out this recently: join it
	constexpr Real HUNT_RADIUS								= 700.0f;		///< this close to the target: hunt instead of attack-move
	constexpr Real TIMEOUT_GOOD_RATIO					= 1.2f;			///< the attack clock does not end an attack forecast at this ratio or better
	constexpr Real RETREAT_FRACTION						= 0.35f;		///< below this share of the start value ...
	constexpr Real RETREAT_ODDS								= 1.2f;			///< ... and outnumbered this much on site: retreat
	constexpr Real LOCAL_RADIUS								= 700.0f;		///< radius for the situation at the attack site
	// Planner forecasts (strength ratio = own / enemy under the square law).
	constexpr Real SQUAD_GOAL_RATIO						= 1.3f;			///< a composed squad stops growing at this forecast ratio
	constexpr Real SQUAD_OBJECTIVE_RADIUS			= 800.0f;		///< defenders around the target that count for the forecast
	constexpr Real REINFORCE_RADIUS						= 2500.0f;	///< enemy units this close to the target come to its help ...
	constexpr Real REINFORCE_SHARE						= 0.5f;			///< ... with this share, roughly
	constexpr UnsignedInt GATHER_STRENGTH_MAX	= 100 * LOGICFRAMES_PER_SECOND;	///< longest gathering while more units are needed against them
	constexpr UnsignedInt SQUAD_WANT_TIME			= 120 * LOGICFRAMES_PER_SECOND;	///< a missing role stays a want this long
	constexpr Real LAUNCH_MIN_RATIO						= 0.8f;			///< alone, set out only if the target's defenders are not stronger than this
	constexpr Real COUNTER_MIN_WAVE						= 1500.0f;	///< a wave worth less opens nothing
	constexpr UnsignedInt COUNTER_TIME				= 60 * LOGICFRAMES_PER_SECOND;	///< a counterattack starts within this time
	constexpr UnsignedInt COUNTER_PAUSE				= 180 * LOGICFRAMES_PER_SECOND;	///< from one chance to the next: a stream of single units is no wave
	constexpr Real COUNTER_SCALE							= 0.6f;			///< share of the usual force that is enough then (the forecast counts the losses of the enemy itself)
	constexpr Real OPENING_RATIO							= 1.5f;			///< forecast an attack on an outpost needs
	constexpr Real OPENING_SCALE							= 0.5f;			///< share of the usual force that is enough for one
	constexpr Real OPENING_RADIUS							= 600.0f;		///< buildings this close belong to the same outpost
	constexpr Real LOOK_STEP									= 400.0f;		///< spacing of the places around an enemy base that a look must cover
	constexpr size_t SEARCHERS_MAX						= 4;				///< single units that search the map besides the force
	constexpr Real FINISH_LOSS								= 0.5f;			///< a far superior army breaks an attack off only below this share of its start value
	constexpr Real FINISH_MIN_RATIO						= 0.4f;			///< forecast it sets out at: the next wave is already on its way
	constexpr UnsignedInt FINISH_AFTER				= 30 * LOGICFRAMES_PER_SECOND;	///< superior for this long, not only for a moment
	constexpr Real FINISH_RESERVE							= 0.1f;			///< share of the army that stays home when far superior
	constexpr Real SWEEP_CELL									= 500.0f;		///< width of the map cells searched for the last enemies
	constexpr UnsignedInt SWEEP_TIME					= 90 * LOGICFRAMES_PER_SECOND;	///< a cell not reached by then is given up
	constexpr Real RETREAT_FORECAST_RATIO			= 0.7f;			///< retreat when the fight on site is forecast this badly ...
	constexpr Int  RETREAT_FORECAST_PLANS			= 2;				///< ... in this many plans in a row ...
	constexpr Real RETREAT_FORECAST_LOSS			= 0.85f;		///< ... and the force is below this share of its start value ...
	constexpr Real RETREAT_HOPELESS_RATIO			= 0.4f;			///< ... unless the forecast is this bad
	// After a broken-off attack the next one waits until the force has grown, otherwise the same force
	// runs into the same defence again.
	constexpr Real REGROW_FACTOR							= 1.3f;			///< next attack needs this times the last start value ...
	constexpr UnsignedInt REGROW_TIME					= 180 * LOGICFRAMES_PER_SECOND;	///< ... for at most this long
	constexpr UnsignedInt OBJECTIVE_HOLD			= 20 * LOGICFRAMES_PER_SECOND;	///< keep a target at least this long

	// Fight control.
	constexpr UnsignedInt MICRO_INTERVAL			= LOGICFRAMES_PER_SECOND / 2;	///< twice a second
	constexpr Real MICRO_ENEMY_MARGIN					= 600.0f;		///< enemies this far around the own fighters count
	constexpr Real FOCUS_APPROACH							= 100.0f;		///< a target this far beyond the weapon's reach may be taken
	constexpr Real FOCUS_KILL_SECONDS					= 4.0f;			///< shooters per target: enough to kill it in this time
	constexpr Real SPLASH_MIN									= 30.0f;		///< area damage from this radius on makes clumps dangerous
	constexpr Real SPLASH_SHARE								= 0.3f;			///< ... if such weapons deal this share of the enemy damage nearby
	constexpr Real SPLASH_SPACING_FACTOR			= 1.5f;			///< spacing = largest damage radius times this
	constexpr Real SUPERWEAPON_SPACING				= 150.0f;		///< spacing while an enemy superweapon is (nearly) ready
	constexpr UnsignedInt SUPERWEAPON_WARNING	= 15 * LOGICFRAMES_PER_SECOND;	///< "nearly ready"
	constexpr UnsignedInt SUPERWEAPON_ALARM		= 30 * LOGICFRAMES_PER_SECOND;	///< ready for longer than this: held back, no reason to stay spread
	constexpr UnsignedInt SPREAD_INTERVAL			= 10 * LOGICFRAMES_PER_SECOND;	///< spread a group at most this often
	constexpr Real GROUP_RADIUS								= 500.0f;		///< enemies this close to a group's centre threaten it

	// Raids.
	constexpr UnsignedInt RAID_START					= 2 * 60 * LOGICFRAMES_PER_SECOND;	///< first raid squad from minute 2
	constexpr UnsignedInt RAID_COOLDOWN				= 45 * LOGICFRAMES_PER_SECOND;	///< pause at home between raids
	constexpr UnsignedInt RAID_ASSEMBLE_MAX		= 120 * LOGICFRAMES_PER_SECOND;	///< build and board within this time
	constexpr UnsignedInt RAID_MAX						= 180 * LOGICFRAMES_PER_SECOND;	///< longest raid
	constexpr UnsignedInt RAID_TARGET_HOLD		= 15 * LOGICFRAMES_PER_SECOND;	///< keep a raid target at least this long
	constexpr Real RAID_RETREAT_HEALTH				= 0.5f;			///< fall back below this share of the transport's health
	constexpr Real RAID_RESTART_HEALTH				= 0.7f;			///< a squad leaves again only with the transport above this share
	constexpr UnsignedInt RAID_REPAIR_MAX			= 60 * LOGICFRAMES_PER_SECOND;	///< wait this long for the repair, then the squad breaks up
	constexpr UnsignedInt RAID_REPAIR_PROBE		= 15 * LOGICFRAMES_PER_SECOND;	///< without a repair depot the transport must have gained health by then
	constexpr Int RAID_REPAIR_GAIN						= 20;				///< per mille of the maximum health
	constexpr Int  RAID_KEEP_MONEY						= 500;			///< the squad must leave this much money
	constexpr Int  RAID_MIN_SLOTS							= 3;				///< transports with fewer slots are no raid vehicles
	constexpr Int  RAID_MAX_RIDERS						= 5;
	constexpr Real RAID_CLAIM_RANGE						= 800.0f;		///< new squad units this far beyond the base edge are taken
	constexpr Real RAID_HOME_MARGIN						= 200.0f;		///< home: within the base radius plus this

	// Superweapon target weights (multiply the build cost of a known enemy object in the radius).
	constexpr Real STRIKE_APPROACH_RANGE			= 1500.0f;	///< units this close beyond the own base edge are approaching
	constexpr Real STRIKE_APPROACH_FACTOR			= 1.5f;
	constexpr Real STRIKE_DEFENCE_RANGE				= 1500.0f;	///< armed buildings this close to the own attack target
	constexpr Real STRIKE_DEFENCE_FACTOR			= 1.5f;
	constexpr Real STRIKE_SUPERWEAPON_FACTOR	= 2.0f;
	constexpr Real STRIKE_FRIENDLY_FACTOR			= 2.0f;		///< own and allied objects in the radius count this much against
	// Powers fired by the command layer itself
	constexpr UnsignedInt POWER_INTERVAL			= LOGICFRAMES_PER_SECOND;				///< one power is judged per pass
	constexpr UnsignedInt POWER_REFIRE				= 10 * LOGICFRAMES_PER_SECOND;	///< pause before the same power goes again
	constexpr UnsignedInt POWER_HIT_MEMORY		= 25 * LOGICFRAMES_PER_SECOND;	///< a place hit counts less for this long
	constexpr UnsignedInt POWER_SCAN_AGE			= 60 * LOGICFRAMES_PER_SECOND;	///< a known place is looked at again after this
	constexpr Real POWER_FIGHT_RANGE					= 450.0f;		///< closer than this two sides are in a fight
	constexpr Real POWER_SLOW_UNIT_FACTOR			= 0.4f;			///< units have often left before a superweapon arrives
	constexpr Real POWER_MOVING_FACTOR				= 0.7f;
	constexpr Real POWER_ENEMY_FACTOR					= 1.5f;			///< objects of the enemy the alliance fights right now
	constexpr Real POWER_LANDING_GUARD				= 1.5f;			///< armed enemies count this much against a landing
	constexpr Real POWER_LANDING_RADIUS				= 300.0f;
	constexpr Real SUPERWEAPON_ORDER_SHARE		= 0.6f;			///< share of the price in the fund when the building is ordered
	constexpr UnsignedInt SUPERWEAPON_START_PATIENCE = 120 * LOGICFRAMES_PER_SECOND;	///< an ordered superweapon or airfield holds the money back this long
	// Aircraft
	constexpr UnsignedInt AIR_ADOPT_IDLE			= 45 * LOGICFRAMES_PER_SECOND;	///< an aircraft of a script team parked this long goes to the command layer
	constexpr UnsignedInt AIR_MISSION_MIN			= 5 * LOGICFRAMES_PER_SECOND;		///< take-off clearance: standing jets do not end a mission before
	constexpr UnsignedInt AIR_MISSION_MAX			= 90 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt AIR_SIGHT_AGE				= 3 * LOGICFRAMES_PER_SECOND;		///< mobile targets must have been in sight this lately
	constexpr Int  AIR_MISSIONS_MAX						= 3;				///< strikes at the same time
	constexpr Int  AIR_INTERCEPT_MAX					= 3;
	constexpr Real AIR_INTERCEPT_RANGE				= 1000.0f;	///< enemy aircraft this close to the edge of the base
	constexpr Real AIR_SPEED									= 150.0f;		///< cautious cruising speed, world units per second
	constexpr Real AIR_RECORD_FADE						= 0.98f;		///< per economy pass, half after about five minutes
	constexpr Int  AIR_LOOSE_SHOTS						= 10;				///< shots counted for a weapon without a clip
	constexpr Real AIR_READY_HEALTH						= 0.7f;
	constexpr Real AIR_REPAIR_HEALTH					= 0.4f;			///< helicopters go to the airfield below this
	constexpr Real AIR_ESCORT_STEP						= 200.0f;		///< the helicopters follow when the force has moved this far
	constexpr Int  AIR_HELICOPTERS_MAX				= 4;
	constexpr Real AIR_KIND_PREFERENCE				= 3.0f;			///< jet or helicopter, whichever is due
	constexpr Real AIR_SUPPLY_FACTOR					= 1.3f;			///< power plants and supply centers
	constexpr Real AIR_ARTILLERY_RANGE				= 250.0f;		///< units that reach this far count as artillery
	constexpr Real AIR_ARTILLERY_FACTOR				= 1.6f;
	constexpr Real AIR_ENEMY_FACTOR						= 1.3f;
	constexpr Real BASE_RECALL_THREAT					= 3000.0f;	///< a threat at home this strong recalls the attack
	constexpr Real DEFENCE_RECALL_THREAT			= 1500.0f;	///< with base defence: from this threat on, if the units at home are weaker
	// Marching together
	constexpr Real LEG_LENGTH									= 500.0f;		///< distance between two halts
	constexpr Real LEG_RADIUS									= 300.0f;		///< arrived at a halt
	constexpr Real LEG_MAX_WAIT								= 20.0f;		///< seconds the first ones wait at a halt ...
	constexpr Real FORM_UP_MAX_WAIT						= 30.0f;		///< ... and at the last one
	constexpr Real LEG_MAX_TIME								= 60.0f;		///< seconds a leg may take
	constexpr Real LEG_MAX_DELAY							= 15.0f;		///< seconds a fast unit leaves later at most
	constexpr Real STUCK_MOVE									= 10.0f;		///< less than this in STUCK_TIME is no headway
	constexpr UnsignedInt STUCK_TIME					= 3 * LOGICFRAMES_PER_SECOND;
	constexpr Real ASSAULT_REAR_DELAY					= 3.0f;			///< seconds siege and anti-air units follow behind the front
	constexpr Real FORM_UP_GAP								= 450.0f;		///< the last halt is at least this far from the target
	constexpr Real MARCH_MIN_WAY							= 900.0f;		///< a target closer than this is attacked without a march
	constexpr Real MARCH_NEW_TARGET						= 400.0f;		///< the target moved this far: new legs
	constexpr UnsignedInt ZERO_HOLD_MAX				= 90 * LOGICFRAMES_PER_SECOND;	///< a loaded power waits for the assault this long at most
	constexpr Real ZERO_BLAST_EDGE						= 250.0f;		///< a strike on the target reaches this far
	constexpr UnsignedInt SKILL_INTERVAL			= 15 * LOGICFRAMES_PER_SECOND;	///< between looks at the science lists while points are left
	constexpr UnsignedInt FORM_UP_HOLD				= 40 * LOGICFRAMES_PER_SECOND;	///< longest wait for reinforcements before a hopeless assault
	constexpr UnsignedInt CONTACT_INTERVAL		= 4 * LOGICFRAMES_PER_SECOND;		///< orders because of a contact at most this often
	constexpr UnsignedInt FALL_BACK_TIME			= 5 * LOGICFRAMES_PER_SECOND;
	constexpr Int  MARCH_PATH_CELLS						= 6;				///< width of the way, as for a moving group
	constexpr size_t SITE_TARGETS							= 8;				///< common targets looked at per unit
	// Reinforcements, retreat, repair
	constexpr Real FOLLOW_FRACTION						= 0.2f;			///< a wave is worth at least this share of the force
	constexpr Real FOLLOW_READY								= 0.7f;			///< share that must have arrived
	constexpr UnsignedInt FOLLOW_GATHER_MAX		= 40 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt FOLLOW_WAY_MAX			= 90 * LOGICFRAMES_PER_SECOND;
	constexpr Real RETREAT_WAY								= 500.0f;		///< the rally point is at least this far from the lost fight
	constexpr Real RETREAT_COVER_DELAY				= 3.0f;			///< seconds the healthy front stays behind to cover the others
	constexpr UnsignedInt RETREAT_LEG_MAX			= 45 * LOGICFRAMES_PER_SECOND;	///< longest way to the rally point, and from there home
	constexpr Real REATTACK_RATIO							= 1.0f;			///< forecast from which the force attacks again ...
	constexpr Int  REATTACKS_MAX							= 1;				///< ... this often per attack
	constexpr UnsignedInt REPAIR_INTERVAL			= 5 * LOGICFRAMES_PER_SECOND;
	constexpr Real REPAIR_HEALTH							= 0.5f;			///< below this share of the health a unit goes to a repair pad
	constexpr size_t REPAIR_PER_PAD						= 3;
	constexpr UnsignedInt ATTACK_TIMEOUT			= 480 * LOGICFRAMES_PER_SECOND;	///< longest attack
	constexpr UnsignedInt ATTACK_COOLDOWN			= 20 * LOGICFRAMES_PER_SECOND;	///< pause after an attack
	constexpr Real ATTACK_REINFORCE_VALUE			= 2500.0f;	///< attack reinforcements in batches of at least this value ...
	constexpr UnsignedInt ATTACK_REINFORCE_INTERVAL = 20 * LOGICFRAMES_PER_SECOND;	///< ... at most every 20 s

	// Late game: the command layer spends money above the threshold itself.
	constexpr UnsignedInt LATE_GAME_START			= 6 * 60 * LOGICFRAMES_PER_SECOND;	///< before this the classic AI builds its base
	constexpr Int  LATE_PRODUCE_MONEY					= 2000;			///< from this balance on the command layer buys ...
	constexpr Int  LATE_KEEP_MONEY						= 1000;			///< ... but never below this rest (left for the classic AI)
	constexpr Int  LATE_INFANTRY_MONEY					= 4000;			///< infantry only from this balance on
	constexpr Int  LATE_SAME_TYPE_CAP					= 6;				///< from this many units of one template on, it counts only one third

	// Opening after human play: against the AI humans build the first war factory after about 1.5
	// minutes and have 3 to 6 after 10, buy units from the start and attack from minute 2 to 3 on.
	// Only for Brutal (the pace without a unit limit).
	constexpr UnsignedInt FACTORY_SECOND_START	= 150 * LOGICFRAMES_PER_SECOND;	///< second war factory from 2:30 ...
	constexpr UnsignedInt FACTORY_THIRD_START	= 300 * LOGICFRAMES_PER_SECOND;	///< ... a third from 5:00
	constexpr UnsignedInt FACTORY_PENDING_PATIENCE = 45 * LOGICFRAMES_PER_SECOND;	///< a priority build that stays open this long is stuck, not waiting
	constexpr Int  FACTORY_KEEP_MONEY					= 300;			///< money left after paying the factory
	constexpr UnsignedInt EARLY_PRODUCTION_START = 180 * LOGICFRAMES_PER_SECOND;	///< own unit purchases from minute 3
	constexpr UnsignedInt EARLY_ATTACK_UNTIL		= 8 * 60 * LOGICFRAMES_PER_SECOND;	///< smaller attacks until minute 8 ...
	constexpr Real EARLY_ATTACK_MIN_VALUE			= 2500.0f;	///< ... from this idle combat value ...
	constexpr Int  EARLY_ATTACK_MIN_UNITS			= 4;				///< ... and this many units

	// Sustainable economy. Money values are in build cost units.
	constexpr UnsignedInt ECONOMY_INTERVAL		= 5 * LOGICFRAMES_PER_SECOND;		///< economy check every 5 s
	constexpr Real SUPPLY_NEAR_RADIUS					= 700.0f;		///< supply depots this close to an own supply center count
	constexpr Real EXPAND_RESERVE							= 12000.0f;	///< below this, open up a new depot ...
	constexpr Int  EXPAND_MIN_CASH							= 6000;			///< ... that still holds at least this much
	constexpr UnsignedInt EXPAND_INTERVAL			= 90 * LOGICFRAMES_PER_SECOND;	///< at most one expansion every 90 s
	constexpr UnsignedInt ECONOMY_START				= 8 * 60 * LOGICFRAMES_PER_SECOND;	///< before this the classic AI builds its base and depots
	constexpr Real PERMANENT_RESERVE					= 25000.0f;	///< below this, build permanent income ...
	constexpr UnsignedInt PERMANENT_START			= 20 * 60 * LOGICFRAMES_PER_SECOND;	///< ... at the latest from minute 20
	constexpr Real DEPLETED_RESERVE						= 5000.0f;		///< below this the depots count as depleted: more permanent income
	// Hackers (China) earn money independent of the depots, inside the internet center (the free slots)
	// and outside it (anywhere); the target grows with the time and with how weak the depots are.
	constexpr UnsignedInt HACKER_START				= 4 * 60 * LOGICFRAMES_PER_SECOND;	///< first hackers from minute 4
	constexpr UnsignedInt HACKER_MORE_START		= 10 * 60 * LOGICFRAMES_PER_SECOND;	///< larger base target from minute 10
	constexpr Int  HACKERS_BASE								= 3;				///< base target from HACKER_START ...
	constexpr Int  HACKERS_BASE_LATE					= 5;				///< ... and from HACKER_MORE_START
	constexpr Int  HACKERS_DEPLETING_EXTRA		= 3;				///< supplies run low: more ...
	constexpr Int  HACKERS_DEPLETED_EXTRA			= 3;				///< ... depots depleted: even more
	constexpr Int  HACKERS_FEW_DEPOTS_EXTRA		= 2;				///< at most one depot with content left in reach
	constexpr Int  HACKERS_NO_CENTER_EXTRA		= 4;				///< no supply center at all
	constexpr Int  HACKERS_MAX								= 14;
	// Lead time: hackers rank up only by hacking (experience per payment), and the elite rank pays
	// much more. They must be at work early enough to have ranked up when the depots run dry.
	constexpr UnsignedInt RATE_WINDOW					= 60 * LOGICFRAMES_PER_SECOND;	///< gather rate measured over a minute
	constexpr UnsignedInt HACKER_LEAD_START		= 3 * 60 * LOGICFRAMES_PER_SECOND;	///< lead-time hackers from minute 3
	constexpr Real HACKER_LEAD_MARGIN					= 2.0f;		///< minutes added to the time a hacker needs to reach elite
	constexpr Real PERMANENT_LEAD							= 5.0f;		///< permanent income buildings this many minutes before the depots run dry
	constexpr Real NO_FORECAST								= 999.0f;	///< minutes left when nothing is gathered
	// Growth: spread out early and take as much income as possible -- further depots, tech
	// buildings (oil derricks), hackers, drop zones, black markets -- not only replace the depots
	// once they run dry. The money left after paying is the only brake.
	constexpr UnsignedInt GROWTH_EXPAND_START		= 90 * LOGICFRAMES_PER_SECOND;	///< open up further depots from 1:30 ...
	constexpr UnsignedInt GROWTH_EXPAND_INTERVAL	= 45 * LOGICFRAMES_PER_SECOND;	///< ... at most one per 45 s ...
	constexpr Int  GROWTH_EXPAND_MIN_CASH				= 8000;			///< ... at depots holding at least this much ...
	constexpr Int  GROWTH_EXPAND_RESERVE				= 500;			///< ... if this much money is left after paying the centre
	constexpr Real GROWTH_SAFE_RADIUS						= 600.0f;		///< no enemy with ...
	constexpr Real GROWTH_SAFE_THREAT						= 600.0f;		///< ... this much combat value this close to the depot
	constexpr UnsignedInt GROWTH_PERMANENT_START	= 3 * 60 * LOGICFRAMES_PER_SECOND;	///< first permanent income building from minute 3 ...
	constexpr Int  GROWTH_PERMANENT_RESERVE		= 800;			///< ... if this much money is left after paying it
	constexpr UnsignedInt GROWTH_SECOND_START		= 6 * 60 * LOGICFRAMES_PER_SECOND;	///< a second one from minute 6 ...
	constexpr Int  GROWTH_SECOND_RESERVE				= 1500;			///< ... with this much left
	constexpr UnsignedInt HACKER_INVEST_START		= 60 * LOGICFRAMES_PER_SECOND;	///< hackers as investment from minute 1:
	constexpr Int  HACKER_INVEST_BASE					= 2;				///< this many ...
	constexpr UnsignedInt HACKER_INVEST_STEP		= 60 * LOGICFRAMES_PER_SECOND;	///< ... plus one every minute ...
	constexpr Int  HACKERS_INVEST_MAX					= 20;				///< ... up to this many ...
	constexpr Real HACKER_PAYBACK_MAX					= 12.0f;		///< ... while one pays back its cost within this many minutes at the lowest rank
	constexpr Int  HACKERS_PER_CENTER					= 8;				///< an internet centre holds about this many
	constexpr Real INVEST_MIN_RATIO						= 0.8f;			///< growth waits while the own army is forecast this much weaker
	constexpr Int  TRUCKS_PER_CENTER					= 3;				///< supply trucks: at most this many per supply center ...
	constexpr Int  TRUCKS_PER_DEPOT						= 2;				///< ... and two per depot with content, plus one
	constexpr Int  ECONOMY_KEEP_MONEY					= 300;			///< economy investments may go lower
	constexpr UnsignedInt CAPTURE_START				= 60 * LOGICFRAMES_PER_SECOND;	///< capture tech buildings (oil derricks) from minute 1
	constexpr Real CAPTURE_RANGE							= 4000.0f;	///< only this close to the own base
	constexpr UnsignedInt CAPTURE_START_SLOW	= 180 * LOGICFRAMES_PER_SECOND;	///< without early growth: from minute 3 ...
	constexpr Real CAPTURE_RANGE_SLOW					= 2500.0f;	///< ... this close, the nearest first
	constexpr Real CAPTURE_SAFE_RADIUS				= 500.0f;		///< no enemy with ...
	constexpr Real CAPTURE_SAFE_THREAT				= 300.0f;		///< ... this much combat value within this radius
	constexpr UnsignedInt CAPTURE_TIMEOUT			= 90 * LOGICFRAMES_PER_SECOND;	///< longest capture

	// Opening by starting cash. Standard (from LOW_CASH_LIMIT to below RICH_CASH_LIMIT) keeps the tuning
	// constants unchanged. Low: money thresholds of the late game lower, supply trucks earlier. Rich (Brutal
	// only for production and factories): thresholds scale with the cash, units from OPENING_RICH_PRODUCTION,
	// further war factories from the first and second minute.
	constexpr Int LOW_CASH_LIMIT							= 7500;
	constexpr Int RICH_CASH_LIMIT							= 20000;
	constexpr Real LOW_MONEY_SCALE						= 0.75f;
	constexpr UnsignedInt LOW_TRUCK_START			= 60 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt OPENING_RICH_PRODUCTION	= 60 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt RICH_FACTORY_SECOND	= 60 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt RICH_FACTORY_THIRD	= 120 * LOGICFRAMES_PER_SECOND;

	enum class CashClass { LOW, STANDARD, RICH };

	Int startingCash( void )
	{
		return TheGameInfo ? static_cast<Int>( TheGameInfo->getStartingCash().countMoney() ) : 10000;
	}

	CashClass cashClass( void )
	{
		const Int cash = startingCash();
		if (cash <= LOW_CASH_LIMIT)
			return CashClass::LOW;
		return (cash >= RICH_CASH_LIMIT) ? CashClass::RICH : CashClass::STANDARD;
	}

	// Multiplies the money thresholds of the late game (LATE_*_MONEY).
	Real cashScale( void )
	{
		switch (cashClass())
		{
			case CashClass::LOW:	return LOW_MONEY_SCALE;
			case CashClass::RICH:	return std::clamp( static_cast<Real>( startingCash() ) / 10000.0f, 2.0f, 5.0f );
			default:							return 1.0f;
		}
	}

	Int scaledMoney( Int money )
	{
		return static_cast<Int>( static_cast<Real>( money ) * cashScale() + 0.5f );
	}

	// Memory (no map knowledge): enemy units count for this long after they were last seen; buildings until
	// the AI sees that they are gone. Scouting: from SCOUT_START one cheap unit visits the start positions
	// nobody has looked at yet, at most SCOUT_TIMEOUT per target.
	constexpr UnsignedInt UNIT_MEMORY					= 180 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt SCOUT_START					= 30 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt SCOUT_TIMEOUT				= 150 * LOGICFRAMES_PER_SECOND;
	constexpr Int  RESCOUT_AGE								= 90;				///< seconds after which a known place is looked at again
	constexpr Real RESCOUT_RADIUS							= 500.0f;		///< what was seen this close to a place counts for it
	constexpr UnsignedInt RESCOUT_PAUSE				= 120 * LOGICFRAMES_PER_SECOND;	///< after a lost scout or a place it did not reach
	constexpr Int SCOUT_MIN_HOME							= 3;		///< a scout only goes when this many idle units are at home

	// Enemy model (from the memory). Rush: enemy combat units in the own base before RUSH_UNTIL; for
	// RUSH_HOLD afterwards RUSH_RESERVE more of the army stays home and growth pauses. Turtle: known armed
	// enemy buildings worth TURTLE_RATIO times his seen army (at least TURTLE_MIN_VALUE); attacks wait for
	// TURTLE_ATTACK_SCALE times the force. Air: aircraft are AIR_SHARE of his seen army; units that hit
	// air count AIR_PREFERENCE times when buying, and while the own anti-air value is below his air share
	// (at most AIR_DEFENSE_MAX) a factory buys anti-air first. Stealth: known enemy units that can stealth
	// worth STEALTH_MIN_VALUE; one stealth detecting building is built. Turtle, air and stealth hold for
	// MODEL_HOLD after the pattern was last seen, so that units coming and going in the memory do not flip them.
	constexpr UnsignedInt RUSH_UNTIL					= 8 * 60 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt RUSH_HOLD						= 180 * LOGICFRAMES_PER_SECOND;
	constexpr Real RUSH_RESERVE								= 0.2f;
	constexpr Real TURTLE_RATIO								= 1.5f;
	constexpr Real TURTLE_MIN_VALUE						= 2000.0f;
	constexpr Real TURTLE_ATTACK_SCALE				= 1.5f;
	constexpr Real AIR_SHARE									= 0.25f;
	constexpr Real AIR_PREFERENCE							= 2.0f;
	constexpr Real AIR_DEFENSE_MAX						= 0.5f;
	constexpr Real STEALTH_MIN_VALUE					= 300.0f;
	constexpr Int STEALTH_DETECTOR_UNITS			= 2;		///< units that detect stealth bought while stealth is known
	constexpr UnsignedInt MODEL_HOLD					= 120 * LOGICFRAMES_PER_SECOND;

	// Superweapon limit: the one own superweapon is the key building; idle combat units at home worth up to
	// this much stay beside it, the nearest first, and attacks leave them out.
	constexpr Real SUPERWEAPON_GUARD_VALUE		= 1500.0f;
	constexpr Real SUPERWEAPON_GUARD_RADIUS		= 200.0f;

	// Start protection: nobody can attack before it ends. Until GRACE_ARMY_LEAD before the end the money
	// goes into economy and tech (growth acts as if the end had come already), then into the army; the
	// first attack gathers GRACE_GATHER_LEAD before the end and sets out GRACE_LAUNCH_LEAD before it, so
	// it arrives when the protection falls.
	constexpr UnsignedInt GRACE_ARMY_LEAD			= 3 * 60 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt GRACE_FACTORY_LEAD	= 60 * LOGICFRAMES_PER_SECOND;	///< more war factories this much before the army
	constexpr UnsignedInt GRACE_GATHER_LEAD		= 90 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt GRACE_LAUNCH_LEAD		= 30 * LOGICFRAMES_PER_SECOND;

	UnsignedInt graceLeft( void )
	{
		const UnsignedInt end = TheGameLogic->getGraceEndFrame();
		const UnsignedInt now = TheGameLogic->getFrame();
		return end > now ? end - now : 0;
	}

	// Throttles of the command layer per difficulty. Brutal uses the tuning constants above unchanged;
	// Easy and Medium react slower, keep more at home, attack with bigger and rarer forces, start the
	// late game later, order fewer units at once and invest less in the economy.
	struct Pace
	{
		UnsignedInt checkInterval;		///< frames between two passes of the command layer (reaction time)
		Real reserveFraction;				///< share of the army that stays home
		Real attackScale;						///< multiplies the minimum value and unit count of an attack
		Real cooldownScale;					///< multiplies the pause after a mission
		UnsignedInt lateStart;			///< late game spending from this frame
		Int lateMaxUnits;						///< units ordered per pass in the late game (0 = no limit)
		Bool assistDuringAttack;		///< may help an ally while an own attack runs (concurrent missions)
		Real economyScale;					///< multiplies the hacker target
	};

	const Pace &difficultyPace( GameDifficulty difficulty )
	{
		static const Pace hard = { CHECK_INTERVAL, RESERVE_FRACTION, 1.0f, 1.0f, LATE_GAME_START, 0, TRUE, 1.0f };
		static const Pace normal = { 4 * LOGICFRAMES_PER_SECOND, 0.45f, 1.3f, 1.5f, 7 * 60 * LOGICFRAMES_PER_SECOND, 3, TRUE, 0.75f };
		static const Pace easy = { 8 * LOGICFRAMES_PER_SECOND, 0.6f, 1.8f, 2.5f, 10 * 60 * LOGICFRAMES_PER_SECOND, 2, FALSE, 0.5f };
		switch (difficulty)
		{
			case DIFFICULTY_EASY:		return easy;
			case DIFFICULTY_NORMAL:	return normal;
			default:								return hard;
		}
	}

	// The personality shifts the throttles of the difficulty: aggressive keeps less at home and attacks
	// earlier and more often, the technician invests (hackers) and attacks later, the turtle keeps much at
	// home and attacks only with a large force (and builds base defences, updateDefences).
	Pace paceFor( GameDifficulty difficulty, Int personality, Int tier, UnsignedInt64 partsOff, UnsignedInt now )
	{
		Pace p = difficultyPace( difficulty );
		if (difficulty == DIFFICULTY_HARD)
		{
			// Tiers above Brutal and the pressure of the late game (AITier.h)
			const AITierRules::TierPace t = AITierRules::tierPace( (partsOff & AI_PART_TIER) ? 0 : tier );
			if (t.checkInterval != static_cast<Int>( p.checkInterval ))
				p.checkInterval = static_cast<UnsignedInt>( t.checkInterval );
			p.reserveFraction = std::clamp( p.reserveFraction + t.reserveDelta, 0.05f, 0.8f );
			p.attackScale *= t.attackScale;
			p.cooldownScale *= t.cooldownScale;
			p.economyScale *= t.economyScale;
			if ((partsOff & AI_PART_LATE_PRESSURE) == 0)
			{
				const AITierRules::Pressure late = AITierRules::latePressure( static_cast<Int>( now / LOGICFRAMES_PER_SECOND ), 0, 0, 0, 0 );
				p.attackScale *= late.attackScale;
				p.cooldownScale *= late.cooldownScale;
			}
		}
		switch (personality)
		{
			case AI_PERSONALITY_AGGRESSIVE:
				p.reserveFraction = std::max( p.reserveFraction - 0.1f, 0.05f );
				p.attackScale *= 0.75f;
				p.cooldownScale *= 0.6f;
				break;
			case AI_PERSONALITY_TECHNICIAN:
				p.attackScale *= 1.25f;
				p.cooldownScale *= 1.2f;
				p.economyScale *= 1.5f;
				break;
			case AI_PERSONALITY_TURTLE:
				p.reserveFraction = std::min( p.reserveFraction + 0.15f, 0.8f );
				p.attackScale *= 1.4f;
				p.cooldownScale *= 1.5f;
				break;
			default:
				break;
		}
		return p;
	}

	constexpr Int TURTLE_DEFENCES							= 4;		///< base defence buildings of the turtle
	constexpr Real DEFENCE_SITE_RADIUS				= 40.0f;	///< a defence this near to an ordered site holds it
	constexpr UnsignedInt OWN_ORDER_TIMEOUT		= 60 * LOGICFRAMES_PER_SECOND;	///< an own order not started by then (money there) is withdrawn
	constexpr Real TECHNICIAN_UPGRADE_MONEY		= 0.5f;	///< the technician buys upgrades with this share of LATE_KEEP_MONEY left

	// Beacons with human partners.
	constexpr Real MARK_HELP_RADIUS					= 500.0f;		///< a partner beacon this near to one of his buildings asks for help
	constexpr Real MARK_RADIUS							= 350.0f;		///< known enemy objects this near to a beacon are its target
	constexpr UnsignedInt MARK_TIME					= 180 * LOGICFRAMES_PER_SECOND;	///< an attack beacon counts this long
	constexpr UnsignedInt RETREAT_BEACON_TIME	= 20 * LOGICFRAMES_PER_SECOND;	///< the own retreat beacon stays this long
	constexpr Real MARK_REACHED							= 200.0f;		///< attackers this near to an empty marked spot: done
	constexpr Real MARK_START_RADIUS				= 500.0f;		///< nothing known at the mark: the enemy whose start position is this near
	constexpr Real ASK_HELP_THREAT					= 2.0f * MIN_THREAT;	///< own base threat from which the AI asks its partners for help

	// Hacker economics from the data of a hacker template (HackInternetAIUpdate module): money per
	// minute at each rank and the frames a new hacker needs from the factory to the elite rank.
	struct HackerEconomy
	{
		Bool valid;
		Real incomePerMinute[LEVEL_COUNT];
		UnsignedInt framesToElite;
	};

	HackerEconomy hackerEconomy( const ThingTemplate *t, const Player *player, Bool inCenter )
	{
		HackerEconomy e;
		e.valid = FALSE;
		e.framesToElite = 0;
		for (Int r = 0; r < LEVEL_COUNT; ++r)
			e.incomePerMinute[r] = 0.0f;
		if (t == nullptr)
			return e;
		const HackInternetAIUpdateModuleData *data = nullptr;
		const ModuleInfo &modules = t->getBehaviorModuleInfo();
		for (Int i = 0; i < modules.getCount() && data == nullptr; ++i)
		{
			if (modules.getNthName( i ).compareNoCase( "HackInternetAIUpdate" ) == 0)
				data = static_cast<const HackInternetAIUpdateModuleData *>( modules.getNthData( i ) );
		}
		if (data == nullptr)
			return e;
		const UnsignedInt delay = (inCenter && data->m_cashUpdateDelayFast > 0) ? data->m_cashUpdateDelayFast : data->m_cashUpdateDelay;
		if (delay == 0)
			return e;
		const Real paymentsPerMinute = static_cast<Real>(60 * LOGICFRAMES_PER_SECOND) / static_cast<Real>(delay);
		e.incomePerMinute[LEVEL_REGULAR] = static_cast<Real>(data->m_regularCashAmount) * paymentsPerMinute;
		e.incomePerMinute[LEVEL_VETERAN] = static_cast<Real>(data->m_veteranCashAmount) * paymentsPerMinute;
		e.incomePerMinute[LEVEL_ELITE] = static_cast<Real>(data->m_eliteCashAmount) * paymentsPerMinute;
		e.incomePerMinute[LEVEL_HEROIC] = static_cast<Real>(data->m_heroicCashAmount) * paymentsPerMinute;
		UnsignedInt payments = 0;
		const Int xpElite = t->getExperienceRequired( LEVEL_ELITE );
		if (data->m_xpPerCashUpdate > 0 && xpElite > 0)
			payments = (static_cast<UnsignedInt>(xpElite) + data->m_xpPerCashUpdate - 1) / data->m_xpPerCashUpdate;
		const Int buildFrames = t->calcTimeToBuild( player );
		e.framesToElite = static_cast<UnsignedInt>(buildFrames > 0 ? buildFrames : 0) + data->m_unpackTime + payments * delay;
		e.valid = TRUE;
		return e;
	}

	Real distSqr2D( const Coord3D *a, const Coord3D *b )
	{
		Real dx = a->x - b->x;
		Real dy = a->y - b->y;
		return dx*dx + dy*dy;
	}

	// Economy traits. Zero Hour marks the buildings with FS_ kinds and hackers with MONEY_HACKER;
	// the Generals data lacks these kinds. Fallback there: supply centers are buildings with
	// CASH_GENERATOR (like AIPlayer::findSupplyCenter), hackers have the HackInternet behaviour, and
	// drop zone, black market and internet center are recognized by the template name.
	Bool templateNameHas( const ThingTemplate *t, const char *part )
	{
		return t != nullptr && strstr( t->getName().str(), part ) != nullptr;
	}

	Bool isHackerTemplate( const ThingTemplate *t )
	{
		return t->isKindOf( KINDOF_MONEY_HACKER ) || templateNameHas( t, "Hacker" );
	}

	Bool isHarvesterTemplate( const ThingTemplate *t )
	{
		return t->isKindOf( KINDOF_HARVESTER );
	}

	Bool isHackerObject( const Object *obj )
	{
		if (obj->isKindOf( KINDOF_MONEY_HACKER ))
			return TRUE;
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		return ai != nullptr && ai->getHackInternetAIInterface() != nullptr;
	}

	/// Slot of a skirmish or network player ("player<slot>"), otherwise -1.
	Int slotOfPlayer( const Player *p )
	{
		const AsciiString name = KEYNAME( p->getPlayerNameKey() );
		const char *c = name.str();
		return strncmp( c, "player", 6 ) == 0 && c[6] >= '0' && c[6] <= '9' && c[7] == 0 ? c[6] - '0' : -1;
	}

	Bool isEconomyKind( const ThingTemplate *t, KindOfType kind )
	{
		if (t == nullptr)
			return FALSE;
		if (t->isKindOf( kind ))
			return TRUE;
		switch (kind)
		{
			case KINDOF_FS_SUPPLY_CENTER:		return t->isKindOf( KINDOF_STRUCTURE ) && t->isKindOf( KINDOF_CASH_GENERATOR );
			case KINDOF_FS_SUPPLY_DROPZONE:	return templateNameHas( t, "SupplyDropZone" );
			case KINDOF_FS_BLACK_MARKET:		return templateNameHas( t, "BlackMarket" );
			case KINDOF_FS_INTERNET_CENTER:	return templateNameHas( t, "InternetCenter" );
			case KINDOF_FS_WARFACTORY:			return t->isKindOf( KINDOF_STRUCTURE ) && (templateNameHas( t, "WarFactory" ) || templateNameHas( t, "ArmsDealer" ));
			default:												return FALSE;
		}
	}

	// Mobile combat unit: infantry or vehicle with a weapon and a valid locomotor; no dozer, harvester or drone.
	Bool isMobileCombatUnit( const Object *obj )
	{
		if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_STRUCTURE ) || obj->isKindOf( KINDOF_IMMOBILE )
			|| obj->testStatus( OBJECT_STATUS_IMMOBILE ))
			return FALSE;
		if (!obj->isKindOf( KINDOF_INFANTRY ) && !obj->isKindOf( KINDOF_VEHICLE ))
			return FALSE;
		if (obj->isKindOf( KINDOF_DOZER ) || obj->isKindOf( KINDOF_HARVESTER ) || obj->isKindOf( KINDOF_DRONE )
			|| obj->isKindOf( KINDOF_IGNORED_IN_GUI ) || obj->isKindOf( KINDOF_PROJECTILE ))
			return FALSE;
		if (isHackerObject( obj ))
			return FALSE;	// hackers earn money and stay out of combat
		const AIUpdateInterface *ai = obj->getAI();
		if (ai == nullptr || ai->getLocomotorSet().getValidSurfaces() == 0)
			return FALSE;
		return obj->isAbleToAttack();
	}

	// Visible to the AI: not stealthed, or detected (it sees no more than a player would).
	Bool isVisibleToAI( const Object *obj )
	{
		return !obj->testStatus( OBJECT_STATUS_STEALTHED ) || obj->testStatus( OBJECT_STATUS_DETECTED );
	}

	// Combat value of a unit: its build cost (at least 50, so free units count too).
	Real unitValue( const Object *obj )
	{
		Int cost = obj->getTemplate()->friend_getBuildCost();
		return static_cast<Real>(cost > 50 ? cost : 50);
	}

	struct HelperCandidate
	{
		Object *obj;
		Real value;
		Real distSqr;
		Bool idle;
	};

	// Total order without addresses: idle units first, then the nearest, then ObjectID.
	bool helperBefore( const HelperCandidate &a, const HelperCandidate &b )
	{
		if (a.idle != b.idle)
			return a.idle;
		if (a.distSqr != b.distSqr)
			return a.distSqr < b.distSqr;
		return a.obj->getID() < b.obj->getID();
	}

	// Picture per player for choosing the enemy (one pass over the object list).
	struct PlayerPicture
	{
		Real army;					///< combat value of the visible mobile combat units
		Real structX, structY;	///< sum of building positions
		Int structures;
		Real unitX, unitY;		///< sum of unit positions
		Int units;
		Real pressure;			///< combat value of this player near alliance buildings
	};

	Bool pictureCenter( const PlayerPicture &p, Coord3D *pos )
	{
		pos->zero();
		if (p.structures > 0)
		{
			pos->x = p.structX / static_cast<Real>(p.structures);
			pos->y = p.structY / static_cast<Real>(p.structures);
			return TRUE;
		}
		if (p.units > 0)
		{
			pos->x = p.unitX / static_cast<Real>(p.units);
			pos->y = p.unitY / static_cast<Real>(p.units);
			return TRUE;
		}
		return FALSE;
	}

	// Adds health to the group of a profile in a force for the combat model.
	void addHealth( std::vector<AICombat::Group> *force, Int profile, float health )
	{
		for (size_t i = 0; i < force->size(); ++i)
		{
			if ((*force)[i].profile == profile)
			{
				(*force)[i].health += health;
				return;
			}
		}
		AICombat::Group g;
		g.profile = profile;
		g.health = health;
		force->push_back( g );
	}

	void addToGroup( AIGroup **group, Object *obj )
	{
		if (*group == nullptr)
			*group = TheAI->createGroup();
		if (*group)
			(*group)->add( obj );
	}
}

// ------------------------------------------------------------------------------------------------
AICommanderPlayer::AICommanderPlayer( Player *p ) : AISkirmishPlayer( p ),
	m_assistAlly( -1 ),
	m_assistThreat( 0.0f ),
	m_assistStartFrame( 0 ),
	m_assistLastThreatFrame( 0 ),
	m_nextAssistCheckFrame( 0 ),
	m_assistCooldownFrame( 0 ),
	m_assistMissions( 0 ),
	m_enemyChosenFrame( 0 ),
	m_attackPhase( CommanderAttackPhase::NONE ),
	m_attackEnemy( -1 ),
	m_objectiveID( INVALID_ID ),
	m_attackPhaseFrame( 0 ),
	m_attackStartValue( 0.0f ),
	m_attackReinforceFrame( 0 ),
	m_attackCooldownFrame( 0 ),
	m_gatherReady( FALSE ),
	m_attackMissions( 0 ),
	m_unitsBuilt( 0 ),
	m_upgradesBought( 0 ),
	m_nextEconomyFrame( 0 ),
	m_nextExpandFrame( 0 ),
	m_nextEconomyReportFrame( 0 ),
	m_economyOrders( 0 ),
	m_economyNeed( 0 ),
	m_powerPlant( nullptr ),
	m_powerPlantFrame( 0 ),
	m_underpoweredFrames( 0 ),
	m_lastPowerSampleFrame( 0 ),
	m_nextPowerLogFrame( 0 ),
	m_marchMission( 0 ),
	m_marchContactFrame( 0 ),
	m_sorties( 0 ),
	m_nextAirLogFrame( 0 ),
	m_lastPowersSample( 0 ),
	m_nextPowersLogFrame( 0 ),
	m_nextMixLogFrame( 0 ),
	m_nextPostFrame( 0 ),
	m_scriptLogPass( 0 ),
	m_squadWant( 0 ),
	m_squadFail( GATE_SQUAD_SHARES ),
	m_gateCount(),
	m_phaseFrames(),
	m_lastPhaseSample( 0 ),
	m_gateValue( 0.0f ),
	m_gateNeeded( 0.0f ),
	m_gateUnits( 0 ),
	m_gateNeededUnits( 0 ),
	m_nextGateLogFrame( 0 ),
	m_squadWantFrame( 0 ),
	m_nextSquadLogFrame( 0 ),
	m_nextThreatLogFrame( 0 ),
	m_threatCacheFrame( 0xFFFFFFFFu ),
	m_threatCache( FALSE ),
	m_heldFrames( 0 ),
	m_lastThreatSampleFrame( 0 ),
	m_captureUnit( INVALID_ID ),
	m_captureTarget( INVALID_ID ),
	m_captureFrame( 0 ),
	m_captures( 0 ),
	m_reserveMark( 0.0f ),
	m_reserveMarkFrame( 0 ),
	m_gatherRate( 0.0f ),
	m_hackerLead( FALSE ),
	m_unitReserve( 0 ),
	m_objectiveFrame( 0 ),
	m_forecastPlanFrame( 0 ),
	m_forecastBad( 0 ),
	m_regrowValue( 0.0f ),
	m_regrowUntil( 0 ),
	m_nextMicroFrame( 0 ),
	m_nextSpreadFrame( 0 ),
	m_microFocus( 0 ),
	m_microKite( 0 ),
	m_microSpread( 0 ),
	m_nextMicroReportFrame( 0 ),
	m_raidPhase( CommanderRaidPhase::NONE ),
	m_raidTransport( INVALID_ID ),
	m_raidTarget( INVALID_ID ),
	m_raidPhaseFrame( 0 ),
	m_raidCooldownFrame( 0 ),
	m_raidTargetFrame( 0 ),
	m_raidRidersWanted( 0 ),
	m_raidRepairHealth( 0 ),
	m_raidRepairSince( 0 ),
	m_raids( 0 )
{
	m_loggedGuardCount = 0;
	m_openingLogged = FALSE;
	m_march = CommanderMarch::NONE;
	m_leg = 0;
	m_legFrame = m_legArrivedFrame = 0;
	m_marchTarget.zero();
	m_rallyPos.zero();
	m_departGoal.zero();
	m_contactFrame = m_fallBackUntil = 0;
	m_followersSet = FALSE;
	m_followersFrame = 0;
	m_followersPos.zero();
	m_retreatHome = FALSE;
	m_reattacks = 0;
	m_nextRepairFrame = 0;
	m_scout = INVALID_ID;
	m_scoutTarget.zero();
	m_scoutFrame = 0;
	m_startsSeen = 0;
	m_startPositionsRead = FALSE;
	m_rushSeenFrame = 0;
	m_turtleSeenFrame = 0;
	m_airSeenFrame = 0;
	m_stealthSeenFrame = 0;
	m_nextPowerFrame = 0;
	m_superweaponFund = 0;
	m_superweaponFundFree = FALSE;
	m_superweaponIncomeMark = 0;
	m_superweaponOpenFrame = 0;
	m_nextFundLogFrame = 0;
	m_zeroFrame = m_zeroImpact = 0;
	m_zeroPowers = m_zeroFlights = 0;
	m_rescoutFrame = 0;
	m_nextSkillFrame = 0;
	m_planFrame = 0;
	m_escorting = FALSE;
	m_escortPos.zero();
	m_airLost = m_airDestroyed = 0.0f;
	m_airFund = 0;
	m_airFundFree = FALSE;
	m_airIncomeMark = m_airOpenFrame = 0;
	m_strikeHeldSince.clear();
	m_personality = AI_PERSONALITY_STANDARD;
	m_tier = AI_TIER_BRUTAL;
	m_nextBonusFrame = 0;
	m_nextTimingLogFrame = 0;
	m_lists.valid = FALSE;
	m_lists.frame = 0;
	for (Int i = 0; i < TIMED_STEPS; ++i)
		m_stepMicros[i] = m_stepMax[i] = 0;
	m_passMicros = m_passMax = 0;
	m_timedPasses = 0;
	for (Int i = 0; i < FG_COUNT; ++i)
		m_factoryGate[i] = 0;
	m_factoryLastHave = m_factoryLastWanted = m_factoryLastFree = 0;
	m_nextFactoryLogFrame = 0;
	m_holderName.clear();
	m_holderSince = 0;
	m_factoryReserve = 0;
	for (Int i = 0; i < SPEND_COUNT; ++i)
		m_spent[i] = 0;
	m_moneyMark = 0;
	m_withdrawnMark = m_depositedMark = 0;
	m_nextWorkerFrame = m_nextParallelFrame = m_nextWorkerLogFrame = m_nextGuardFrame = 0;
	m_headquartersLostFrame = 0;
	m_headquartersWait = FALSE;
	m_workersLast = 0;
	m_workersOrdered = m_workersLost = m_headquartersOrders = m_guardOrders = 0;
	m_blockedName.clear();
	m_markSeen = INVALID_ID;
	m_markBeacon = INVALID_ID;
	m_markPos.zero();
	m_markFrame = 0;
	m_markEnemy = -1;
	m_ownBeacon = INVALID_ID;
	m_ownBeaconKind = OWN_BEACON_ATTACK;
	m_ownBeaconUntil = 0;
	m_modelRush = FALSE;
	m_modelTurtle = FALSE;
	m_modelAir = FALSE;
	m_modelStealth = FALSE;
	m_enemyAirShare = 0.0f;
	m_loggedModel = 0;
	m_assistPos.zero();
	m_assistAnchor.zero();
	m_stagePos.zero();
	m_objectivePos.zero();
	m_lastReinforceFrame = 0;
	// Spread the players' checks over different frames (load only; order does not matter).
	m_nextAssistCheckFrame = TheGameLogic->getFrame() + CHECK_INTERVAL + static_cast<UnsignedInt>(p->getPlayerIndex());
	m_planner.init( p );
	m_partsOff = TheGlobalData->m_aiParts.offFor( slotOfPlayer( p ) );
	m_planner.setSiteSupport( !partOff( AI_PART_SITE_SUPPORT ) );
	m_planner.setMarkParked( !partOff( AI_PART_PARKED ) );
	if (m_partsOff != 0)
	{
		char line[96];
		WWFormat::Into(line, "AIOFF {:d} player {:d} parts {:d} high {:d}", TheGameLogic->getFrame(), p->getPlayerIndex(), static_cast<Int>( m_partsOff & 0xFFFFFFFFu ), static_cast<Int>( m_partsOff >> 32 ));	// negative: an unknown name
		GameEngine_RunnerLog( line );
	}
}

AICommanderPlayer::~AICommanderPlayer()
{
}

AICommanderPlayer *AICommanderPlayer::commanderOf( Player *p )
{
	if (p == nullptr)
		return nullptr;
	return dynamic_cast<AICommanderPlayer *>( p->getAIPlayer() );
}

// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::update( void )
{
	pruneMissions();
	AISkirmishPlayer::update();
	if (m_planner.isSnapshotDue())
	{
		std::vector<AIPlanCandidate> candidates;
		collectArmyCandidates( &candidates );
		Player *enemy = m_player->peekCurrentEnemy();
		std::vector<UnsignedInt> mission;
		if (m_attackPhase != CommanderAttackPhase::NONE)
		{
			for (size_t i = 0; i < m_attackers.size(); ++i)
				mission.push_back( static_cast<UnsignedInt>( m_attackers[i] ) );
		}
		std::vector<UnsignedInt> raid;
		if (m_raidPhase == CommanderRaidPhase::RAID || m_raidPhase == CommanderRaidPhase::RETURN)
		{
			raid.push_back( static_cast<UnsignedInt>( m_raidTransport ) );
			for (size_t i = 0; i < m_raiders.size(); ++i)
				raid.push_back( static_cast<UnsignedInt>( m_raiders[i] ) );
		}
		std::vector<AIPlanObject> memory;
		if (!partOff( AI_PART_MEMORY_MIX ))
			collectRememberedUnits( &memory );
		m_planner.setInputs( candidates, enemy ? enemy->getPlayerIndex() : -1, mission, raid, memory );
	}
	m_planner.update( m_player );
	runDepartures();
	const auto microStart = std::chrono::steady_clock::now();
	updateMicro();
	const long long microMicros = std::chrono::duration_cast<std::chrono::microseconds>( std::chrono::steady_clock::now() - microStart ).count();
	m_stepMicros[7] += microMicros;
	if (microMicros > m_stepMax[7])
		m_stepMax[7] = microMicros;
	payIncomeBonus();
	updatePowers();

	UnsignedInt now = TheGameLogic->getFrame();
	if (now >= m_nextAssistCheckFrame)
	{
		m_nextAssistCheckFrame = now + paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).checkInterval;
		if (!m_openingLogged)
		{
			m_openingLogged = TRUE;
			static const char *const names[] = { "scarce", "standard", "rich" };
			char line[160];
			WWFormat::Into(line, "AIOPENING {:d} player {:d} start_money {:d} class {} money_factor {:.2f}", now, m_player->getPlayerIndex(),
				startingCash(), names[static_cast<Int>( cashClass() )], cashScale());
			GameEngine_RunnerLog( line );
			if (m_personality != AI_PERSONALITY_STANDARD)
			{
				static const char *const characters[AI_PERSONALITY_COUNT] = { "standard", "aggressive", "technician", "hedgehog" };
				WWFormat::Into(line, "AIPERSONALITY {:d} player {:d} kind {}", now, m_player->getPlayerIndex(), characters[m_personality]);
				GameEngine_RunnerLog( line );
			}
		}
		logPower();
		logMix();
		logThreat();
		logGate();
		logMarch();
		logAircraft();
		logPowers();
		// Real time per step of the pass (measurement; the steps are not reordered): 0 memory and model, 1 detector, energy,
		// defences and posts, 2 enemy choice and scouting, 3 base defence, 4 partner and allies, 5 attack and raid, 6 economy and late game
		const auto passStart = std::chrono::steady_clock::now();
		auto mark = passStart;
		auto lap = [&]( Int step )
		{
			const auto t = std::chrono::steady_clock::now();
			const long long micros = std::chrono::duration_cast<std::chrono::microseconds>( t - mark ).count();
			m_stepMicros[step] += micros;
			if (micros > m_stepMax[step])
				m_stepMax[step] = micros;
			mark = t;
		};
		updateMemory();
		updateOutlook();
		updateEnemyModel();
		lap( 0 );
		updateDetector();
		updateEnergy();
		updateDefences();
		updatePosts();
		lap( 1 );
		getAiEnemy();			// choose the enemy at a fixed rate even without a script query
		updateScouting();
		updateSuperweaponGuard();
		lap( 2 );
		updateHeadquarters();
		updateWorkers();
		defendOwnBase();
		protectWorkers();
		lap( 3 );
		updatePartner();
		updateOwnOrders();
		updateAllyAssist();
		lap( 4 );
		updateAttack();
		updateRepairs();
		updateRaid();
		updateAir();
		updateBattlePlan();
		lap( 5 );
		updateEconomy();
		updateOwnSuperweapon();
		updateAirForce();
		updateFactories();
		updateLateGame();
		lap( 6 );
		const long long passMicros = std::chrono::duration_cast<std::chrono::microseconds>( std::chrono::steady_clock::now() - passStart ).count();
		m_passMicros += passMicros;
		if (passMicros > m_passMax)
			m_passMax = passMicros;
		++m_timedPasses;
		logCommandTimes();
	}
}

// Real-time figures of the command layer, in their own line like AITIMING of the planner (not equal between runs).
// Every 30 s of game time: passes, objects in the game, average and worst pass, and per step average and worst.
void AICommanderPlayer::logCommandTimes( void )
{
	if (TheGlobalData->m_aiStatsInterval <= 0 || m_timedPasses < 1)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	static constexpr UnsignedInt REPORT_FRAMES = 30 * LOGICFRAMES_PER_SECOND;
	if (now < m_nextTimingLogFrame)
		return;
	m_nextTimingLogFrame = now + REPORT_FRAMES;
	const long long n = m_timedPasses;
	char line[480];
	WWFormat::Into( line, "AICMDTIMING {:d} player {:d} tier {:d} passes {:d} objects {:d} pass_us {:d} pass_max {:d} memory {:d}/{:d} base {:d}/{:d} enemy {:d}/{:d} defend {:d}/{:d} allies {:d}/{:d} attack {:d}/{:d} economy {:d}/{:d} micro_total {:d}/{:d}",
		now, m_player->getPlayerIndex(), m_tier, static_cast<Int>( n ), static_cast<Int>( TheGameLogic->getObjectCount() ),
		static_cast<Int>( m_passMicros / n ), static_cast<Int>( m_passMax ),
		static_cast<Int>( m_stepMicros[0] / n ), static_cast<Int>( m_stepMax[0] ), static_cast<Int>( m_stepMicros[1] / n ), static_cast<Int>( m_stepMax[1] ),
		static_cast<Int>( m_stepMicros[2] / n ), static_cast<Int>( m_stepMax[2] ), static_cast<Int>( m_stepMicros[3] / n ), static_cast<Int>( m_stepMax[3] ),
		static_cast<Int>( m_stepMicros[4] / n ), static_cast<Int>( m_stepMax[4] ), static_cast<Int>( m_stepMicros[5] / n ), static_cast<Int>( m_stepMax[5] ),
		static_cast<Int>( m_stepMicros[6] / n ), static_cast<Int>( m_stepMax[6] ), static_cast<Int>( m_stepMicros[7] / n ), static_cast<Int>( m_stepMax[7] ) );
	GameEngine_RunnerLog( line );
	m_passMicros = m_passMax = 0;
	for (Int i = 0; i < TIMED_STEPS; ++i)
		m_stepMicros[i] = m_stepMax[i] = 0;
	m_timedPasses = 0;
}

// ------------------------------------------------------------------------------------------------
// Assist allies
// ------------------------------------------------------------------------------------------------
// Base defence: the classic AI defends with its script teams; idle units outside a team stand at the
// factory and only fight what comes into their reach, so raids on the outskirts of the base go unanswered.
// While enemies worth MIN_THREAT are in the base, every idle own combat unit at home attack-moves to them.
// The units stay out of missions; once idle again they are sent anew while the threat lasts.
void AICommanderPlayer::defendOwnBase( void )
{
	// During the start protection enemies in the base do no harm; shortly before its end the units go to
	// them, so they fight when it falls.
	if (partOff( AI_PART_DEFENCE ) || !m_baseCenterSet || graceLeft() > GRACE_LAUNCH_LEAD)
		return;
	std::vector<BaseThreat> threats;
	collectBaseThreats( &threats );
	std::vector<ThreatCluster> clusters;
	clusterThreats( threats, &clusters );
	Real threat = 0.0f;
	for (size_t c = 0; c < clusters.size(); ++c)
		threat += clusters[c].value;
	if (threat < MIN_THREAT)
		return;
	if (baseUnderThreat())
		evadeWorkers( clusters );
	const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	struct Defender
	{
		Object *obj;
		Real value;
	};
	std::vector<Defender> defenders;
	const std::vector<Object *> &ownUnits = passLists().own;
	for (size_t u = 0; u < ownUnits.size(); ++u)
	{
		Object *obj = ownUnits[u];
		if (obj->isEffectivelyDead() || isOnMission( obj->getID() ) || isRaider( obj->getID() ))
			continue;
		if (!isHelperCandidate( obj ) || !isAvailable( obj ))
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) > homeRadius * homeRadius)
			continue;
		Defender d;
		d.obj = obj;
		d.value = unitValue( obj );
		defenders.push_back( d );
	}
	if (defenders.empty())
		return;
	// Each threat group gets the nearest defenders until they are worth HELP_FACTOR times the group (the biggest group
	// first); what is left goes to the biggest group.
	std::vector<AIGroup *> groups( clusters.size(), nullptr );
	std::vector<Int> units( clusters.size(), 0 );
	std::vector<Real> values( clusters.size(), 0.0f );
	std::vector<Bool> taken( defenders.size(), FALSE );
	for (size_t c = 0; c < clusters.size(); ++c)
	{
		while (values[c] < clusters[c].value * HELP_FACTOR)
		{
			Int best = -1;
			Real bestDist = 0.0f;
			for (size_t i = 0; i < defenders.size(); ++i)
			{
				if (taken[i])
					continue;
				const Real d = distSqr2D( defenders[i].obj->getPosition(), &clusters[c].centre );
				if (best < 0 || d < bestDist)
				{
					best = static_cast<Int>( i );
					bestDist = d;
				}
			}
			if (best < 0)
				break;
			taken[static_cast<size_t>( best )] = TRUE;
			unpost( defenders[static_cast<size_t>( best )].obj->getID() );
			addToGroup( &groups[c], defenders[static_cast<size_t>( best )].obj );
			++units[c];
			values[c] += defenders[static_cast<size_t>( best )].value;
		}
	}
	for (size_t i = 0; i < defenders.size(); ++i)
	{
		if (taken[i])
			continue;
		unpost( defenders[i].obj->getID() );
		addToGroup( &groups[0], defenders[i].obj );
		++units[0];
		values[0] += defenders[i].value;
	}
	for (size_t c = 0; c < clusters.size(); ++c)
	{
		if (groups[c] == nullptr)
			continue;
		groups[c]->groupAttackMoveToPosition( &clusters[c].centre, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		char line[192];
		WWFormat::Into(line, "AIDEFENCE {:d} player {:d} threat {:.0f} units {:d} value {:.0f} pos {:.0f} {:.0f}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), clusters[c].value, units[c], values[c], clusters[c].centre.x, clusters[c].centre.y);
		GameEngine_RunnerLog( line );
	}
}

// ------------------------------------------------------------------------------------------------
// Reconnaissance and memory
// ------------------------------------------------------------------------------------------------
// In sight of the AI or an ally right now (allies share their vision).
Bool AICommanderPlayer::isSeenNow( const Coord3D *pos ) const
{
	return ThePartitionManager->getShroudStatusForPlayer( m_player->getPlayerIndex(), pos ) == CellShroudStatus::CELLSHROUD_CLEAR;
}

// Enemy buildings and combat units in sight are remembered with position and time. A building is
// forgotten once its place is in sight and it is not there any more (destroyed, sold, captured); a unit
// when its last position is in sight without it, or after UNIT_MEMORY.
// The classic AI's script teams: a freshly built team of ground combat units would be set to its wave by its scripts (no forecast,
// no gathering, no fight control). The units go to the default team instead, not recruitable, and join the missions of the
// command layer; the empty team is activated as usual and removed. Teams with workers, transports, aircraft, perimeter
// defence or singletons stay as they are; so do all teams while the AI has a big army anyway.
// Teams the scripts keep: perimeter defence, singletons, and teams with their own task (capturing tech buildings, base
// alarm, hijackers, base expansion, fire bases), recognised by their names.
Bool AICommanderPlayer::isOwnTaskTeam( Team *team ) const
{
	const TeamTemplateInfo *info = team->getPrototype()->getTemplateInfo();
	if (info->m_isPerimeterDefense || team->getPrototype()->getIsSingleton())
		return TRUE;
	static const char *const OWN_TASK[] = { "capture", "alert", "hijack", "expander", "fire base", "firebase", "defen", "harvest", "supply", "dozer", "tech" };
	AsciiString lowerName = team->getPrototype()->getName();
	lowerName.toLower();
	for (size_t i = 0; i < sizeof( OWN_TASK ) / sizeof( OWN_TASK[0] ); ++i)
	{
		if (strstr( lowerName.str(), OWN_TASK[i] ) != nullptr)
			return TRUE;
	}
	return FALSE;
}

void AICommanderPlayer::takeOverTeam( Team *team )
{
	if (partOff( AI_PART_TAKEOVER ) || getAIDifficulty() == DIFFICULTY_EASY || !m_baseCenterSet || team == nullptr || m_player->getDefaultTeam() == nullptr)
		return;
	if (isOwnTaskTeam( team ))
		return;
	Real value = 0.0f;
	Int units = 0;
	for (DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance())
	{
		Object *obj = iter.cur();
		if (obj == nullptr || obj->isEffectivelyDead() || !isMobileCombatUnit( obj ) || obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_TRANSPORT )
			|| obj->isKindOf( KINDOF_DOZER ) || obj->isKindOf( KINDOF_HARVESTER ) || obj->getAIUpdateInterface() == nullptr)
			return;
		// A unit inside a container (parachute, transport, bunker) or a unit that holds others keeps the team it has:
		// a team change would redeploy or orphan the occupants.
		if (obj->isContained() || obj->getContain() != nullptr)
			return;
		value += unitValue( obj );
		++units;
	}
	if (units == 0)
		return;
	Int own = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && isMobileCombatUnit( obj ) && obj->getTeam() == m_player->getDefaultTeam())
			++own;
	}
	if (own + units > TAKEOVER_MAX_UNITS)
		return;
	for (DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance())
	{
		if (iter.cur()->getAIUpdateInterface())
			iter.cur()->getAIUpdateInterface()->setIsRecruitable( FALSE );
	}
	char line[192];
	WWFormat::Into(line, "AITAKEOVER {:d} player {:d} team {} units {:d} value {:.0f}", TheGameLogic->getFrame(), m_player->getPlayerIndex(),
		team->getPrototype()->getName().str(), units, value);
	GameEngine_RunnerLog( line );
	team->transferUnitsTo( m_player->getDefaultTeam() );
}

// Enemy units that are out of sight, as planner objects: the health counts with the weight of the age (half after 90 s,
// gone after UNIT_MEMORY). An enemy mix of seen units only would flip with every unit that leaves the view.
void AICommanderPlayer::collectRememberedUnits( std::vector<AIPlanObject> *out ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		if (k.structure || k.tmpl.isEmpty() || k.frame >= now)
			continue;
		const Int weight = AIEconomy::memoryWeight( now - k.frame, 90 * LOGICFRAMES_PER_SECOND, UNIT_MEMORY );
		if (weight <= 0)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		if (t == nullptr)
			continue;
		AIPlanObject o;
		o.id = static_cast<UnsignedInt>( k.id );
		o.owner = k.owner;
		o.relation = AI_PLAN_ENEMY;
		o.flags = AIPlanObject::REMEMBERED | AIPlanObject::CAN_ATTACK;
		if (t->isKindOf( KINDOF_INFANTRY ))	o.flags |= AIPlanObject::INFANTRY;
		if (t->isKindOf( KINDOF_VEHICLE ))	o.flags |= AIPlanObject::VEHICLE;
		if (t->isKindOf( KINDOF_AIRCRAFT ))	o.flags |= AIPlanObject::AIRCRAFT;
		if (k.parked)												o.flags |= AIPlanObject::PARKED;
		o.cost = t->friend_getBuildCost();
		o.x = static_cast<Int>( k.pos.x );
		o.y = static_cast<Int>( k.pos.y );
		o.profile = m_planner.profileOf( t );
		o.health = std::max( 1, k.health * weight / 1000 );
		out->push_back( o );
	}
}

void AICommanderPlayer::updateMemory( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Team *ownTeam = m_player->getDefaultTeam();
	if (ownTeam == nullptr)
		return;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || !isVisibleToAI( obj ))
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr || owner == m_player || owner->getDefaultTeam() == nullptr
			|| m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const Bool structure = obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_MINE );
		if (!structure && !isMobileCombatUnit( obj ))
			continue;
		// Brutal++ knows where the enemy buildings are, as the classic AI does through its scripts
		const Bool mapKnown = structure && mapKnowledge();
		const Bool inSight = isSeenNow( obj->getPosition() );
		if (!mapKnown && !inSight)
			continue;
		KnownObject *k = nullptr;
		for (size_t i = 0; i < m_known.size() && k == nullptr; ++i)
			if (m_known[i].id == obj->getID())
				k = &m_known[i];
		if (k == nullptr)
		{
			m_known.push_back( KnownObject() );
			k = &m_known.back();
			k->id = obj->getID();
			k->seen = 0;
		}
		k->owner = owner->getPlayerIndex();
		k->pos = *obj->getPosition();
		k->frame = now;
		if (inSight)
			k->seen = now;	// a building only known from the map is still worth a look
		k->parked = !partOff( AI_PART_PARKED ) && obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->isAirborneTarget();
		k->value = unitValue( obj );
		k->structure = structure;
		k->tmpl = obj->getTemplate()->getName();
		k->health = 1000;
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body && body->getMaxHealth() > 0.0f)
			k->health = static_cast<Int>( body->getHealth() * 1000.0f / body->getMaxHealth() );
	}
	// drop the forgotten entries in place (order kept, no allocation per pass)
	size_t kept = 0;
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		Bool keep = TRUE;
		if (k.frame != now)
		{
			if (!k.structure && now - k.frame > UNIT_MEMORY)
				keep = FALSE;
			else if (k.structure && mapKnowledge())
				keep = FALSE;	// not in the object list any more: gone
			else if (isSeenNow( &k.pos ))
				keep = FALSE;	// in sight but not seen this pass: gone or moved away
		}
		if (keep)
		{
			if (kept != i)
				m_known[kept] = k;
			++kept;
		}
	}
	m_known.resize( kept );
	// start positions in sight count as explored (independent of the shroud setting of the game)
	const std::vector<std::pair<Int, Coord3D>> &starts = startPositions();
	for (size_t i = 0; i < starts.size(); ++i)
	{
		if (mapKnowledge() || isSeenNow( &starts[i].second ))
			m_startsSeen |= 1u << (starts[i].first - 1);
	}
}

// The start waypoints of the map (slot, place); a map's waypoints do not change, so they are looked up once.
Bool AICommanderPlayer::mapKnowledge( void ) const
{
	return getAIDifficulty() == DIFFICULTY_HARD && !partOff( AI_PART_TIER ) && AITierRules::tierPace( m_tier ).mapKnowledge;
}

const std::vector<std::pair<Int, Coord3D>> &AICommanderPlayer::startPositions( void ) const
{
	if (!m_startPositionsRead)
	{
		m_startPositionsRead = TRUE;
		for (Int i = 1; i <= MAX_SLOTS; ++i)
		{
			AsciiString name;
			name.format( "Player_%d_Start", i );
			Waypoint *way = TheTerrainLogic->getWaypointByName( name );
			if (way)
				m_startPositions.push_back( std::make_pair( i, *way->getLocation() ) );
		}
	}
	return m_startPositions;
}

// Nearest start position (from the map, as every player knows them) that nobody of the alliance has
// had in sight yet (m_startsSeen).
Bool AICommanderPlayer::nextScoutTarget( const Coord3D &from, Coord3D *target ) const
{
	Bool found = FALSE;
	Real best = 0.0f;
	const std::vector<std::pair<Int, Coord3D>> &starts = startPositions();
	for (size_t s = 0; s < starts.size(); ++s)
	{
		const Coord3D *pos = &starts[s].second;
		if (m_startsSeen & (1u << (starts[s].first - 1)))
			continue;
		const Real d = distSqr2D( pos, &from );
		if (!found || d < best)
		{
			*target = *pos;
			best = d;
			found = TRUE;
		}
	}
	return found;
}

// Seconds since something of the enemy near the place was last in sight, -1 = never.
Int AICommanderPlayer::knowledgeAge( const Coord3D &pos ) const
{
	if (isSeenNow( &pos ))
		return 0;
	const KnownObject *newest = nullptr;
	for (const KnownObject &k : m_known)
	{
		if (k.seen != 0 && distSqr2D( &k.pos, &pos ) <= RESCOUT_RADIUS * RESCOUT_RADIUS && (newest == nullptr || k.seen > newest->seen))
			newest = &k;
	}
	return newest ? static_cast<Int>( (TheGameLogic->getFrame() - newest->seen) / LOGICFRAMES_PER_SECOND ) : -1;
}

// A place worth another look: the target of the attack that gathers, else the enemy building not seen for longest.
Bool AICommanderPlayer::rescoutTarget( Coord3D *target ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (partOff( AI_PART_RESCOUT ) || getAIDifficulty() == DIFFICULTY_EASY || now < m_rescoutFrame || TheGameLogic->isGracePeriod() || ownBaseThreat() > 0.0f)
		return FALSE;
	if (m_attackPhase == CommanderAttackPhase::GATHER)
	{
		const Int age = knowledgeAge( m_objectivePos );
		if (age < 0 || age > RESCOUT_AGE)
		{
			*target = m_objectivePos;
			return TRUE;
		}
	}
	const KnownObject *oldest = nullptr;
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || now - k.seen <= RESCOUT_AGE * LOGICFRAMES_PER_SECOND || !isValidEnemy( ThePlayerList->getNthPlayer( k.owner ) ))
			continue;
		if (oldest == nullptr || k.seen < oldest->seen)
			oldest = &k;
	}
	if (oldest == nullptr)
		return FALSE;
	*target = oldest->pos;
	return TRUE;
}

// One scout at a time: the cheapest idle combat unit at home (vehicles first), moving (not fighting)
// from one unexplored start position to the next until all have been seen. Not the last defenders: a
// scout often brings pursuers home.
void AICommanderPlayer::updateScouting( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (partOff( AI_PART_SCOUTING ) || !m_baseCenterSet || now < SCOUT_START)
		return;
	Object *scout = (m_scout != INVALID_ID) ? TheGameLogic->findObjectByID( m_scout ) : nullptr;
	if (scout && (scout->isEffectivelyDead() || scout->getControllingPlayer() != m_player || scout->getAIUpdateInterface() == nullptr))
		scout = nullptr;
	if (scout == nullptr && m_scout != INVALID_ID)
		m_rescoutFrame = now + RESCOUT_PAUSE;		// the scout was lost
	const Bool reached = scout && (isSeenNow( &m_scoutTarget ) || now - m_scoutFrame > SCOUT_TIMEOUT || scout->getAIUpdateInterface()->isIdle());
	if (scout && !reached)
		return;
	if (reached && !isSeenNow( &m_scoutTarget ))
		m_rescoutFrame = now + RESCOUT_PAUSE;
	// A scout that stops short cannot get there; give the place up instead of sending it again.
	if (scout && scout->getAIUpdateInterface()->isIdle())
	{
		const std::vector<std::pair<Int, Coord3D>> &starts = startPositions();
		for (size_t s = 0; s < starts.size(); ++s)
		{
			if (starts[s].second.x == m_scoutTarget.x && starts[s].second.y == m_scoutTarget.y)
				m_startsSeen |= 1u << (starts[s].first - 1);
		}
	}
	const Coord3D from = scout ? *scout->getPosition() : m_baseCenter;
	Coord3D target;
	Bool again = FALSE;
	Bool more = nextScoutTarget( from, &target );
	if (!more)
		more = again = rescoutTarget( &target );
	if (!more)
	{
		if (scout)
		{
			scout->getAIUpdateInterface()->aiMoveToPosition( &m_baseCenter, CMD_FROM_AI );
			char line[160];
			WWFormat::Into(line, "AISCOUT {:d} player {:d} done unit {}", now, m_player->getPlayerIndex(), scout->getTemplate()->getName().str());
			GameEngine_RunnerLog( line );
		}
		m_scout = INVALID_ID;
		return;
	}
	if (scout == nullptr)
	{
		m_scout = INVALID_ID;
		const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
		Real bestCost = 0.0f;
		Bool bestVehicle = FALSE;
		Int atHome = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (!isHelperCandidate( obj ) || !isAvailable( obj ) || isSuperweaponGuard( obj->getID() ))
				continue;
			if (distSqr2D( obj->getPosition(), &m_baseCenter ) > homeRadius * homeRadius)
				continue;
			++atHome;
			const Bool vehicle = obj->isKindOf( KINDOF_VEHICLE );
			const Real cost = unitValue( obj );
			if (m_scout == INVALID_ID || (vehicle && !bestVehicle) || (vehicle == bestVehicle && cost < bestCost))
			{
				m_scout = obj->getID();
				bestCost = cost;
				bestVehicle = vehicle;
				scout = obj;
			}
		}
		if (scout == nullptr || atHome < SCOUT_MIN_HOME)
		{
			m_scout = INVALID_ID;
			scout = nullptr;
			// An attack that gathers has taken all: its cheapest unit looks at the target first.
			if (!again || m_attackPhase != CommanderAttackPhase::GATHER || static_cast<Int>( m_attackers.size() ) <= SCOUT_MIN_HOME)
				return;
			for (ObjectID id : m_attackers)
			{
				Object *obj = TheGameLogic->findObjectByID( id );
				if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface() && (scout == nullptr || unitValue( obj ) < unitValue( scout )))
					scout = obj;
			}
			if (scout == nullptr)
				return;
			m_scout = scout->getID();
			m_attackers.erase( std::find( m_attackers.begin(), m_attackers.end(), m_scout ) );
			scout->getAIUpdateInterface()->setIsRecruitable( TRUE );
		}
	}
	m_scoutTarget = target;
	m_scoutFrame = now;
	scout->getAIUpdateInterface()->aiMoveToPosition( &m_scoutTarget, CMD_FROM_AI );
	char line[192];
	WWFormat::Into(line, "AISCOUT {:d} player {:d} scout {} target {:.0f} {:.0f}{}", now, m_player->getPlayerIndex(), scout->getTemplate()->getName().str(), target.x, target.y,
		again ? " again" : "");
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// Enemy model
// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::updateEnemyModel( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Real baseRadius = m_baseRadius + OWN_BASE_MARGIN;
	Real unitValueSum = 0.0f, airValue = 0.0f, armedStructures = 0.0f, stealthValue = 0.0f;
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		const Object *obj = TheGameLogic->findObjectByID( k.id );	// the type of a seen object is known
		if (k.structure)
		{
			if (obj && !obj->isEffectivelyDead() && obj->isAbleToAttack())
				armedStructures += k.value;
			continue;
		}
		unitValueSum += k.value;
		if (obj && obj->isKindOf( KINDOF_AIRCRAFT ))
			airValue += k.value;
		if (obj && obj->getStatusBits().test( OBJECT_STATUS_CAN_STEALTH ))
			stealthValue += k.value;
		if (m_baseCenterSet && k.frame == now && now < RUSH_UNTIL && !TheGameLogic->isGracePeriod()
			&& distSqr2D( &k.pos, &m_baseCenter ) <= baseRadius * baseRadius)
			m_rushSeenFrame = now;
	}
	if (armedStructures >= TURTLE_MIN_VALUE && armedStructures >= TURTLE_RATIO * unitValueSum)
		m_turtleSeenFrame = now;
	if (unitValueSum > 0.0f && airValue >= AIR_SHARE * unitValueSum)
		m_airSeenFrame = now;
	if (stealthValue >= STEALTH_MIN_VALUE)
		m_stealthSeenFrame = now;
	if (unitValueSum > 0.0f)
		m_enemyAirShare = airValue / unitValueSum;
	m_modelRush = m_rushSeenFrame != 0 && now - m_rushSeenFrame < RUSH_HOLD;
	m_modelTurtle = m_turtleSeenFrame != 0 && now - m_turtleSeenFrame < MODEL_HOLD;
	m_modelAir = m_airSeenFrame != 0 && now - m_airSeenFrame < MODEL_HOLD;
	m_modelStealth = m_stealthSeenFrame != 0 && now - m_stealthSeenFrame < MODEL_HOLD;
	const Int model = (m_modelRush ? 1 : 0) | (m_modelTurtle ? 2 : 0) | (m_modelAir ? 4 : 0) | (m_modelStealth ? 8 : 0);
	if (model == m_loggedModel)
		return;
	m_loggedModel = model;
	char line[224];
	WWFormat::Into(line, "AIENEMYMODEL {:d} player {:d} rush {:d} turtle {:d} air {:d} stealth {:d} army {:.0f} air_value {:.0f} defence {:.0f} stealthed {:.0f}", now,
		m_player->getPlayerIndex(), m_modelRush ? 1 : 0, m_modelTurtle ? 1 : 0, m_modelAir ? 1 : 0, m_modelStealth ? 1 : 0, unitValueSum, airValue,
		armedStructures, stealthValue);
	GameEngine_RunnerLog( line );
}

// A building the own dozers can put up that detects stealthed units (StealthDetectorUpdate).
const ThingTemplate *AICommanderPlayer::findConstructableDetector( void ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_DOZER ))
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT || !isButtonAllowed( button, obj ))
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (t == nullptr || t->getBuildable() == BSTATUS_NO || !m_player->canBuild( t ))
				continue;
			if (isDetectorTemplate( t ))
				return t;
		}
	}
	return nullptr;
}

// Detects stealthed units (StealthDetectorUpdate).
Bool AICommanderPlayer::isDetectorTemplate( const ThingTemplate *t )
{
	const ModuleInfo &modules = t->getBehaviorModuleInfo();
	for (Int i = 0; i < modules.getCount(); ++i)
	{
		if (modules.getNthName( i ).compareNoCase( "StealthDetectorUpdate" ) == 0)
			return TRUE;
	}
	return FALSE;
}

void AICommanderPlayer::setPersonality( Int personality )
{
	m_personality = (personality > AI_PERSONALITY_STANDARD && personality < AI_PERSONALITY_COUNT) ? personality : AI_PERSONALITY_STANDARD;
}

void AICommanderPlayer::setTier( Int tier )
{
	m_tier = (tier > AI_TIER_BRUTAL && tier < AI_TIER_COUNT) ? tier : AI_TIER_BRUTAL;
}

// Per logic frame once: the own mobile combat units and the mobile combat units in sight, both in object list order.
// With -aiOff passlists the lists are rebuilt on every query, which is what the queries did before (for measuring).
const AICommanderPlayer::PassLists &AICommanderPlayer::passLists( void ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_lists.valid && m_lists.frame == now && !partOff( AI_PART_PASS_LISTS ))
		return m_lists;
	m_lists.valid = TRUE;
	m_lists.frame = now;
	m_lists.own.clear();
	m_lists.seen.clear();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!isMobileCombatUnit( obj ))
			continue;
		if (obj->getControllingPlayer() == m_player)
			m_lists.own.push_back( obj );
		if (isVisibleToAI( obj ) && isSeenNow( obj->getPosition() ))
			m_lists.seen.push_back( obj );
	}
	return m_lists;
}

// Brutal++ gets a steady income on top of what its harvesters bring.
void AICommanderPlayer::payIncomeBonus( void )
{
	if (getAIDifficulty() != DIFFICULTY_HARD || partOff( AI_PART_TIER ))
		return;
	const Int bonus = AITierRules::incomeBonusPerStep( m_tier );
	const UnsignedInt now = TheGameLogic->getFrame();
	if (bonus <= 0 || now < m_nextBonusFrame)
		return;
	m_nextBonusFrame = now + AITierRules::BONUS_STEP_SECONDS * LOGICFRAMES_PER_SECOND;
	m_player->getMoney()->deposit( static_cast<UnsignedInt>( bonus ), FALSE );
}

// An ordered defence site is held while an own defence stands there (also under construction) or its
// build order still waits.
Bool AICommanderPlayer::defenceSiteHeld( const Coord3D &site ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_FS_BASE_DEFENSE ) && !obj->isEffectivelyDead()
			&& distSqr2D( obj->getPosition(), &site ) <= DEFENCE_SITE_RADIUS * DEFENCE_SITE_RADIUS)
			return TRUE;
	}
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (info->isPriorityBuild() && info->isBuildable() && TheGameLogic->findObjectByID( info->getObjectID() ) == nullptr
			&& distSqr2D( info->getLocation(), &site ) <= 1.0f)
			return TRUE;
	}
	return FALSE;
}

// Turtle: up to TURTLE_DEFENCES own base defence buildings (FS_BASE_DEFENSE) in addition to those of the build
// list and scripts, one at a time, from the second minute; a destroyed one is ordered anew.
void AICommanderPlayer::updateDefences( void )
{
	if (m_personality != AI_PERSONALITY_TURTLE || TheGameLogic->getFrame() < FACTORY_SECOND_START / 2)
		return;
	char line[224];
	const UnsignedInt now = TheGameLogic->getFrame();
	for (size_t i = 0; i < m_defenceSites.size(); )
	{
		DefenceSite &site = m_defenceSites[i];
		if (defenceSiteHeld( site.pos ))
		{
			++i;
			continue;
		}
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} {} pos {:.0f} {:.0f}", now, m_player->getPlayerIndex(), "defence_lost", site.pos.x, site.pos.y);
		GameEngine_RunnerLog( line );
		m_defenceSites.erase( m_defenceSites.begin() + static_cast<std::ptrdiff_t>( i ) );
	}
	if (growthBuildPending())
		return;
	const ThingTemplate *t = findConstructable( KINDOF_FS_BASE_DEFENSE );
	if (t == nullptr)
		return;
	const Int have = static_cast<Int>( m_defenceSites.size() );
	if (have >= TURTLE_DEFENCES || freeMoney() - t->calcCostToBuild( m_player ) < scaledMoney( LATE_KEEP_MONEY ))
		return;
	DefenceSite site;
	site.frame = now;
	if (queueBaseBuilding( t, &site.pos ))
	{
		++m_economyOrders;
		noteSpend( SPEND_DEFENCE, t->calcCostToBuild( m_player ) );
		m_defenceSites.push_back( site );
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason {}", TheGameLogic->getFrame(),
			m_player->getPlayerIndex(), t->getName().str(), have, TURTLE_DEFENCES, 0.0f, "defence");
		GameEngine_RunnerLog( line );
	}
}

// A priority build the command layer just queued (the build list grows at its head).
void AICommanderPlayer::noteOwnOrder( const BuildListInfo *headBefore )
{
	BuildListInfo *head = m_player->getBuildList();
	if (head == nullptr || head == headBefore || !head->isPriorityBuild())
		return;
	OwnOrder order;
	order.name = head->getTemplateName();
	order.pos = *head->getLocation();
	order.frame = TheGameLogic->getFrame();
	m_ownOrders.push_back( order );
}

// Own priority builds the classic AI does not start (site unsafe or blocked, prerequisites missing) are
// withdrawn after OWN_ORDER_TIMEOUT with the money there: a waiting order would block all growth
// (growthBuildPending). Waiting for money is no reason; the clock starts when the money is there.
void AICommanderPlayer::updateOwnOrders( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	for (size_t i = 0; i < m_ownOrders.size(); )
	{
		OwnOrder &order = m_ownOrders[i];
		BuildListInfo *entry = nullptr;
		for (BuildListInfo *info = m_player->getBuildList(); info && entry == nullptr; info = info->getNext())
		{
			if (info->isPriorityBuild() && info->getTemplateName() == order.name && distSqr2D( info->getLocation(), &order.pos ) <= 1.0f)
				entry = info;
		}
		const Bool waiting = entry && entry->isBuildable() && TheGameLogic->findObjectByID( entry->getObjectID() ) == nullptr;
		if (!waiting)
		{
			m_ownOrders.erase( m_ownOrders.begin() + static_cast<std::ptrdiff_t>( i ) );	// started, used or gone
			continue;
		}
		const ThingTemplate *t = TheThingFactory->findTemplate( order.name );
		if (t == nullptr || static_cast<Int>( m_player->getMoney()->countMoney() ) < t->calcCostToBuild( m_player ))
			order.frame = now;
		if (now - order.frame <= OWN_ORDER_TIMEOUT)
		{
			++i;
			continue;
		}
		entry->setNumRebuilds( 0 );
		char line[224];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} order_cancelled {} pos {:.0f} {:.0f}", now, m_player->getPlayerIndex(), order.name.str(), order.pos.x, order.pos.y);
		GameEngine_RunnerLog( line );
		m_ownOrders.erase( m_ownOrders.begin() + static_cast<std::ptrdiff_t>( i ) );
	}
}

// The beacon template of the owner's side.
static Bool isBeaconOf( const Object *obj, const Player *owner )
{
	const PlayerTemplate *pt = owner ? owner->getPlayerTemplate() : nullptr;
	return pt != nullptr && !pt->getBeaconTemplate().isEmpty() && obj->getTemplate()->getName() == pt->getBeaconTemplate();
}

Bool AICommanderPlayer::hasHumanPartner( void ) const
{
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (p->getPlayerType() == PLAYER_HUMAN && isHelpableAlly( p ))
			return TRUE;
	}
	return FALSE;
}

// Known object of the enemy nearest to the attack mark, within MARK_RADIUS.
Bool AICommanderPlayer::findMarkObjective( const Player *enemy, Coord3D *pos, ObjectID *id ) const
{
	const KnownObject *best = nullptr;
	Real bestDist = MARK_RADIUS * MARK_RADIUS;
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		if (k.owner != enemy->getPlayerIndex())
			continue;
		const Real d = distSqr2D( &k.pos, &m_markPos );
		if (d < bestDist || (d == bestDist && best && k.id < best->id))
		{
			best = &k;
			bestDist = d;
		}
	}
	if (best == nullptr)
		return FALSE;
	*pos = best->pos;
	*id = best->id;
	return TRUE;
}

// Attack target: a partner's mark first (what is known there, otherwise the spot itself), then the usual choice.
Bool AICommanderPlayer::findAttackObjective( const Player *enemy, const Coord3D &from, Coord3D *pos, ObjectID *id ) const
{
	if (m_markFrame != 0 && (m_markEnemy < 0 || m_markEnemy == enemy->getPlayerIndex()))
	{
		if (findMarkObjective( enemy, pos, id ))
			return TRUE;
		*pos = m_markPos;
		*id = INVALID_ID;
		return TRUE;
	}
	return findObjective( enemy, from, pos, id );
}

void AICommanderPlayer::placeOwnBeacon( const Coord3D &pos, Int kind, UnsignedInt until )
{
	static const char *const names[] = { "attack", "help", "retreat", "coming" };
	static const char *const captions[] = { "GZH:AIBeaconAttack", "GZH:AIBeaconHelp", "GZH:AIBeaconRetreat", "GZH:AIBeaconComing" };
	if (m_ownBeacon != INVALID_ID)
		removeOwnBeacon( "replaced" );
	Coord3D where = pos;
	Object *beacon = TheGameLogic->placeBeacon( m_player, &where, nullptr );
	char line[192];
	if (beacon == nullptr)
	{
		WWFormat::Into(line, "AIMARK {:d} player {:d} set_failed {}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), names[kind]);
		GameEngine_RunnerLog( line );
		return;
	}
	m_ownBeacon = beacon->getID();
	m_ownBeaconKind = kind;
	m_ownBeaconUntil = until;
	if (beacon->getDrawable() && TheGameText)
		beacon->getDrawable()->setCaptionText( TheGameText->fetch( captions[kind] ) );
	WWFormat::Into(line, "AIMARK {:d} player {:d} sets {} pos {:.0f} {:.0f}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), names[kind], where.x, where.y);
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::removeOwnBeacon( const char *reason )
{
	Object *beacon = TheGameLogic->findObjectByID( m_ownBeacon );
	if (beacon && beacon->getControllingPlayer() == m_player && isBeaconOf( beacon, m_player ))
		TheGameLogic->destroyObject( beacon );
	m_ownBeacon = INVALID_ID;
	char line[160];
	WWFormat::Into(line, "AIMARK {:d} player {:d} removed {}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), reason);
	GameEngine_RunnerLog( line );
}

// Beacons with human partners. A partner's beacon near one of his buildings asks for help (an assist
// mission there); elsewhere it marks the attack target (what is known there), for MARK_TIME or until the
// partner removes it. The AI itself marks the target of its attack and, with its base under attack, asks
// for help. Without a human partner nothing happens.
void AICommanderPlayer::updatePartner( void )
{
	const Bool partner = hasHumanPartner();
	if (!partner && m_markFrame == 0 && m_ownBeacon == INVALID_ID)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	char line[256];

	// a new beacon of a partner
	Object *newest = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj && partner; obj = obj->getNextObject())
	{
		Player *owner = obj->getControllingPlayer();
		if (obj->getID() <= m_markSeen || owner == nullptr || owner->getPlayerType() != PLAYER_HUMAN || !isBeaconOf( obj, owner ) || !isHelpableAlly( owner ))
			continue;
		if (newest == nullptr || obj->getID() > newest->getID())
			newest = obj;
	}
	if (newest)
	{
		m_markSeen = newest->getID();
		Player *ally = newest->getControllingPlayer();
		const Coord3D pos = *newest->getPosition();
		Bool help = FALSE;
		for (Object *obj = TheGameLogic->getFirstObject(); obj && !help; obj = obj->getNextObject())
		{
			help = obj->getControllingPlayer() == ally && obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isEffectivelyDead()
				&& distSqr2D( obj->getPosition(), &pos ) <= MARK_HELP_RADIUS * MARK_HELP_RADIUS;
		}
		if (help)
		{
			const char *result = "accepted";
			if (m_assistAlly == ally->getPlayerIndex())
			{
				m_assistPos = pos;
				m_assistAnchor = pos;
				result = "moved";
				if (m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_COMING)
					placeOwnBeacon( pos, OWN_BEACON_COMING );
			}
			else if (m_assistAlly >= 0 || baseUnderThreat())
				result = "declined";
			else
			{
				Coord3D centroid;
				const Real threat = std::max( enemyStrengthNear( ally, &pos, HOTSPOT_RADIUS, &centroid ), MIN_THREAT );
				startAssist( ally->getPlayerIndex(), pos, pos, threat );
				if (m_assistAlly != ally->getPlayerIndex())
					result = "too_weak";	// not enough idle units to send
			}
			WWFormat::Into(line, "AIMARK {:d} player {:d} from {:d} kind help pos {:.0f} {:.0f} {}", now, m_player->getPlayerIndex(), ally->getPlayerIndex(), pos.x, pos.y, result);
			GameEngine_RunnerLog( line );
		}
		else
		{
			// the enemy at the spot: owner of the known object nearest to it
			Int enemy = -1;
			Real bestDist = MARK_RADIUS * MARK_RADIUS;
			ObjectID bestId = INVALID_ID;
			for (size_t i = 0; i < m_known.size(); ++i)
			{
				const KnownObject &k = m_known[i];
				if (!isValidEnemy( ThePlayerList->getNthPlayer( k.owner ) ))
					continue;
				const Real d = distSqr2D( &k.pos, &pos );
				if (d < bestDist || (d == bestDist && bestId != INVALID_ID && k.id < bestId))
				{
					bestDist = d;
					bestId = k.id;
					enemy = k.owner;
				}
			}
			// nothing known there: the enemy who started there (start positions are public, as in the lobby)
			const std::vector<std::pair<Int, Coord3D>> &starts = startPositions();
			Real startDist = MARK_START_RADIUS * MARK_START_RADIUS;
			for (size_t i = 0; i < starts.size() && enemy < 0; ++i)
			{
				if (distSqr2D( &starts[i].second, &pos ) > startDist)
					continue;
				for (Int j = 0; j < ThePlayerList->getPlayerCount(); ++j)
				{
					Player *p = ThePlayerList->getNthPlayer( j );
					if (isValidEnemy( p ) && p->getMpStartIndex() + 1 == starts[i].first)
						enemy = p->getPlayerIndex();
				}
			}
			m_markBeacon = newest->getID();
			m_markPos = pos;
			m_markFrame = now;
			m_markEnemy = enemy;
			if (enemy >= 0)
				setEnemy( ThePlayerList->getNthPlayer( enemy ), "mark", 0.0f );
			if (m_attackPhase == CommanderAttackPhase::ATTACK)
				m_objectiveID = INVALID_ID;	// the attack turns to the mark in its next pass
			if (m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_ATTACK)
				removeOwnBeacon( "partner_target" );
			WWFormat::Into(line, "AIMARK {:d} player {:d} from {:d} kind attack pos {:.0f} {:.0f} enemy {:d}", now, m_player->getPlayerIndex(), ally->getPlayerIndex(), pos.x, pos.y, enemy);
			GameEngine_RunnerLog( line );
		}
	}

	// end of the attack mark
	if (m_markFrame != 0)
	{
		const char *reason = nullptr;
		Object *beacon = TheGameLogic->findObjectByID( m_markBeacon );
		Coord3D target;
		ObjectID targetId = INVALID_ID;
		Player *attackEnemy = (m_attackPhase == CommanderAttackPhase::ATTACK) ? ThePlayerList->getNthPlayer( m_attackEnemy ) : nullptr;
		Coord3D centroid;
		if (beacon == nullptr || beacon->isDestroyed())
			reason = "removed";
		else if (now - m_markFrame > MARK_TIME)
			reason = "time";
		else if (m_markEnemy >= 0 && !isValidEnemy( ThePlayerList->getNthPlayer( m_markEnemy ) ))
			reason = "enemy_defeated";
		else if (attackEnemy && !findMarkObjective( attackEnemy, &target, &targetId )
			&& forceCentroid( m_attackers, &centroid, nullptr, 0.0f, nullptr ) > 0.0f && distSqr2D( &centroid, &m_markPos ) <= MARK_REACHED * MARK_REACHED)
			reason = "reached";
		if (reason)
		{
			m_markFrame = 0;
			m_markBeacon = INVALID_ID;
			m_markEnemy = -1;
			WWFormat::Into(line, "AIMARK {:d} player {:d} target_end {}", now, m_player->getPlayerIndex(), reason);
			GameEngine_RunnerLog( line );
		}
	}

	// own beacon: ask for help with the base under attack
	if (m_ownBeacon != INVALID_ID && TheGameLogic->findObjectByID( m_ownBeacon ) == nullptr)
		m_ownBeacon = INVALID_ID;
	const Real threat = ownBaseThreat();
	if (partner && threat >= ASK_HELP_THREAT && (m_ownBeacon == INVALID_ID || m_ownBeaconKind != OWN_BEACON_HELP))
	{
		Coord3D centroid;
		enemyStrengthNear( m_player, &m_baseCenter, m_baseRadius + OWN_BASE_MARGIN, &centroid );
		placeOwnBeacon( centroid, OWN_BEACON_HELP );
	}
	else if (m_ownBeacon != INVALID_ID && m_ownBeaconUntil != 0 && now >= m_ownBeaconUntil)
		removeOwnBeacon( "expired" );
	else if (m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_COMING && m_assistAlly < 0)
		removeOwnBeacon( "help_end" );
	else if (m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_HELP && threat < MIN_THREAT * 0.5f)
		removeOwnBeacon( "repelled" );
	else if (m_ownBeacon != INVALID_ID && !partner)
		removeOwnBeacon( "no_partner" );
}

// Stealthed enemies known: one detecting building near the base.
void AICommanderPlayer::updateDetector( void )
{
	if (!m_modelStealth || baseUnderThreat() || growthBuildPending())
		return;
	const ThingTemplate *t = findConstructableDetector();
	if (t == nullptr || countOwnOrPlanned( t ) > 0 || freeMoney() < t->calcCostToBuild( m_player ))
		return;
	if (queueBaseBuilding( t ))
	{
		++m_economyOrders;
		char line[224];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason {}", TheGameLogic->getFrame(),
			m_player->getPlayerIndex(), t->getName().str(), 0, 1, 0.0f, "detector");
		GameEngine_RunnerLog( line );
	}
}

// Share of the army that stays home: the difficulty's, more while a rush is going on.
Real AICommanderPlayer::reserveFraction( void ) const
{
	const Real base = paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).reserveFraction;
	if (m_finishing)
		return std::min( base, FINISH_RESERVE );
	return m_modelRush ? std::min( base + RUSH_RESERVE, 0.8f ) : base;
}

// Has a weapon that hurts air targets (combat table of the planner).
Bool AICommanderPlayer::hitsAir( const ThingTemplate *t ) const
{
	const Int profile = m_planner.profileOf( t );
	if (profile < 0)
		return FALSE;
	const AICombat::Table &table = m_planner.getCombatTable();
	for (Int armor = -1; armor < table.armorCount; ++armor)
	{
		const size_t index = (static_cast<size_t>( profile ) * static_cast<size_t>( table.slots() ) + static_cast<size_t>( armor + 1 )) * 2 + 1;
		if (index < table.dps.size() && table.dps[index] > 0.0f)
			return TRUE;
	}
	return FALSE;
}

// Superweapon limit: guards for the own superweapon (see SUPERWEAPON_GUARD_VALUE). Stray guards walk back
// to it; the rest of the time they stand there and fight what comes into reach.
void AICommanderPlayer::updateSuperweaponGuard( void )
{
	m_superweaponGuards.clear();
	if (TheGameLogic->getSuperweaponRestriction() == 0 || partOff( AI_PART_SUPERWEAPON ) || !m_baseCenterSet)
		return;
	Object *weapon = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj && weapon == nullptr; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isEffectivelyDead()
			&& AIPlanner_isSuperweapon( obj->getTemplate() ))
			weapon = obj;
	}
	if (weapon == nullptr)
		return;
	const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	std::vector<std::pair<Real, Object *>> candidates;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!isHelperCandidate( obj ) || isRaider( obj->getID() ))
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) > homeRadius * homeRadius)
			continue;
		candidates.push_back( std::make_pair( distSqr2D( obj->getPosition(), weapon->getPosition() ), obj ) );
	}
	std::stable_sort( candidates.begin(), candidates.end(),
		[]( const std::pair<Real, Object *> &a, const std::pair<Real, Object *> &b ) { return a.first < b.first; } );
	AIGroup *group = nullptr;
	Real value = 0.0f;
	Int sent = 0;
	for (size_t i = 0; i < candidates.size() && value < SUPERWEAPON_GUARD_VALUE; ++i)
	{
		Object *obj = candidates[i].second;
		m_superweaponGuards.push_back( obj->getID() );
		value += unitValue( obj );
		if (obj->getAIUpdateInterface()->isIdle() && candidates[i].first > SUPERWEAPON_GUARD_RADIUS * SUPERWEAPON_GUARD_RADIUS)
		{
			addToGroup( &group, obj );
			++sent;
		}
	}
	if (group)
		group->groupAttackMoveToPosition( weapon->getPosition(), NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	if (group == nullptr && static_cast<Int>( m_superweaponGuards.size() ) == m_loggedGuardCount)
		return;
	m_loggedGuardCount = static_cast<Int>( m_superweaponGuards.size() );
	char line[192];
	WWFormat::Into(line, "AISUPERGUARD {:d} player {:d} superweapon {} guards {:d} sent {:d} value {:.0f}", TheGameLogic->getFrame(),
		m_player->getPlayerIndex(), weapon->getTemplate()->getName().str(), static_cast<Int>( m_superweaponGuards.size() ), sent, value);
	GameEngine_RunnerLog( line );
}

Bool AICommanderPlayer::isSuperweaponGuard( ObjectID id ) const
{
	return std::find( m_superweaponGuards.begin(), m_superweaponGuards.end(), id ) != m_superweaponGuards.end();
}

Bool AICommanderPlayer::isHelpableAlly( Player *p ) const
{
	if (p == nullptr || p == m_player || p == ThePlayerList->getNeutralPlayer() || p->isPlayerObserver())
		return FALSE;
	if (p->getDefaultTeam() == nullptr || m_player->getDefaultTeam() == nullptr)
		return FALSE;
	if (m_player->getRelationship( p->getDefaultTeam() ) != ALLIES || p->getRelationship( m_player->getDefaultTeam() ) != ALLIES)
		return FALSE;
	return p->hasAnyObjects();
}

// Sum of the combat values of all enemies of victim within radius, plus their value-weighted centroid.
// Stealthed, undetected units do not count (the AI cannot see them otherwise either).
Real AICommanderPlayer::enemyStrengthNear( const Player *victim, const Coord3D *pos, Real radius, Coord3D *centroid ) const
{
	Real sum = 0.0f, cx = 0.0f, cy = 0.0f;
	Real radiusSqr = radius * radius;
	const std::vector<Object *> &seenUnits = passLists().seen;
	for (size_t u = 0; u < seenUnits.size(); ++u)
	{
		Object *obj = seenUnits[u];
		if (obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr || owner == victim || owner->getDefaultTeam() == nullptr)
			continue;
		if (victim->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		if (distSqr2D( obj->getPosition(), pos ) > radiusSqr)
			continue;
		Real v = unitValue( obj );
		sum += v;
		cx += obj->getPosition()->x * v;
		cy += obj->getPosition()->y * v;
	}
	if (centroid)
	{
		*centroid = *pos;
		if (sum > 0.0f)
		{
			centroid->x = cx / sum;
			centroid->y = cy / sum;
		}
	}
	return sum;
}

// Forecast of the units and armed buildings at home against the enemies in the base (combat table, no ranges).
Bool AICommanderPlayer::homeDefendersWin( void ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	std::vector<AICombat::Group> own, enemy;
	auto add = [&]( std::vector<AICombat::Group> *force, const Object *obj )
	{
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		const BodyModuleInterface *body = obj->getBodyModule();
		if (profile < 0 || body == nullptr)
			return;
		const float health = static_cast<float>( body->getHealth() );
		for (size_t i = 0; i < force->size(); ++i)
		{
			if ((*force)[i].profile == profile)
			{
				(*force)[i].health += health;
				return;
			}
		}
		AICombat::Group g;
		g.profile = profile;
		g.health = health;
		force->push_back( g );
	};
	const Real baseRadius = m_baseRadius + OWN_BASE_MARGIN;
	const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr)
			continue;
		if (owner == m_player)
		{
			if (isMobileCombatUnit( obj ))
			{
				if (!isOnMission( obj->getID() ) && !isRaider( obj->getID() ) && distSqr2D( obj->getPosition(), &m_baseCenter ) <= homeRadius * homeRadius)
					add( &own, obj );
			}
			else if (obj->isKindOf( KINDOF_STRUCTURE ) && obj->isAbleToAttack() && distSqr2D( obj->getPosition(), &m_baseCenter ) <= baseRadius * baseRadius)
				add( &own, obj );
		}
	}
	std::vector<BaseThreat> threats;
	collectBaseThreats( &threats );
	for (size_t i = 0; i < threats.size(); ++i)
		add( &enemy, threats[i].obj );
	if (enemy.empty())
		return TRUE;
	if (own.empty())
		return FALSE;
	const AICombat::Outcome outcome = AICombat::predict( table, own, enemy );
	return outcome.winner == 0 && outcome.strengthRatio >= HANDLED_RATIO;
}

// Gate for growth, help, factories and the like: enemies worth the minimum threat in the base, unless the defenders at
// home win anyway (then the defence handles it and the economy goes on). Cached per frame.
Bool AICommanderPlayer::baseUnderThreat( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_threatCacheFrame == now)
		return m_threatCache;
	m_threatCacheFrame = now;
	m_threatCache = findBaseUnderThreat();
	return m_threatCache;
}

Bool AICommanderPlayer::findBaseUnderThreat( void ) const
{
	return ownBaseThreat() >= MIN_THREAT && (partOff( AI_PART_THREAT ) || !homeDefendersWin());
}

Real AICommanderPlayer::ownBaseThreat( void ) const
{
	// enemies cannot do harm during the start protection
	if (!m_baseCenterSet || TheGameLogic->isGracePeriod())
		return 0.0f;
	std::vector<BaseThreat> threats;
	collectBaseThreats( &threats );
	Real sum = 0.0f;
	for (size_t i = 0; i < threats.size(); ++i)
		sum += threats[i].value;
	return sum;
}

// Visible enemies that threaten the base: armed units within OWN_BASE_MARGIN of its edge, or within their weapon reach
// (up to THREAT_MAX_REACH) when that is farther, and armed buildings inside it. Value = combat value, buildings their cost.
void AICommanderPlayer::collectBaseThreats( std::vector<BaseThreat> *out ) const
{
	out->clear();
	if (!m_baseCenterSet)
		return;
	const AICombat::Table &table = m_planner.getCombatTable();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr || owner == m_player || owner->getDefaultTeam() == nullptr
			|| m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const Bool structure = obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_MINE );
		if (!structure && !isMobileCombatUnit( obj ))
			continue;
		if (!isVisibleToAI( obj ) || !isSeenNow( obj->getPosition() ))
			continue;
		Real reach = OWN_BASE_MARGIN;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (structure)
		{
			if (profile < 0 || table.profiles[static_cast<size_t>( profile )].range <= 0.0f)
				continue;	// an unarmed building does no harm
			reach = 0.0f;
		}
		else if (!partOff( AI_PART_THREAT ) && profile >= 0)
			reach = std::max( reach, std::min( THREAT_MAX_REACH, static_cast<Real>( table.profiles[static_cast<size_t>( profile )].range ) ) );
		const Real limit = m_baseRadius + reach;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) > limit * limit)
			continue;
		BaseThreat t;
		t.obj = obj;
		t.pos = *obj->getPosition();
		t.value = structure ? static_cast<Real>( obj->getTemplate()->friend_getBuildCost() ) : unitValue( obj );
		out->push_back( t );
	}
}

// Threats grouped by place: each enemy joins the first group within THREAT_CLUSTER_RADIUS of its centre, else starts one;
// the biggest THREAT_MAX_CLUSTERS groups by value are kept (the others are merged into the nearest).
void AICommanderPlayer::clusterThreats( const std::vector<BaseThreat> &threats, std::vector<ThreatCluster> *out ) const
{
	out->clear();
	for (size_t i = 0; i < threats.size(); ++i)
	{
		ThreatCluster *home = nullptr;
		for (size_t c = 0; c < out->size() && home == nullptr; ++c)
		{
			if (distSqr2D( &threats[i].pos, &(*out)[c].centre ) <= THREAT_CLUSTER_RADIUS * THREAT_CLUSTER_RADIUS)
				home = &(*out)[c];
		}
		if (home == nullptr)
		{
			ThreatCluster c;
			c.centre = threats[i].pos;
			c.value = 0.0f;
			out->push_back( c );
			home = &out->back();
		}
		home->members.push_back( i );
		home->value += threats[i].value;
		Real x = 0.0f, y = 0.0f, w = 0.0f;
		for (size_t m = 0; m < home->members.size(); ++m)
		{
			const BaseThreat &t = threats[home->members[m]];
			x += t.pos.x * t.value;
			y += t.pos.y * t.value;
			w += t.value;
		}
		if (w > 0.0f)
		{
			home->centre.x = x / w;
			home->centre.y = y / w;
		}
	}
	std::stable_sort( out->begin(), out->end(), []( const ThreatCluster &a, const ThreatCluster &b ) { return a.value > b.value; } );
	while (static_cast<Int>( out->size() ) > THREAT_MAX_CLUSTERS)
	{
		ThreatCluster last = out->back();
		out->pop_back();
		size_t nearest = 0;
		Real best = 0.0f;
		for (size_t c = 0; c < out->size(); ++c)
		{
			const Real d = distSqr2D( &last.centre, &(*out)[c].centre );
			if (c == 0 || d < best)
			{
				best = d;
				nearest = c;
			}
		}
		(*out)[nearest].value += last.value;
		for (size_t m = 0; m < last.members.size(); ++m)
			(*out)[nearest].members.push_back( last.members[m] );
	}
}

// Harvesters and dozers near a threat group fall back to the base centre; they go back to work on their own once it is quiet.
void AICommanderPlayer::evadeWorkers( const std::vector<ThreatCluster> &clusters )
{
	if (partOff( AI_PART_EVADE ) || clusters.empty())
		return;
	AIGroup *group = nullptr;
	Int moved = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || obj->isContained() || obj->getAIUpdateInterface() == nullptr)
			continue;
		if (!obj->isKindOf( KINDOF_DOZER ) && !obj->isKindOf( KINDOF_HARVESTER ))
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) <= 0.25f * m_baseRadius * m_baseRadius)
			continue;
		Bool closeBy = FALSE;
		for (size_t c = 0; c < clusters.size() && !closeBy; ++c)
			closeBy = distSqr2D( obj->getPosition(), &clusters[c].centre ) <= EVADE_RADIUS * EVADE_RADIUS;
		if (!closeBy)
			continue;
		addToGroup( &group, obj );
		++moved;
	}
	if (group)
		group->groupMoveToPosition( &m_baseCenter, FALSE, CMD_FROM_AI );
	if (moved > 0)
	{
		char line[160];
		WWFormat::Into(line, "AIEVADE {:d} player {:d} workers {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), moved);
		GameEngine_RunnerLog( line );
	}
}

// Ally emergency: buildings, harvesters or dozers recently damaged by enemies, with attackers worth
// at least MIN_THREAT at one of these spots. Picks the spot with the largest threat (on a tie the
// first in player and object order).
Bool AICommanderPlayer::findAllyEmergency( Int *allyIndex, Coord3D *hotspot, Coord3D *anchor, Real *threat ) const
{
	const Int MAX_SPOTS_PER_ALLY = 8;
	UnsignedInt now = TheGameLogic->getFrame();
	Real best = 0.0f;
	Bool found = FALSE;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *ally = ThePlayerList->getNthPlayer( i );
		if (!isHelpableAlly( ally ))
			continue;
		if (ally->getAttackedFrame() == 0 || ally->getAttackedFrame() + ATTACK_RECENT < now)
			continue;
		Int spots = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj && spots < MAX_SPOTS_PER_ALLY; obj = obj->getNextObject())
		{
			if (obj->getControllingPlayer() != ally || obj->isEffectivelyDead())
				continue;
			if (!obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_HARVESTER ) && !obj->isKindOf( KINDOF_DOZER ))
				continue;
			BodyModuleInterface *body = obj->getBodyModule();
			if (body == nullptr)
				continue;
			UnsignedInt stamp = body->getLastDamageTimestamp();
			if (stamp == 0xffffffff || stamp + ATTACK_RECENT < now)
				continue;
			const DamageInfo *info = body->getLastDamageInfo();
			if (info == nullptr || info->out.m_noEffect)
				continue;
			if (info->in.m_sourcePlayerMask == 0 || (info->in.m_sourcePlayerMask & ally->getPlayerMask()) != 0)
				continue;	// unknown source or friendly fire
			++spots;
			Coord3D centroid;
			Real t = enemyStrengthNear( ally, obj->getPosition(), HOTSPOT_RADIUS, &centroid );
			if (t > best)
			{
				best = t;
				*hotspot = centroid;
				*anchor = *obj->getPosition();
				*allyIndex = i;
				found = TRUE;
			}
		}
	}
	*threat = best;
	return found && best >= MIN_THREAT;
}

Bool AICommanderPlayer::isHelper( ObjectID id ) const
{
	return std::find( m_helpers.begin(), m_helpers.end(), id ) != m_helpers.end();
}

Bool AICommanderPlayer::isOnMission( ObjectID id ) const
{
	return isHelper( id ) || isSearcher( id ) || isOnAirMission( id ) || std::find( m_attackers.begin(), m_attackers.end(), id ) != m_attackers.end() || isRaider( id )
		|| std::find( m_followers.begin(), m_followers.end(), id ) != m_followers.end()
		|| (id != INVALID_ID && id == m_scout);
}

Real AICommanderPlayer::missionValue( const std::vector<ObjectID> &ids ) const
{
	Real sum = 0.0f;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( ids[i] );
		if (obj && !obj->isEffectivelyDead())
			sum += unitValue( obj );
	}
	return sum;
}

// Units the command layer may use for a mission: own mobile ground combat units, not loaded, not
// disabled, not in a team the classic AI is still assembling (inactive teams), and not already on a
// mission (assist or attack).
Bool AICommanderPlayer::isHelperCandidate( Object *obj ) const
{
	if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ))
		return FALSE;
	if (obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isContained() || obj->isDisabled())
		return FALSE;
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (ai == nullptr || ai->isClearingMines())
		return FALSE;
	Team *team = obj->getTeam();
	if (team == nullptr || !team->isActive())
		return FALSE;
	return !isOnMission( obj->getID() );
}

// A captured or hijacked unit keeps its ObjectID, so the owner counts as well as being alive.
Object *AICommanderPlayer::findOwnUnit( ObjectID id ) const
{
	Object *obj = (id != INVALID_ID) ? TheGameLogic->findObjectByID( id ) : nullptr;
	return (obj && !obj->isEffectivelyDead() && obj->getControllingPlayer() == m_player) ? obj : nullptr;
}

void AICommanderPlayer::pruneUnits( std::vector<ObjectID> *list ) const
{
	list->erase( std::remove_if( list->begin(), list->end(), [this]( ObjectID id ) { return findOwnUnit( id ) == nullptr; } ), list->end() );
}

void AICommanderPlayer::pruneHelpers( void )
{
	pruneUnits( &m_helpers );
}

// Units lost since the last frame leave every mission before anything counts or orders them.
void AICommanderPlayer::pruneMissions( void )
{
	pruneHelpers();
	pruneUnits( &m_attackers );
	pruneUnits( &m_followers );
	pruneUnits( &m_raiders );
	m_searchers.erase( std::remove_if( m_searchers.begin(), m_searchers.end(), [&]( const Searcher &s ) { return findOwnUnit( s.id ) == nullptr; } ), m_searchers.end() );
	if (m_raidTransport != INVALID_ID && findOwnUnit( m_raidTransport ) == nullptr)
		endRaid( "lost" );
}

// Picks helpers up to needed without touching the reserve and attack-moves them to the hotspot.
// If they do not reach minimum, nobody goes.
Int AICommanderPlayer::sendHelpers( const Coord3D &hotspot, Real needed, Real minimum, Real *sentValue, AsciiString *why,
	Real *available, Bool dryRun )
{
	*sentValue = 0.0f;
	std::vector<HelperCandidate> candidates;
	Real army = 0.0f;
	Real onMission = 0.0f;
	Real maxDistSqr = MAX_HELP_DISTANCE * MAX_HELP_DISTANCE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ))
			continue;
		Real v = unitValue( obj );
		army += v;
		if (isOnMission( obj->getID() ))
		{
			onMission += v;
			continue;
		}
		if (!isHelperCandidate( obj ))
			continue;
		Real d = distSqr2D( obj->getPosition(), &hotspot );
		if (d > maxDistSqr)
			continue;
		HelperCandidate c;
		c.obj = obj;
		c.value = v;
		c.distSqr = d;
		c.idle = isAvailable( obj );
		candidates.push_back( c );
	}
	Real sendable = army * (1.0f - reserveFraction()) - onMission;
	Real candidateValue = 0.0f;
	for (size_t i = 0; i < candidates.size(); ++i)
		candidateValue += candidates[i].value;
	if (why)	// log why help was (not) sent
		why->format( "armee %.0f einsetzbar %.0f kandidaten %d wert %.0f", army, sendable, static_cast<Int>(candidates.size()), candidateValue );
	if (available)
		*available = (sendable <= 0.0f) ? 0.0f : ((candidateValue < sendable) ? candidateValue : sendable);
	if (sendable <= 0.0f || candidates.empty() || dryRun)
		return 0;
	std::sort( candidates.begin(), candidates.end(), helperBefore );

	std::vector<Object *> chosen;
	Real sum = 0.0f;
	for (size_t i = 0; i < candidates.size() && sum < needed; ++i)
	{
		if (static_cast<Int>(m_helpers.size() + chosen.size()) >= MAX_HELPERS)
			break;
		if (sum + candidates[i].value > sendable)
			continue;
		chosen.push_back( candidates[i].obj );
		sum += candidates[i].value;
	}
	if (chosen.empty() || sum < minimum)
		return 0;

	takeIntoMission( chosen, &m_helpers, hotspot );
	*sentValue = sum;
	return static_cast<Int>(chosen.size());
}

// Take units into a mission: remove them from their script team so the EA scripts do not redirect
// them, make them unrecruitable for the mission (else the classic AI pulls them into a new team),
// and attack-move them to the target.
void AICommanderPlayer::takeIntoMission( const std::vector<Object *> &units, std::vector<ObjectID> *list, const Coord3D &pos )
{
	if (units.empty())
		return;
	AIGroup *group = TheAI->createGroup();
	if (group == nullptr)
		return;
	Team *defaultTeam = m_player->getDefaultTeam();
	for (size_t i = 0; i < units.size(); ++i)
	{
		Object *obj = units[i];
		if (defaultTeam && obj->getTeam() != defaultTeam)
			obj->setTeam( defaultTeam );
		obj->getAIUpdateInterface()->setIsRecruitable( FALSE );
		group->add( obj );
		list->push_back( obj->getID() );
	}
	group->groupAttackMoveToPosition( &pos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
}

// Release the units of a mission: recruitable again and attack-moved back to the own base, where
// they are in the default team and the classic AI can take them into its teams again.
void AICommanderPlayer::releaseUnits( std::vector<ObjectID> *list )
{
	AIGroup *group = nullptr;
	for (size_t i = 0; i < list->size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( (*list)[i] );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getControllingPlayer() != m_player || obj->getAIUpdateInterface() == nullptr)
			continue;
		obj->getAIUpdateInterface()->setIsRecruitable( TRUE );
		addToGroup( &group, obj );
	}
	if (group && group->isEmpty())
		TheAI->destroyGroup( group );	// no units left: do not leave an empty group behind
	else if (group)
	{
		// With posts the units stay where the mission ended and updatePosts sends them to their post.
		if (m_baseCenterSet && partOff( AI_PART_POSTS ))
			group->groupAttackMoveToPosition( &m_baseCenter, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		else
		{
			group->groupIdle( CMD_FROM_AI );
			m_nextPostFrame = 0;
		}
	}
	list->clear();
}

void AICommanderPlayer::startAssist( Int allyIndex, const Coord3D &hotspot, const Coord3D &anchor, Real threat )
{
	Real sent = 0.0f;
	AsciiString why;
	Int n = sendHelpers( hotspot, threat * HELP_FACTOR, threat * MIN_SEND_FACTOR, &sent, &why );
	UnsignedInt now = TheGameLogic->getFrame();
	char line[320];
	if (n == 0)
	{
		WWFormat::Into(line, "AIHELP {:d} player {:d} rejected ally {:d} threat {:.0f} {}", now, m_player->getPlayerIndex(), allyIndex, threat, why.str());
		GameEngine_RunnerLog( line );
		m_assistCooldownFrame = now + static_cast<UnsignedInt>(static_cast<Real>(COOLDOWN) * paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).cooldownScale);
		return;
	}
	m_assistAlly = allyIndex;
	m_assistPos = hotspot;
	m_assistAnchor = anchor;
	m_assistThreat = threat;
	m_assistStartFrame = now;
	m_lastReinforceFrame = now;
	m_assistLastThreatFrame = now;
	++m_assistMissions;
	WWFormat::Into(line, "AIHELP {:d} player {:d} start ally {:d} threat {:.0f} units {:d} value {:.0f} pos {:.0f} {:.0f} {}", now, m_player->getPlayerIndex(), allyIndex, threat, n, sent, hotspot.x, hotspot.y, why.str());
	GameEngine_RunnerLog( line );
	// tell a human ally that help is on its way; asking for help ourselves goes first
	Player *ally = ThePlayerList->getNthPlayer( allyIndex );
	if (ally && ally->getPlayerType() == PLAYER_HUMAN && !(m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_HELP))
		placeOwnBeacon( hotspot, OWN_BEACON_COMING );
}

void AICommanderPlayer::endAssist( const char *reason )
{
	pruneHelpers();
	UnsignedInt now = TheGameLogic->getFrame();
	char line[192];
	WWFormat::Into(line, "AIHELP {:d} player {:d} end {} duration {:d} remaining {:d}", now, m_player->getPlayerIndex(), reason, (now - m_assistStartFrame) / LOGICFRAMES_PER_SECOND, static_cast<Int>(m_helpers.size()));
	GameEngine_RunnerLog( line );

	releaseUnits( &m_helpers );
	m_assistAlly = -1;
	m_assistThreat = 0.0f;
	m_assistCooldownFrame = now + static_cast<UnsignedInt>(static_cast<Real>(COOLDOWN) * paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).cooldownScale);
}

void AICommanderPlayer::continueAssist( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	pruneHelpers();
	if (m_helpers.empty())
	{
		endAssist( "lost" );
		return;
	}
	Player *ally = ThePlayerList->getNthPlayer( m_assistAlly );
	if (!isHelpableAlly( ally ))
	{
		endAssist( "ally_gone" );
		return;
	}
	if (baseUnderThreat())
	{
		endAssist( "own_base" );
		return;
	}
	if (now - m_assistStartFrame > MISSION_TIMEOUT)
	{
		endAssist( "time" );
		return;
	}

	// Track the hotspot: a new emergency of the same ally takes precedence (new anchor), otherwise the
	// attackers around the attacked spot (anchor) count. Helpers defend and do not chase into the
	// enemy base.
	Int emergencyAlly = -1;
	Coord3D hotspot, anchor;
	Real threat = 0.0f;
	if (findAllyEmergency( &emergencyAlly, &hotspot, &anchor, &threat ) && emergencyAlly == m_assistAlly)
	{
		m_assistPos = hotspot;
		m_assistAnchor = anchor;
	}
	else
	{
		threat = enemyStrengthNear( ally, &m_assistAnchor, ANCHOR_RADIUS, &hotspot );
		m_assistPos = (threat > 0.0f) ? hotspot : m_assistAnchor;
	}
	m_assistThreat = threat;
	if (threat < MIN_THREAT * 0.5f)
	{
		if (now - m_assistLastThreatFrame > THREAT_CLEAR)
			endAssist( "repelled" );
		return;
	}
	m_assistLastThreatFrame = now;

	// Send idle helpers (arrived or target gone) back to the hotspot.
	AIGroup *group = nullptr;
	for (size_t i = 0; i < m_helpers.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( m_helpers[i] );
		if (obj == nullptr || obj->getAIUpdateInterface() == nullptr || !obj->getAIUpdateInterface()->isIdle())
			continue;
		addToGroup( &group, obj );
	}
	if (group)
		group->groupAttackMoveToPosition( &m_assistPos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );

	// If the threat has grown, send reinforcements in batches, not piece by piece into a lost
	// fight. If the situation is hopeless, give up instead.
	Real sentValue = 0.0f;
	Real helpersValue = missionValue( m_helpers );
	Real available = 0.0f;
	sendHelpers( m_assistPos, 0.0f, 0.0f, &sentValue, nullptr, &available, TRUE );
	if (threat > HOPELESS_FACTOR * (helpersValue + available))
	{
		endAssist( "hopeless" );
		return;
	}
	Real deficit = threat * HELP_FACTOR - helpersValue;
	if (deficit >= MIN_REINFORCE && now - m_lastReinforceFrame >= REINFORCE_INTERVAL)
	{
		Int n = sendHelpers( m_assistPos, deficit, MIN_REINFORCE, &sentValue );
		if (n > 0)
		{
			m_lastReinforceFrame = now;
			char line[192];
			WWFormat::Into(line, "AIHELP {:d} player {:d} reinforcement units {:d} value {:.0f} threat {:.0f}", now, m_player->getPlayerIndex(), n, sentValue, threat);
			GameEngine_RunnerLog( line );
		}
	}
}

void AICommanderPlayer::updateAllyAssist( void )
{
	if (m_assistAlly >= 0)
	{
		continueAssist();
		return;
	}
	if (TheGameLogic->getFrame() < m_assistCooldownFrame)
		return;
	if (m_attackPhase != CommanderAttackPhase::NONE && !paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).assistDuringAttack)
		return;		// one mission at a time

	Int allyIndex = -1;
	Coord3D hotspot, anchor;
	Real threat = 0.0f;
	if (!findAllyEmergency( &allyIndex, &hotspot, &anchor, &threat ))
		return;
	// Own defence first: with an enemy at the own base everything stays home.
	if (baseUnderThreat())
		return;
	startAssist( allyIndex, hotspot, anchor, threat );
}

// ------------------------------------------------------------------------------------------------
// Common enemy
// ------------------------------------------------------------------------------------------------
Bool AICommanderPlayer::isValidEnemy( Player *p ) const
{
	if (p == nullptr || p == m_player || p == ThePlayerList->getNeutralPlayer() || p->isPlayerObserver())
		return FALSE;
	if (p->getDefaultTeam() == nullptr || m_player->getRelationship( p->getDefaultTeam() ) != ENEMIES)
		return FALSE;
	return p->hasAnyObjects();
}

// Alliance: oneself and every player mutually allied with us (AI or human).
Bool AICommanderPlayer::isAllianceMember( Player *p ) const
{
	if (p == m_player)
		return TRUE;
	return isHelpableAlly( p );
}

// Alliance leader: the living new AI with the lowest player index. It chooses the common enemy
// and the other new AIs follow (a shared board without extra storage: everyone reads the leader's
// state, which is in the save game anyway).
AICommanderPlayer *AICommanderPlayer::allianceLeader( void ) const
{
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (p != m_player && !isHelpableAlly( p ))
			continue;
		AICommanderPlayer *c = commanderOf( p );
		if (c)
			return c;
	}
	return nullptr;
}

Player *AICommanderPlayer::getAiEnemy( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	if (now >= m_frameToCheckEnemy)
	{
		m_frameToCheckEnemy = now + ENEMY_CHECK_INTERVAL;
		chooseCommonEnemy();
	}
	return m_currentEnemy;
}

void AICommanderPlayer::setEnemy( Player *enemy, const char *reason, Real score )
{
	if (enemy == m_currentEnemy)
		return;
	char line[192];
	WWFormat::Into(line, "AIFOCUS {:d} player {:d} enemy {:d} before {:d} reason {} cost {:.0f}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), enemy ? enemy->getPlayerIndex() : -1, m_currentEnemy ? m_currentEnemy->getPlayerIndex() : -1, reason, score);
	GameEngine_RunnerLog( line );
	m_currentEnemy = enemy;
	m_enemyChosenFrame = TheGameLogic->getFrame();
	// Conditions about <This Player's Enemy> cache their result until the object count changes.
	TheScriptEngine->notifyOfObjectCreationOrDestruction();
}

// Enemy choice in the alliance. Followers take the leader's enemy; the leader (or whoever has no
// usable leader) computes a cost per enemy:
//   mean distance from the alliance bases to the enemy base
//   + STRENGTH_WEIGHT * (enemy army / mean enemy army)
//   - PRESSURE_WEIGHT * pressure / (pressure + PRESSURE_HALF)
// Pressure is the enemy's combat value near alliance buildings, so whoever presses us becomes the
// target. Switch only by at least SWITCH_MARGIN and after the hold time, unless the pressure is
// strong. Unlike the classic AI there is no surcharge when another player hunts the same enemy;
// concentrating on one enemy is intended.
void AICommanderPlayer::chooseCommonEnemy( void )
{
	// A human partner's mark on an enemy decides.
	if (m_markFrame != 0 && m_markEnemy >= 0 && isValidEnemy( ThePlayerList->getNthPlayer( m_markEnemy ) ))
	{
		setEnemy( ThePlayerList->getNthPlayer( m_markEnemy ), "mark", 0.0f );
		return;
	}
	AICommanderPlayer *leader = allianceLeader();
	if (leader && leader != this)
	{
		Player *e = leader->peekAiEnemy();
		if (isValidEnemy( e ))
		{
			setEnemy( e, "alliance", 0.0f );
			return;
		}
	}

	PlayerPicture pic[MAX_PLAYER_COUNT];
	memset( pic, 0, sizeof( pic ) );
	std::vector<Coord3D> allianceStructures;
	Int count = ThePlayerList->getPlayerCount();
	if (count > MAX_PLAYER_COUNT)
		count = MAX_PLAYER_COUNT;
	Bool member[MAX_PLAYER_COUNT];
	Bool enemy[MAX_PLAYER_COUNT];
	for (Int i = 0; i < count; ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		member[i] = isAllianceMember( p ) && p->hasAnyObjects();
		enemy[i] = isValidEnemy( p );
	}
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr)
			continue;
		Int idx = owner->getPlayerIndex();
		if (idx < 0 || idx >= count || !member[idx])
			continue;	// enemies come from the memory below
		PlayerPicture &pp = pic[idx];
		if (obj->isKindOf( KINDOF_STRUCTURE ))
		{
			if (obj->isKindOf( KINDOF_MINE ) || !isVisibleToAI( obj ))
				continue;
			pp.structX += obj->getPosition()->x;
			pp.structY += obj->getPosition()->y;
			++pp.structures;
			if (member[idx])
				allianceStructures.push_back( *obj->getPosition() );
			continue;
		}
		if (!isMobileCombatUnit( obj ) || !isVisibleToAI( obj ))
			continue;
		pp.army += unitValue( obj );
		pp.unitX += obj->getPosition()->x;
		pp.unitY += obj->getPosition()->y;
		++pp.units;
	}
	// Enemies: what the AI has seen of them.
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		if (k.owner < 0 || k.owner >= count || !enemy[k.owner])
			continue;
		PlayerPicture &pp = pic[k.owner];
		if (k.structure)
		{
			pp.structX += k.pos.x;
			pp.structY += k.pos.y;
			++pp.structures;
			continue;
		}
		pp.army += k.value;
		pp.unitX += k.pos.x;
		pp.unitY += k.pos.y;
		++pp.units;
	}
	// Pressure: enemy combat units in sight near alliance buildings (second pass, enemies only).
	Real pressureRadiusSqr = PRESSURE_RADIUS * PRESSURE_RADIUS;
	for (Object *obj = TheGameLogic->getFirstObject(); obj && !allianceStructures.empty(); obj = obj->getNextObject())
	{
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr)
			continue;
		Int idx = owner->getPlayerIndex();
		if (idx < 0 || idx >= count || !enemy[idx])
			continue;
		if (!isMobileCombatUnit( obj ) || !isVisibleToAI( obj ) || !isSeenNow( obj->getPosition() ))
			continue;
		for (size_t s = 0; s < allianceStructures.size(); ++s)
		{
			if (distSqr2D( obj->getPosition(), &allianceStructures[s] ) <= pressureRadiusSqr)
			{
				pic[idx].pressure += unitValue( obj );
				break;
			}
		}
	}

	Real armySum = 0.0f;
	Int enemies = 0;
	for (Int i = 0; i < count; ++i)
	{
		if (enemy[i])
		{
			armySum += pic[i].army;
			++enemies;
		}
	}
	if (enemies == 0)
		return;
	Real avgArmy = armySum / static_cast<Real>(enemies);
	if (avgArmy < 1.0f)
		avgArmy = 1.0f;

	Real bestCost = 0.0f, currentCost = 0.0f;
	Int best = -1;
	Bool currentValid = FALSE;
	for (Int i = 0; i < count; ++i)
	{
		if (!enemy[i])
			continue;
		Coord3D enemyPos;
		if (!pictureCenter( pic[i], &enemyPos ))
			continue;	// nothing visible: no target
		Real distSum = 0.0f;
		Int members = 0;
		for (Int m = 0; m < count; ++m)
		{
			Coord3D memberPos;
			if (!member[m] || !pictureCenter( pic[m], &memberPos ))
				continue;
			distSum += sqrtf( distSqr2D( &memberPos, &enemyPos ) );
			++members;
		}
		Real cost = (members > 0) ? distSum / static_cast<Real>(members) : 0.0f;
		cost += STRENGTH_WEIGHT * pic[i].army / avgArmy;
		cost -= PRESSURE_WEIGHT * pic[i].pressure / (pic[i].pressure + PRESSURE_HALF);
		if (best < 0 || cost < bestCost)
		{
			best = i;
			bestCost = cost;
		}
		if (m_currentEnemy && m_currentEnemy->getPlayerIndex() == i)
		{
			currentValid = TRUE;
			currentCost = cost;
		}
	}
	if (best < 0)
		return;
	Player *bestPlayer = ThePlayerList->getNthPlayer( best );
	if (!currentValid || !isValidEnemy( m_currentEnemy ))
	{
		setEnemy( bestPlayer, "choice", bestCost );
		return;
	}
	if (bestPlayer == m_currentEnemy)
		return;
	UnsignedInt now = TheGameLogic->getFrame();
	Bool holdOver = now - m_enemyChosenFrame >= ENEMY_HOLD;
	if (bestCost < currentCost - SWITCH_MARGIN && (holdOver || pic[best].pressure >= URGENT_PRESSURE))
		setEnemy( bestPlayer, pic[best].pressure >= URGENT_PRESSURE ? "pressure" : "switch", bestCost );
}

// ------------------------------------------------------------------------------------------------
// Attack mission with pincer
// ------------------------------------------------------------------------------------------------

// Idle own combat units at home (base radius plus margin), by ObjectID, up to the budget and
// without touching the reserve. Returns the number of chosen units.
Int AICommanderPlayer::collectIdleForce( std::vector<Object *> *chosen, Real budget, Real *chosenValue, Real *sendable ) const
{
	*chosenValue = 0.0f;
	Real army = 0.0f;
	Real onMission = 0.0f;
	Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	Real homeRadiusSqr = homeRadius * homeRadius;
	std::vector<Object *> idle;
	const std::vector<Object *> &ownUnits = passLists().own;
	for (size_t u = 0; u < ownUnits.size(); ++u)
	{
		Object *obj = ownUnits[u];
		if (obj->isEffectivelyDead())
			continue;
		Real v = unitValue( obj );
		army += v;
		if (isOnMission( obj->getID() ))
		{
			onMission += v;
			continue;
		}
		if (!isHelperCandidate( obj ) || !isAvailable( obj ) || isSuperweaponGuard( obj->getID() ))
			continue;
		// a unit standing guard at its post is available wherever the post is (outlying supply centres lie beyond the home radius)
		if (m_baseCenterSet && distSqr2D( obj->getPosition(), &m_baseCenter ) > homeRadiusSqr && !isPosted( obj->getID() ))
			continue;
		if (!m_squadHome.empty() && std::find( m_squadHome.begin(), m_squadHome.end(), obj->getID() ) != m_squadHome.end())
			continue;
		idle.push_back( obj );	// object list: fixed order
	}
	Real reserve = reserveFraction();
	if (!partOff( AI_PART_COMMIT ) && ownBaseThreat() <= 0.0f)
		reserve *= QUIET_RESERVE;	// a force that leaves half the army at home meets the whole enemy army
	Real limit = army * (1.0f - reserve) - onMission;
	if (limit > budget)
		limit = budget;
	*sendable = limit;
	for (size_t i = 0; i < idle.size(); ++i)
	{
		if (static_cast<Int>(chosen->size() + m_attackers.size()) >= MAX_ATTACKERS)
			break;
		Real v = unitValue( idle[i] );
		if (*chosenValue + v > limit)
			continue;
		chosen->push_back( idle[i] );
		*chosenValue += v;
	}
	return static_cast<Int>(chosen->size());
}

// Value-weighted centroid of the units; optionally the value within radius around nearPos.
Real AICommanderPlayer::forceCentroid( const std::vector<ObjectID> &ids, Coord3D *centroid, const Coord3D *nearPos, Real radius, Real *valueNear ) const
{
	Real sum = 0.0f, cx = 0.0f, cy = 0.0f, nearSum = 0.0f;
	Real radiusSqr = radius * radius;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( ids[i] );
		if (obj == nullptr || obj->isEffectivelyDead())
			continue;
		Real v = unitValue( obj );
		sum += v;
		cx += obj->getPosition()->x * v;
		cy += obj->getPosition()->y * v;
		if (nearPos && distSqr2D( obj->getPosition(), nearPos ) <= radiusSqr)
			nearSum += v;
	}
	if (centroid)
	{
		centroid->zero();
		if (sum > 0.0f)
		{
			centroid->x = cx / sum;
			centroid->y = cy / sum;
		}
	}
	if (valueNear)
		*valueNear = nearSum;
	return sum;
}

// Nearest known enemy building (lowest ObjectID on a tie); else the centroid of its known units; else
// the nearest unexplored start position.
Bool AICommanderPlayer::findObjective( const Player *enemy, const Coord3D &from, Coord3D *pos, ObjectID *id ) const
{
	const KnownObject *best = nullptr;
	Real bestDist = 0.0f;
	Real ux = 0.0f, uy = 0.0f;
	Int units = 0;
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		if (k.owner != enemy->getPlayerIndex())
			continue;
		if (k.structure)
		{
			Real d = distSqr2D( &k.pos, &from );
			if (best == nullptr || d < bestDist || (d == bestDist && k.id < best->id))
			{
				best = &k;
				bestDist = d;
			}
			continue;
		}
		ux += k.pos.x;
		uy += k.pos.y;
		++units;
	}
	if (best)
	{
		*pos = best->pos;
		*id = best->id;
		return TRUE;
	}
	if (units > 0)
	{
		pos->set( ux / static_cast<Real>(units), uy / static_cast<Real>(units), 0.0f );
		pos->z = TheTerrainLogic->getGroundHeight( pos->x, pos->y );
		*id = INVALID_ID;
		return TRUE;
	}
	// nothing known: go and look at the nearest start position nobody has seen yet
	if (nextScoutTarget( from, pos ))
	{
		*id = INVALID_ID;
		return TRUE;
	}
	if (m_sweepCell >= 0)
	{
		*pos = m_sweepPos;
		*id = INVALID_ID;
		return TRUE;
	}
	return FALSE;
}

// What is known of the enemies around a target: units with the weight of the age of their sighting, armed buildings (covered).
void AICommanderPlayer::knownDefenders( const Coord3D &objective, std::vector<AICombat::Group> *defenders, Bool *covered ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	const UnsignedInt now = TheGameLogic->getFrame();
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		const KnownObject &k = m_known[i];
		if (k.tmpl.isEmpty() || k.parked || distSqr2D( &k.pos, &objective ) > SQUAD_OBJECTIVE_RADIUS * SQUAD_OBJECTIVE_RADIUS)
			continue;
		const Player *owner = ThePlayerList->getNthPlayer( k.owner );
		if (owner == nullptr || owner->getDefaultTeam() == nullptr || m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		const Int profile = m_planner.profileOf( t );
		if (profile < 0)
			continue;
		const AICombat::Profile &pr = table.profiles[static_cast<size_t>( profile )];
		Int weight = 1000;
		if (k.structure)
		{
			if (pr.range <= 0.0f)
				continue;	// an unarmed building defends nothing
			if (covered)
				*covered = TRUE;
		}
		else if (k.frame != now)
			weight = AIEconomy::memoryWeight( now - k.frame, 90 * LOGICFRAMES_PER_SECOND, UNIT_MEMORY );
		if (weight > 0)
			addHealth( defenders, profile, pr.maxHealth * static_cast<float>( k.health ) / 1000.0f * static_cast<float>( weight ) / 1000.0f );
	}
}

// Mobile enemies further off that will join the fight at the target.
void AICommanderPlayer::knownReinforcements( const Coord3D &objective, std::vector<AICombat::Group> *defenders ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	const UnsignedInt now = TheGameLogic->getFrame();
	for (const KnownObject &k : m_known)
	{
		const Real d = distSqr2D( &k.pos, &objective );
		if (k.structure || k.parked || k.tmpl.isEmpty() || d <= SQUAD_OBJECTIVE_RADIUS * SQUAD_OBJECTIVE_RADIUS || d > REINFORCE_RADIUS * REINFORCE_RADIUS)
			continue;
		const Player *owner = ThePlayerList->getNthPlayer( k.owner );
		if (owner == nullptr || owner->getDefaultTeam() == nullptr || m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( k.tmpl ) );
		const Int weight = k.frame == now ? 1000 : AIEconomy::memoryWeight( now - k.frame, 90 * LOGICFRAMES_PER_SECOND, UNIT_MEMORY );
		if (profile >= 0 && weight > 0)
			addHealth( defenders, profile, REINFORCE_SHARE * table.profiles[static_cast<size_t>( profile )].maxHealth * static_cast<float>( k.health ) / 1000.0f * static_cast<float>( weight ) / 1000.0f );
	}
}

// The units of the force within the radius against these defenders.
AICombat::Outcome AICommanderPlayer::forecastForce( const std::vector<ObjectID> &ids, const Coord3D &centre, Real radius, const std::vector<AICombat::Group> &defenders ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	std::vector<AICombat::Group> own;
	for (ObjectID id : ids)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || distSqr2D( obj->getPosition(), &centre ) > radius * radius)
			continue;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		const BodyModuleInterface *body = obj->getBodyModule();
		if (profile < 0 || body == nullptr || body->getMaxHealth() <= 0.0f)
			continue;
		addHealth( &own, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * body->getHealth() / body->getMaxHealth() );
	}
	return AICombat::predict( table, own, defenders );
}

// The attack squad for its target. Defenders: what is known of the enemy around the target (units with the weight of the
// age, armed buildings). Units under half health and slow ones stay home; the squad grows by effect against the
// defenders until the forecast reaches SQUAD_GOAL_RATIO, with front, air cover and siege shares. Without known
// defenders the forecast is the share of the available value that is sent (goal reached at 65 %). Enemies that will come to
// help make the squad bigger, but do not keep it at home. It is never smaller than an attack must be (minValue, minUnits).
Bool AICommanderPlayer::composeAttackSquad( std::vector<Object *> *chosen, const Coord3D &objective, Bool invited, Real minValue, Int minUnits, Real *value )
{
	const AICombat::Table &table = m_planner.getCombatTable();
	const UnsignedInt now = TheGameLogic->getFrame();
	std::vector<AICombat::Group> defenders;
	Bool covered = FALSE;
	const Bool outlook = leadsBy( AI_PART_OUTLOOK ) && !m_finishing && m_currentEnemy != nullptr;	// far superior: what is known counts
	if (outlook)
		expectedDefenders( m_currentEnemy->getPlayerIndex(), objective, &defenders, &covered );
	else
		knownDefenders( objective, &defenders, &covered );

	std::vector<AISquad::Unit> units;
	float available = 0.0f;
	for (size_t i = 0; i < chosen->size(); ++i)
	{
		Object *obj = (*chosen)[i];
		AISquad::Unit u;
		u.roles = unitRoles( obj->getTemplate() );
		u.value = static_cast<float>( unitValue( obj ) );
		const BodyModuleInterface *body = obj->getBodyModule();
		u.health = (body && body->getMaxHealth() > 0.0f) ? body->getHealth() / body->getMaxHealth() : 1.0f;
		u.speed = obj->getAIUpdateInterface() ? obj->getAIUpdateInterface()->getCurLocomotorSpeed() : 0.0f;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		u.effect = (defenders.empty() || profile < 0) ? u.value : static_cast<float>( AICombat::counterScore( table, profile, defenders ) ) * u.value;
		available += u.value;
		units.push_back( u );
	}
	AISquad::Request req;
	req.wantAirCover = m_enemyAirShare > 0.1f;
	req.targetCovered = covered;
	if (!partOff( AI_PART_ECHELONS ))
		req.slowFactor = 0.0f;	// the march waits for the slow ones
	req.maxUnits = std::max( 0, MAX_ATTACKERS - static_cast<Int>( m_attackers.size() ) );
	req.goalRatio = m_finishing ? 1.0e9f : SQUAD_GOAL_RATIO;	// far superior: everything goes
	std::vector<AICombat::Group> expected = defenders;
	if (!partOff( AI_PART_SQUAD_SIZE ))
	{
		req.minValue = minValue;
		req.minUnits = minUnits;
	}
	if (!partOff( AI_PART_REINFORCEMENTS ))
		knownReinforcements( objective, &expected );
	req.minRatio = invited ? 0.0f : (outlook ? neededLaunchRatio() : (m_finishing ? FINISH_MIN_RATIO : LAUNCH_MIN_RATIO));
	std::function<float( const std::vector<int> & )> ratioOf = [&]( const std::vector<int> &picked )
	{
		float sum = 0.0f;
		std::vector<AICombat::Group> own;
		for (int i : picked)
		{
			sum += units[static_cast<size_t>( i )].value;
			const Int profile = m_planner.profileOf( (*chosen)[static_cast<size_t>( i )]->getTemplate() );
			if (profile >= 0)
				addHealth( &own, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * units[static_cast<size_t>( i )].health );
		}
		if (defenders.empty())
			return available > 0.0f ? 2.0f * sum / available : 0.0f;
		return static_cast<float>( AICombat::predict( table, own, defenders ).strengthRatio );
	};
	// the goal counts those who come to help, the minimum only what stands at the target
	const Bool reinforced = AICombat::totalHealth( expected ) > AICombat::totalHealth( defenders );
	std::function<float( const std::vector<int> & )> goalOf = [&]( const std::vector<int> &picked )
	{
		if (!reinforced)
			return ratioOf( picked );
		std::vector<AICombat::Group> own;
		for (int i : picked)
		{
			const Int profile = m_planner.profileOf( (*chosen)[static_cast<size_t>( i )]->getTemplate() );
			if (profile >= 0)
				addHealth( &own, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * units[static_cast<size_t>( i )].health );
		}
		return static_cast<float>( AICombat::predict( table, own, expected ).strengthRatio );
	};
	const AISquad::Result result = AISquad::composeSquad( units, req, goalOf, ratioOf );

	// What stays home during this gather: the damaged and the slow.
	m_squadHome.clear();
	for (size_t i = 0; i < units.size(); ++i)
	{
		if (units[i].health < req.minHealth)
			m_squadHome.push_back( (*chosen)[i]->getID() );
	}
	for (size_t i = 0; i < result.secondWave.size(); ++i)
		m_squadHome.push_back( (*chosen)[static_cast<size_t>( result.secondWave[i] )]->getID() );

	if (now >= m_nextSquadLogFrame || result.ok)
	{
		m_nextSquadLogFrame = now + 30 * LOGICFRAMES_PER_SECOND;
		float shareValue[AIRoles::SHARE_ROLES] = { 0, 0, 0, 0, 0 };
		for (size_t i = 0; i < result.picked.size(); ++i)
		{
			const AISquad::Unit &u = units[static_cast<size_t>( result.picked[i] )];
			for (int k = 0; k < AIRoles::SHARE_ROLES; ++k)
			{
				if (u.roles & AIRoles::ROLE_BIT[k])
					shareValue[k] += u.value;
			}
		}
		const float shareBase = std::max( 1.0f, static_cast<float>( result.value ) );
		char line[320];
		WWFormat::Into(line, "AISQUAD {:d} player {:d} picked {:d} of {:d} value {:.0f} ratio {:.2f} min_ratio {:.2f} invited {:d} covered {:d} defenders {:d} second_wave {:d} front {:d} anti_air {:d} siege {:d} ok {:d} missing {:d}", now,
			m_player->getPlayerIndex(), static_cast<Int>( result.picked.size() ), static_cast<Int>( units.size() ), result.value, result.ratio, req.minRatio, invited ? 1 : 0,
			covered ? 1 : 0, static_cast<Int>( defenders.size() ), static_cast<Int>( result.secondWave.size() ),
			static_cast<Int>( 1000.0f * shareValue[0] / shareBase ), static_cast<Int>( 1000.0f * shareValue[3] / shareBase ), static_cast<Int>( 1000.0f * shareValue[4] / shareBase ),
			result.ok ? 1 : 0, static_cast<Int>( result.missing ));
		GameEngine_RunnerLog( line );
	}
	if (!result.ok)
	{
		m_squadFail = (result.ratio < req.minRatio) ? GATE_SQUAD_RATIO : GATE_SQUAD_SHARES;
		if (result.missing != 0)
		{
			m_squadWant = result.missing;
			m_squadWantFrame = now;
		}
		m_squadHome.clear();
		return FALSE;
	}
	m_squadWant = 0;
	std::vector<Object *> picked;
	Real pickedValue = 0.0f;
	for (size_t i = 0; i < result.picked.size(); ++i)
	{
		picked.push_back( (*chosen)[static_cast<size_t>( result.picked[i] )] );
		pickedValue += units[static_cast<size_t>( result.picked[i] )].value;
	}
	chosen->swap( picked );
	*value = pickedValue;
	return TRUE;
}

Bool AICommanderPlayer::attackGate( Int reason )
{
	if (reason >= 0 && reason < static_cast<Int>( sizeof( m_gateCount ) / sizeof( m_gateCount[0] ) ))
		++m_gateCount[reason];
	return FALSE;
}

// One line a minute: how often each condition kept an attack from starting since the last line.
void AICommanderPlayer::logGate( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_lastPhaseSample != 0)
	{
		const Int phase = (m_attackPhase == CommanderAttackPhase::ATTACK || m_attackPhase == CommanderAttackPhase::RETREAT) ? 2 : ((m_attackPhase == CommanderAttackPhase::GATHER) ? 1 : 0);
		m_phaseFrames[phase] += now - m_lastPhaseSample;
	}
	m_lastPhaseSample = now;
	if (now < m_nextGateLogFrame)
		return;
	m_nextGateLogFrame = now + 60 * LOGICFRAMES_PER_SECOND;
	char line[320];
	WWFormat::Into(line, "AIGATE {:d} player {:d} cooldown {:d} assist {:d} grace {:d} threat {:d} no_enemy {:d} no_target {:d} squad_ratio {:d} squad_shares {:d} small_force {:d} regrow {:d} started {:d} force {:.0f}/{:.0f} units {:d}/{:d} idle_s {:d} gather_s {:d} attack_s {:d}",
		now, m_player->getPlayerIndex(), m_gateCount[GATE_COOLDOWN], m_gateCount[GATE_ASSIST], m_gateCount[GATE_GRACE], m_gateCount[GATE_THREAT],
		m_gateCount[GATE_NO_ENEMY], m_gateCount[GATE_NO_TARGET], m_gateCount[GATE_SQUAD_RATIO], m_gateCount[GATE_SQUAD_SHARES], m_gateCount[GATE_SMALL_FORCE], m_gateCount[GATE_REGROW],
		m_gateCount[GATE_STARTED], m_gateValue, m_gateNeeded, m_gateUnits, m_gateNeededUnits,
		static_cast<Int>( m_phaseFrames[0] / LOGICFRAMES_PER_SECOND ), static_cast<Int>( m_phaseFrames[1] / LOGICFRAMES_PER_SECOND ), static_cast<Int>( m_phaseFrames[2] / LOGICFRAMES_PER_SECOND ));
	m_phaseFrames[0] = m_phaseFrames[1] = m_phaseFrames[2] = 0;
	GameEngine_RunnerLog( line );
	for (size_t i = 0; i < sizeof( m_gateCount ) / sizeof( m_gateCount[0] ); ++i)
		m_gateCount[i] = 0;
}

Bool AICommanderPlayer::startGather( void )
{
	if (!m_baseCenterSet)
		return attackGate( GATE_NO_ENEMY );
	Player *enemy = m_currentEnemy;
	if (!isValidEnemy( enemy ))
		return attackGate( GATE_NO_ENEMY );
	Coord3D objective;
	ObjectID objectiveID = INVALID_ID;
	if (!findAttackObjective( enemy, m_baseCenter, &objective, &objectiveID ))
		return attackGate( GATE_NO_TARGET );

	// If an allied commander is already gathering against the same enemy, less is enough: better
	// together with it from two sides than alone later (pincer).
	Bool invited = FALSE;
	for (Int i = 0; i < ThePlayerList->getPlayerCount() && !invited; ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		AICommanderPlayer *c = isHelpableAlly( p ) ? commanderOf( p ) : nullptr;
		invited = c && c->getAttackPhase() == CommanderAttackPhase::GATHER && c->getAttackEnemyIndex() == enemy->getPlayerIndex();
	}
	invited = invited || m_markFrame != 0;	// a human partner marked the target
	const Pace &pace = paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() );
	Real minValue = (invited ? JOIN_MIN_VALUE : ATTACK_MIN_VALUE) * pace.attackScale;
	Int minUnits = static_cast<Int>((invited ? JOIN_MIN_UNITS : ATTACK_MIN_UNITS) * pace.attackScale + 0.5f);
	if (!invited && pace.lateMaxUnits == 0 && !partOff( AI_PART_EARLY_ATTACK ) && TheGameLogic->getFrame() < EARLY_ATTACK_UNTIL)
	{
		minValue = std::min( minValue, EARLY_ATTACK_MIN_VALUE );
		minUnits = std::min( minUnits, EARLY_ATTACK_MIN_UNITS );
	}
	if (m_modelTurtle && !m_finishing)
		minValue *= TURTLE_ATTACK_SCALE;	// a fortified enemy needs a bigger force
	const Bool regrow = !invited && !m_finishing && TheGameLogic->getFrame() < m_regrowUntil && TheGameLogic->getFrame() >= m_counterUntil;
	std::vector<Object *> chosen;
	Real value = 0.0f, sendable = 0.0f;
	collectIdleForce( &chosen, 1.0e9f, &value, &sendable );
	// The enemy army is too strong at the target: an outpost that it does not cover in time will do.
	Bool opening = FALSE;
	if (!invited && !m_finishing && leadsBy( AI_PART_OPENINGS ) && !chosen.empty())
	{
		std::vector<AICombat::Group> defenders;
		std::vector<ObjectID> ids;
		for (const Object *obj : chosen)
			ids.push_back( obj->getID() );
		expectedDefenders( enemy->getPlayerIndex(), objective, &defenders, nullptr );
		if (!defenders.empty() && forecastForce( ids, m_baseCenter, 1.0e6f, defenders ).strengthRatio < neededLaunchRatio())
			opening = findOpening( enemy, chosen, &objective, &objectiveID );
	}
	const Bool counter = TheGameLogic->getFrame() < m_counterUntil || m_sweepCell >= 0 || m_finishing;
	if (opening || counter)
	{
		minValue *= opening ? OPENING_SCALE : COUNTER_SCALE;
		minUnits = std::max( 2, static_cast<Int>( static_cast<Real>( minUnits ) * (opening ? OPENING_SCALE : COUNTER_SCALE) ) );
	}
	if (!partOff( AI_PART_SQUAD ) && !chosen.empty() && !composeAttackSquad( &chosen, objective, invited, regrow ? std::max( minValue, m_regrowValue ) : minValue, minUnits, &value ))
		return attackGate( m_squadFail );
	m_gateValue = value;
	m_gateNeeded = minValue;
	m_gateUnits = static_cast<Int>( chosen.size() );
	m_gateNeededUnits = minUnits;
	if (value < minValue || static_cast<Int>(chosen.size()) < minUnits)
		return attackGate( GATE_SMALL_FORCE );
	if (regrow && value < m_regrowValue)
		return attackGate( GATE_REGROW );


	// Staging point: from the base center towards the target, just beyond the edge of the build
	// list; every AI sets out from its own base, so two allies attack from two sides.
	Coord2D dir;
	dir.x = objective.x - m_baseCenter.x;
	dir.y = objective.y - m_baseCenter.y;
	Real len = dir.length();
	Real stageDist = m_baseRadius + STAGE_MARGIN;
	if (len > 1.0f)
	{
		if (stageDist > len * 0.5f)
			stageDist = len * 0.5f;
		dir.x /= len;
		dir.y /= len;
	}
	else
	{
		dir.x = 0.0f;
		dir.y = 0.0f;
	}
	// Staging point as far towards the target as the known armed buildings of the enemy allow (outside their reach).
	if (!partOff( AI_PART_MARCH ) && len > 1.0f)
	{
		const AICombat::Table &stageTable = m_planner.getCombatTable();
		static const Real FRACTIONS[] = { 0.6f, 0.5f, 0.4f, 0.3f };
		for (size_t f = 0; f < sizeof( FRACTIONS ) / sizeof( FRACTIONS[0] ); ++f)
		{
			const Real d = len * FRACTIONS[f];
			if (d <= stageDist)
				break;
			Coord3D spot;
			spot.x = m_baseCenter.x + dir.x * d;
			spot.y = m_baseCenter.y + dir.y * d;
			Bool safe = TRUE;
			for (size_t i = 0; i < m_known.size() && safe; ++i)
			{
				const KnownObject &k = m_known[i];
				if (!k.structure || k.tmpl.isEmpty() || k.owner != enemy->getPlayerIndex())
					continue;
				const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( k.tmpl ) );
				if (profile < 0 || stageTable.profiles[static_cast<size_t>( profile )].range <= 0.0f)
					continue;
				const Real reach = stageTable.profiles[static_cast<size_t>( profile )].range + STAGE_SAFE_MARGIN;
				safe = distSqr2D( &k.pos, &spot ) > reach * reach;
			}
			if (safe)
			{
				stageDist = d;
				break;
			}
		}
	}
	m_stagePos = m_baseCenter;
	m_stagePos.x += dir.x * stageDist;
	m_stagePos.y += dir.y * stageDist;
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	m_stagePos.x = std::clamp( m_stagePos.x, extent.lo.x + 50.0f, extent.hi.x - 50.0f );
	m_stagePos.y = std::clamp( m_stagePos.y, extent.lo.y + 50.0f, extent.hi.y - 50.0f );
	m_stagePos.z = TheTerrainLogic->getGroundHeight( m_stagePos.x, m_stagePos.y );

	UnsignedInt now = TheGameLogic->getFrame();
	m_attackers.clear();
	takeIntoMission( chosen, &m_attackers, m_stagePos );
	m_attackPhase = CommanderAttackPhase::GATHER;
	m_opening = opening;
	m_attackPhaseFrame = now;
	m_attackEnemy = enemy->getPlayerIndex();
	m_objectivePos = objective;
	m_objectiveID = objectiveID;
	m_attackStartValue = value;
	m_attackReinforceFrame = now;
	m_gatherReady = FALSE;
	++m_attackMissions;

	char line[256];
	WWFormat::Into(line, "AIATTACK {:d} player {:d} gather enemy {:d} units {:d} value {:.0f} usable {:.0f} pos {:.0f} {:.0f}{}", now, m_player->getPlayerIndex(), m_attackEnemy, static_cast<Int>(chosen.size()), value, sendable, m_stagePos.x, m_stagePos.y, invited ? " eingeladen" : (opening ? " opening" : (m_sweepCell >= 0 ? " sweep" : (m_finishing ? " finish" : (counter ? " counter" : "")))));
	GameEngine_RunnerLog( line );
	return TRUE;
}

void AICommanderPlayer::continueGather( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	Real value = forceCentroid( m_attackers, nullptr, nullptr, 0.0f, nullptr );
	if (value <= 0.0f)
	{
		endAttack( "lost" );
		return;
	}
	if (baseUnderThreat())
	{
		endAttack( "own_base" );	// the units are at home anyway and defend
		return;
	}
	if (isValidEnemy( m_currentEnemy ))
		m_attackEnemy = m_currentEnemy->getPlayerIndex();
	else
	{
		endAttack( "no_enemy" );
		return;
	}

	// New idle units join while gathering.
	std::vector<Object *> more;
	Real moreValue = 0.0f, sendable = 0.0f;
	collectIdleForce( &more, 1.0e9f, &moreValue, &sendable );
	if (!more.empty())
		takeIntoMission( more, &m_attackers, m_stagePos );

	// Send stragglers without orders back to the staging point.
	AIGroup *group = nullptr;
	Real stageRadiusSqr = GATHER_RADIUS * GATHER_RADIUS;
	for (size_t i = 0; i < m_attackers.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( m_attackers[i] );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr)
			continue;
		if (obj->getAIUpdateInterface()->isIdle() && distSqr2D( obj->getPosition(), &m_stagePos ) > stageRadiusSqr)
			addToGroup( &group, obj );
	}
	if (group)
		group->groupAttackMoveToPosition( &m_stagePos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );

	Real atStage = 0.0f;
	value = forceCentroid( m_attackers, nullptr, &m_stagePos, GATHER_RADIUS, &atStage );
	UnsignedInt waited = now - m_attackPhaseFrame;
	if (partOff( AI_PART_MARCH ))
		m_gatherReady = atStage >= GATHER_READY_FRACTION * value || waited >= GATHER_MAX;
	else	// gathered means arrived at the staging point, not that the time is up
		m_gatherReady = atStage >= GATHER_READY_FRACTION * value || (waited >= GATHER_MAX && atStage >= GATHER_MIN_FRACTION * value) || waited >= GATHER_HARD_MAX;
	if (!m_gatherReady)
		return;
	// Start protection: set out so that the force arrives when it ends; meanwhile more units join.
	if (graceLeft() > GRACE_LAUNCH_LEAD)
		return;

	// Pincer: if an allied commander just set out against the same enemy, go along at once. If it is
	// still gathering, wait for it (at most GATHER_SYNC_MAX). Otherwise go alone.
	Bool waitForAlly = FALSE;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (!isHelpableAlly( p ))
			continue;
		AICommanderPlayer *c = commanderOf( p );
		if (c == nullptr || c->getAttackEnemyIndex() != m_attackEnemy)
			continue;
		if (c->getAttackPhase() == CommanderAttackPhase::ATTACK && now - c->getAttackPhaseFrame() <= JOIN_WINDOW)
		{
			launchAttack( "with_ally" );
			return;
		}
		if (c->getAttackPhase() == CommanderAttackPhase::GATHER && !c->isGatherReady())
			waitForAlly = TRUE;
		if (c->getAttackPhase() == CommanderAttackPhase::GATHER && c->isGatherReady())
		{
			launchAttack( "pincer" );
			return;
		}
	}
	if (waitForAlly && waited < GATHER_SYNC_MAX)
		return;
	// Alone: only if the forecast does not see the target's defenders clearly stronger; meanwhile
	// more units join. If it stays hopeless, give up.
	if (const AIPlanResult *plan = (partOff( AI_PART_LAUNCH_GATE ) || m_finishing) ? nullptr : planFor( m_attackPhaseFrame ))
	{
		if (plan->objectiveId != 0 && plan->objectiveWinner == 1 && plan->objectiveRatio < LAUNCH_MIN_RATIO)
		{
			if (waited < 2 * GATHER_MAX)
				return;
			endAttack( "too_weak" );
			return;
		}
	}
	// Those who come to help the target count too: more units join for a while, then the force goes.
	if (!partOff( AI_PART_REINFORCEMENTS ) && waited < GATHER_STRENGTH_MAX)
	{
		std::vector<AICombat::Group> expected;
		knownDefenders( m_objectivePos, &expected, nullptr );
		knownReinforcements( m_objectivePos, &expected );
		if (!expected.empty())
		{
			const AICombat::Outcome outcome = forecastForce( m_attackers, m_stagePos, GATHER_RADIUS, expected );
			if (outcome.winner == 1 && outcome.strengthRatio < LAUNCH_MIN_RATIO)
				return;
		}
	}
	// Judged again with what was learned while gathering; the force waits for more units, but not for ever.
	if (leadsBy( AI_PART_OUTLOOK ) && !m_finishing)
	{
		std::vector<AICombat::Group> expected;
		expectedDefenders( m_attackEnemy, m_objectivePos, &expected, nullptr );
		if (!expected.empty() && forecastForce( m_attackers, m_stagePos, GATHER_RADIUS, expected ).strengthRatio < neededLaunchRatio())
		{
			if (waited >= GATHER_STRENGTH_MAX)
				endAttack( "too_weak" );
			return;
		}
	}
	launchAttack( "alone" );
}

// ------------------------------------------------------------------------------------------------
// Fight control for the units of the own missions (attack and assist). Only what the player knows
// counts as enemy: units in sight, armed buildings once seen, stealthed ones only detected.
Bool AICommanderPlayer::isKnownEnemy( const Object *obj, Player *enemyOf ) const
{
	Player *owner = obj->getControllingPlayer();
	if (owner == nullptr || owner == enemyOf || enemyOf->getDefaultTeam() == nullptr || owner->getDefaultTeam() == nullptr
		|| enemyOf->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
		return FALSE;
	if (!isVisibleToAI( obj ))
		return FALSE;
	const CellShroudStatus seen = ThePartitionManager->getShroudStatusForPlayer( enemyOf->getPlayerIndex(), obj->getPosition() );
	return obj->isKindOf( KINDOF_STRUCTURE ) ? seen != CellShroudStatus::CELLSHROUD_SHROUDED : seen == CellShroudStatus::CELLSHROUD_CLEAR;
}

// Top speed of the current locomotor in the current damage state; 0 for immobile objects.
static Real topSpeed( const Object *obj )
{
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	const Locomotor *loco = ai ? ai->getCurLocomotor() : nullptr;
	const BodyModuleInterface *body = obj->getBodyModule();
	if (loco == nullptr || body == nullptr)
		return 0.0f;
	return loco->getMaxSpeedForCondition( body->getDamageState() );
}

void AICommanderPlayer::updateMicro( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextMicroFrame)
		return;
	m_nextMicroFrame = now + ((getAIDifficulty() == DIFFICULTY_HARD && !partOff( AI_PART_TIER ))
		? static_cast<UnsignedInt>( AITierRules::tierPace( m_tier ).microInterval ) : MICRO_INTERVAL);
	if ((m_attackers.empty() && m_helpers.empty()) || partOff( AI_PART_MICRO ))
		return;
	const AICombat::Table &table = m_planner.getCombatTable();

	// Own fighters: the mission units on the ground and free (not loaded).
	std::vector<AICombat::Fighter> own;
	std::vector<Object *> ownObjects;
	std::vector<Bool> inAttack;
	Real minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
	auto addOwn = [&]( ObjectID id, Bool attack )
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->isContained() || obj->isKindOf( KINDOF_AIRCRAFT )
			|| obj->getAIUpdateInterface() == nullptr)
			return;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (profile < 0)
			return;
		AICombat::Fighter f;
		f.id = static_cast<unsigned>( obj->getID() );
		f.profile = profile;
		f.health = table.profiles[static_cast<size_t>( profile )].maxHealth;
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body && body->getMaxHealth() > 0.0f)
			f.health *= body->getHealth() / body->getMaxHealth();
		f.x = obj->getPosition()->x;
		f.y = obj->getPosition()->y;
		f.speed = topSpeed( obj );
		f.fireOnMove = obj->getAIUpdateInterface()->getWhichTurretForCurWeapon() != TURRET_INVALID;
		if (own.empty())
		{
			minX = maxX = f.x;
			minY = maxY = f.y;
		}
		minX = std::min( minX, f.x );
		maxX = std::max( maxX, f.x );
		minY = std::min( minY, f.y );
		maxY = std::max( maxY, f.y );
		own.push_back( f );
		ownObjects.push_back( obj );
		inAttack.push_back( attack );
	};
	if (m_attackPhase == CommanderAttackPhase::ATTACK && now >= m_fallBackUntil)
		for (size_t i = 0; i < m_attackers.size(); ++i)
			addOwn( m_attackers[i], TRUE );
	for (size_t i = 0; i < m_helpers.size(); ++i)
		addOwn( m_helpers[i], FALSE );
	if (own.empty())
		return;

	// Known enemies around them; superweapons of any enemy that are (nearly) ready.
	std::vector<AICombat::Fighter> enemies;
	std::vector<Object *> enemyObjects;
	Bool superweaponDanger = FALSE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || obj->isContained())
			continue;
		if (!isKnownEnemy( obj, m_player ))
			continue;
		if (obj->isKindOf( KINDOF_STRUCTURE ) && AIPlanner_isSuperweapon( obj->getTemplate() ) && !superweaponDanger)
		{
			const SpecialPowerModuleInterface *power = obj->findSpecialPowerModuleInterface( SPECIAL_INVALID );
			if (power && !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ))
			{
				const UnsignedInt ready = power->getReadyFrame();
				superweaponDanger = ready <= now + SUPERWEAPON_WARNING && now <= ready + SUPERWEAPON_ALARM;
			}
		}
		const Coord3D *pos = obj->getPosition();
		if (pos->x < minX - MICRO_ENEMY_MARGIN || pos->x > maxX + MICRO_ENEMY_MARGIN || pos->y < minY - MICRO_ENEMY_MARGIN || pos->y > maxY + MICRO_ENEMY_MARGIN)
			continue;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (profile < 0)
			continue;
		AICombat::Fighter f;
		f.id = static_cast<unsigned>( obj->getID() );
		f.profile = profile;
		f.health = table.profiles[static_cast<size_t>( profile )].maxHealth;
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body && body->getMaxHealth() > 0.0f)
			f.health *= body->getHealth() / body->getMaxHealth();
		f.x = pos->x;
		f.y = pos->y;
		f.speed = topSpeed( obj );
		enemies.push_back( f );
		enemyObjects.push_back( obj );
	}

	std::vector<Bool> moved( own.size(), FALSE );

	// Spread the attack group against area damage or an imminent superweapon.
	if (now >= m_nextSpreadFrame)
	{
		std::vector<size_t> members;
		std::vector<AICombat::Fighter> group;
		Real cx = 0.0f, cy = 0.0f;
		for (size_t i = 0; i < own.size(); ++i)
		{
			if (!inAttack[i])
				continue;
			members.push_back( i );
			group.push_back( own[i] );
			cx += own[i].x;
			cy += own[i].y;
		}
		Real spacing = 0.0f;
		if (!group.empty())
		{
			cx /= static_cast<Real>( group.size() );
			cy /= static_cast<Real>( group.size() );
			Real splashDps = 0.0f, allDps = 0.0f, splash = 0.0f;
			for (const AICombat::Fighter &e : enemies)
			{
				const Real dx = e.x - cx, dy = e.y - cy;
				const AICombat::Profile &p = table.profiles[static_cast<size_t>( e.profile )];
				if (dx * dx + dy * dy > (GROUP_RADIUS + p.range) * (GROUP_RADIUS + p.range))
					continue;
				const Real dps = AICombat::groundThreat( table, e.profile );
				allDps += dps;
				if (p.splash >= SPLASH_MIN)
				{
					splashDps += dps;
					splash = std::max( splash, p.splash );
				}
			}
			if (allDps > 0.0f && splashDps >= SPLASH_SHARE * allDps)
				spacing = splash * SPLASH_SPACING_FACTOR;
			if (superweaponDanger)
				spacing = std::max( spacing, SUPERWEAPON_SPACING );
		}
		if (spacing > 0.0f && AICombat::isClumped( group, spacing ))
		{
			const std::vector<AICombat::Fighter> spots = AICombat::spreadPositions( group, spacing );
			for (size_t k = 0; k < members.size(); ++k)
			{
				// the spot must be ground the unit can stand on; the unit fights on its way
				AIPosts::Point spot;
				spot.x = spots[k].x;
				spot.y = spots[k].y;
				makeWalkable( ownObjects[members[k]]->getAIUpdateInterface()->getLocomotorSet(), &spot );
				Coord3D goal;
				goal.set( spot.x, spot.y, TheTerrainLogic->getGroundHeight( spot.x, spot.y ) );
				ownObjects[members[k]]->getAIUpdateInterface()->aiAttackMoveToPosition( &goal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
				moved[members[k]] = TRUE;
			}
			m_nextSpreadFrame = now + SPREAD_INTERVAL;
			m_microSpread += static_cast<Int>( members.size() );
			char line[192];
			WWFormat::Into(line, "AIMICRO {:d} player {:d} spread_out units {:d} spacing {:.0f} superweapon {:d}", now, m_player->getPlayerIndex(), static_cast<Int>( members.size() ), spacing, superweaponDanger ? 1 : 0);
			GameEngine_RunnerLog( line );
		}
	}

	// Keep distance from short-ranged threats.
	for (size_t i = 0; i < own.size(); ++i)
	{
		if (moved[i])
			continue;
		Real x, y;
		if (AICombat::kiteStep( table, own[i], enemies, &x, &y ))
		{
			Coord3D goal;
			goal.set( x, y, TheTerrainLogic->getGroundHeight( x, y ) );
			// only to ground the unit can stand on and that no other enemy covers with its weapons
			if (!TheAI->pathfinder()->validMovementPosition( FALSE, LAYER_GROUND, ownObjects[i]->getAIUpdateInterface()->getLocomotorSet(), &goal ))
				continue;
			Bool covered = FALSE;
			for (size_t e = 0; e < enemies.size() && !covered; ++e)
			{
				if (enemies[e].profile < 0 || table.dpsAgainst( enemies[e].profile, own[i].profile ) <= 0.0f)
					continue;
				const Real dx = enemies[e].x - x, dy = enemies[e].y - y;
				const Real reach = table.profiles[static_cast<size_t>( enemies[e].profile )].range + MICRO_KITE_MARGIN;
				covered = dx * dx + dy * dy <= reach * reach && table.profiles[static_cast<size_t>( enemies[e].profile )].range >= 0.7f * table.profiles[static_cast<size_t>( own[i].profile )].range;
			}
			if (covered)
				continue;
			ownObjects[i]->getAIUpdateInterface()->aiAttackMoveToPosition( &goal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			moved[i] = TRUE;
			++m_microKite;
		}
	}

	// Focus fire with the rest.
	std::vector<AICombat::Fighter> shooters;
	std::vector<size_t> shooterIndex;
	for (size_t i = 0; i < own.size(); ++i)
	{
		if (!moved[i])
		{
			shooters.push_back( own[i] );
			shooterIndex.push_back( i );
		}
	}
	const std::vector<AICombat::FocusAssignment> plan = AICombat::assignFocusFire( table, shooters, enemies, FOCUS_APPROACH, FOCUS_KILL_SECONDS, &m_focusPrevious );
	m_focusPrevious = plan;
	for (const AICombat::FocusAssignment &a : plan)
	{
		Object *shooter = nullptr;
		for (size_t k = 0; k < shooters.size() && shooter == nullptr; ++k)
			if (shooters[k].id == a.shooter)
				shooter = ownObjects[shooterIndex[k]];
		Object *target = nullptr;
		for (size_t k = 0; k < enemies.size() && target == nullptr; ++k)
			if (enemies[k].id == a.target)
				target = enemyObjects[k];
		if (shooter == nullptr || target == nullptr)
			continue;
		AIUpdateInterface *ai = shooter->getAIUpdateInterface();
		if (ai->getGoalObject() == target || ai->getCurrentVictim() == target)
			continue;
		ai->aiAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		++m_microFocus;
	}

	if (now >= m_nextMicroReportFrame && (m_microFocus + m_microKite + m_microSpread) > 0)
	{
		m_nextMicroReportFrame = now + 10 * LOGICFRAMES_PER_SECOND;
		char line[192];
		WWFormat::Into(line, "AIMICRO {:d} player {:d} situation focus {:d} spacing {:d} spread {:d} own {:d} enemies {:d}", now, m_player->getPlayerIndex(), m_microFocus, m_microKite, m_microSpread, static_cast<Int>( own.size() ), static_cast<Int>( enemies.size() ));
		GameEngine_RunnerLog( line );
		m_microFocus = m_microKite = m_microSpread = 0;
	}
}

// ------------------------------------------------------------------------------------------------
// Raids with transports. A squad is a transport that lets its riders fire from inside plus as many
// riders as fit (at most RAID_MAX_RIDERS); the planner picks the enemy's workers or supply centres
// as targets. The squad falls back when the transport is damaged, empty or the fight on site is
// forecast lost, and is kept for the next raid.
Bool AICommanderPlayer::isRaider( ObjectID id ) const
{
	if (id == INVALID_ID)
		return FALSE;
	return id == m_raidTransport || std::find( m_raiders.begin(), m_raiders.end(), id ) != m_raiders.end();
}

Int AICommanderPlayer::ridersAboard( void ) const
{
	Int aboard = 0;
	for (size_t i = 0; i < m_raiders.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( m_raiders[i] );
		if (obj && !obj->isEffectivelyDead() && obj->getContainedBy() && obj->getContainedBy()->getID() == m_raidTransport)
			++aboard;
	}
	return aboard;
}

// Transport (cheapest that lets riders fire, with at least RAID_MIN_SLOTS slots) and rider (the
// infantry the planner ranks best against the enemy mix, otherwise the most damage per money) the
// own factories may build now.
Bool AICommanderPlayer::findRaidTemplates( const ThingTemplate **transport, Object **transportFactory, const ThingTemplate **rider,
	Object **riderFactory, Int *riders ) const
{
	*transport = nullptr;
	*rider = nullptr;
	*transportFactory = nullptr;
	*riderFactory = nullptr;
	*riders = 0;
	Int slots = 0;
	Int transportCost = 0;
	Real riderScore = 0.0f;
	const AICombat::Table &table = m_planner.getCombatTable();
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead()
			|| factory->getProductionUpdateInterface() == nullptr)
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD || !isButtonAllowed( button, factory ))
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (t == nullptr)
				continue;
			if (t->isKindOf( KINDOF_TRANSPORT ) && t->isKindOf( KINDOF_VEHICLE ) && !t->isKindOf( KINDOF_AIRCRAFT ))
			{
				const ModuleInfo &modules = t->getBehaviorModuleInfo();
				for (Int m = 0; m < modules.getCount(); ++m)
				{
					if (modules.getNthName( m ).compareNoCase( "TransportContain" ) != 0)
						continue;
					const TransportContainModuleData *data = static_cast<const TransportContainModuleData *>( modules.getNthData( m ) );
					const Int cost = t->calcCostToBuild( m_player );
					if (data->m_passengersAllowedToFire && data->m_slotCapacity >= RAID_MIN_SLOTS
						&& (*transport == nullptr || cost < transportCost))
					{
						*transport = t;
						*transportFactory = factory;
						transportCost = cost;
						slots = data->m_slotCapacity;
					}
					break;
				}
			}
			else if (t->isKindOf( KINDOF_INFANTRY ) && isArmyTemplate( t ))
			{
				const Int profile = m_planner.profileOf( t );
				const Int cost = t->calcCostToBuild( m_player );
				Real score = m_planner.counterScoreOf( profile );
				if (score <= 0.0f && cost > 0)
					score = 1.0e-6f * AICombat::groundThreat( table, profile ) / static_cast<Real>( cost );	// below any counter score
				if (score > 0.0f && (*rider == nullptr || score > riderScore))
				{
					*rider = t;
					*riderFactory = factory;
					riderScore = score;
				}
			}
		}
	}
	if (*transport == nullptr || *rider == nullptr)
		return FALSE;
	const Int perRider = std::max( 1, (*rider)->getRawTransportSlotCount() );
	*riders = std::min( RAID_MAX_RIDERS, slots / perRider );
	return *riders > 0;
}

Bool AICommanderPlayer::startRaidProduction( void )
{
	const ThingTemplate *transport, *rider;
	Object *transportFactory, *riderFactory;
	Int riders;
	if (!findRaidTemplates( &transport, &transportFactory, &rider, &riderFactory, &riders ))
		return FALSE;
	const Int cost = transport->calcCostToBuild( m_player ) + riders * rider->calcCostToBuild( m_player );
	if (freeMoney() - cost < RAID_KEEP_MONEY)
		return FALSE;
	ProductionUpdateInterface *tp = transportFactory->getProductionUpdateInterface();
	ProductionUpdateInterface *rp = riderFactory->getProductionUpdateInterface();
	if (TheBuildAssistant->canMakeUnit( transportFactory, transport ) != CanMakeType::CANMAKE_OK
		|| !tp->queueCreateUnit( transport, tp->requestUniqueUnitID() ))
		return FALSE;
	Int queued = 0;
	for (Int i = 0; i < riders; ++i)
	{
		if (TheBuildAssistant->canMakeUnit( riderFactory, rider ) != CanMakeType::CANMAKE_OK
			|| !rp->queueCreateUnit( rider, rp->requestUniqueUnitID() ))
			break;
		++queued;
	}
	m_raidTransportName = transport->getName();
	m_raidRiderName = rider->getName();
	m_raidRidersWanted = std::max( 1, queued );
	m_raidPhase = CommanderRaidPhase::ASSEMBLE;
	m_raidPhaseFrame = TheGameLogic->getFrame();
	char line[256];
	WWFormat::Into(line, "AIRAID {:d} player {:d} build transport {} riders {} count {:d} cost {:d}", m_raidPhaseFrame, m_player->getPlayerIndex(), transport->getName().str(), rider->getName().str(), queued, cost);
	GameEngine_RunnerLog( line );
	return TRUE;
}

void AICommanderPlayer::continueRaidAssemble( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Object *transport = (m_raidTransport != INVALID_ID) ? TheGameLogic->findObjectByID( m_raidTransport ) : nullptr;
	if (m_raidTransport != INVALID_ID && (transport == nullptr || transport->isEffectivelyDead()))
	{
		endRaid( "lost" );
		return;
	}

	// Take the new squad units: idle, near the base, of the ordered templates, not on a mission.
	const Real claim = m_baseRadius + RAID_CLAIM_RANGE;
	Team *defaultTeam = m_player->getDefaultTeam();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || obj->isContained() || obj->getAIUpdateInterface() == nullptr
			|| !obj->getAIUpdateInterface()->isIdle() || isOnMission( obj->getID() ))
			continue;
		// not from a team the scripts are still assembling
		if (obj->getTeam() == nullptr || !obj->getTeam()->isActive())
			continue;
		if (m_baseCenterSet && distSqr2D( obj->getPosition(), &m_baseCenter ) > claim * claim)
			continue;
		const AsciiString &name = obj->getTemplate()->getName();
		Bool take = FALSE;
		if (m_raidTransport == INVALID_ID && name == m_raidTransportName)
		{
			m_raidTransport = obj->getID();
			transport = obj;
			take = TRUE;
		}
		else if (static_cast<Int>( m_raiders.size() ) < m_raidRidersWanted && name == m_raidRiderName)
		{
			m_raiders.push_back( obj->getID() );
			take = TRUE;
		}
		if (take)
		{
			if (defaultTeam && obj->getTeam() != defaultTeam)
				obj->setTeam( defaultTeam );
			obj->getAIUpdateInterface()->setIsRecruitable( FALSE );
		}
	}

	// Riders board the transport.
	if (transport)
	{
		AIGroup *board = nullptr;
		for (size_t i = 0; i < m_raiders.size(); ++i)
		{
			Object *obj = TheGameLogic->findObjectByID( m_raiders[i] );
			if (obj && !obj->isEffectivelyDead() && !obj->isContained() && obj->getAIUpdateInterface() && obj->getAIUpdateInterface()->isIdle())
				addToGroup( &board, obj );
		}
		if (board)
			board->groupEnter( transport, CMD_FROM_AI );
	}

	const Int aboard = (transport != nullptr) ? ridersAboard() : 0;
	const Bool full = transport != nullptr && aboard >= m_raidRidersWanted;
	const Bool late = now - m_raidPhaseFrame >= RAID_ASSEMBLE_MAX;
	if (full || (late && aboard > 0))
	{
		m_raidPhase = CommanderRaidPhase::RAID;
		m_raidPhaseFrame = now;
		m_raidTarget = INVALID_ID;
		++m_raids;
		char line[192];
		WWFormat::Into(line, "AIRAID {:d} player {:d} launch riders {:d}", now, m_player->getPlayerIndex(), aboard);
		GameEngine_RunnerLog( line );
	}
	else if (late)
		endRaid( "gather_timeout" );
}

void AICommanderPlayer::continueRaid( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Object *transport = TheGameLogic->findObjectByID( m_raidTransport );
	if (transport == nullptr || transport->isEffectivelyDead())
	{
		endRaid( "lost" );
		return;
	}
	const BodyModuleInterface *body = transport->getBodyModule();
	if (body && body->getMaxHealth() > 0.0f && body->getHealth() < RAID_RETREAT_HEALTH * body->getMaxHealth())
	{
		returnRaid( "damaged" );
		return;
	}
	if (ridersAboard() == 0)
	{
		returnRaid( "empty" );
		return;
	}
	if (now - m_raidPhaseFrame > RAID_MAX)
	{
		returnRaid( "time" );
		return;
	}
	const AIPlanResult *plan = planFor( m_raidPhaseFrame );
	if (plan && plan->raidSiteEnemyHealth > 0 && plan->raidSiteWinner == 1)
	{
		returnRaid( "forecast" );
		return;
	}

	Object *target = (m_raidTarget != INVALID_ID) ? TheGameLogic->findObjectByID( m_raidTarget ) : nullptr;
	const Bool gone = target == nullptr || target->isEffectivelyDead() || target->getControllingPlayer() == m_player;
	Bool order = transport->getAIUpdateInterface() && transport->getAIUpdateInterface()->isIdle();
	// A partner's attack mark names the raid target too: what is known of the enemy there.
	Object *marked = nullptr;
	Player *markEnemy = (m_markFrame != 0 && m_markEnemy >= 0) ? ThePlayerList->getNthPlayer( m_markEnemy ) : nullptr;
	Coord3D markedPos;
	ObjectID markedId = INVALID_ID;
	if (markEnemy && isValidEnemy( markEnemy ) && findMarkObjective( markEnemy, &markedPos, &markedId ))
	{
		marked = TheGameLogic->findObjectByID( markedId );
		if (marked && (marked->isEffectivelyDead() || marked->getControllingPlayer() != markEnemy))
			marked = nullptr;
	}
	if (marked && marked->getID() != m_raidTarget)
	{
		m_raidTarget = marked->getID();
		m_raidTargetFrame = now;
		target = marked;
		order = TRUE;
		char line[192];
		WWFormat::Into(line, "AIRAID {:d} player {:d} target {} id {:d} mark", now, m_player->getPlayerIndex(), marked->getTemplate()->getName().str(), static_cast<Int>( marked->getID() ));
		GameEngine_RunnerLog( line );
	}
	else if (marked == nullptr && plan && plan->raidTargetId != 0 && static_cast<ObjectID>( plan->raidTargetId ) != m_raidTarget
		&& (gone || now - m_raidTargetFrame >= RAID_TARGET_HOLD))
	{
		Object *next = TheGameLogic->findObjectByID( static_cast<ObjectID>( plan->raidTargetId ) );
		if (next && !next->isEffectivelyDead())
		{
			m_raidTarget = next->getID();
			m_raidTargetFrame = now;
			target = next;
			order = TRUE;
			char line[224];
			WWFormat::Into(line, "AIRAID {:d} player {:d} target {} id {:d} winner {:d} ratio {:.2f}", now, m_player->getPlayerIndex(), next->getTemplate()->getName().str(), static_cast<Int>( next->getID() ), plan->raidTargetWinner, plan->raidTargetRatio);
			GameEngine_RunnerLog( line );
		}
	}
	if (target == nullptr || target->isEffectivelyDead() || target->getControllingPlayer() == m_player)
	{
		// Target gone: the next plan names a new one; none left means the raid is over.
		if (marked == nullptr && plan && plan->raidTargetId == 0)
			returnRaid( "no_target" );
		return;
	}
	if (order)
	{
		AIGroup *group = nullptr;
		addToGroup( &group, transport );
		if (group)
			group->groupAttackMoveToPosition( target->getPosition(), NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	}
}

void AICommanderPlayer::returnRaid( const char *reason )
{
	m_raidPhase = CommanderRaidPhase::RETURN;
	m_raidPhaseFrame = TheGameLogic->getFrame();
	m_raidTarget = INVALID_ID;
	Object *transport = TheGameLogic->findObjectByID( m_raidTransport );
	if (transport && m_baseCenterSet)
	{
		AIGroup *group = nullptr;
		addToGroup( &group, transport );
		if (group)
			group->groupMoveToPosition( &m_baseCenter, FALSE, CMD_FROM_AI );
	}
	char line[160];
	WWFormat::Into(line, "AIRAID {:d} player {:d} retreat {}", m_raidPhaseFrame, m_player->getPlayerIndex(), reason);
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::continueRaidReturn( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Object *transport = TheGameLogic->findObjectByID( m_raidTransport );
	if (transport == nullptr || transport->isEffectivelyDead())
	{
		endRaid( "lost" );
		return;
	}
	const Real home = m_baseRadius + RAID_HOME_MARGIN;
	if (!m_baseCenterSet || distSqr2D( transport->getPosition(), &m_baseCenter ) <= home * home || now - m_raidPhaseFrame > RAID_MAX)
	{
		m_raidPhase = CommanderRaidPhase::NONE;
		m_raidCooldownFrame = now + RAID_COOLDOWN;
		char line[160];
		WWFormat::Into(line, "AIRAID {:d} player {:d} home riders {:d}", now, m_player->getPlayerIndex(), ridersAboard());
		GameEngine_RunnerLog( line );
		return;
	}
	if (transport->getAIUpdateInterface() && transport->getAIUpdateInterface()->isIdle())
	{
		AIGroup *group = nullptr;
		addToGroup( &group, transport );
		if (group)
			group->groupMoveToPosition( &m_baseCenter, FALSE, CMD_FROM_AI );
	}
}

// The squad breaks up: riders get out, all units go back to the classic AI.
void AICommanderPlayer::endRaid( const char *reason )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Object *transport = findOwnUnit( m_raidTransport );
	const Bool evacuate = transport && ridersAboard() > 0;
	std::vector<ObjectID> all = m_raiders;
	if (m_raidTransport != INVALID_ID)
		all.push_back( m_raidTransport );
	releaseUnits( &all );
	if (evacuate)
	{
		// after the release: its order to the riders would replace the one to get out
		AIGroup *group = nullptr;
		addToGroup( &group, transport );
		if (group)
			group->groupEvacuate( CMD_FROM_AI );
	}
	m_raiders.clear();
	m_raidTransport = INVALID_ID;
	m_raidTarget = INVALID_ID;
	m_raidPhase = CommanderRaidPhase::NONE;
	m_raidCooldownFrame = now + RAID_COOLDOWN;
	char line[160];
	WWFormat::Into(line, "AIRAID {:d} player {:d} end {}", now, m_player->getPlayerIndex(), reason);
	GameEngine_RunnerLog( line );
}

// Orders riders for the squad that stays home (the template names are kept from the first order).
Bool AICommanderPlayer::orderMissingRiders( Int missing )
{
	if (missing <= 0 || m_raidRiderName.isEmpty())
		return FALSE;
	const ThingTemplate *rider = TheThingFactory->findTemplate( m_raidRiderName );
	if (rider == nullptr)
		return FALSE;
	Int queued = 0;
	for (Object *factory = TheGameLogic->getFirstObject(); factory && queued == 0; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead())
			continue;
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		if (pu == nullptr || TheBuildAssistant->canMakeUnit( factory, rider ) != CanMakeType::CANMAKE_OK)
			continue;
		for (Int i = 0; i < missing; ++i)
		{
			if (freeMoney() - rider->calcCostToBuild( m_player ) < RAID_KEEP_MONEY || !pu->queueCreateUnit( rider, pu->requestUniqueUnitID() ))
				break;
			++queued;
		}
	}
	return queued > 0;
}

// The squad of an earlier raid stands at home. Damaged transport: it goes to a repair depot (or waits at the base) for at
// most RAID_REPAIR_MAX, a squad that leaves damaged only comes back at once. Missing riders are ordered again before it
// leaves. FALSE: nothing to restart, the caller dissolves the squad.
Bool AICommanderPlayer::restartRaid( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Object *transport = TheGameLogic->findObjectByID( m_raidTransport );
	if (transport == nullptr || transport->isEffectivelyDead())
		return FALSE;
	const BodyModuleInterface *body = transport->getBodyModule();
	const Real fraction = (body && body->getMaxHealth() > 0.0f) ? body->getHealth() / body->getMaxHealth() : 1.0f;
	if (fraction < RAID_RESTART_HEALTH)
	{
		// The sides repair in different ways (depot building, repair vehicles or drones, units that repair themselves);
		// only the depot is known here. Without one the wait goes on only while the health rises.
		Object *depot = nullptr;
		for (Object *obj = TheGameLogic->getFirstObject(); obj && depot == nullptr; obj = obj->getNextObject())
		{
			if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && obj->isKindOf( KINDOF_REPAIR_PAD ))
				depot = obj;
		}
		if (m_raidRepairSince == 0)
		{
			m_raidRepairSince = now;
			m_raidRepairHealth = static_cast<Int>( fraction * 1000.0f );
			AIGroup *group = nullptr;
			addToGroup( &group, transport );
			if (group && depot)
				group->groupGetRepaired( depot, CMD_FROM_AI );
			char line[160];
			WWFormat::Into(line, "AIRAID {:d} player {:d} repair health {:d} depot {:d}", now, m_player->getPlayerIndex(),
				static_cast<Int>( fraction * 100.0f ), depot ? 1 : 0);
			GameEngine_RunnerLog( line );
		}
		const Bool noGain = static_cast<Int>( fraction * 1000.0f ) < m_raidRepairHealth + RAID_REPAIR_GAIN;
		if (now - m_raidRepairSince > RAID_REPAIR_MAX || (depot == nullptr && noGain && now - m_raidRepairSince > RAID_REPAIR_PROBE))
		{
			m_raidRepairSince = 0;
			return FALSE;
		}
		return TRUE;
	}
	m_raidRepairSince = 0;
	const Int missing = m_raidRidersWanted - ridersAboard();
	if (missing > 0)
	{
		if (!orderMissingRiders( missing ))
			return ridersAboard() > 0 && startRaidNow( now );
		m_raidPhase = CommanderRaidPhase::ASSEMBLE;
		m_raidPhaseFrame = now;
		char line[160];
		WWFormat::Into(line, "AIRAID {:d} player {:d} riders_reordered count {:d}", now, m_player->getPlayerIndex(), missing);
		GameEngine_RunnerLog( line );
		return TRUE;
	}
	return startRaidNow( now );
}

Bool AICommanderPlayer::startRaidNow( UnsignedInt now )
{
	m_raidPhase = CommanderRaidPhase::RAID;
	m_raidPhaseFrame = now;
	m_raidTarget = INVALID_ID;
	++m_raids;
	char line[160];
	WWFormat::Into(line, "AIRAID {:d} player {:d} launch riders {:d}", now, m_player->getPlayerIndex(), ridersAboard());
	GameEngine_RunnerLog( line );
	return TRUE;
}

void AICommanderPlayer::updateRaid( void )
{
	if (getAIDifficulty() == DIFFICULTY_EASY || partOff( AI_PART_RAIDS ))
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	switch (m_raidPhase)
	{
		case CommanderRaidPhase::ASSEMBLE:
			continueRaidAssemble();
			return;
		case CommanderRaidPhase::RAID:
			continueRaid();
			return;
		case CommanderRaidPhase::RETURN:
			continueRaidReturn();
			return;
		default:
			break;
	}
	if (now < m_raidCooldownFrame || TheGameLogic->isGracePeriod())
		return;
	// A squad from an earlier raid goes again once the transport is repaired and the riders are back; otherwise it
	// breaks up.
	if (m_raidTransport != INVALID_ID)
	{
		if (!restartRaid())
			endRaid( "dissolved" );
		return;
	}
	if (now < RAID_START || !isValidEnemy( m_currentEnemy ))
		return;
	startRaidProduction();
}

// ------------------------------------------------------------------------------------------------
// Superweapons and general powers (fired by the EA scripts, which ask for the target here).
// Only what the player knows counts: enemy buildings once seen, units while in sight, stealthed
// ones only detected. Mines and the sneak attack keep the placement of the classic AI.
Bool AICommanderPlayer::computeSuperweaponTarget( const SpecialPowerTemplate *power, Coord3D *pos, Int playerNdx, Real weaponRadius )
{
	const SpecialPowerType type = power->getSpecialPowerType();
	Player *target = ThePlayerList->getNthPlayer( playerNdx );
	if (type == SPECIAL_CLUSTER_MINES || type == NUKE_SPECIAL_CLUSTER_MINES || type == SPECIAL_SNEAK_ATTACK || target == nullptr
		|| partOff( AI_PART_SUPERWEAPON ))
		return AISkirmishPlayer::computeSuperweaponTarget( power, pos, playerNdx, weaponRadius );

	const Real radius = std::max( weaponRadius, 4.0f * PATHFIND_CELL_SIZE_F );
	Coord3D base;
	const Bool hasBase = getBaseCenter( &base );
	const Real approach = m_baseRadius + STRIKE_APPROACH_RANGE;
	const Int self = m_player->getPlayerIndex();
	std::vector<AICombat::StrikePoint> points;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || obj->isKindOf( KINDOF_IGNORED_IN_GUI ))
			continue;
		Player *owner = obj->getControllingPlayer();
		const Bool structure = obj->isKindOf( KINDOF_STRUCTURE );
		Real value = static_cast<Real>( std::max( obj->getTemplate()->friend_getBuildCost(), 50 ) );
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body && body->getMaxHealth() > 0.0f)
			value *= body->getHealth() / body->getMaxHealth();
		if (owner == target)
		{
			if (!isVisibleToAI( obj ))
				continue;
			const CellShroudStatus seen = ThePartitionManager->getShroudStatusForPlayer( self, obj->getPosition() );
			if (structure ? seen == CellShroudStatus::CELLSHROUD_SHROUDED : seen != CellShroudStatus::CELLSHROUD_CLEAR)
				continue;
			if (!structure && hasBase && distSqr2D( obj->getPosition(), &base ) <= approach * approach)
				value *= STRIKE_APPROACH_FACTOR;
			if (structure && obj->isAbleToAttack() && m_attackPhase != CommanderAttackPhase::NONE
				&& distSqr2D( obj->getPosition(), &m_objectivePos ) <= STRIKE_DEFENCE_RANGE * STRIKE_DEFENCE_RANGE)
				value *= STRIKE_DEFENCE_FACTOR;
			if (structure && AIPlanner_isSuperweapon( obj->getTemplate() ))
				value *= STRIKE_SUPERWEAPON_FACTOR;
		}
		else if (owner == m_player || isHelpableAlly( owner ))
			value *= -STRIKE_FRIENDLY_FACTOR;
		else
			continue;
		AICombat::StrikePoint p;
		p.id = static_cast<unsigned>( obj->getID() );
		p.x = obj->getPosition()->x;
		p.y = obj->getPosition()->y;
		p.value = value;
		points.push_back( p );
	}
	const AICombat::StrikeChoice choice = AICombat::bestStrike( points, radius );
	if (!choice.found)
		return AISkirmishPlayer::computeSuperweaponTarget( power, pos, playerNdx, weaponRadius );
	// Timing: the scripts ask as soon as the power is ready. Waiting returns a zero position, which the
	// script action does not fire at (FALSE would assert in debug builds on every script pass). Generals
	// scripts fire at the returned position unchecked, so there the power goes at once.
	const UnsignedInt now = TheGameLogic->getFrame();
	const std::map<Int, UnsignedInt>::const_iterator waiting = m_strikeHeldSince.find( static_cast<Int>( type ) );
	const UnsignedInt held = (waiting != m_strikeHeldSince.end()) ? now - waiting->second : 0;
	if (!TheGlobalData->m_scriptsLikeGenerals && !AICombat::fireStrikeNow( choice.value, m_attackPhase == CommanderAttackPhase::ATTACK, held, AICombat::StrikeTiming() ))
	{
		if (waiting == m_strikeHeldSince.end())
		{
			m_strikeHeldSince[ static_cast<Int>( type ) ] = now;
			char wait[192];
			WWFormat::Into(wait, "AISUPERWEAPON {:d} player {:d} special_power {} wait value {:.0f}", now, self, power->getName().str(), choice.value);
			GameEngine_RunnerLog( wait );
		}
		pos->zero();
		return TRUE;
	}
	m_strikeHeldSince.erase( static_cast<Int>( type ) );
	pos->set( choice.x, choice.y, TheTerrainLogic->getGroundHeight( choice.x, choice.y ) );
	char line[256];
	WWFormat::Into(line, "AISUPERWEAPON {:d} player {:d} special_power {} enemy {:d} target_id {:d} value {:.0f} radius {:.0f}", TheGameLogic->getFrame(), self, power->getName().str(), playerNdx, static_cast<Int>( choice.id ), choice.value, radius);
	GameEngine_RunnerLog( line );
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
// General sciences. The side has several lists of purchases; the one whose next entries fit the seen enemy and the own
// army best is used. Without a difference between them the choice stays with the random pick.

Bool AICommanderPlayer::leadsSkills( void ) const
{
	return !partOff( AI_PART_SKILLS ) && getAIDifficulty() != DIFFICULTY_EASY;
}

// A script picks a list blindly; the command layer chooses itself.
void AICommanderPlayer::selectSkillset( Int skillset )
{
	if (!leadsSkills())
		AISkirmishPlayer::selectSkillset( skillset );
}

void AICommanderPlayer::doUpgradesAndSkills( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (leadsSkills() && now >= 2 && now >= m_nextSkillFrame && m_player->getSciencePurchasePoints() > 0)
	{
		m_nextSkillFrame = now + SKILL_INTERVAL;
		chooseSkillset();
	}
	AISkirmishPlayer::doUpgradesAndSkills();
}

// What a science brings: the power it allows, the unit it allows, or training.
Real AICommanderPlayer::scienceWorth( ScienceType science, const AICombined::Situation &situation ) const
{
	Real worth = 0.0f;
	for (Int i = 0; i < TheSpecialPowerStore->getNumSpecialPowers(); ++i)
	{
		const SpecialPowerTemplate *power = TheSpecialPowerStore->getSpecialPowerTemplateByIndex( i );
		if (power != nullptr && power->getRequiredScience() == science)
			worth = std::max( worth, static_cast<Real>( AICombined::powerWorth( AIPowers::useOf( power->getSpecialPowerType() ), situation ) ) );
	}
	if (worth > 0.0f)
		return worth;
	Real unit = -1.0f, usual = 0.0f;
	for (const ThingTemplate *t = TheThingFactory->firstTemplate(); t != nullptr; t = t->friend_getNextTemplate())
	{
		if (t->getDefaultOwningSide() != m_player->getSide() || t->getBuildable() == BSTATUS_NO || (!isArmyTemplate( t ) && !isAircraftTemplate( t )))
			continue;
		const Real score = m_planner.counterScoreOf( m_planner.profileOf( t ) );
		Bool needs = FALSE;
		for (Int i = 0; i < t->getPrereqCount(); ++i)
		{
			const ScienceVec &sciences = t->getNthPrereq( i )->getSciencePrereqs();
			needs = needs || std::find( sciences.begin(), sciences.end(), science ) != sciences.end();
		}
		if (needs)
			unit = std::max( unit, score );
		else
			usual = std::max( usual, score );
	}
	if (unit < 0.0f)
		return AICombined::OTHER_SCIENCE_WORTH;
	return (usual > 0.0f) ? std::clamp( unit / usual, 0.2f, 1.5f ) : 0.7f;
}

void AICommanderPlayer::chooseSkillset( void )
{
	const AISideInfo *side = TheAI->getAiData()->m_sideInfo;
	while (side != nullptr && side->m_side != m_player->getSide())
		side = side->m_next;
	if (side == nullptr)
		return;
	AICombined::Situation s;
	Real enemy = 0.0f, own = 0.0f;
	for (const KnownObject &k : m_known)
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		if (t == nullptr || !isValidEnemy( ThePlayerList->getNthPlayer( k.owner ) ))
			continue;
		enemy += k.value;
		if (k.structure)
		{
			s.enemyBuildings += k.value;
			if (t->canPossiblyHaveAnyWeapon())
				s.enemyDefences += k.value;
		}
		else if (t->isKindOf( KINDOF_VEHICLE ))
			s.enemyVehicles += k.value;
		if (hitsAir( t ) && !t->isKindOf( KINDOF_AIRCRAFT ))
			s.enemyAntiAir += k.value;
	}
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ))
			continue;
		const Real v = unitValue( obj );
		own += v;
		(obj->isKindOf( KINDOF_INFANTRY ) ? s.ownInfantry : s.ownVehicles) += v;
	}
	if (enemy > 0.0f)
	{
		s.known = TRUE;
		s.enemyBuildings /= enemy;
		s.enemyDefences /= enemy;
		s.enemyVehicles /= enemy;
		s.enemyAntiAir /= enemy;
	}
	if (own > 0.0f)
	{
		s.ownVehicles /= own;
		s.ownInfantry /= own;
	}
	const TSkillSet *const lists[] = { &side->m_skillSet1, &side->m_skillSet2, &side->m_skillSet3, &side->m_skillSet4, &side->m_skillSet5 };
	std::vector<std::pair<ScienceType, Real>> known;		// lists share many entries
	std::vector<float> worths;
	Bool any = FALSE;
	for (const TSkillSet *list : lists)
	{
		std::vector<float> entries;
		for (Int i = 0; i < list->m_numSkills; ++i)
		{
			const ScienceType science = list->m_skills[i];
			const Int cost = TheScienceStore->getSciencePurchaseCost( science );
			if (m_player->hasScience( science ) || cost <= 0)
				continue;
			any = any || m_player->isCapableOfPurchasingScience( science );
			size_t n = 0;
			while (n < known.size() && known[n].first != science)
				++n;
			if (n == known.size())
				known.push_back( std::make_pair( science, scienceWorth( science, s ) ) );
			entries.push_back( known[n].second / static_cast<Real>( cost ) );
		}
		worths.push_back( AICombined::listWorth( entries ) );
	}
	if (!any)
		return;
	const Int before = (m_skillsetSelector == INVALID_SKILLSET_SELECTION) ? -1 : m_skillsetSelector;
	const Int chosen = AICombined::chooseList( worths, before );
	if (chosen >= 0)
		m_skillsetSelector = chosen;
	char line[256];
	WWFormat::Into(line, "AISKILLS {:d} player {:d} list {:d} before {:d} points {:d} enemy_seen {:d} worth {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", TheGameLogic->getFrame(), m_player->getPlayerIndex(),
		chosen + 1, before + 1, m_player->getSciencePurchasePoints(), s.known ? 1 : 0, worths[0], worths[1], worths[2], worths[3], worths[4]);
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// Aircraft. Jets wait at the airfield until enough of them are loaded to destroy a target that pays, fly there together
// and come home to reload; the known anti-air decides which targets pay. Helicopters go with the attack on the ground.

Bool AICommanderPlayer::isAircraftTemplate( const ThingTemplate *t ) const
{
	return t != nullptr && t->isKindOf( KINDOF_AIRCRAFT ) && t->isKindOf( KINDOF_VEHICLE ) && !t->isKindOf( KINDOF_TRANSPORT )
		&& !t->isKindOf( KINDOF_DRONE ) && !t->isKindOf( KINDOF_IGNORED_IN_GUI ) && !t->isKindOf( KINDOF_PROJECTILE ) && t->canPossiblyHaveAnyWeapon();
}

// Combat aircraft under the command layer: in the default team, so no script leads it.
Bool AICommanderPlayer::isOwnAircraft( const Object *obj ) const
{
	return obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_AIRCRAFT ) && !obj->isEffectivelyDead() && isAircraftTemplate( obj->getTemplate() )
		&& isMobileCombatUnit( obj ) && !obj->isContained() && obj->getAIUpdateInterface() != nullptr && obj->getTeam() == m_player->getDefaultTeam();
}

Bool AICommanderPlayer::isOnAirMission( ObjectID id ) const
{
	for (const AirMission &m : m_airMissions)
	{
		if (std::find( m.ids.begin(), m.ids.end(), id ) != m.ids.end())
			return TRUE;
	}
	return FALSE;
}

// Aircraft of a finished script team that stand idle at home for a while do nothing for it: the command layer takes them.
void AICommanderPlayer::adoptAircraft( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Team *own = m_player->getDefaultTeam();
	std::vector<std::pair<ObjectID, UnsignedInt>> idle;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_AIRCRAFT ) || !isAircraftTemplate( obj->getTemplate() )
			|| !isMobileCombatUnit( obj ) || obj->isContained() || obj->getContain() != nullptr)
			continue;
		Team *team = obj->getTeam();
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (team == nullptr || team == own || !team->isActive() || isOwnTaskTeam( team ) || !ai->isIdle()
			|| distSqr2D( obj->getPosition(), &m_baseCenter ) > (m_baseRadius + HOME_RADIUS_MARGIN) * (m_baseRadius + HOME_RADIUS_MARGIN))
			continue;
		UnsignedInt since = now;
		for (size_t i = 0; i < m_airIdle.size(); ++i)
		{
			if (m_airIdle[i].first == obj->getID())
				since = m_airIdle[i].second;
		}
		if (now - since < AIR_ADOPT_IDLE)
		{
			idle.push_back( std::make_pair( obj->getID(), since ) );
			continue;
		}
		ai->setIsRecruitable( FALSE );
		obj->setTeam( own );
		char line[192];
		WWFormat::Into(line, "AITAKEOVER {:d} player {:d} aircraft {} value {:.0f}", now, m_player->getPlayerIndex(), obj->getTemplate()->getName().str(), unitValue( obj ));
		GameEngine_RunnerLog( line );
	}
	m_airIdle.swap( idle );
}

// Everything known that hits this aircraft; units out of sight count less with the age of the sighting.
void AICommanderPlayer::collectFlak( Int aircraftProfile, std::vector<AIAir::Flak> *out ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const AICombat::Table &table = m_planner.getCombatTable();
	for (const KnownObject &k : m_known)
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		const Int profile = (t != nullptr && !t->isKindOf( KINDOF_AIRCRAFT )) ? m_planner.profileOf( t ) : -1;	// parked fighters guard nothing
		if (profile < 0)
			continue;
		AIAir::Flak f;
		f.dps = table.dpsAgainst( profile, aircraftProfile );
		if (!k.structure)
			f.dps *= static_cast<Real>( AIEconomy::memoryWeight( now - k.frame, 90 * LOGICFRAMES_PER_SECOND, UNIT_MEMORY ) ) / 1000.0f;
		if (f.dps <= 0.0f)
			continue;
		f.pos.x = k.pos.x;
		f.pos.y = k.pos.y;
		f.reach = table.profiles[static_cast<size_t>( profile )].range;
		out->push_back( f );
	}
}

// Damage of one load of an aircraft against the target: the best weapon with all its shots.
static Real loadDamage( const Object *aircraft, const Object *target )
{
	Real best = 0.0f;
	for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
	{
		Weapon *weapon = aircraft->getWeaponInWeaponSlot( static_cast<WeaponSlotType>( i ) );
		if (weapon == nullptr)
			continue;
		const Int shots = weapon->getClipSize() > 0 ? static_cast<Int>( weapon->getRemainingAmmo() ) : AIR_LOOSE_SHOTS;
		best = std::max( best, weapon->estimateWeaponDamage( aircraft, target ) * static_cast<Real>( shots ) );
	}
	return best;
}

// Worth of a target for a flight: its build cost, more for what a few aircraft can take out and hurts most.
Real AICommanderPlayer::airWorth( const KnownObject &k, const Object *target ) const
{
	Real worth = k.value;
	if (k.structure)
	{
		if (AIPlanner_isSuperweapon( target->getTemplate() ))
			worth *= STRIKE_SUPERWEAPON_FACTOR;
		else if (target->isKindOf( KINDOF_FS_POWER ) || isEconomyKind( target->getTemplate(), KINDOF_FS_SUPPLY_CENTER ))
			worth *= AIR_SUPPLY_FACTOR;
		else if (target->isAbleToAttack() && m_attackPhase != CommanderAttackPhase::NONE
			&& distSqr2D( &k.pos, &m_objectivePos ) <= STRIKE_DEFENCE_RANGE * STRIKE_DEFENCE_RANGE)
			worth *= STRIKE_DEFENCE_FACTOR;
	}
	else
	{
		const Int profile = m_planner.profileOf( target->getTemplate() );
		if (profile >= 0 && m_planner.getCombatTable().profiles[static_cast<size_t>( profile )].range >= AIR_ARTILLERY_RANGE)
			worth *= AIR_ARTILLERY_FACTOR;
		const Real approach = m_baseRadius + STRIKE_APPROACH_RANGE;
		if (distSqr2D( &k.pos, &m_baseCenter ) <= approach * approach)
			worth *= STRIKE_APPROACH_FACTOR;
	}
	if (m_currentEnemy != nullptr && k.owner == m_currentEnemy->getPlayerIndex())
		worth *= AIR_ENEMY_FACTOR;
	return worth;
}

void AICommanderPlayer::launchAirMission( const std::vector<Object *> &ready, Int count, Object *target, Real worth, Real lost, Bool intercept )
{
	AirMission m;
	m.intercept = intercept;
	m.target = target->getID();
	m.start = TheGameLogic->getFrame();
	m.worth = worth;
	m.each = unitValue( ready[0] );
	for (Int i = 0; i < count && i < static_cast<Int>( ready.size() ); ++i)
	{
		m.ids.push_back( ready[i]->getID() );
		ready[i]->getAIUpdateInterface()->aiAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	}
	m_airMissions.push_back( m );
	if (isZeroHour() && !intercept && distSqr2D( target->getPosition(), &m_objectivePos ) <= HUNT_RADIUS * HUNT_RADIUS)
	{
		noteZeroStrike( sqrtf( distSqr2D( ready[0]->getPosition(), target->getPosition() ) ) / AIR_SPEED );
		++m_zeroFlights;
	}
	char line[256];
	WWFormat::Into(line, "AIAIRMISSION {:d} player {:d} start {} aircraft {} count {:d} ready {:d} target {} worth {:.0f} expected_loss {:.1f}", m.start, m_player->getPlayerIndex(),
		intercept ? "intercept" : "strike", ready[0]->getTemplate()->getName().str(), static_cast<Int>( m.ids.size() ), static_cast<Int>( ready.size() ),
		target->getTemplate()->getName().str(), worth, lost);
	GameEngine_RunnerLog( line );
}

// ready: loaded jets of one template at the airfield.
Bool AICommanderPlayer::startAirMission( const std::vector<Object *> &ready )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int own = m_planner.profileOf( ready[0]->getTemplate() );
	if (own < 0)
		return FALSE;
	const AICombat::Table &table = m_planner.getCombatTable();
	AIAir::Squadron squadron;
	squadron.base.x = ready[0]->getPosition()->x;
	squadron.base.y = ready[0]->getPosition()->y;
	squadron.ready = static_cast<Int>( ready.size() );
	squadron.health = table.profiles[static_cast<size_t>( own )].maxHealth;
	squadron.cost = unitValue( ready[0] );
	squadron.speed = AIR_SPEED;
	squadron.deficit = m_airLost - m_airDestroyed;
	std::vector<AIAir::Flak> flak;
	collectFlak( own, &flak );
	std::vector<AIAir::Target> targets;
	std::vector<AIAir::Target> defences;		// armed buildings at the target while the force marches there
	const Bool marching = combinedLevel() > 0 && m_attackPhase == CommanderAttackPhase::ATTACK && m_march != CommanderMarch::NONE;
	for (const KnownObject &k : m_known)
	{
		if (!isValidEnemy( ThePlayerList->getNthPlayer( k.owner ) ) || (!k.structure && now - k.frame > AIR_SIGHT_AGE))
			continue;
		Object *obj = TheGameLogic->findObjectByID( k.id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->isAirborneTarget() || !isKnownTarget( obj ))
			continue;
		Bool taken = FALSE;
		for (const AirMission &m : m_airMissions)
			taken = taken || m.target == k.id;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (taken || profile < 0 || table.dpsAgainst( own, profile ) <= 0.0f)
			continue;
		AIAir::Target t;
		t.id = static_cast<unsigned>( k.id );
		t.pos.x = k.pos.x;
		t.pos.y = k.pos.y;
		t.worth = airWorth( k, obj );
		t.health = table.profiles[static_cast<size_t>( profile )].maxHealth * static_cast<Real>( k.health ) / 1000.0f;	// as last seen
		t.damage = loadDamage( ready[0], obj );
		targets.push_back( t );
		if (marching && k.structure && obj->isAbleToAttack() && distSqr2D( &k.pos, &m_objectivePos ) <= HUNT_RADIUS * HUNT_RADIUS)
			defences.push_back( t );
	}
	AIAir::Choice choice = AIAir::choose( defences, flak, squadron );
	const Bool atDefences = choice.index >= 0;
	if (!atDefences)
		choice = AIAir::choose( targets, flak, squadron );
	if (choice.index < 0)
		return FALSE;
	const AIAir::Target &t = (atDefences ? defences : targets)[static_cast<size_t>( choice.index )];
	launchAirMission( ready, choice.aircraft, TheGameLogic->findObjectByID( static_cast<ObjectID>( t.id ) ), t.worth, choice.lost, FALSE );
	return TRUE;
}

// Enemy aircraft over or near the base: jets that hit air go for them.
Bool AICommanderPlayer::startIntercept( const std::vector<Object *> &ready )
{
	const Int own = m_planner.profileOf( ready[0]->getTemplate() );
	if (own < 0)
		return FALSE;
	const AICombat::Table &table = m_planner.getCombatTable();
	const Real range = m_baseRadius + AIR_INTERCEPT_RANGE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_AIRCRAFT ) || !obj->isAirborneTarget() || obj->isEffectivelyDead() || !isValidEnemy( obj->getControllingPlayer() )
			|| !isKnownTarget( obj ) || distSqr2D( obj->getPosition(), &m_baseCenter ) > range * range)
			continue;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (profile < 0 || table.dpsAgainst( own, profile ) <= 0.0f)
			continue;
		Bool taken = FALSE;
		for (const AirMission &m : m_airMissions)
			taken = taken || m.target == obj->getID();
		const Real damage = loadDamage( ready[0], obj );
		if (taken || damage <= 0.0f)
			continue;
		const BodyModuleInterface *body = obj->getBodyModule();
		const Real health = body ? body->getHealth() : 0.0f;
		const Int count = std::min( { static_cast<Int>( health / damage ) + 1, AIR_INTERCEPT_MAX, static_cast<Int>( ready.size() ) } );
		launchAirMission( ready, count, obj, unitValue( obj ), 0.0f, TRUE );
		return TRUE;
	}
	return FALSE;
}

// Losses, the end of the target, unexpected anti-air, and the way home.
void AICommanderPlayer::continueAirMissions( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	for (size_t i = 0; i < m_airMissions.size(); )
	{
		AirMission &m = m_airMissions[i];
		std::vector<Object *> alive;
		std::vector<ObjectID> ids;
		Coord3D centre;
		centre.zero();
		Bool out = FALSE;		// someone is on the way
		for (size_t k = 0; k < m.ids.size(); ++k)
		{
			Object *obj = TheGameLogic->findObjectByID( m.ids[k] );
			if (obj == nullptr || obj->isEffectivelyDead() || obj->getControllingPlayer() != m_player || obj->getAIUpdateInterface() == nullptr)
			{
				m_airLost += m.each;
				continue;
			}
			ids.push_back( m.ids[k] );
			alive.push_back( obj );
			centre.x += obj->getPosition()->x;
			centre.y += obj->getPosition()->y;
			const JetAIUpdate *jet = obj->getAIUpdateInterface()->getJetAIUpdate();
			if (obj->isAirborneTarget() || (!obj->getAIUpdateInterface()->isIdle() && !(jet && jet->isReloading())))
				out = TRUE;
		}
		m.ids.swap( ids );
		Object *target = (m.target != INVALID_ID) ? TheGameLogic->findObjectByID( m.target ) : nullptr;
		if (target != nullptr && target->isEffectivelyDead())
			target = nullptr;
		const char *home = nullptr;
		if (m.target != INVALID_ID && target == nullptr)
		{
			m_airDestroyed += m.worth;
			m.target = INVALID_ID;
			if (!m.recalled)
				home = "destroyed";
		}
		else if (!m.recalled && !alive.empty())
		{
			if (now - m.start > AIR_MISSION_MAX)
				home = "timeout";
			else if (!m.intercept)
			{
				// Anti-air that was not known at the start: turn back while there is something to save.
				const Int own = m_planner.profileOf( alive[0]->getTemplate() );
				std::vector<AIAir::Flak> flak;
				if (own >= 0)
					collectFlak( own, &flak );
				AIAir::Point from, to;
				from.x = centre.x / static_cast<Real>( alive.size() );
				from.y = centre.y / static_cast<Real>( alive.size() );
				to.x = target->getPosition()->x;
				to.y = target->getPosition()->y;
				const Real health = own >= 0 ? m_planner.getCombatTable().profiles[static_cast<size_t>( own )].maxHealth : 0.0f;
				const Real lost = health > 0.0f ? AIAir::flightDamage( flak, from, to, AIR_SPEED ) / health : 0.0f;
				if (lost > 1.0f && lost * m.each > m.worth)
					home = "anti_air";
			}
		}
		if (home != nullptr)
		{
			m.recalled = TRUE;
			for (Object *obj : alive)
				obj->getAIUpdateInterface()->aiIdle( CMD_FROM_AI );		// in the air this means: fly home and reload
		}
		const Bool over = alive.empty() || (!out && now - m.start > AIR_MISSION_MIN);
		if (home != nullptr || over)
		{
			char line[224];
			WWFormat::Into(line, "AIAIRMISSION {:d} player {:d} {} reason {} count {:d} recent_lost {:.0f} recent_destroyed {:.0f}", now, m_player->getPlayerIndex(), over ? "end" : "home",
				home ? home : (alive.empty() ? "lost" : "back"), static_cast<Int>( alive.size() ), m_airLost, m_airDestroyed);
			GameEngine_RunnerLog( line );
		}
		if (over)
			m_airMissions.erase( m_airMissions.begin() + i );
		else
			++i;
	}
}

// Helicopters stay with the force on its way and in the fight, at home they guard the base; badly hurt ones go to the airfield.
void AICommanderPlayer::escortAttack( const std::vector<Object *> &helicopters )
{
	std::vector<ObjectID> hurt;
	Object *airfield = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj && airfield == nullptr; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_FS_AIRFIELD ) && !obj->isEffectivelyDead()
			&& !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->testStatus( OBJECT_STATUS_SOLD ))
			airfield = obj;
	}
	Coord3D goal = m_baseCenter;
	const Bool attack = m_attackPhase == CommanderAttackPhase::ATTACK && forceCentroid( m_attackers, &goal, nullptr, 0.0f, nullptr ) > 0.0f;
	if (!attack)
		goal = m_baseCenter;
	const Bool moved = attack != m_escorting || distSqr2D( &goal, &m_escortPos ) > AIR_ESCORT_STEP * AIR_ESCORT_STEP;
	for (Object *obj : helicopters)
	{
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		const BodyModuleInterface *body = obj->getBodyModule();
		const Real health = (body && body->getMaxHealth() > 0.0f) ? body->getHealth() / body->getMaxHealth() : 1.0f;
		const Bool sent = std::find( m_airHurt.begin(), m_airHurt.end(), obj->getID() ) != m_airHurt.end();
		if (airfield != nullptr && health < (sent ? 0.95f : AIR_REPAIR_HEALTH))
		{
			hurt.push_back( obj->getID() );
			if (!sent)
				ai->aiGetRepaired( airfield, CMD_FROM_AI );
			continue;
		}
		if (moved || sent || ai->isIdle())
			ai->aiGuardPosition( &goal, GUARDMODE_NORMAL, CMD_FROM_AI );
	}
	m_airHurt.swap( hurt );
	if (moved)
	{
		if (attack != m_escorting)
		{
			char line[160];
			WWFormat::Into(line, "AIAIRESCORT {:d} player {:d} {} helicopters {:d} hurt {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), attack ? "attack" : "home",
				static_cast<Int>( helicopters.size() ), static_cast<Int>( m_airHurt.size() ));
			GameEngine_RunnerLog( line );
		}
		m_escorting = attack;
		m_escortPos = goal;
	}
}

void AICommanderPlayer::updateAir( void )
{
	if (partOff( AI_PART_AIR ) || getAIDifficulty() == DIFFICULTY_EASY || !m_baseCenterSet || TheGameLogic->isGracePeriod())
		return;
	adoptAircraft();
	continueAirMissions();
	std::vector<Object *> helicopters;
	std::vector<std::vector<Object *>> ready;		// loaded jets per template, in object order
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!isOwnAircraft( obj ))
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		ai->setIsRecruitable( FALSE );		// new ones start in the default team, where script teams look for members
		const JetAIUpdate *jet = ai->getJetAIUpdate();
		if (jet == nullptr || obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ))
		{
			helicopters.push_back( obj );
			continue;
		}
		if (isOnAirMission( obj->getID() ) || !ai->isIdle() || jet->isReloading() || obj->isDisabled())
			continue;
		if (obj->isAirborneTarget())
		{
			ai->aiIdle( CMD_FROM_AI );
			continue;
		}
		const BodyModuleInterface *body = obj->getBodyModule();
		if (jet->isOutOfSpecialReloadAmmo() || (body && body->getHealth() < AIR_READY_HEALTH * body->getMaxHealth()))
			continue;
		size_t g = 0;
		while (g < ready.size() && !ready[g][0]->getTemplate()->isEquivalentTo( obj->getTemplate() ))
			++g;
		if (g == ready.size())
			ready.push_back( std::vector<Object *>() );
		ready[g].push_back( obj );
	}
	// One new mission per pass and template: the next one is judged with the jets that are left.
	for (const std::vector<Object *> &group : ready)
	{
		if (!startIntercept( group ) && static_cast<Int>( m_airMissions.size() ) < AIR_MISSIONS_MAX)
			startAirMission( group );
	}
	if (!helicopters.empty())
		escortAttack( helicopters );
}

// Airfield a dozer can build now, if armed aircraft come out of it.
const ThingTemplate *AICommanderPlayer::findAirfield( void ) const
{
	const ThingTemplate *t = findConstructable( KINDOF_FS_AIRFIELD );
	const CommandSet *set = (t != nullptr) ? TheControlBar->findCommandSet( t->friend_getCommandSetString() ) : nullptr;
	for (Int j = 0; set != nullptr && j < MAX_COMMANDS_PER_SET; ++j)
	{
		const CommandButton *button = set->getCommandButton( j );
		if (button != nullptr && button->getCommandType() == GUI_COMMAND_UNIT_BUILD && isAircraftTemplate( button->getThingTemplate() ))
			return t;
	}
	return nullptr;
}

// Money for the air force: a share of the income after the anti-air the enemy shows. It pays the airfield first, then jets
// until the parking places are full, and one helicopter for every two jets.
void AICommanderPlayer::updateAirForce( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt deposited = m_player->getMoney()->totalDeposited();
	const Int income = (deposited > m_airIncomeMark) ? static_cast<Int>( deposited - m_airIncomeMark ) : 0;
	m_airIncomeMark = deposited;
	m_airLost *= AIR_RECORD_FADE;
	m_airDestroyed *= AIR_RECORD_FADE;
	const Int level = (getAIDifficulty() == DIFFICULTY_EASY) ? 0 : ((getAIDifficulty() == DIFFICULTY_HARD) ? 2 : 1);
	if (partOff( AI_PART_AIR ) || level == 0 || !m_baseCenterSet || TheGameLogic->isGracePeriod() || m_headquartersWait
		|| now < static_cast<UnsignedInt>( AIAir::airfieldStartSeconds( level ) ) * LOGICFRAMES_PER_SECOND)
	{
		m_airFund = 0;
		return;
	}
	const Bool threat = baseUnderThreat();
	const Int money = static_cast<Int>( m_player->getMoney()->countMoney() );
	Bool factory = FALSE, center = FALSE, standing = FALSE, begun = FALSE;
	Int jets = 0, helicopters = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead())
			continue;
		if (isAircraftTemplate( obj->getTemplate() ))
			++(obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) ? helicopters : jets);
		if (!obj->isKindOf( KINDOF_STRUCTURE ))
			continue;
		const Bool done = !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION );
		const Bool airfield = obj->isKindOf( KINDOF_FS_AIRFIELD ) && obj->getProductionUpdateInterface() != nullptr;	// a captured tech airfield builds nothing
		begun = begun || airfield;
		standing = standing || (done && airfield);
		factory = factory || (done && isEconomyKind( obj->getTemplate(), KINDOF_FS_WARFACTORY ));
		center = center || (done && isEconomyKind( obj->getTemplate(), KINDOF_FS_SUPPLY_CENTER ));
	}
	Real enemyValue = 0.0f, antiAir = 0.0f;
	for (const KnownObject &k : m_known)
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		if (t == nullptr || (k.structure && !t->canPossiblyHaveAnyWeapon()))
			continue;
		enemyValue += k.value;
		if (!t->isKindOf( KINDOF_AIRCRAFT ) && hitsAir( t ))
			antiAir += k.value;
	}
	const Int share = AIAir::incomeShare( enemyValue, antiAir, m_airLost, m_airDestroyed );
	if (!standing)
	{
		// The first airfield
		const ThingTemplate *t = begun ? nullptr : findAirfield();
		if (t == nullptr || share == 0)
		{
			m_airFund = 0;
			m_airOpenFrame = 0;
			return;
		}
		const Int cost = t->calcCostToBuild( m_player );
		if (countOwnOrPlanned( t ) > 0)
		{
			if (m_airOpenFrame == 0)
				m_airOpenFrame = now;
			m_airFund = cost;
			m_airFundFree = threat || now - m_airOpenFrame > SUPERWEAPON_START_PATIENCE;
			return;
		}
		m_airOpenFrame = 0;
		m_airFundFree = threat;
		const Bool ready = factory && center && !threat && !m_modelRush && !armyIsBehind();
		if (!ready && !partOff( AI_PART_FUND_RELEASE ))
			m_airFundFree = TRUE;
		if (ready)
			m_airFund += income * share / 100;
		m_airFund = std::min( { m_airFund, cost, money } );
		if (!ready || growthBuildPending()
			|| (m_airFund < static_cast<Int>( SUPERWEAPON_ORDER_SHARE * static_cast<Real>(cost) ) && freeMoney() + airReserve() < cost + scaledMoney( LATE_KEEP_MONEY )))
			return;
		if (buildListHas( t ))
			buildSpecificAIBuilding( t->getName() );
		else if (!queueBaseBuilding( t ))
			return;
		m_airFund = cost;
		m_airOpenFrame = now;
		++m_economyOrders;
		char line[224];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason airfield", now, m_player->getPlayerIndex(), t->getName().str(), 0, 1, 0.0f);
		GameEngine_RunnerLog( line );
		return;
	}
	m_airOpenFrame = 0;
	m_airFundFree = threat;
	if (!threat)
		m_airFund += income * share / 100;
	// Aircraft: the best of what the airfields offer
	const ThingTemplate *best = nullptr;
	Object *bestField = nullptr;
	Real bestScore = 0.0f;
	const Bool wantHelicopter = helicopters < AIR_HELICOPTERS_MAX && helicopters * 2 < jets;
	for (Object *field = TheGameLogic->getFirstObject(); field; field = field->getNextObject())
	{
		if (field->getControllingPlayer() != m_player || !field->isKindOf( KINDOF_FS_AIRFIELD ) || field->isEffectivelyDead())
			continue;
		ProductionUpdateInterface *pu = field->getProductionUpdateInterface();
		const CommandSet *set = TheControlBar->findCommandSet( field->getCommandSetString() );
		if (pu == nullptr || set == nullptr || pu->getProductionCount() > 0)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD || !isAircraftTemplate( button->getThingTemplate() )
				|| !isButtonAllowed( button, field ))
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			const Bool helicopter = t->isKindOf( KINDOF_PRODUCED_AT_HELIPAD );
			if (helicopter && helicopters >= AIR_HELICOPTERS_MAX)
				continue;
			const CanMakeType can = TheBuildAssistant->canMakeUnit( field, t );
			if (can != CanMakeType::CANMAKE_OK && can != CanMakeType::CANMAKE_NO_MONEY)
				continue;
			// Fighting value per money against the seen enemy; without one the price stands for it.
			Real score = std::max( m_planner.counterScoreOf( m_planner.profileOf( t ) ), 0.0f ) * 1000.0f + static_cast<Real>( t->friend_getBuildCost() ) / 1000.0f;
			if (helicopter == wantHelicopter)
				score *= AIR_KIND_PREFERENCE;
			if (m_modelAir && hitsAir( t ))
				score *= AIR_PREFERENCE;
			if (best == nullptr || score > bestScore)
			{
				best = t;
				bestField = field;
				bestScore = score;
			}
		}
	}
	if (best == nullptr)
	{
		m_airFund = 0;		// parking places full, or an aircraft is under way: the money goes to the army
		return;
	}
	const Int cost = best->calcCostToBuild( m_player );
	m_airFund = std::min( { m_airFund, cost, money } );
	if (threat || share == 0 || money < cost || (m_airFund < cost && freeMoney() + airReserve() < cost + scaledMoney( LATE_PRODUCE_MONEY )))
		return;
	ProductionUpdateInterface *pu = bestField->getProductionUpdateInterface();
	if (TheBuildAssistant->canMakeUnit( bestField, best ) != CanMakeType::CANMAKE_OK || !pu->queueCreateUnit( best, pu->requestUniqueUnitID() ))
		return;
	m_airFund = 0;
	++m_unitsBuilt;
	noteSpend( SPEND_UNIT, cost );
	char line[224];
	WWFormat::Into(line, "AIBUILD {:d} player {:d} unit {} cost {:d} money {:d} choice air share {:d} jets {:d} helicopters {:d}", now, m_player->getPlayerIndex(), best->getName().str(), cost, money,
		share, jets, helicopters);
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// Superweapons and general powers under the command layer: each power has its own waiting time, its own kind of target and
// its own wanted value. Only what the player knows counts, like in computeSuperweaponTarget.

// Enemy object the player knows of: buildings once seen, units while in sight, stealthed ones only detected.
Bool AICommanderPlayer::isKnownTarget( const Object *obj ) const
{
	if (!isVisibleToAI( obj ))
		return FALSE;
	const CellShroudStatus seen = ThePartitionManager->getShroudStatusForPlayer( m_player->getPlayerIndex(), obj->getPosition() );
	return obj->isKindOf( KINDOF_STRUCTURE ) ? seen != CellShroudStatus::CELLSHROUD_SHROUDED : seen == CellShroudStatus::CELLSHROUD_CLEAR;
}

// A power of an own finished building the command layer fires.
Bool AICommanderPlayer::usesPower( Object *obj, const SpecialPowerModuleInterface *module ) const
{
	if (module == nullptr || module->isScriptOnly() || obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_STRUCTURE )
		|| obj->isEffectivelyDead() || obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ))
		return FALSE;
	const SpecialPowerTemplate *power = module->getSpecialPowerTemplate();
	return power != nullptr && AIPowers::useOf( power->getSpecialPowerType() ) != AIPowers::Use::SCRIPT;
}

Bool AICommanderPlayer::leadsSpecialPower( const SpecialPowerTemplate *power ) const
{
	if (power != nullptr && power->getSpecialPowerType() == SPECIAL_CHANGE_BATTLE_PLANS)
		return !partOff( AI_PART_BATTLE_PLANS ) && getAIDifficulty() != DIFFICULTY_EASY;
	if (partOff( AI_PART_POWERS ) || getAIDifficulty() == DIFFICULTY_EASY || power == nullptr
		|| AIPowers::useOf( power->getSpecialPowerType() ) == AIPowers::Use::SCRIPT)
		return FALSE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_STRUCTURE ) && usesPower( obj, obj->getSpecialPowerModule( power ) ))
			return TRUE;
	}
	return FALSE;
}

// One ready power per pass: the one whose last search is longest ago.
void AICommanderPlayer::updatePowers( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextPowerFrame || partOff( AI_PART_POWERS ) || getAIDifficulty() == DIFFICULTY_EASY || TheGameLogic->isGracePeriod())
		return;
	m_nextPowerFrame = now + POWER_INTERVAL;
	for (size_t i = m_hits.size(); i-- > 0; )
	{
		if (now - m_hits[i].frame > POWER_HIT_MEMORY)
			m_hits.erase( m_hits.begin() + i );
	}
	std::vector<Bool> ready( m_ownPowers.size(), FALSE );
	Object *bestSource = nullptr;
	SpecialPowerModuleInterface *bestModule = nullptr;
	size_t best = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_STRUCTURE ) || obj->isDisabled())
			continue;
		for (BehaviorModule **m = obj->getBehaviorModules(); *m; ++m)
		{
			SpecialPowerModuleInterface *module = (*m)->getSpecialPower();
			if (!usesPower( obj, module ))
				continue;
			const SpecialPowerTemplate *power = module->getSpecialPowerTemplate();
			if (!TheSpecialPowerStore->canUseSpecialPower( obj, power ) || !module->isReady())
				continue;
			size_t p = 0;
			while (p < m_ownPowers.size() && m_ownPowers[p].name != power->getName())
				++p;
			if (p == m_ownPowers.size())
			{
				OwnPower fresh;
				fresh.name = power->getName();
				m_ownPowers.push_back( fresh );
				ready.push_back( FALSE );
			}
			// some powers start their attack later and still read as ready meanwhile
			if (m_ownPowers[p].firedFrame != 0 && now - m_ownPowers[p].firedFrame < POWER_REFIRE)
				continue;
			if (ready[p])
				continue;		// one building per power is enough
			ready[p] = TRUE;
			if (m_ownPowers[p].readySince == 0)
				m_ownPowers[p].readySince = now;
			if (bestModule == nullptr || m_ownPowers[p].checkedFrame < m_ownPowers[best].checkedFrame)
			{
				bestSource = obj;
				bestModule = module;
				best = p;
			}
		}
	}
	for (size_t p = 0; p < m_ownPowers.size(); ++p)
	{
		if (!ready[p])
			m_ownPowers[p].readySince = 0;
	}
	if (bestModule == nullptr)
		return;
	m_ownPowers[best].checkedFrame = now;
	if (tryPower( bestSource, bestModule, &m_ownPowers[best] ))
	{
		m_ownPowers[best].firedFrame = now;
		m_ownPowers[best].readySince = 0;
	}
}

// Values of the objects a power of this use looks for; own and allied objects count against a harmful one.
void AICommanderPlayer::collectPowerTargets( AIPowers::Use use, std::vector<AICombat::StrikePoint> *out ) const
{
	using AIPowers::Use;
	Coord3D base;
	const Bool hasBase = getBaseCenter( &base );
	const Real approach = m_baseRadius + STRIKE_APPROACH_RANGE;
	const Bool harmful = AIPowers::hurtsOwn( use );
	// before the assault only the target counts; once it runs, a slow weapon would hit the own force there
	const Bool zero = harmful && isZeroHour();
	const Bool ownThere = use == Use::SUPERWEAPON && combinedLevel() > 0 && !zero && m_attackPhase == CommanderAttackPhase::ATTACK && m_march == CommanderMarch::NONE;
	// the two sides of a running fight: what an own unit or building faces, and own units that face something
	std::vector<Coord3D> facing;
	if (use == Use::DISABLE || use == Use::SUPPORT)
	{
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->isEffectivelyDead())
				continue;
			const Bool counts = (use == Use::DISABLE)
				? obj->getControllingPlayer() == m_player && (obj->isKindOf( KINDOF_STRUCTURE ) || isMobileCombatUnit( obj ))
				: isValidEnemy( obj->getControllingPlayer() ) && obj->isAbleToAttack() && isKnownTarget( obj );
			if (counts)
				facing.push_back( *obj->getPosition() );
		}
		if (facing.empty() && !zero)
			return;
	}
	auto inFight = [&]( const Coord3D *pos )
	{
		for (const Coord3D &f : facing)
		{
			if (distSqr2D( &f, pos ) <= POWER_FIGHT_RANGE * POWER_FIGHT_RANGE)
				return TRUE;
		}
		return FALSE;
	};
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_MINE ) || obj->isKindOf( KINDOF_IGNORED_IN_GUI ))
			continue;
		Player *owner = obj->getControllingPlayer();
		const Coord3D *pos = obj->getPosition();
		const Bool structure = obj->isKindOf( KINDOF_STRUCTURE );
		const Bool own = owner == m_player;
		const Bool enemy = !own && isValidEnemy( owner );
		const Bool ally = !own && !enemy && harmful && isHelpableAlly( owner );
		if (!own && !enemy && !ally)
			continue;
		if (!structure && obj->isAirborneTarget())
			continue;		// gone before anything arrives
		if (enemy && !isKnownTarget( obj ))
			continue;
		if (enemy && (zero || ownThere) && (distSqr2D( pos, &m_objectivePos ) <= HUNT_RADIUS * HUNT_RADIUS) != zero)
			continue;
		const BodyModuleInterface *body = obj->getBodyModule();
		const Real health = (body && body->getMaxHealth() > 0.0f) ? body->getHealth() / body->getMaxHealth() : 1.0f;
		const Real cost = static_cast<Real>( std::max( obj->getTemplate()->friend_getBuildCost(), 50 ) );
		Real value = 0.0f;
		if (own || ally)
		{
			if (harmful)
				value = -STRIKE_FRIENDLY_FACTOR * cost * health;
			else if (use == Use::REPAIR && obj->isKindOf( KINDOF_VEHICLE ))
				value = cost * (1.0f - health);
			else if (use == Use::SUPPORT && isMobileCombatUnit( obj ) && inFight( pos ))
				value = cost * health;
		}
		else
		{
			const Bool armed = obj->isAbleToAttack();
			switch (use)
			{
				case Use::SUPERWEAPON:
				case Use::AREA:
				{
					value = cost * health;
					if (!structure)
					{
						const AIUpdateInterface *ai = obj->getAIUpdateInterface();
						if (use == Use::SUPERWEAPON)
							value *= POWER_SLOW_UNIT_FACTOR;
						else if (ai && ai->isMoving())
							value *= POWER_MOVING_FACTOR;
						if (hasBase && distSqr2D( pos, &base ) <= approach * approach)
							value *= STRIKE_APPROACH_FACTOR;
					}
					else if (AIPlanner_isSuperweapon( obj->getTemplate() ))
						value *= STRIKE_SUPERWEAPON_FACTOR;
					else if (armed && m_attackPhase != CommanderAttackPhase::NONE
						&& distSqr2D( pos, &m_objectivePos ) <= STRIKE_DEFENCE_RANGE * STRIKE_DEFENCE_RANGE)
						value *= STRIKE_DEFENCE_FACTOR;
					break;
				}
				case Use::DISABLE:
					if (armed && (zero || inFight( pos )))
						value = cost * health;
					break;
				case Use::LANDING:
					if (armed)
						value = -POWER_LANDING_GUARD * cost * health;
					else if (structure || obj->isKindOf( KINDOF_DOZER ) || obj->isKindOf( KINDOF_HARVESTER ))
						value = cost * health;
					break;
				default:
					break;
			}
			if (value > 0.0f)
			{
				if (owner == m_currentEnemy)
					value *= POWER_ENEMY_FACTOR;
				if (use == Use::SUPERWEAPON || use == Use::AREA)
					value *= AIPowers::shareLeft( m_hits, pos->x, pos->y );
			}
		}
		if (value == 0.0f)
			continue;
		AICombat::StrikePoint point;
		point.id = static_cast<unsigned>( obj->getID() );
		point.x = pos->x;
		point.y = pos->y;
		point.value = value;
		out->push_back( point );
	}
}

// Where to look: the target of an attack that is about to start, an unknown start position, or the enemy place that was
// out of sight the longest.
Bool AICommanderPlayer::findScanTarget( Coord3D *pos ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if ((m_attackPhase == CommanderAttackPhase::GATHER || m_attackPhase == CommanderAttackPhase::ATTACK) && !isSeenNow( &m_objectivePos ))
	{
		*pos = m_objectivePos;
		return TRUE;
	}
	if (nextScoutTarget( m_baseCenter, pos ))
		return TRUE;
	const KnownObject *oldest = nullptr;
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || now - k.seen < POWER_SCAN_AGE || !isValidEnemy( ThePlayerList->getNthPlayer( k.owner ) ))
			continue;
		if (oldest == nullptr || k.seen < oldest->seen)
			oldest = &k;
	}
	if (oldest == nullptr)
		return FALSE;
	*pos = oldest->pos;
	return TRUE;
}

Object *AICommanderPlayer::findCashTarget( const Object *source, const SpecialPowerTemplate *power ) const
{
	Object *found = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_CASH_GENERATOR ) || !isValidEnemy( obj->getControllingPlayer() ) || !isKnownTarget( obj )
			|| !TheActionManager->canDoSpecialPowerAtObject( source, obj, CMD_FROM_AI, power, 0 ))
			continue;
		if (obj->getControllingPlayer() == m_currentEnemy)
			return obj;
		if (found == nullptr)
			found = obj;
	}
	return found;
}

// Looks for a target and fires; FALSE = nothing worth it yet.
Bool AICommanderPlayer::tryPower( Object *source, SpecialPowerModuleInterface *module, OwnPower *power )
{
	using AIPowers::Use;
	const SpecialPowerTemplate *t = module->getSpecialPowerTemplate();
	const Use use = AIPowers::useOf( t->getSpecialPowerType() );
	const UnsignedInt now = TheGameLogic->getFrame();
	const Real held = static_cast<Real>(now - power->readySince) / static_cast<Real>(LOGICFRAMES_PER_SECOND);
	const Real radius = std::max( t->getRadiusCursorRadius(), 5.0f * PATHFIND_CELL_SIZE_F );
	Coord3D pos;
	pos.zero();
	Real value = 0.0f, wanted = 0.0f;
	const Bool zero = isZeroHour() && AIPowers::hurtsOwn( use );
	if ((use == Use::AREA || use == Use::DISABLE) && now - power->readySince < ZERO_HOLD_MAX && holdsForZeroHour())
		return FALSE;
	// The script flag also spares the steered powers their operator.
	const UnsignedInt options = COMMAND_FIRED_BY_SCRIPT;
	switch (use)
	{
		case Use::INTELLIGENCE:
			module->doSpecialPower( options );
			break;
		case Use::CASH:
		{
			Object *target = findCashTarget( source, t );
			if (target == nullptr)
				return FALSE;
			pos = *target->getPosition();
			module->doSpecialPowerAtObject( target, options );
			break;
		}
		case Use::SCOUT:
			if (!m_baseCenterSet || !findScanTarget( &pos ) || !TheActionManager->canDoSpecialPowerAtLocation( source, &pos, CMD_FROM_AI, t, nullptr, 0 ))
				return FALSE;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
			module->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
			break;
		default:
		{
			std::vector<AICombat::StrikePoint> points;
			collectPowerTargets( use, &points );
			const AICombat::StrikeChoice choice = AICombat::bestStrike( points, (use == Use::LANDING) ? std::max( radius, POWER_LANDING_RADIUS ) : radius );
			if (!choice.found)
				return FALSE;
			pos.set( choice.x, choice.y, TheTerrainLogic->getGroundHeight( choice.x, choice.y ) );
			const Bool attackThere = m_attackPhase == CommanderAttackPhase::ATTACK
				&& distSqr2D( &pos, &m_objectivePos ) <= STRIKE_DEFENCE_RANGE * STRIKE_DEFENCE_RANGE;
			value = choice.value;
			wanted = AIPowers::wantedValue( use, static_cast<Real>( t->getReloadTime() ) / static_cast<Real>(LOGICFRAMES_PER_SECOND), radius, held, attackThere );
			if (zero)
				wanted = std::max( AIPowers::FLOOR_VALUE, 0.6f * wanted );
			if (value < wanted || !TheActionManager->canDoSpecialPowerAtLocation( source, &pos, CMD_FROM_AI, t, nullptr, 0 ))
				return FALSE;
			module->doSpecialPowerAtLocation( &pos, INVALID_ANGLE, options );
			if (zero)
			{
				noteZeroStrike( AICombined::impactSeconds( use ) );
				++m_zeroPowers;
			}
			if (use == Use::SUPERWEAPON || use == Use::AREA)
			{
				AIPowers::Hit hit;
				hit.x = pos.x;
				hit.y = pos.y;
				hit.radius = radius;
				hit.frame = now;
				m_hits.push_back( hit );
			}
			break;
		}
	}
	static const char *const names[] = { "script", "superweapon", "area", "disable", "landing", "repair", "support", "scout", "intelligence", "cash" };
	char line[256];
	WWFormat::Into(line, "AISTRIKE {:d} player {:d} special_power {} use {} value {:.0f} wanted {:.0f} held_s {:.0f} x {:.0f} y {:.0f}", now, m_player->getPlayerIndex(),
		t->getName().str(), names[static_cast<Int>( use )], value, wanted, held, pos.x, pos.y);
	GameEngine_RunnerLog( line );
	return TRUE;
}

static BattlePlanUpdate *battlePlanOf( const Object *obj )
{
	static const NameKeyType key = NAMEKEY( "BattlePlanUpdate" );
	return static_cast<BattlePlanUpdate *>( obj->findUpdateModule( key ) );
}

// A strategy center gets its first plan at once. The bonuses are read from the game data. Two centers take different plans, equal
// ones do not add up.
void AICommanderPlayer::updateBattlePlan( void )
{
	if (partOff( AI_PART_BATTLE_PLANS ) || getAIDifficulty() == DIFFICULTY_EASY || TheGameLogic->isGracePeriod())
		return;
	static const CommandOption OPTIONS[] = { static_cast<CommandOption>( 0 ), OPTION_ONE, OPTION_TWO, OPTION_THREE };	// by BattlePlanStatus
	static const WeaponBonusConditionType BONUSES[] = { WEAPONBONUSCONDITION_BATTLEPLAN_BOMBARDMENT, WEAPONBONUSCONDITION_BATTLEPLAN_BOMBARDMENT,
		WEAPONBONUSCONDITION_BATTLEPLAN_HOLDTHELINE, WEAPONBONUSCONDITION_BATTLEPLAN_SEARCHANDDESTROY };
	const UnsignedInt now = TheGameLogic->getFrame();
	std::vector<Object *> centers;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isEffectivelyDead()
			&& !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->testStatus( OBJECT_STATUS_SOLD ) && battlePlanOf( obj ) != nullptr)
			centers.push_back( obj );
	}
	for (Object *center : centers)
	{
		const BattlePlanUpdate *plans = battlePlanOf( center );
		SpecialPowerModuleInterface *module = nullptr;
		for (BehaviorModule **m = center->getBehaviorModules(); *m && module == nullptr; ++m)
		{
			SpecialPowerModuleInterface *power = (*m)->getSpecialPower();
			if (power != nullptr && power->getSpecialPowerTemplate() != nullptr
				&& power->getSpecialPowerTemplate()->getSpecialPowerType() == SPECIAL_CHANGE_BATTLE_PLANS)
				module = power;
		}
		if (module == nullptr || center->isDisabled() || !TheSpecialPowerStore->canUseSpecialPower( center, module->getSpecialPowerTemplate() ) || !module->isReady())
			continue;
		Real worth[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		Int best = PLANSTATUS_NONE;
		for (Int p = PLANSTATUS_BOMBARDMENT; p <= PLANSTATUS_SEARCHANDDESTROY; ++p)
		{
			Bool taken = FALSE;
			for (const Object *other : centers)
				taken = taken || (other != center && battlePlanOf( other )->getDesiredBattlePlan() == p);
			AIPowers::BattlePlan plan;
			if (TheGlobalData->m_weaponBonusSet != nullptr)
			{
				WeaponBonus bonus;
				TheGlobalData->m_weaponBonusSet->appendBonuses( static_cast<WeaponBonusConditionFlags>( 1 ) << BONUSES[p], bonus );
				plan.damage = bonus.getField( WeaponBonus::DAMAGE );
				plan.rate = bonus.getField( WeaponBonus::RATE_OF_FIRE );
				plan.range = bonus.getField( WeaponBonus::RANGE );
			}
			if (p == PLANSTATUS_HOLDTHELINE)
				plan.damageTaken = plans->getHoldTheLineDamageScalar();
			plan.detects = p == PLANSTATUS_SEARCHANDDESTROY;
			worth[p] = AIPowers::planWorth( plan, m_modelTurtle, m_modelStealth );
			if (!taken && (best == PLANSTATUS_NONE || worth[p] > worth[best]))
				best = p;
		}
		const Int current = plans->getDesiredBattlePlan();
		if (best == PLANSTATUS_NONE || best == current)
			continue;
		if (current != PLANSTATUS_NONE)
		{
			const Bool quiet = m_attackPhase == CommanderAttackPhase::NONE && m_raidPhase == CommanderRaidPhase::NONE && m_helpers.empty() && ownBaseThreat() <= 0.0f;
			if (!AIPowers::changePlan( worth[current], worth[best], static_cast<Real>( now - m_planFrame ) / static_cast<Real>(LOGICFRAMES_PER_SECOND), quiet ))
				continue;
		}
		module->doSpecialPower( COMMAND_FIRED_BY_SCRIPT | OPTIONS[best] );
		if (plans->getDesiredBattlePlan() != best)
			continue;
		m_planFrame = now;
		char line[192];
		WWFormat::Into(line, "AIBATTLEPLAN {:d} player {:d} plan {:d} before {:d} worth {:.2f} {:.2f} {:.2f} fortified {:d} stealth {:d}", now, m_player->getPlayerIndex(), best, current,
			worth[1], worth[2], worth[3], m_modelTurtle ? 1 : 0, m_modelStealth ? 1 : 0);
		GameEngine_RunnerLog( line );
	}
}

// The own army is forecast clearly weaker than the enemy's seen one.
Bool AICommanderPlayer::armyIsBehind( void ) const
{
	const AIPlanResult *forecast = m_planner.hasResult() ? &m_planner.getResult() : nullptr;
	return forecast && forecast->enemyHealthSeen > 0 && forecast->fieldWinner == 1 && forecast->fieldRatio < INVEST_MIN_RATIO
		&& !TheGameLogic->isGracePeriod() && !m_modelTurtle;
}

// Superweapon building a dozer can build now: from its buttons, else from the build list of the faction.
const ThingTemplate *AICommanderPlayer::findSuperweapon( void ) const
{
	auto allowed = [&]( const ThingTemplate *t )
	{
		return t != nullptr && AIPlanner_isSuperweapon( t ) && t->getBuildable() != BSTATUS_NO && m_player->canBuild( t )
			&& (TheGameLogic->getSuperweaponRestriction() == 0 || m_player->canBuildMoreOfType( t ));
	};
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_DOZER ))
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		for (Int j = 0; set != nullptr && j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT || !allowed( button->getThingTemplate() ))
				continue;
			Bool known = TRUE;
			for (size_t s = 0; s < button->getScienceVec().size(); ++s)
				known = known && m_player->hasScience( button->getScienceVec()[s] );
			if (known)
				return button->getThingTemplate();
		}
	}
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (allowed( t ))
			return t;
	}
	return nullptr;
}

// Own superweapon: a quarter of the income goes into a fund, at a share of the price the building is ordered, then the fund
// keeps the whole price until it is started. Under a threat the money is free for the defence. Further ones only from
// money that lies around.
void AICommanderPlayer::updateOwnSuperweapon( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int level = (getAIDifficulty() == DIFFICULTY_EASY) ? 0 : ((getAIDifficulty() == DIFFICULTY_HARD) ? 2 : 1);
	const UnsignedInt deposited = m_player->getMoney()->totalDeposited();
	const Int income = (deposited > m_superweaponIncomeMark) ? static_cast<Int>( deposited - m_superweaponIncomeMark ) : 0;
	m_superweaponIncomeMark = deposited;
	const ThingTemplate *t = nullptr;
	const Int money = static_cast<Int>( m_player->getMoney()->countMoney() );
	const Int seconds = static_cast<Int>( now / LOGICFRAMES_PER_SECOND );
	if (!partOff( AI_PART_OWN_SUPERWEAPON ) && m_baseCenterSet && AIPowers::mayWantSuperweapon( level, seconds, 3, 1 ))
	{
		t = findSuperweapon();
		if (t != nullptr && !AIPowers::mayWantSuperweapon( level, seconds, freeMoney(), t->calcCostToBuild( m_player ) ))
			t = nullptr;
	}
	Int have = 0;
	Bool factory = FALSE, center = FALSE;
	const ThingTemplate *open = nullptr;
	if (t != nullptr)
	{
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_STRUCTURE ))
				continue;
			if (AIPlanner_isSuperweapon( obj->getTemplate() ))
				++have;
			else if (!obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ))
			{
				factory = factory || isEconomyKind( obj->getTemplate(), KINDOF_FS_WARFACTORY );
				center = center || isEconomyKind( obj->getTemplate(), KINDOF_FS_SUPPLY_CENTER );
			}
		}
		for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
		{
			if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
				continue;
			const ThingTemplate *planned = TheThingFactory->findTemplate( info->getTemplateName() );
			if (AIPlanner_isSuperweapon( planned ) && m_player->canBuild( planned ))
				open = planned;
		}
	}
	const Int cost = (t != nullptr) ? (open ? open : t)->calcCostToBuild( m_player ) : 0;
	if (t == nullptr || (have > 0 && open == nullptr))
	{
		m_superweaponFund = 0;
		m_superweaponOpenFrame = 0;
		if (t == nullptr)
			return;
	}
	const Bool threat = baseUnderThreat();
	if (open != nullptr)
	{
		if (m_superweaponOpenFrame == 0)
			m_superweaponOpenFrame = now;
		m_superweaponFund = cost;
		// The building waits for something else than money: do not starve the army for it.
		m_superweaponFundFree = threat || now - m_superweaponOpenFrame > SUPERWEAPON_START_PATIENCE;
		return;
	}
	m_superweaponOpenFrame = 0;
	m_superweaponFundFree = threat;
	const Bool behind = armyIsBehind();
	const Bool ready = factory && center && !threat && !m_modelRush && !behind;
	if (!ready && !partOff( AI_PART_FUND_RELEASE ))
		m_superweaponFundFree = TRUE;		// it cannot be ordered now: the army may have the money
	if (TheGlobalData->m_aiStatsInterval > 0 && now >= m_nextFundLogFrame)
	{
		m_nextFundLogFrame = now + 60 * LOGICFRAMES_PER_SECOND;
		char fund[224];
		WWFormat::Into(fund, "AISUPERFUND {:d} player {:d} have {:d} fund {:d} cost {:d} factory {:d} center {:d} threat {:d} rush {:d} behind {:d} priority_open {:d}", now, m_player->getPlayerIndex(),
			have, m_superweaponFund, cost, factory ? 1 : 0, center ? 1 : 0, threat ? 1 : 0, m_modelRush ? 1 : 0, behind ? 1 : 0, growthBuildPending() ? 1 : 0);
		GameEngine_RunnerLog( fund );
	}
	const char *reason = "fund";
	if (have == 0)
	{
		if (ready)
			m_superweaponFund += AIPowers::saveShareOf( income );
		m_superweaponFund = std::min( { m_superweaponFund, cost, money } );
		if (m_superweaponFund < static_cast<Int>( SUPERWEAPON_ORDER_SHARE * static_cast<Real>(cost) ) && freeMoney() + m_superweaponFund < 2 * cost)
			return;
	}
	else
	{
		if (have >= AIPowers::superweaponsWanted( level, freeMoney(), cost ))
			return;
		reason = "surplus";
	}
	if (!ready || growthBuildPending())
		return;
	if (buildListHas( t ))
		buildSpecificAIBuilding( t->getName() );
	else if (!queueBaseBuilding( t ))
		return;
	m_superweaponFund = cost;
	m_superweaponOpenFrame = now;
	++m_economyOrders;
	char line[224];
	WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason superweapon_{}", now, m_player->getPlayerIndex(), t->getName().str(), have,
		AIPowers::superweaponsWanted( level, freeMoney(), cost ), 0.0f, reason);
	GameEngine_RunnerLog( line );
}

// Last planner result if it was computed after `since` (and so knows the current mission).
const AIPlanResult *AICommanderPlayer::planFor( UnsignedInt since ) const
{
	if (!m_planner.hasResult() || m_planner.getResult().frame < since)
		return nullptr;
	return &m_planner.getResult();
}

void AICommanderPlayer::launchAttack( const char *reason )
{
	UnsignedInt now = TheGameLogic->getFrame();
	Coord3D centroid;
	Real value = forceCentroid( m_attackers, &centroid, nullptr, 0.0f, nullptr );
	Player *enemy = ThePlayerList->getNthPlayer( m_attackEnemy );
	const Object *outpost = m_opening ? TheGameLogic->findObjectByID( m_objectiveID ) : nullptr;
	m_opening = enemy != nullptr && outpost != nullptr && !outpost->isEffectivelyDead() && outpost->getControllingPlayer() == enemy;
	if (enemy == nullptr || (!m_opening && !findAttackObjective( enemy, centroid, &m_objectivePos, &m_objectiveID )))
	{
		endAttack( "no_target" );
		return;
	}
	m_attackPhase = CommanderAttackPhase::ATTACK;
	m_attackPhaseFrame = now;
	m_attackStartValue = value;
	m_attackReinforceFrame = now;
	m_gatherReady = FALSE;
	m_forecastBad = 0;

	m_reattacks = 0;
	m_rallyPos = m_stagePos;
	if (TheGlobalData->m_aiStatsInterval > 0)
	{
		char intel[128];
		WWFormat::Into(intel, "AIINTEL {:d} player {:d} target_age_s {:d}", now, m_player->getPlayerIndex(), knowledgeAge( m_objectivePos ));
		GameEngine_RunnerLog( intel );
	}
	if (!startMarch( centroid ))
	{
		AIGroup *group = nullptr;
		for (size_t i = 0; i < m_attackers.size(); ++i)
		{
			Object *obj = TheGameLogic->findObjectByID( m_attackers[i] );
			if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface())
				addToGroup( &group, obj );
		}
		if (group)
			group->groupAttackMoveToPosition( &m_objectivePos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	}

	char line[256];
	WWFormat::Into(line, "AIATTACK {:d} player {:d} launch {} enemy {:d} units {:d} value {:.0f} target {:.0f} {:.0f}", now, m_player->getPlayerIndex(), reason, m_attackEnemy, static_cast<Int>(m_attackers.size()), value, m_objectivePos.x, m_objectivePos.y);
	GameEngine_RunnerLog( line );
	if (m_markFrame == 0 && !(m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_HELP) && hasHumanPartner())
		placeOwnBeacon( m_objectivePos, OWN_BEACON_ATTACK );
}

void AICommanderPlayer::adoptSceneForce( const std::vector<Object *> &units )
{
	if (units.empty() || m_attackPhase != CommanderAttackPhase::NONE)
		return;
	Coord3D from = *units[0]->getPosition();
	Player *enemy = nullptr;
	for (Int i = 0; i < ThePlayerList->getPlayerCount() && enemy == nullptr; ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (isValidEnemy( p ))
			enemy = p;
	}
	Coord3D objective;
	ObjectID objectiveID = INVALID_ID;
	if (enemy == nullptr || !findAttackObjective( enemy, from, &objective, &objectiveID ))
		return;
	m_currentEnemy = enemy;
	TheScriptEngine->notifyOfObjectCreationOrDestruction();
	m_attackers.clear();
	takeIntoMission( units, &m_attackers, objective );
	const UnsignedInt now = TheGameLogic->getFrame();
	m_attackPhase = CommanderAttackPhase::ATTACK;
	m_attackPhaseFrame = now;
	m_attackEnemy = enemy->getPlayerIndex();
	m_objectivePos = objective;
	m_objectiveID = objectiveID;
	m_attackStartValue = forceCentroid( m_attackers, &from, nullptr, 0.0f, nullptr );
	m_attackReinforceFrame = now;
	m_gatherReady = FALSE;
	m_forecastBad = 0;
	++m_attackMissions;
	m_reattacks = 0;
	m_stagePos = from;
	m_rallyPos = from;
	startMarch( from );
}

void AICommanderPlayer::continueAttack( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	Coord3D centroid;
	Real value = forceCentroid( m_attackers, &centroid, nullptr, 0.0f, nullptr );
	if (value <= 0.0f)
	{
		endAttack( "lost" );
		return;
	}
	// The clock ends an attack only if the fight is not forecast as won (then up to twice as long).
	if (now - m_attackPhaseFrame > ATTACK_TIMEOUT && !m_finishing)
	{
		const AIPlanResult *outlook = partOff( AI_PART_DURABILITY ) ? nullptr : planFor( m_attackPhaseFrame );
		const Bool winning = outlook && outlook->siteEnemyHealth > 0 && outlook->siteWinner == 0 && outlook->siteRatio >= TIMEOUT_GOOD_RATIO;
		if (!winning || now - m_attackPhaseFrame > 2 * ATTACK_TIMEOUT)
		{
			endAttack( "time" );
			return;
		}
	}

	// Home in danger: return on a strong threat the units left at home cannot handle.
	Real homeThreat = ownBaseThreat();
	if (homeThreat >= (partOff( AI_PART_DEFENCE ) ? BASE_RECALL_THREAT : DEFENCE_RECALL_THREAT))
	{
		if (!partOff( AI_PART_STRENGTH ))
		{
			// the combat model: units and armed buildings at home against the enemies in the base
			if (baseUnderThreat())
			{
				endAttack( "own_base" );
				return;
			}
		}
		else
		{
			std::vector<Object *> dummy;
			Real homeValue = 0.0f, sendable = 0.0f;
			collectIdleForce( &dummy, 1.0e9f, &homeValue, &sendable );
			if (homeValue < homeThreat)
			{
				endAttack( "own_base" );
				return;
			}
		}
	}

	// Forecast: the fight where the force stands is lost. A single plan may catch the force while it
	// is still strung out, and the model ignores terrain and reinforcements, so the forecast must
	// hold over several plans and be confirmed by losses -- unless it is hopeless.
	const AIPlanResult *plan = planFor( m_attackPhaseFrame );
	if (plan && plan->frame != m_forecastPlanFrame)
	{
		m_forecastPlanFrame = plan->frame;
		const Bool lost = plan->siteEnemyHealth > 0 && plan->siteWinner == 1 && plan->siteRatio < RETREAT_FORECAST_RATIO;
		m_forecastBad = lost ? m_forecastBad + 1 : 0;
	}
	const Bool confirm = !partOff( AI_PART_CONFIRM );
	if (plan && !partOff( AI_PART_FORECAST_RETREAT ) && (!m_finishing || value < FINISH_LOSS * m_attackStartValue) && m_forecastBad >= (confirm ? RETREAT_FORECAST_PLANS : 1)
		&& (!confirm || value < RETREAT_FORECAST_LOSS * m_attackStartValue || plan->siteRatio < RETREAT_HOPELESS_RATIO))
	{
		endAttack( "forecast" );
		return;
	}

	// Losses: below RETREAT_FRACTION of the start value and outnumbered on site, retreat -- only without a forecast of the
	// fight on site (with one, the forecast above decides).
	const Bool forecastKnown = plan != nullptr && plan->siteEnemyHealth > 0 && !partOff( AI_PART_DURABILITY );
	if (value < RETREAT_FRACTION * m_attackStartValue && !forecastKnown)
	{
		Real local = enemyStrengthNear( m_player, &centroid, LOCAL_RADIUS, nullptr );
		if (local > RETREAT_ODDS * value)
		{
			endAttack( "retreat" );
			return;
		}
	}

	// Track the target: the common enemy may change or be defeated.
	if (isValidEnemy( m_currentEnemy ) && m_currentEnemy->getPlayerIndex() != m_attackEnemy)
	{
		m_attackEnemy = m_currentEnemy->getPlayerIndex();
		m_objectiveID = INVALID_ID;
		m_objectivePos.zero();
	}
	Player *enemy = ThePlayerList->getNthPlayer( m_attackEnemy );
	if (m_finishing && !isValidEnemy( enemy ) && nextEnemy( centroid ) != nullptr)
	{
		// on to the next one, not home first
		enemy = nextEnemy( centroid );
		m_attackEnemy = enemy->getPlayerIndex();
		m_objectiveID = INVALID_ID;
		m_objectivePos.zero();
	}
	if (!isValidEnemy( enemy ))
	{
		endAttack( "enemy_defeated" );
		return;
	}
	Bool objectiveGone = TRUE;
	if (m_objectiveID != INVALID_ID)
	{
		Object *target = TheGameLogic->findObjectByID( m_objectiveID );
		objectiveGone = target == nullptr || target->isEffectivelyDead() || target->getControllingPlayer() != enemy;
	}
	// Target from the planner (value, defenders, threat on the way); held a while to avoid wavering.
	Bool retarget = FALSE;
	if (m_opening && objectiveGone)
	{
		// the rest of the outpost, then home: the force is too small for the base
		const KnownObject *next = nullptr;
		for (const KnownObject &k : m_known)
		{
			if (k.structure && k.owner == m_attackEnemy && distSqr2D( &k.pos, &m_objectivePos ) <= OPENING_RADIUS * OPENING_RADIUS && k.id != m_objectiveID
				&& (next == nullptr || k.id < next->id))
				next = &k;
		}
		if (next == nullptr)
		{
			endAttack( "opening_done" );
			return;
		}
		m_objectiveID = next->id;
		m_objectivePos = next->pos;
		m_objectiveFrame = now;
		objectiveGone = FALSE;
		retarget = TRUE;
	}
	if (plan && !m_opening && m_markFrame == 0 && !partOff( AI_PART_PLANNER_TARGET ) && plan->objectiveId != 0 && static_cast<ObjectID>( plan->objectiveId ) != m_objectiveID
		&& (objectiveGone || now - m_objectiveFrame >= OBJECTIVE_HOLD))
	{
		Object *target = TheGameLogic->findObjectByID( static_cast<ObjectID>( plan->objectiveId ) );
		if (target && !target->isEffectivelyDead() && target->getControllingPlayer() == enemy)
		{
			m_objectiveID = target->getID();
			m_objectivePos = *target->getPosition();
			m_objectiveFrame = now;
			objectiveGone = FALSE;
			retarget = TRUE;
			char line[256];
			WWFormat::Into(line, "AITARGET {:d} player {:d} target {} id {:d} winner {:d} ratio {:.2f} path_threat {:.0f}", now, m_player->getPlayerIndex(), target->getTemplate()->getName().str(), static_cast<Int>( target->getID() ), plan->objectiveWinner, plan->objectiveRatio, plan->objectiveThreat);
			GameEngine_RunnerLog( line );
		}
	}
	if (objectiveGone)
	{
		if (!findAttackObjective( enemy, centroid, &m_objectivePos, &m_objectiveID ))
		{
			endAttack( "no_target" );
			return;
		}
		m_objectiveFrame = now;
	}

	continueFollowers();
	if (!partOff( AI_PART_ECHELONS ))
		releaseStuck( m_march != CommanderMarch::NONE ? m_legs[static_cast<size_t>( m_leg )] : m_objectivePos );
	if (m_march != CommanderMarch::NONE)
	{
		continueMarch();
		if (m_attackPhase == CommanderAttackPhase::ATTACK)
			sendFollowers( value );
		return;
	}
	// The next target is far away: the force marches there together again.
	if (!partOff( AI_PART_ECHELONS ) && distSqr2D( &m_marchTarget, &m_objectivePos ) > MARCH_NEW_TARGET * MARCH_NEW_TARGET
		&& enemyStrengthNear( m_player, &centroid, LOCAL_RADIUS, nullptr ) <= 0.0f && startMarch( centroid ))
		return;
	std::vector<Object *> siteTargets;
	if (!partOff( AI_PART_ECHELONS ))
		collectSiteTargets( centroid, &siteTargets );

	// Units without orders: hunt near the target (units and buildings nearby), otherwise
	// attack-move to the target.
	AIGroup *huntGroup = nullptr;
	AIGroup *moveGroup = nullptr;
	Real huntRadiusSqr = HUNT_RADIUS * HUNT_RADIUS;
	for (size_t i = 0; i < m_attackers.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID( m_attackers[i] );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr)
			continue;
		const Bool distant = distSqr2D( obj->getPosition(), &m_objectivePos ) > huntRadiusSqr;
		// A new target redirects the units still on their way; those fighting near it stay.
		if (!obj->getAIUpdateInterface()->isIdle() && !(retarget && distant))
			continue;
		if (isDeparting( obj->getID() ))
			continue;
		if (!distant)
		{
			// one target for all instead of each its own: the force stays together
			Object *target = nullptr;
			for (size_t t = 0; t < siteTargets.size() && target == nullptr; ++t)
			{
				const CanAttackResult can = obj->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, siteTargets[t], CMD_FROM_AI );
				if (can == CanAttackResult::ATTACKRESULT_POSSIBLE || can == CanAttackResult::ATTACKRESULT_POSSIBLE_AFTER_MOVING)
					target = siteTargets[t];
			}
			if (target != nullptr)
			{
				obj->getAIUpdateInterface()->aiAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
				continue;
			}
		}
		if (!distant)
			addToGroup( &huntGroup, obj );
		else
			addToGroup( &moveGroup, obj );
	}
	if (huntGroup)
		huntGroup->groupHunt( CMD_FROM_AI );
	if (moveGroup)
		moveGroup->groupAttackMoveToPosition( &m_objectivePos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );

	if (!partOff( AI_PART_REGROUP ))
	{
		sendFollowers( value );
		return;
	}
	// Reinforcements: new idle units at home follow in batches.
	if (now - m_attackReinforceFrame >= ATTACK_REINFORCE_INTERVAL)
	{
		std::vector<Object *> more;
		Real moreValue = 0.0f, sendable = 0.0f;
		collectIdleForce( &more, 1.0e9f, &moreValue, &sendable );
		if (moreValue >= ATTACK_REINFORCE_VALUE)
		{
			takeIntoMission( more, &m_attackers, centroid );
			m_attackReinforceFrame = now;
			m_attackStartValue += moreValue;
			char line[192];
			WWFormat::Into(line, "AIATTACK {:d} player {:d} resupply units {:d} value {:.0f}", now, m_player->getPlayerIndex(), static_cast<Int>(more.size()), moreValue);
			GameEngine_RunnerLog( line );
		}
	}
}

void AICommanderPlayer::logAttackSite( const char *reason ) const
{
	Coord3D centre;
	const Real force = forceCentroid( m_attackers, &centre, nullptr, 0.0f, nullptr );
	Real nearValue = 0.0f;
	forceCentroid( m_attackers, nullptr, &centre, LOCAL_RADIUS, &nearValue );
	Real army = 0.0f, ownNear = 0.0f, allyNear = 0.0f, remembered = 0.0f;
	for (const Object *obj : passLists().own)
	{
		if (obj->isEffectivelyDead())
			continue;
		army += unitValue( obj );
		if (distSqr2D( obj->getPosition(), &centre ) <= LOCAL_RADIUS * LOCAL_RADIUS && std::find( m_attackers.begin(), m_attackers.end(), obj->getID() ) == m_attackers.end())
			ownNear += unitValue( obj );
	}
	for (const Object *obj : passLists().seen)
	{
		const Player *owner = obj->getControllingPlayer();
		if (!obj->isEffectivelyDead() && owner != nullptr && owner != m_player && owner->getDefaultTeam() != nullptr
			&& m_player->getRelationship( owner->getDefaultTeam() ) == ALLIES && distSqr2D( obj->getPosition(), &centre ) <= LOCAL_RADIUS * LOCAL_RADIUS)
			allyNear += unitValue( obj );
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	const AICombat::Table &table = m_planner.getCombatTable();
	Int armed = 0;
	Real parked = 0.0f;
	for (const KnownObject &k : m_known)
	{
		if (k.tmpl.isEmpty() || distSqr2D( &k.pos, &centre ) > LOCAL_RADIUS * LOCAL_RADIUS)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( k.tmpl );
		const Int profile = m_planner.profileOf( t );
		if (profile < 0)
			continue;
		if (k.parked)
			parked += k.value;
		if (k.structure)
			armed += table.profiles[static_cast<size_t>( profile )].range > 0.0f ? 1 : 0;
		else if (k.frame != now)
			remembered += static_cast<Real>( t->friend_getBuildCost() ) * static_cast<Real>( k.health * AIEconomy::memoryWeight( now - k.frame, 90 * LOGICFRAMES_PER_SECOND, UNIT_MEMORY ) ) / 1.0e6f;
	}
	const AIPlanResult *plan = planFor( m_attackPhaseFrame );
	char line[320];
	WWFormat::Into(line, "AISITE {:d} player {:d} end {} ratio {:.2f} force {:.0f} near {:.0f} start {:.0f} army {:.0f} own_near {:.0f} ally_near {:.0f} seen {:.0f} remembered {:.0f} parked {:.0f} armed {:d} march {:d} to_target {:.0f} from_base {:.0f}", now,
		m_player->getPlayerIndex(), reason, plan != nullptr ? plan->siteRatio : -1.0f, force, nearValue, m_attackStartValue, army, ownNear, allyNear,
		enemyStrengthNear( m_player, &centre, LOCAL_RADIUS, nullptr ), remembered, parked, armed, static_cast<Int>( m_march ), std::sqrt( distSqr2D( &centre, &m_objectivePos ) ),
		std::sqrt( distSqr2D( &centre, &m_baseCenter ) ));
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::endAttack( const char *reason )
{
	if (TheGlobalData->m_aiStatsInterval > 0 && m_attackPhase == CommanderAttackPhase::ATTACK)
		logAttackSite( reason );
	m_squadHome.clear();
	UnsignedInt now = TheGameLogic->getFrame();
	Real value = forceCentroid( m_attackers, nullptr, nullptr, 0.0f, nullptr );
	char line[224];
	WWFormat::Into(line, "AIATTACK {:d} player {:d} end {} phase {:d} duration {:d} value {:.0f} start {:.0f}", now, m_player->getPlayerIndex(), reason, static_cast<Int>(m_attackPhase), (now - m_attackPhaseFrame) / LOGICFRAMES_PER_SECOND, value, m_attackStartValue);
	GameEngine_RunnerLog( line );

	if (m_attackPhase == CommanderAttackPhase::ATTACK)
		m_lastAttackFrame = now;
	m_opening = FALSE;
	const Bool brokenOff = strcmp( reason, "forecast" ) == 0 || strcmp( reason, "retreat" ) == 0 || strcmp( reason, "too_weak" ) == 0;
	Coord3D retreatFrom;
	const Bool retreatBeacon = brokenOff && m_attackPhase == CommanderAttackPhase::ATTACK && hasHumanPartner()
		&& !(m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_HELP)
		&& forceCentroid( m_attackers, &retreatFrom, nullptr, 0.0f, nullptr ) > 0.0f;
	// with the outlook the enemies met are counted from now on, a flat surcharge on top is not needed
	if (brokenOff && !partOff( AI_PART_REGROW ) && !leadsBy( AI_PART_OUTLOOK ))
	{
		m_regrowValue = REGROW_FACTOR * m_attackStartValue;
		m_regrowUntil = now + REGROW_TIME;
		WWFormat::Into(line, "AIATTACK {:d} player {:d} regrow_from value {:.0f} until {:d}", now, m_player->getPlayerIndex(), m_regrowValue, m_regrowUntil);
		GameEngine_RunnerLog( line );
	}

	Coord3D lostAt;
	const Bool fallBack = brokenOff && !partOff( AI_PART_REGROUP ) && m_attackPhase == CommanderAttackPhase::ATTACK
		&& forceCentroid( m_attackers, &lostAt, nullptr, 0.0f, nullptr ) > 0.0f;
	m_march = CommanderMarch::NONE;
	m_zeroFrame = m_zeroImpact = 0;
	m_zeroPowers = m_zeroFlights = 0;
	m_departures.clear();
	m_fallBackUntil = 0;
	if (!fallBack)
	{
		m_legs.clear();
		releaseUnits( &m_followers );
		releaseUnits( &m_attackers );
	}
	if (m_ownBeacon != INVALID_ID && m_ownBeaconKind == OWN_BEACON_ATTACK)
		removeOwnBeacon( "attack_end" );
	// warn the human partners where the army fell back from
	if (retreatBeacon)
		placeOwnBeacon( retreatFrom, OWN_BEACON_RETREAT, now + RETREAT_BEACON_TIME );
	m_attackPhase = fallBack ? CommanderAttackPhase::RETREAT : CommanderAttackPhase::NONE;
	m_attackPhaseFrame = now;
	if (fallBack)
		startRetreat( lostAt );
	m_objectiveID = INVALID_ID;
	m_gatherReady = FALSE;
	m_attackCooldownFrame = now + static_cast<UnsignedInt>(static_cast<Real>(ATTACK_COOLDOWN) * paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).cooldownScale);
}

// ------------------------------------------------------------------------------------------------
// Outlook: the probable strength of the enemy, chances for an attack, the end of a won game.
// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::updateSeenArmy( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	for (const KnownObject &k : m_known)
	{
		if (k.structure || k.frame != now)
			continue;
		SeenUnit &u = m_seenArmy[k.id];
		u.owner = k.owner;
		u.pos = k.pos;
		u.frame = now;
		u.value = k.value;
		u.tmpl = k.tmpl;
		u.health = k.health;
		u.parked = k.parked;
	}
	for (std::map<ObjectID, SeenUnit>::iterator it = m_seenArmy.begin(); it != m_seenArmy.end(); )
	{
		const Object *obj = TheGameLogic->findObjectByID( it->first );
		const Bool dead = obj == nullptr || obj->isEffectivelyDead();
		if (dead)
		{
			Fallen f;
			f.owner = it->second.owner;
			f.frame = now;
			f.value = it->second.value;
			m_fallen.push_back( f );
		}
		if (dead || obj->getControllingPlayer() == nullptr || obj->getControllingPlayer()->getPlayerIndex() != it->second.owner)
			it = m_seenArmy.erase( it );
		else
			++it;
	}
	std::map<Int, Real> armies, inSight;
	for (const std::pair<const ObjectID, SeenUnit> &entry : m_seenArmy)
	{
		armies[entry.second.owner] += entry.second.value;
		if (entry.second.frame == now)
			inSight[entry.second.owner] += entry.second.value;
	}
	for (const std::pair<const Int, Real> &force : inSight)
	{
		if (force.second >= AIOutlook::SHOWN_FORCE)
			m_looks[force.first].shownFrame = now;
	}
	for (const std::pair<const Int, Real> &army : armies)
	{
		Look &look = m_looks[army.first];
		if (army.second >= AIOutlook::peakWorth( look.peak, static_cast<Real>( now - look.peakFrame ) / LOGICFRAMES_PER_SECONDS_REAL ))
		{
			look.peak = army.second;
			look.peakFrame = now;
		}
	}
	const UnsignedInt keep = static_cast<UnsignedInt>( AIOutlook::KILL_SECONDS ) * LOGICFRAMES_PER_SECOND;
	m_fallen.erase( std::remove_if( m_fallen.begin(), m_fallen.end(), [&]( const Fallen &f ) { return now - f.frame >= keep; } ), m_fallen.end() );
}

Real AICommanderPlayer::ownArmyValue( void ) const
{
	Real sum = 0.0f;
	for (const Object *obj : passLists().own)
	{
		if (!obj->isEffectivelyDead() && isMobileCombatUnit( obj ) && !obj->isKindOf( KINDOF_AIRCRAFT ))
			sum += unitValue( obj );
	}
	return sum;
}

// The middle of the known buildings of a player.
Bool AICommanderPlayer::enemyHome( Int owner, Coord3D *home ) const
{
	Real x = 0.0f, y = 0.0f;
	Int n = 0;
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || k.owner != owner)
			continue;
		x += k.pos.x;
		y += k.pos.y;
		++n;
	}
	if (n == 0)
		return FALSE;
	home->set( x / static_cast<Real>( n ), y / static_cast<Real>( n ), 0.0f );
	return TRUE;
}

// Value of the units the player probably has beyond the known ones (seen).
Real AICommanderPlayer::unseenArmy( Int owner, float prior, Real ownArmy, Real *seen ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	*seen = 0.0f;
	for (const std::pair<const ObjectID, SeenUnit> &entry : m_seenArmy)
	{
		if (entry.second.owner == owner)
			*seen += entry.second.value;
	}
	Real killed = 0.0f;
	for (const Fallen &f : m_fallen)
	{
		if (f.owner == owner)
			killed += f.value * AIOutlook::killWeight( static_cast<Real>( now - f.frame ) / LOGICFRAMES_PER_SECONDS_REAL );
	}
	std::map<Int, Look>::const_iterator look = m_looks.find( owner );
	const Real known = look == m_looks.end() ? 0.0f
		: AIOutlook::lookWorth( look->second.covered, static_cast<Real>( now - look->second.frame ) / LOGICFRAMES_PER_SECONDS_REAL );
	const Real peak = look == m_looks.end() ? 0.0f
		: AIOutlook::peakWorth( look->second.peak, static_cast<Real>( now - look->second.peakFrame ) / LOGICFRAMES_PER_SECONDS_REAL );
	const UnsignedInt shown = look == m_looks.end() ? 0 : look->second.shownFrame;
	const Real unknown = AIOutlook::unknownArmy( prior, ownArmy, static_cast<Real>( now - shown ) / LOGICFRAMES_PER_SECONDS_REAL );
	return AIOutlook::unseenValue( unknown, peak, *seen, killed, 1.0f - known );
}

// A scout at the edge sees a corner of the base, not the army: what counts is how much of the surroundings is in sight.
void AICommanderPlayer::updateLook( Int owner )
{
	Coord3D home;
	if (!enemyHome( owner, &home ))
		return;
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	Int places = 0, inSight = 0;
	for (Int i = -2; i <= 2; ++i)
	{
		for (Int k = -2; k <= 2; ++k)
		{
			Coord3D p;
			p.x = home.x + static_cast<Real>( i ) * LOOK_STEP;
			p.y = home.y + static_cast<Real>( k ) * LOOK_STEP;
			p.z = 0.0f;
			if (p.x < extent.lo.x || p.x > extent.hi.x || p.y < extent.lo.y || p.y > extent.hi.y)
				continue;
			++places;
			if (isSeenNow( &p ))
				++inSight;
		}
	}
	if (places == 0)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Real covered = static_cast<Real>( inSight ) / static_cast<Real>( places );
	Look &look = m_looks[owner];
	if (covered >= AIOutlook::lookWorth( look.covered, static_cast<Real>( now - look.frame ) / LOGICFRAMES_PER_SECONDS_REAL ))
	{
		look.covered = covered;
		look.frame = now;
	}
}

// Who will probably fight for the target: armed buildings known there, the units of the owner known there, and of the rest
// of his army, known or estimated, the share that can come to help.
void AICommanderPlayer::expectedDefenders( Int owner, const Coord3D &objective, std::vector<AICombat::Group> *defenders, Bool *covered ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	const Real radiusSqr = SQUAD_OBJECTIVE_RADIUS * SQUAD_OBJECTIVE_RADIUS;
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || k.tmpl.isEmpty() || distSqr2D( &k.pos, &objective ) > radiusSqr)
			continue;
		const Player *p = ThePlayerList->getNthPlayer( k.owner );
		if (p == nullptr || p->getDefaultTeam() == nullptr || m_player->getRelationship( p->getDefaultTeam() ) != ENEMIES)
			continue;
		const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( k.tmpl ) );
		if (profile < 0 || table.profiles[static_cast<size_t>( profile )].range <= 0.0f)
			continue;
		if (covered)
			*covered = TRUE;
		addHealth( defenders, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * static_cast<float>( k.health ) / 1000.0f );
	}
	Coord3D home;
	const Real share = enemyHome( owner, &home ) ? AIOutlook::helpShare( sqrtf( distSqr2D( &home, &objective ) ) ) : 1.0f;
	std::vector<AICombat::Group> rest;
	Real parked = 0.0f;
	for (const std::pair<const ObjectID, SeenUnit> &entry : m_seenArmy)
	{
		const SeenUnit &u = entry.second;
		const Player *p = ThePlayerList->getNthPlayer( u.owner );
		if (p == nullptr || p->getDefaultTeam() == nullptr || m_player->getRelationship( p->getDefaultTeam() ) != ENEMIES)
			continue;
		if (u.parked)
		{
			if (u.owner == owner)
				parked += u.value;
			continue;
		}
		const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( u.tmpl ) );
		if (profile < 0)
			continue;
		const Bool there = distSqr2D( &u.pos, &objective ) <= radiusSqr;
		if (!there && u.owner != owner)
			continue;
		const float health = table.profiles[static_cast<size_t>( profile )].maxHealth * static_cast<float>( u.health ) / 1000.0f;
		addHealth( defenders, profile, there ? health : share * health );
		if (u.owner == owner)
			addHealth( &rest, profile, health );
	}
	// The unseen part is taken to be made up like the known one, without any like the own army.
	Real seen = 0.0f;
	const Real ownArmy = ownArmyValue();
	const Real unseen = unseenArmy( owner, AIOutlook::PRIOR_ATTACK, ownArmy, &seen );
	Real base = seen - parked;	// the value of what rest holds
	if (base < 0.2f * ownArmy)
	{
		rest.clear();
		base = ownArmy;
		for (const Object *obj : passLists().own)
		{
			if (obj->isEffectivelyDead() || !isMobileCombatUnit( obj ) || obj->isKindOf( KINDOF_AIRCRAFT ))
				continue;
			const Int profile = m_planner.profileOf( obj->getTemplate() );
			if (profile >= 0)
				addHealth( &rest, profile, table.profiles[static_cast<size_t>( profile )].maxHealth );
		}
	}
	if (unseen > 0.0f && base > 0.0f)
	{
		for (const AICombat::Group &g : rest)
			addHealth( defenders, g.profile, g.health * share * unseen / base );
	}
}

Real AICommanderPlayer::neededLaunchRatio( void ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_sweepCell >= 0)
		return 0.0f;	// all his known buildings are gone: what is left is not an army with a base
	return AIOutlook::neededRatio( LAUNCH_MIN_RATIO, static_cast<Real>( now - m_lastAttackFrame ) / LOGICFRAMES_PER_SECONDS_REAL );
}

// The best building of the enemy that the force can take although it cannot take on his whole army.
Bool AICommanderPlayer::findOpening( const Player *enemy, const std::vector<Object *> &force, Coord3D *pos, ObjectID *id ) const
{
	Coord3D home;
	if (force.empty() || !enemyHome( enemy->getPlayerIndex(), &home ))
		return FALSE;
	const AICombat::Table &table = m_planner.getCombatTable();
	std::vector<AICombat::Group> own;
	for (const Object *obj : force)
	{
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		const BodyModuleInterface *body = obj->getBodyModule();
		if (profile >= 0 && body && body->getMaxHealth() > 0.0f)
			addHealth( &own, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * body->getHealth() / body->getMaxHealth() );
	}
	const KnownObject *best = nullptr;
	Real bestScore = 0.0f;
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || k.owner != enemy->getPlayerIndex() || AIOutlook::helpShare( sqrtf( distSqr2D( &k.pos, &home ) ) ) >= 1.0f)
			continue;
		std::vector<AICombat::Group> defenders;
		expectedDefenders( k.owner, k.pos, &defenders, nullptr );
		if (!defenders.empty() && AICombat::predict( table, own, defenders ).strengthRatio < OPENING_RATIO)
			continue;
		const Real score = (k.value + 1.0f) / (1.0f + sqrtf( distSqr2D( &k.pos, &m_baseCenter ) ) / 3000.0f);
		if (best == nullptr || score > bestScore || (score == bestScore && k.id < best->id))
		{
			best = &k;
			bestScore = score;
		}
	}
	if (best == nullptr)
		return FALSE;
	*pos = best->pos;
	*id = best->id;
	return TRUE;
}

void AICommanderPlayer::updateOutlook( void )
{
	if (!leadsBy( AI_PART_OUTLOOK ) && !leadsBy( AI_PART_OPENINGS ) && !leadsBy( AI_PART_FINISH ))
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	updateSeenArmy();
	const Real ownArmy = ownArmyValue();

	// A wave on the base that was destroyed leaves the enemy weaker than usual for a while.
	const Real threat = ownBaseThreat();
	if (threat > 0.0f)
	{
		if (m_wavePeak <= 0.0f)
			m_waveFrame = now;
		m_wavePeak = std::max( m_wavePeak, threat );
	}
	else if (m_wavePeak > 0.0f)
	{
		Real destroyed = 0.0f;
		for (const Fallen &f : m_fallen)
		{
			if (f.frame >= m_waveFrame)
				destroyed += f.value;
		}
		if (leadsBy( AI_PART_OPENINGS ) && (m_counterUntil == 0 || now >= m_counterUntil + COUNTER_PAUSE) && AIOutlook::waveBeaten( m_wavePeak, threat, destroyed, COUNTER_MIN_WAVE ))
		{
			m_counterUntil = now + COUNTER_TIME;
			char line[160];
			WWFormat::Into(line, "AICOUNTERATTACK {:d} player {:d} wave {:.0f} destroyed {:.0f} army {:.0f}", now, m_player->getPlayerIndex(), m_wavePeak, destroyed, ownArmy);
			GameEngine_RunnerLog( line );
		}
		m_wavePeak = 0.0f;
	}

	// Superior to all enemies together?
	Real enemies = 0.0f;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (!isValidEnemy( p ))
			continue;
		updateLook( i );
		Real seen = 0.0f;
		const Real unseen = unseenArmy( i, AIOutlook::PRIOR_FINISH, ownArmy, &seen );
		enemies += seen + unseen;
		for (const KnownObject &k : m_known)
		{
			if (!k.structure || k.owner != i || k.tmpl.isEmpty())
				continue;
			const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( k.tmpl ) );
			if (profile >= 0 && m_planner.getCombatTable().profiles[static_cast<size_t>( profile )].range > 0.0f)
				enemies += AIOutlook::GUARD_SHARE * k.value;
		}
	}
	const Bool superior = leadsBy( AI_PART_FINISH ) && AIOutlook::finishes( m_finishing != FALSE, ownArmy, enemies, ATTACK_MIN_VALUE );
	if (!superior)
		m_superiorSince = 0;
	else if (m_superiorSince == 0)
		m_superiorSince = now;
	const Bool finishing = superior && now - m_superiorSince >= FINISH_AFTER;
	if (finishing != m_finishing)
	{
		m_finishing = finishing;
		char line[160];
		WWFormat::Into(line, "AIFINISH {:d} player {:d} {} army {:.0f} enemies {:.0f}", now, m_player->getPlayerIndex(), finishing ? "on" : "off", ownArmy, enemies);
		GameEngine_RunnerLog( line );
	}
	updateSweep();
}

// The next map cell to search: the nearest one never explored, else the next in order out of sight. Cells others search are left out.
Bool AICommanderPlayer::nextSweepCell( Int last, Bool gaveUp, const Coord3D &from, const Object *walker, Int *cell, Coord3D *pos ) const
{
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	const Int columns = std::max( 1, static_cast<Int>( (extent.hi.x - extent.lo.x) / SWEEP_CELL ) );
	const Int rows = std::max( 1, static_cast<Int>( (extent.hi.y - extent.lo.y) / SWEEP_CELL ) );
	const Int cells = columns * rows;
	Int unexplored = -1, next = -1;
	Coord3D unexploredPos = from, nextPos = from;
	Real best = 0.0f;
	for (Int step = 1; step <= cells; ++step)
	{
		const Int c = (last + step) % cells;
		Bool taken = c == last || c == m_sweepCell;
		for (const Searcher &searcher : m_searchers)
			taken = taken || c == searcher.cell;
		if (taken)
			continue;
		Coord3D p;
		p.x = extent.lo.x + (static_cast<Real>( c % columns ) + 0.5f) * (extent.hi.x - extent.lo.x) / static_cast<Real>( columns );
		p.y = extent.lo.y + (static_cast<Real>( c / columns ) + 0.5f) * (extent.hi.y - extent.lo.y) / static_cast<Real>( rows );
		p.z = TheTerrainLogic->getGroundHeight( p.x, p.y );
		const CellShroudStatus seen = ThePartitionManager->getShroudStatusForPlayer( m_player->getPlayerIndex(), &p );
		if (seen == CellShroudStatus::CELLSHROUD_CLEAR)
			continue;
		if (next < 0)
		{
			next = c;
			nextPos = p;
		}
		const Real d = distSqr2D( &p, &from );
		if (seen == CellShroudStatus::CELLSHROUD_SHROUDED && (unexplored < 0 || d < best))
		{
			unexplored = c;
			unexploredPos = p;
			best = d;
		}
	}
	const Bool fresh = unexplored >= 0 && !gaveUp;
	if (!fresh && next < 0)
		return FALSE;
	*cell = fresh ? unexplored : next;
	*pos = fresh ? unexploredPos : nextPos;
	if (walker != nullptr)
	{
		AIPosts::Point spot;
		spot.x = pos->x;
		spot.y = pos->y;
		makeWalkable( walker->getAIUpdateInterface()->getLocomotorSet(), &spot );
		pos->x = spot.x;
		pos->y = spot.y;
		pos->z = TheTerrainLogic->getGroundHeight( spot.x, spot.y );
	}
	return TRUE;
}

Bool AICommanderPlayer::isSearcher( ObjectID id ) const
{
	for (const Searcher &searcher : m_searchers)
	{
		if (searcher.id == id)
			return TRUE;
	}
	return FALSE;
}

// While the force searches one cell, a few single units, the fastest at hand, look at others.
void AICommanderPlayer::updateSearchers( Bool search )
{
	if (!search)
	{
		std::vector<ObjectID> done;
		for (const Searcher &searcher : m_searchers)
			done.push_back( searcher.id );
		m_searchers.clear();
		if (!done.empty())
			releaseUnits( &done );
		return;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	while (m_searchers.size() < SEARCHERS_MAX)
	{
		Object *best = nullptr;
		Real bestSpeed = 0.0f;
		for (Object *obj : passLists().own)
		{
			if (obj->isEffectivelyDead() || !isHelperCandidate( obj ) || !isAvailable( obj ) || isSuperweaponGuard( obj->getID() ))
				continue;
			const Real speed = obj->getAIUpdateInterface()->getCurLocomotorSpeed();
			if (best == nullptr || speed > bestSpeed)
			{
				best = obj;
				bestSpeed = speed;
			}
		}
		if (best == nullptr)
			break;
		Searcher searcher;
		searcher.id = best->getID();
		unpost( searcher.id );
		best->getAIUpdateInterface()->setIsRecruitable( FALSE );
		if (Team *own = m_player->getDefaultTeam())
		{
			if (best->getTeam() != own)
				best->setTeam( own );
		}
		m_searchers.push_back( searcher );
	}
	for (Searcher &searcher : m_searchers)
	{
		Object *obj = findOwnUnit( searcher.id );
		if (obj == nullptr || obj->getAIUpdateInterface() == nullptr)
			continue;
		const Bool seen = searcher.cell >= 0 && isSeenNow( &searcher.pos );
		if (searcher.cell >= 0 && !seen && now - searcher.frame < SWEEP_TIME)
			continue;
		if (!nextSweepCell( searcher.cell, searcher.cell >= 0 && !seen, *obj->getPosition(), obj, &searcher.cell, &searcher.pos ))
			continue;
		searcher.frame = now;
		obj->getAIUpdateInterface()->aiAttackMoveToPosition( &searcher.pos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
		char line[160];
		WWFormat::Into(line, "AISWEEP {:d} player {:d} cell {:d} unit {:d} at {:.0f} {:.0f}", now, m_player->getPlayerIndex(), searcher.cell, static_cast<Int>( searcher.id ), searcher.pos.x, searcher.pos.y);
		GameEngine_RunnerLog( line );
	}
}

// The enemy whose known building is nearest, else any that is left.
Player *AICommanderPlayer::nextEnemy( const Coord3D &from ) const
{
	Player *best = nullptr;
	Real bestDist = -1.0f;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (!isValidEnemy( p ))
			continue;
		if (best == nullptr)
			best = p;
		for (const KnownObject &k : m_known)
		{
			if (!k.structure || k.owner != i)
				continue;
			const Real d = distSqr2D( &k.pos, &from );
			if (bestDist < 0.0f || d < bestDist)
			{
				best = p;
				bestDist = d;
			}
		}
	}
	return best;
}

// No enemy known and every start position seen, but there is still one: search the map cell by cell, unexplored cells first.
void AICommanderPlayer::updateSweep( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Coord3D start;
	Bool search = leadsBy( AI_PART_FINISH ) && m_baseCenterSet && isValidEnemy( m_currentEnemy ) && !nextScoutTarget( m_baseCenter, &start );
	for (size_t i = 0; i < m_known.size() && search; ++i)
		search = m_known[i].owner != m_currentEnemy->getPlayerIndex();
	updateSearchers( search );
	if (!search)
	{
		m_sweepCell = -1;
		return;
	}
	if (m_sweepCell >= 0 && now - m_sweepFrame < SWEEP_TIME && !isSeenNow( &m_sweepPos ))
		return;
	Coord3D from = m_baseCenter;
	forceCentroid( m_attackers, &from, nullptr, 0.0f, nullptr );
	const Object *walker = nullptr;
	for (size_t i = 0; i < passLists().own.size() && walker == nullptr; ++i)
	{
		const Object *obj = passLists().own[i];
		if (!obj->isEffectivelyDead() && isMobileCombatUnit( obj ) && !obj->isKindOf( KINDOF_AIRCRAFT ) && obj->getAIUpdateInterface())
			walker = obj;
	}
	// A cell that could not be reached stays unexplored: after it the plain order goes on.
	const Int last = m_sweepCell;
	if (!nextSweepCell( last, last >= 0 && !isSeenNow( &m_sweepPos ), from, walker, &m_sweepCell, &m_sweepPos ))
	{
		m_sweepCell = -1;
		return;
	}
	m_sweepFrame = now;
	char line[160];
	WWFormat::Into(line, "AISWEEP {:d} player {:d} cell {:d} force at {:.0f} {:.0f}", now, m_player->getPlayerIndex(), m_sweepCell, m_sweepPos.x, m_sweepPos.y);
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// The force on its way: halts along the path, everybody arrives together, forms up outside the known defences, then the
// assault. Reinforcements travel as a wave of their own, a broken-off force falls back together.
// ------------------------------------------------------------------------------------------------

// Lays the halts from here to the target and sets out. FALSE: the target is too close (or no way there is known), the
// caller orders the attack itself.
Bool AICommanderPlayer::startMarch( const Coord3D &from )
{
	m_march = CommanderMarch::NONE;
	m_zeroFrame = m_zeroImpact = 0;
	m_zeroPowers = m_zeroFlights = 0;
	m_legs.clear();
	m_departures.clear();
	m_marchTarget = m_objectivePos;
	if (partOff( AI_PART_ECHELONS ) || distSqr2D( &from, &m_objectivePos ) < MARCH_MIN_WAY * MARCH_MIN_WAY)
		return FALSE;

	// The path starts at the unit closest to the centre: the centre itself may lie on a cliff or in water.
	const Object *middle = nullptr;
	Real best = 0.0f;
	for (ObjectID id : m_attackers)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead())
			continue;
		const Real d = distSqr2D( obj->getPosition(), &from );
		if (middle == nullptr || d < best)
		{
			middle = obj;
			best = d;
		}
	}
	if (middle == nullptr)
		return FALSE;
	std::vector<AIMarch::Point> way;
	auto addPoint = [&way]( const Coord3D &pos )
	{
		AIMarch::Point p;
		p.x = pos.x;
		p.y = pos.y;
		way.push_back( p );
	};
	addPoint( *middle->getPosition() );
	Path *path = TheAI->pathfinder()->findGroundPath( middle->getPosition(), &m_objectivePos, MARCH_PATH_CELLS, FALSE );
	if (path != nullptr)
	{
		for (const PathNode *node = path->getFirstNode(); node != nullptr; node = node->getNext())
			addPoint( *node->getPosition() );
		deleteInstanceOf( path );
	}
	addPoint( m_objectivePos );

	const AICombat::Table &table = m_planner.getCombatTable();
	std::vector<std::pair<Coord3D, Real>> armed;	// known armed enemy buildings and their reach
	for (const KnownObject &k : m_known)
	{
		if (!k.structure || k.tmpl.isEmpty())
			continue;
		const Player *owner = ThePlayerList->getNthPlayer( k.owner );
		if (owner == nullptr || owner->getDefaultTeam() == nullptr || m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const Int profile = m_planner.profileOf( TheThingFactory->findTemplate( k.tmpl ) );
		if (profile >= 0 && table.profiles[static_cast<size_t>( profile )].range > 0.0f)
			armed.push_back( std::make_pair( k.pos, table.profiles[static_cast<size_t>( profile )].range + STAGE_SAFE_MARGIN * 0.5f ) );
	}
	const std::vector<AIMarch::Point> halts = AIMarch::legsOf( way, LEG_LENGTH, FORM_UP_GAP, [&armed]( const AIMarch::Point &p )
	{
		for (const std::pair<Coord3D, Real> &a : armed)
		{
			const Real dx = a.first.x - p.x, dy = a.first.y - p.y;
			if (dx * dx + dy * dy < a.second * a.second)
				return false;
		}
		return true;
	} );
	if (halts.empty())
		return FALSE;
	for (const AIMarch::Point &h : halts)
	{
		Coord3D pos;
		pos.set( h.x, h.y, TheTerrainLogic->getGroundHeight( h.x, h.y ) );
		m_legs.push_back( pos );
	}
	m_leg = 0;
	m_march = CommanderMarch::LEGS;
	m_legFrame = TheGameLogic->getFrame();
	m_legArrivedFrame = 0;
	m_contactFrame = 0;
	orderDepartures( m_attackers, m_legs[0], LEG_MAX_DELAY, FALSE );
	char line[192];
	WWFormat::Into(line, "AIMARCH {:d} player {:d} start halts {:d} form_up {:.0f} {:.0f} path {:d}", m_legFrame, m_player->getPlayerIndex(), static_cast<Int>( m_legs.size() ),
		m_legs.back().x, m_legs.back().y, path != nullptr ? 1 : 0);
	GameEngine_RunnerLog( line );
	return TRUE;
}

// Each unit gets the frame it leaves at. Those that wait stop where they are.
void AICommanderPlayer::orderDepartures( const std::vector<ObjectID> &ids, const Coord3D &goal, Real maxDelay, Bool assault )
{
	std::vector<AIMarch::Mover> movers;
	std::vector<Object *> units;
	for (ObjectID id : ids)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr)
			continue;
		AIMarch::Mover m;
		m.x = obj->getPosition()->x;
		m.y = obj->getPosition()->y;
		m.value = unitValue( obj );
		m.speed = topSpeed( obj ) * LOGICFRAMES_PER_SECONDS_REAL;
		m.rear = assault && (unitRoles( obj->getTemplate() ) & (AIRoles::ROLE_SIEGE | AIRoles::ROLE_ANTI_AIR)) != 0;
		movers.push_back( m );
		units.push_back( obj );
	}
	const std::vector<float> delays = AIMarch::departures( movers, goal.x, goal.y, maxDelay, assault ? ASSAULT_REAR_DELAY : 0.0f );
	const UnsignedInt now = TheGameLogic->getFrame();
	m_departures.clear();
	m_departGoal = goal;
	AIGroup *waiting = nullptr;
	for (size_t i = 0; i < units.size(); ++i)
	{
		const UnsignedInt delay = static_cast<UnsignedInt>( delays[i] * LOGICFRAMES_PER_SECONDS_REAL );
		m_departures.push_back( std::make_pair( units[i]->getID(), now + delay ) );
		if (delay > 0 && !units[i]->getAIUpdateInterface()->isIdle() && !units[i]->getAIUpdateInterface()->isAttacking())
			addToGroup( &waiting, units[i] );
	}
	if (waiting)
		waiting->groupIdle( CMD_FROM_AI );
	runDepartures();
}

void AICommanderPlayer::runDepartures( void )
{
	if (m_departures.empty())
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	AIGroup *group = nullptr;
	std::vector<std::pair<ObjectID, UnsignedInt>> later;
	for (const std::pair<ObjectID, UnsignedInt> &d : m_departures)
	{
		if (now < d.second)
		{
			later.push_back( d );
			continue;
		}
		Object *obj = TheGameLogic->findObjectByID( d.first );
		if (obj && !obj->isEffectivelyDead() && obj->getControllingPlayer() == m_player && obj->getAIUpdateInterface())
			addToGroup( &group, obj );
	}
	m_departures.swap( later );
	if (group == nullptr)
		return;
	if (m_attackPhase == CommanderAttackPhase::RETREAT)
		group->groupMoveToPosition( &m_departGoal, FALSE, CMD_FROM_AI );
	else
		group->groupAttackMoveToPosition( &m_departGoal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
}

// Units that block each other can stand for many seconds with a valid order while those ahead fight alone. Without an
// order they are given a new one, and with it a new path, in the same pass.
void AICommanderPlayer::releaseStuck( const Coord3D &goal )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	std::vector<Standing> standing;
	AIGroup *group = nullptr;
	Int count = 0;
	for (ObjectID id : m_attackers)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : nullptr;
		if (ai == nullptr || obj->isEffectivelyDead() || ai->isIdle() || ai->isAttacking() || isDeparting( id )
			|| distSqr2D( obj->getPosition(), &goal ) <= LEG_RADIUS * LEG_RADIUS)
			continue;
		Standing s;
		s.id = id;
		s.pos = *obj->getPosition();
		s.since = now;
		for (const Standing &old : m_standing)
			if (old.id == id && distSqr2D( &old.pos, &s.pos ) < STUCK_MOVE * STUCK_MOVE)
				s = old;
		if (now - s.since >= STUCK_TIME)
		{
			addToGroup( &group, obj );
			++count;
			continue;
		}
		standing.push_back( s );
	}
	m_standing.swap( standing );
	if (group == nullptr)
		return;
	group->groupIdle( CMD_FROM_AI );
	char line[128];
	WWFormat::Into(line, "AIMARCH {:d} player {:d} stuck units {:d}", now, m_player->getPlayerIndex(), count);
	GameEngine_RunnerLog( line );
}

Bool AICommanderPlayer::isDeparting( ObjectID id ) const
{
	for (const std::pair<ObjectID, UnsignedInt> &d : m_departures)
		if (d.first == id)
			return TRUE;
	return FALSE;
}

void AICommanderPlayer::continueMarch( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Real value = 0.0f;
	Coord3D centre;
	value = forceCentroid( m_attackers, &centre, nullptr, 0.0f, nullptr );
	if (distSqr2D( &m_marchTarget, &m_objectivePos ) > MARCH_NEW_TARGET * MARCH_NEW_TARGET)
	{
		if (!startMarch( centre ))
			startAssault();
		return;
	}
	if (marchContact( value ))
		return;
	const Coord3D goal = m_legs[static_cast<size_t>( m_leg )];
	Real arrived = 0.0f;
	forceCentroid( m_attackers, nullptr, &goal, LEG_RADIUS, &arrived );
	const Real nearShare = value > 0.0f ? arrived / value : 0.0f;
	if (m_legArrivedFrame == 0 && nearShare >= 0.25f)
		m_legArrivedFrame = now;
	const Bool last = m_leg + 1 >= static_cast<Int>( m_legs.size() );
	const Real waited = m_legArrivedFrame != 0 ? static_cast<Real>( now - m_legArrivedFrame ) / LOGICFRAMES_PER_SECONDS_REAL : 0.0f;
	const Real onLeg = static_cast<Real>( now - m_legFrame ) / LOGICFRAMES_PER_SECONDS_REAL;
	if (m_march == CommanderMarch::LEGS)
	{
		if (!AIMarch::haltDone( nearShare, waited, onLeg, last ? FORM_UP_MAX_WAIT : LEG_MAX_WAIT, LEG_MAX_TIME ))
		{
			// those that stopped on the way (a fight, a jam) go on
			AIGroup *group = nullptr;
			for (ObjectID id : m_attackers)
			{
				Object *obj = TheGameLogic->findObjectByID( id );
				if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface() && obj->getAIUpdateInterface()->isIdle() && !isDeparting( id )
					&& distSqr2D( obj->getPosition(), &goal ) > LEG_RADIUS * LEG_RADIUS)
					addToGroup( &group, obj );
			}
			if (group)
				group->groupAttackMoveToPosition( &goal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			return;
		}
		char line[192];
		WWFormat::Into(line, "AIMARCH {:d} player {:d} halt {:d} of {:d} near {:d} seconds {:.0f} waited {:.0f}", now, m_player->getPlayerIndex(), m_leg + 1,
			static_cast<Int>( m_legs.size() ), static_cast<Int>( nearShare * 100.0f + 0.5f ), onLeg, waited);
		GameEngine_RunnerLog( line );
		m_rallyPos = goal;
		m_legFrame = now;
		m_legArrivedFrame = 0;
		if (!last)
		{
			++m_leg;
			orderDepartures( m_attackers, m_legs[static_cast<size_t>( m_leg )], LEG_MAX_DELAY, FALSE );
			return;
		}
		m_march = CommanderMarch::FORM_UP;
		m_zeroFrame = combinedLevel() > 0 ? now : 0;
	}
	// Formed up: the fight ahead is forecast with the force as it stands. Hopeless: wait for reinforcements for a while (the
	// planner may choose another target meanwhile), then fall back.
	if (holdsAtFormUp( goal ))
	{
		if (now - m_legFrame >= FORM_UP_HOLD)
			endAttack( "too_weak" );
		return;
	}
	if (m_zeroFrame != 0 && !zeroHourReached( goal ))
		return;
	startAssault();
}

// Enemies at the front on the way: the front holds and the others come up; outnumbered and alone, it falls back to them.
// TRUE: the march waits.
Bool AICommanderPlayer::marchContact( Real value )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_fallBackUntil)
		return TRUE;
	const Coord3D &goal = m_legs[static_cast<size_t>( m_leg )];
	const Object *front = nullptr;
	Real best = 0.0f;
	for (ObjectID id : m_attackers)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr || !obj->getAIUpdateInterface()->isAttacking())
			continue;
		const Real d = distSqr2D( obj->getPosition(), &goal );
		if (front == nullptr || d < best)
		{
			front = obj;
			best = d;
		}
	}
	AIMarch::Contact contact = AIMarch::Contact::NONE;
	Coord3D place;
	place.zero();
	Real nearValue = 0.0f, enemy = 0.0f;
	if (front != nullptr)
	{
		place = *front->getPosition();
		forceCentroid( m_attackers, nullptr, &place, LEG_RADIUS, &nearValue );
		enemy = enemyStrengthNear( m_player, &place, LOCAL_RADIUS, nullptr );
		contact = AIMarch::onContact( enemy, nearValue, value, RETREAT_ODDS );
	}
	if (contact == AIMarch::Contact::NONE)
	{
		if (m_contactFrame == 0)
			return FALSE;
		// the fight is over: the leg starts again from here
		m_contactFrame = 0;
		if (m_march == CommanderMarch::LEGS)
		{
			m_legFrame = now;
			m_legArrivedFrame = 0;
			orderDepartures( m_attackers, goal, LEG_MAX_DELAY, FALSE );
			return TRUE;
		}
		return FALSE;
	}
	if (m_contactFrame != 0 && now - m_contactFrame < CONTACT_INTERVAL)
		return TRUE;
	const Bool first = m_contactFrame == 0;
	m_contactFrame = now;
	m_departures.clear();
	const Bool back = contact == AIMarch::Contact::FALL_BACK;
	Coord3D target = place;
	if (back)
	{
		// centre of those behind
		Real x = 0.0f, y = 0.0f, sum = 0.0f;
		for (ObjectID id : m_attackers)
		{
			const Object *obj = TheGameLogic->findObjectByID( id );
			if (obj == nullptr || obj->isEffectivelyDead() || distSqr2D( obj->getPosition(), &place ) <= LEG_RADIUS * LEG_RADIUS)
				continue;
			const Real v = unitValue( obj );
			x += obj->getPosition()->x * v;
			y += obj->getPosition()->y * v;
			sum += v;
		}
		if (sum > 0.0f)
			target.set( x / sum, y / sum, TheTerrainLogic->getGroundHeight( x / sum, y / sum ) );
		m_fallBackUntil = now + FALL_BACK_TIME;
	}
	AIGroup *group = nullptr;
	for (ObjectID id : m_attackers)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr)
			continue;
		const Bool atFront = distSqr2D( obj->getPosition(), &place ) <= LEG_RADIUS * LEG_RADIUS;
		if (atFront == back && (back || !obj->getAIUpdateInterface()->isAttacking()))
			addToGroup( &group, obj );
	}
	if (group && back)
		group->groupMoveToPosition( &target, FALSE, CMD_FROM_AI );
	else if (group)
		group->groupAttackMoveToPosition( &target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	if (first || back)
	{
		char line[192];
		WWFormat::Into(line, "AIMARCH {:d} player {:d} meets enemies {:.0f} front {:.0f} force {:.0f} {}", now, m_player->getPlayerIndex(), enemy, nearValue, value,
			back ? "fall_back" : "close_up");
		GameEngine_RunnerLog( line );
	}
	return TRUE;
}

// The force at the last halt is forecast to lose against what is known at the target.
Bool AICommanderPlayer::holdsAtFormUp( const Coord3D &centre ) const
{
	if (partOff( AI_PART_LAUNCH_GATE ) || m_finishing)
		return FALSE;
	std::vector<AICombat::Group> defenders;
	if (leadsBy( AI_PART_OUTLOOK ))
		expectedDefenders( m_attackEnemy, m_objectivePos, &defenders, nullptr );
	else
		knownDefenders( m_objectivePos, &defenders, nullptr );
	if (defenders.empty())
		return FALSE;
	const AICombat::Outcome outcome = forecastForce( m_attackers, centre, GATHER_RADIUS, defenders );
	return outcome.winner == 1 && outcome.strengthRatio < LAUNCH_MIN_RATIO;
}

// ------------------------------------------------------------------------------------------------
// Combined assault. The force stands formed up outside the known defences; what can strike from afar strikes the target
// now, and the force sets out so that it arrives after the blast.

Int AICommanderPlayer::combinedLevel( void ) const
{
	if (partOff( AI_PART_COMBINED ) || partOff( AI_PART_ECHELONS ) || getAIDifficulty() == DIFFICULTY_EASY)
		return 0;
	return (getAIDifficulty() == DIFFICULTY_HARD) ? 2 : 1;
}

// Powers load slowly: on the march (brutal: from the gathering on) they are kept for the assault, unless the own base needs
// them. Jets are not kept back, that costs them sorties.
Bool AICommanderPlayer::holdsForZeroHour( void ) const
{
	if (combinedLevel() < 1 || ownBaseThreat() > 0.0f)
		return FALSE;
	if (combinedLevel() >= 2 && m_attackPhase == CommanderAttackPhase::GATHER)
		return TRUE;
	return m_attackPhase == CommanderAttackPhase::ATTACK && m_march == CommanderMarch::LEGS && m_contactFrame == 0;
}

void AICommanderPlayer::noteZeroStrike( Real impactSeconds )
{
	const UnsignedInt at = TheGameLogic->getFrame() + static_cast<UnsignedInt>( std::min( impactSeconds, AICombined::IMPACT_MAX ) * LOGICFRAMES_PER_SECONDS_REAL );
	m_zeroImpact = std::max( m_zeroImpact, at );
}

UnsignedInt AICommanderPlayer::getStrikeFrame( const Coord3D &target ) const
{
	return (isZeroHour() && distSqr2D( &target, &m_objectivePos ) <= HUNT_RADIUS * HUNT_RADIUS) ? m_zeroImpact : 0;
}

static Real slowestSpeed( const std::vector<ObjectID> &ids )
{
	Real slowest = 0.0f;
	for (ObjectID id : ids)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		const Real speed = (obj != nullptr && !obj->isEffectivelyDead()) ? topSpeed( obj ) * LOGICFRAMES_PER_SECONDS_REAL : 0.0f;
		if (speed > 0.0f && (slowest <= 0.0f || speed < slowest))
			slowest = speed;
	}
	return slowest;
}

Real AICommanderPlayer::marchSecondsLeft( void ) const
{
	if (m_attackPhase != CommanderAttackPhase::ATTACK || m_march == CommanderMarch::NONE)
		return -1.0f;
	if (m_march == CommanderMarch::FORM_UP)
		return 0.0f;
	Coord3D at;
	const Real speed = slowestSpeed( m_attackers );
	if (speed <= 0.0f || forceCentroid( m_attackers, &at, nullptr, 0.0f, nullptr ) <= 0.0f)
		return -1.0f;
	Real way = 0.0f;
	for (size_t i = static_cast<size_t>( m_leg ); i < m_legs.size(); ++i)
	{
		way += sqrtf( distSqr2D( &at, &m_legs[i] ) );
		at = m_legs[i];
	}
	return way / speed;
}

// A power or a jet that could strike now. powerIn: seconds until the next power is loaded, < 0 = none.
Bool AICommanderPlayer::strikeArmsReady( Real *powerIn ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Bool ready = FALSE;
	*powerIn = -1.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isDisabled())
			continue;
		if (!partOff( AI_PART_POWERS ) && obj->isKindOf( KINDOF_STRUCTURE ))
		{
			for (BehaviorModule **m = obj->getBehaviorModules(); *m; ++m)
			{
				SpecialPowerModuleInterface *module = (*m)->getSpecialPower();
				if (!usesPower( obj, module ) || !AIPowers::hurtsOwn( AIPowers::useOf( module->getSpecialPowerTemplate()->getSpecialPowerType() ) )
					|| !TheSpecialPowerStore->canUseSpecialPower( obj, module->getSpecialPowerTemplate() ))
					continue;
				if (module->isReady())
				{
					ready = TRUE;
					continue;
				}
				const UnsignedInt at = module->getReadyFrame();
				const Real in = at > now ? static_cast<Real>( at - now ) / LOGICFRAMES_PER_SECONDS_REAL : 0.0f;
				if (*powerIn < 0.0f || in < *powerIn)
					*powerIn = in;
			}
		}
		else if (!partOff( AI_PART_AIR ) && isOwnAircraft( obj ) && !obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) && !obj->isAirborneTarget())
		{
			const JetAIUpdate *jet = obj->getAIUpdateInterface()->getJetAIUpdate();
			ready = ready || (jet != nullptr && jet->isIdle() && !jet->isReloading() && !jet->isOutOfSpecialReloadAmmo() && !isOnAirMission( obj->getID() ));
		}
	}
	return ready;
}

Bool AICommanderPlayer::zeroHourReached( const Coord3D &formUp )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	AICombined::Moment m;
	m.level = combinedLevel();
	if (m.level == 0)
		return TRUE;
	m.waited = static_cast<Real>( now - m_zeroFrame ) / LOGICFRAMES_PER_SECONDS_REAL;
	UnsignedInt impact = m_zeroImpact;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		const AICommanderPlayer *c = isHelpableAlly( p ) ? commanderOf( p ) : nullptr;
		if (c != nullptr)
			impact = std::max( impact, c->getStrikeFrame( m_objectivePos ) );
	}
	m.impactIn = impact > now ? static_cast<Real>( impact - now ) / LOGICFRAMES_PER_SECONDS_REAL : 0.0f;
	// the first unit at the edge of the blast
	m.travel = -1.0f;
	for (ObjectID id : m_attackers)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		const Real speed = (obj != nullptr && !obj->isEffectivelyDead()) ? topSpeed( obj ) * LOGICFRAMES_PER_SECONDS_REAL : 0.0f;
		if (speed <= 0.0f)
			continue;
		const Real seconds = std::max( 0.0f, sqrtf( distSqr2D( obj->getPosition(), &m_objectivePos ) ) - ZERO_BLAST_EDGE ) / speed;
		if (m.travel < 0.0f || seconds < m.travel)
			m.travel = seconds;
	}
	m.travel = std::max( m.travel, 0.0f );
	Real powerIn = -1.0f;
	m.armsReady = strikeArmsReady( &powerIn );
	auto expect = [&m]( Real seconds )
	{
		if (seconds > 0.0f && (m.supportIn < 0.0f || seconds < m.supportIn))
			m.supportIn = seconds;
	};
	if (powerIn >= 0.0f)
		expect( powerIn + AICombined::SETTLE_SECONDS );
	if (m.level >= 2)
	{
		// the wave behind comes straight here instead of to the halt before
		Coord3D at;
		const Real speed = slowestSpeed( m_followers );
		if (m_followersSet && speed > 0.0f && forceCentroid( m_followers, &at, nullptr, 0.0f, nullptr ) > 0.0f)
		{
			const Real seconds = sqrtf( distSqr2D( &at, &formUp ) ) / speed;
			expect( seconds );
			if (seconds <= AICombined::maxWait( m.level ) && distSqr2D( &m_followersPos, &formUp ) > LEG_RADIUS * LEG_RADIUS)
			{
				m_followersPos = formUp;
				AIGroup *group = nullptr;
				for (ObjectID id : m_followers)
				{
					Object *obj = TheGameLogic->findObjectByID( id );
					if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface())
						addToGroup( &group, obj );
				}
				if (group)
					group->groupAttackMoveToPosition( &m_followersPos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			}
		}
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			const AICommanderPlayer *c = isHelpableAlly( p ) ? commanderOf( p ) : nullptr;
			if (c != nullptr && c->getAttackEnemyIndex() == m_attackEnemy)
				expect( c->marchSecondsLeft() );
		}
	}
	if (!AICombined::assaultNow( m ))
		return FALSE;
	char line[256];
	WWFormat::Into(line, "AICOMBINED {:d} player {:d} level {:d} waited {:.0f} powers {:d} flights {:d} impact_in {:.0f} travel {:.0f} support_in {:.0f}", now, m_player->getPlayerIndex(), m.level,
		m.waited, m_zeroPowers, m_zeroFlights, m.impactIn, m.travel, m.supportIn);
	GameEngine_RunnerLog( line );
	return TRUE;
}

void AICommanderPlayer::startAssault( void )
{
	m_zeroFrame = m_zeroImpact = 0;
	m_zeroPowers = m_zeroFlights = 0;
	m_march = CommanderMarch::NONE;
	m_marchTarget = m_objectivePos;
	orderDepartures( m_attackers, m_objectivePos, 0.0f, TRUE );	// formed up already: all at once
	Coord3D centre;
	const Real value = forceCentroid( m_attackers, &centre, nullptr, 0.0f, nullptr );
	Real close = 0.0f;
	forceCentroid( m_attackers, nullptr, &centre, LEG_RADIUS, &close );
	char line[192];
	WWFormat::Into(line, "AIMARCH {:d} player {:d} assault units {:d} value {:.0f} near {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), static_cast<Int>( m_attackers.size() ),
		value, static_cast<Int>( value > 0.0f ? close * 100.0f / value + 0.5f : 0.0f ));
	GameEngine_RunnerLog( line );
}

// Targets at the attack site for all: first what shoots back, then production, then the rest; the nearest to the force
// first, the lower id on a tie.
void AICommanderPlayer::collectSiteTargets( const Coord3D &centre, std::vector<Object *> *out ) const
{
	const AICombat::Table &table = m_planner.getCombatTable();
	struct Target
	{
		Int kind;
		Real distance;
		Object *obj;
	};
	std::vector<Target> targets;
	for (const KnownObject &k : m_known)
	{
		Object *obj = TheGameLogic->findObjectByID( k.id );
		if (obj == nullptr || obj->isEffectivelyDead() || !isKnownEnemy( obj, m_player ) || distSqr2D( obj->getPosition(), &m_objectivePos ) > HUNT_RADIUS * HUNT_RADIUS)
			continue;
		Target t;
		const Int profile = m_planner.profileOf( obj->getTemplate() );
		if (profile >= 0 && table.profiles[static_cast<size_t>( profile )].range > 0.0f)
			t.kind = 0;
		else if (obj->isKindOf( KINDOF_FS_FACTORY ) || obj->isKindOf( KINDOF_FS_BARRACKS ) || obj->isKindOf( KINDOF_FS_WARFACTORY ) || obj->isKindOf( KINDOF_FS_AIRFIELD ))
			t.kind = 1;
		else
			t.kind = 2;
		t.distance = distSqr2D( obj->getPosition(), &centre );
		t.obj = obj;
		targets.push_back( t );
	}
	std::sort( targets.begin(), targets.end(), []( const Target &a, const Target &b )
	{
		if (a.kind != b.kind)
			return a.kind < b.kind;
		if (a.distance != b.distance)
			return a.distance < b.distance;
		return a.obj->getID() < b.obj->getID();
	} );
	for (size_t i = 0; i < targets.size() && i < SITE_TARGETS; ++i)
		out->push_back( targets[i].obj );
}

// Reinforcements gather at home first and go to the last halt of the force as one wave.
void AICommanderPlayer::sendFollowers( Real value )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (partOff( AI_PART_REGROUP ) || !m_followers.empty() || m_forecastBad > 0 || now - m_attackReinforceFrame < ATTACK_REINFORCE_INTERVAL)
		return;
	std::vector<Object *> more;
	Real moreValue = 0.0f, sendable = 0.0f;
	collectIdleForce( &more, 1.0e9f, &moreValue, &sendable );
	if (moreValue < std::max( ATTACK_REINFORCE_VALUE, FOLLOW_FRACTION * value ))
		return;
	takeIntoMission( more, &m_followers, m_stagePos );
	m_attackReinforceFrame = now;
	m_followersSet = FALSE;
	m_followersFrame = now;
	m_followersPos = m_stagePos;
	char line[192];
	WWFormat::Into(line, "AIATTACK {:d} player {:d} resupply units {:d} value {:.0f}", now, m_player->getPlayerIndex(), static_cast<Int>( more.size() ), moreValue);
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::continueFollowers( void )
{
	if (m_followers.empty())
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	Real arrived = 0.0f;
	const Real value = forceCentroid( m_followers, nullptr, &m_followersPos, GATHER_RADIUS, &arrived );
	if (value <= 0.0f)
	{
		m_followers.clear();
		return;
	}
	const Bool there = arrived >= FOLLOW_READY * value || now - m_followersFrame >= (m_followersSet ? FOLLOW_WAY_MAX : FOLLOW_GATHER_MAX);
	if (there && m_followersSet)
	{
		joinFollowers( "wave" );
		return;
	}
	if (there)
	{
		m_followersSet = TRUE;
		m_followersFrame = now;
		m_followersPos = m_rallyPos;
	}
	AIGroup *group = nullptr;
	for (ObjectID id : m_followers)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface()
			&& (there || (obj->getAIUpdateInterface()->isIdle() && distSqr2D( obj->getPosition(), &m_followersPos ) > GATHER_RADIUS * GATHER_RADIUS)))
			addToGroup( &group, obj );
	}
	if (group)
		group->groupAttackMoveToPosition( &m_followersPos, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
}

void AICommanderPlayer::joinFollowers( const char *reason )
{
	const Real value = missionValue( m_followers );
	for (ObjectID id : m_followers)
		m_attackers.push_back( id );
	m_attackStartValue += value;
	char line[160];
	WWFormat::Into(line, "AIMARCH {:d} player {:d} joined units {:d} value {:.0f} {}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), static_cast<Int>( m_followers.size() ), value, reason);
	GameEngine_RunnerLog( line );
	m_followers.clear();
}

// The broken-off force goes to the last halt far enough from the fight, the healthy front leaves last. A wave on its way
// goes there too.
void AICommanderPlayer::startRetreat( const Coord3D &from )
{
	// A gathering place next to the fight is no place to fall back to: all the way home then.
	if (m_baseCenterSet && distSqr2D( &m_stagePos, &from ) < RETREAT_WAY * RETREAT_WAY)
		m_stagePos = m_baseCenter;
	m_rallyPos = m_stagePos;
	for (Int i = std::min( m_leg, static_cast<Int>( m_legs.size() ) - 1 ); i >= 0; --i)
	{
		if (distSqr2D( &m_legs[static_cast<size_t>( i )], &from ) >= RETREAT_WAY * RETREAT_WAY)
		{
			// not past the enemy: the halt lies on the side of home
			if (distSqr2D( &m_legs[static_cast<size_t>( i )], &m_stagePos ) < distSqr2D( &from, &m_stagePos ))
			{
				m_rallyPos = m_legs[static_cast<size_t>( i )];
				break;
			}
		}
	}
	m_legs.clear();
	m_leg = 0;
	m_retreatHome = FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	m_legFrame = now;
	m_departGoal = m_rallyPos;
	for (ObjectID id : m_attackers)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		const BodyModuleInterface *body = obj ? obj->getBodyModule() : nullptr;
		if (body == nullptr)
			continue;
		const Bool covers = (unitRoles( obj->getTemplate() ) & AIRoles::ROLE_FRONT) != 0 && body->getHealth() >= REPAIR_HEALTH * body->getMaxHealth();
		m_departures.push_back( std::make_pair( id, now + (covers ? static_cast<UnsignedInt>( RETREAT_COVER_DELAY * LOGICFRAMES_PER_SECONDS_REAL ) : 0) ) );
	}
	for (ObjectID id : m_followers)
		m_departures.push_back( std::make_pair( id, now ) );
	if (!m_followers.empty())
		joinFollowers( "retreat" );
	runDepartures();
	char line[160];
	WWFormat::Into(line, "AIMARCH {:d} player {:d} retreat units {:d} to {:.0f} {:.0f}", now, m_player->getPlayerIndex(), static_cast<Int>( m_attackers.size() ), m_rallyPos.x, m_rallyPos.y);
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::continueRetreat( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Coord3D goal = m_retreatHome ? m_stagePos : m_rallyPos;
	Real arrived = 0.0f;
	const Real value = forceCentroid( m_attackers, nullptr, &goal, GATHER_RADIUS, &arrived );
	const Bool there = arrived >= GATHER_READY_FRACTION * value || now - m_legFrame >= RETREAT_LEG_MAX;
	const char *end = nullptr;
	if (value <= 0.0f)
		end = "lost";
	else if (baseUnderThreat())
		end = "own_base";
	else if (there && (m_retreatHome || distSqr2D( &m_rallyPos, &m_stagePos ) < GATHER_RADIUS * GATHER_RADIUS))
		end = "home";
	if (end == nullptr && there && m_reattacks < REATTACKS_MAX)
	{
		// Together again, perhaps with a wave: attack once more if the forecast turned.
		Player *enemy = ThePlayerList->getNthPlayer( m_attackEnemy );
		Coord3D objective;
		ObjectID id = INVALID_ID;
		if (isValidEnemy( enemy ) && value >= ATTACK_MIN_VALUE * 0.5f && findAttackObjective( enemy, goal, &objective, &id ))
		{
			std::vector<AICombat::Group> defenders, own;
			if (leadsBy( AI_PART_OUTLOOK ))
				expectedDefenders( m_attackEnemy, objective, &defenders, nullptr );
			else
				knownDefenders( objective, &defenders, nullptr );
			const AICombat::Table &table = m_planner.getCombatTable();
			for (ObjectID unit : m_attackers)
			{
				const Object *obj = TheGameLogic->findObjectByID( unit );
				const BodyModuleInterface *body = (obj && !obj->isEffectivelyDead()) ? obj->getBodyModule() : nullptr;
				const Int profile = body ? m_planner.profileOf( obj->getTemplate() ) : -1;
				if (profile >= 0 && body->getMaxHealth() > 0.0f)
					addHealth( &own, profile, table.profiles[static_cast<size_t>( profile )].maxHealth * body->getHealth() / body->getMaxHealth() );
			}
			if (!defenders.empty() && AICombat::predict( table, own, defenders ).strengthRatio >= REATTACK_RATIO)
			{
				const Int count = m_reattacks + 1;
				launchAttack( "again" );
				m_reattacks = count;
				m_rallyPos = goal;
				return;
			}
		}
	}
	if (end != nullptr)
	{
		char line[160];
		WWFormat::Into(line, "AIMARCH {:d} player {:d} retreat_end {} units {:d} value {:.0f}", now, m_player->getPlayerIndex(), end, static_cast<Int>( m_attackers.size() ), value);
		GameEngine_RunnerLog( line );
		m_departures.clear();
		m_attackPhase = CommanderAttackPhase::NONE;
		m_attackPhaseFrame = now;
		releaseUnits( &m_attackers );
		return;
	}
	if (there)
	{
		m_retreatHome = TRUE;
		m_legFrame = now;
		m_departures.clear();
	}
	const Coord3D next = m_retreatHome ? m_stagePos : m_rallyPos;
	AIGroup *group = nullptr;
	for (ObjectID id : m_attackers)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj && !obj->isEffectivelyDead() && obj->getAIUpdateInterface() && !isDeparting( id )
			&& (there || (obj->getAIUpdateInterface()->isIdle() && distSqr2D( obj->getPosition(), &next ) > GATHER_RADIUS * GATHER_RADIUS)))
			addToGroup( &group, obj );
	}
	if (group)
		group->groupMoveToPosition( &next, FALSE, CMD_FROM_AI );
}

// Free vehicles under half health go to an own repair pad, a few per pad. Sides without one repair in their own ways.
void AICommanderPlayer::updateRepairs( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (partOff( AI_PART_REGROUP ) || now < m_nextRepairFrame)
		return;
	m_nextRepairFrame = now + REPAIR_INTERVAL;
	std::vector<ObjectID> still;
	for (ObjectID id : m_repairing)
	{
		const Object *obj = TheGameLogic->findObjectByID( id );
		if (obj && !obj->isEffectivelyDead() && obj->getControllingPlayer() == m_player && !isOnMission( id ) && obj->getAIUpdateInterface()
			&& !obj->getAIUpdateInterface()->isIdle() && !isPosted( id ))
			still.push_back( id );
	}
	m_repairing.swap( still );
	std::vector<Object *> hurt;
	for (Object *obj : passLists().own)
	{
		const BodyModuleInterface *body = obj->getBodyModule();
		if (!obj->isEffectivelyDead() && obj->isKindOf( KINDOF_VEHICLE ) && body && body->getHealth() < REPAIR_HEALTH * body->getMaxHealth()
			&& isHelperCandidate( obj ) && isAvailable( obj ) && std::find( m_repairing.begin(), m_repairing.end(), obj->getID() ) == m_repairing.end())
			hurt.push_back( obj );
	}
	if (hurt.empty())
		return;
	std::vector<Object *> pads;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && obj->isKindOf( KINDOF_REPAIR_PAD ) && !obj->isDisabled())
			pads.push_back( obj );
	}
	Int sent = 0;
	for (Object *obj : hurt)
	{
		if (m_repairing.size() >= REPAIR_PER_PAD * pads.size())
			break;
		Object *pad = pads[m_repairing.size() % pads.size()];
		if (!TheActionManager->canGetRepairedAt( obj, pad, CMD_FROM_AI ))
			continue;
		unpost( obj->getID() );
		obj->getAIUpdateInterface()->aiGetRepaired( pad, CMD_FROM_AI );
		m_repairing.push_back( obj->getID() );
		++sent;
	}
	if (sent > 0)
	{
		char line[128];
		WWFormat::Into(line, "AIREPAIR {:d} player {:d} sent {:d} hurt {:d} pads {:d}", now, m_player->getPlayerIndex(), sent, static_cast<Int>( hurt.size() ), static_cast<Int>( pads.size() ));
		GameEngine_RunnerLog( line );
	}
}

void AICommanderPlayer::updateAttack( void )
{
	switch (m_attackPhase)
	{
		case CommanderAttackPhase::RETREAT:
			continueRetreat();
			break;
		case CommanderAttackPhase::GATHER:
			continueGather();
			break;
		case CommanderAttackPhase::ATTACK:
			continueAttack();
			break;
		case CommanderAttackPhase::NONE:
		default:
			if (TheGameLogic->getFrame() < m_attackCooldownFrame && !m_finishing && TheGameLogic->getFrame() >= m_counterUntil)
			{
				attackGate( GATE_COOLDOWN );
				break;
			}
			if (m_assistAlly >= 0)
			{
				attackGate( GATE_ASSIST );
				break;
			}
			if (graceLeft() > GRACE_GATHER_LEAD)
			{
				attackGate( GATE_GRACE );
				break;
			}
			if (baseUnderThreat())
			{
				attackGate( GATE_THREAT );
				break;
			}
			if (startGather())
				attackGate( GATE_STARTED );
			break;
	}
}

// ------------------------------------------------------------------------------------------------
// Late game: the army keeps growing, upgrades
// ------------------------------------------------------------------------------------------------

// May the AI use this button on this building? Same rules as the control bar
// (ControlBar::getCommandAvailability), but from the game state only: building finished, not
// being sold, not disabled, required upgrades and sciences present.
Bool AICommanderPlayer::isButtonAllowed( const CommandButton *button, Object *obj ) const
{
	if (button == nullptr || obj == nullptr)
		return FALSE;
	if (obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ) || obj->isDisabled())
		return FALSE;
	if (obj->testScriptStatusBit( OBJECT_STATUS_SCRIPT_DISABLED ) || obj->testScriptStatusBit( OBJECT_STATUS_SCRIPT_UNPOWERED ))
		return FALSE;
	if (BitTest( button->getOptions(), NEED_UPGRADE ))
	{
		const UpgradeTemplate *needed = button->getUpgradeTemplate();
		if (needed)
		{
			if (needed->getUpgradeType() == UPGRADE_TYPE_PLAYER && !m_player->hasUpgradeComplete( needed ))
				return FALSE;
			if (needed->getUpgradeType() == UPGRADE_TYPE_OBJECT && !obj->hasUpgrade( needed ))
				return FALSE;
		}
	}
	for (size_t i = 0; i < button->getScienceVec().size(); ++i)
	{
		if (!m_player->hasScience( button->getScienceVec()[i] ))
			return FALSE;
	}
	return TRUE;
}

// Unit for the army: infantry or vehicle with a weapon on the ground; no dozer, harvester, drone
// or aircraft (the command layer's missions use ground forces only).
Bool AICommanderPlayer::isArmyTemplate( const ThingTemplate *t ) const
{
	if (t == nullptr)
		return FALSE;
	if (!t->isKindOf( KINDOF_INFANTRY ) && !t->isKindOf( KINDOF_VEHICLE ))
		return FALSE;
	if (t->isKindOf( KINDOF_DOZER ) || t->isKindOf( KINDOF_HARVESTER ) || t->isKindOf( KINDOF_DRONE ) || t->isKindOf( KINDOF_AIRCRAFT )
		|| isHackerTemplate( t )
		|| t->isKindOf( KINDOF_TRANSPORT )	// transports would otherwise be bought as the "most expensive unit" in Generals
		|| t->isKindOf( KINDOF_IGNORED_IN_GUI ) || t->isKindOf( KINDOF_PROJECTILE ))
		return FALSE;
	return t->canPossiblyHaveAnyWeapon();
}

// Buy an upgrade: the first in object and button order the AI can afford without dropping below
// LATE_KEEP_MONEY. Player upgrades only (armor, ammunition, ...): per-building object upgrades
// (mines) would eat the money, and the classic AI buys upgrades of single units through its scripts.
Bool AICommanderPlayer::buyUpgrade( void )
{
	Int money = freeMoney();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_STRUCTURE ) || obj->isEffectivelyDead())
			continue;
		ProductionUpdateInterface *pu = obj->getProductionUpdateInterface();
		if (pu == nullptr || pu->getProductionCount() > 0)
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getUpgradeTemplate() == nullptr)
				continue;
			if (button->getCommandType() != GUI_COMMAND_PLAYER_UPGRADE)
				continue;
			const UpgradeTemplate *up = button->getUpgradeTemplate();
			if (up->getUpgradeType() != UPGRADE_TYPE_PLAYER || m_player->hasUpgradeComplete( up ) || m_player->hasUpgradeInProduction( up ))
				continue;
			Int cost = up->calcCostToBuild( m_player );
			const Real keep = static_cast<Real>( scaledMoney( LATE_KEEP_MONEY ) ) * ((m_personality == AI_PERSONALITY_TECHNICIAN) ? TECHNICIAN_UPGRADE_MONEY : 1.0f);
			if (static_cast<Real>( money - cost ) < keep)
				continue;
			if (!isButtonAllowed( button, obj ))
				continue;
			if (pu->queueUpgrade( up ))
			{
				++m_upgradesBought;
				noteSpend( SPEND_UPGRADE, cost );
				char line[224];
				WWFormat::Into(line, "AIBUILD {:d} player {:d} upgrade {} cost {:d} money {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), up->getUpgradeName().str(), cost, money);
				GameEngine_RunnerLog( line );
				return TRUE;
			}
		}
	}
	return FALSE;
}

// Build units: one per idle factory while the money stays above LATE_KEEP_MONEY; infantry only
// from LATE_INFANTRY_MONEY on, so the barracks do not take all the money. Picks the most expensive
// buildable ground unit; once the AI has LATE_SAME_TYPE_CAP of it, it counts only one third, which
// yields a mix of the side's strongest units.
// Army units the own factories may build now (button allowed), one entry per combat table row,
// in factory and button order; the planner ranks them against the enemy mix.
void AICommanderPlayer::collectArmyCandidates( std::vector<AIPlanCandidate> *out ) const
{
	out->clear();
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead())
			continue;
		if (factory->getProductionUpdateInterface() == nullptr)
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD)
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (!isArmyTemplate( t ) || !isButtonAllowed( button, factory ))
				continue;
			const Int profile = m_planner.profileOf( t );
			if (profile < 0)
				continue;
			Bool known = FALSE;
			for (size_t i = 0; i < out->size() && !known; ++i)
				known = (*out)[i].profile == profile;
			if (known)
				continue;
			AIPlanCandidate c;
			c.profile = profile;
			c.cost = t->calcCostToBuild( m_player );
			out->push_back( c );
		}
	}
}

// Roles of a unit template (combat table plus the support kinds the table does not know).
unsigned AICommanderPlayer::unitRoles( const ThingTemplate *t ) const
{
	unsigned roles = m_planner.roleOf( m_planner.profileOf( t ) );
	if (isDetectorTemplate( t ) || t->isKindOf( KINDOF_TRANSPORT ))
		roles |= AIRoles::ROLE_SUPPORT;
	return roles;
}

// The wanted shares for the enemy the planner sees now (base shares without a known enemy army).
void AICommanderPlayer::currentShares( float shares[AIRoles::SHARE_ROLES] ) const
{
	AIRoles::EnemyMix mix;
	if (m_planner.hasResult())
	{
		const AIPlanResult &r = m_planner.getResult();
		const Real field = r.enemyInfantryValue + r.enemyVehicleValue + r.enemyAirValue;
		if (field > 0.0f)
		{
			mix.known = true;
			mix.infantryShare = r.enemyInfantryValue / field;
			mix.vehicleShare = r.enemyVehicleValue / field;
			mix.airShare = std::max( r.enemyAirValue / field, m_enemyAirShare );
			mix.fieldValue = field;
			mix.defenceValue = r.enemyDefenceValue;
		}
	}
	AIRoles::targetShares( mix, shares );
}

// Army value per role of the own mobile combat units (a unit counts for every role it has).
void AICommanderPlayer::collectRoleValues( float have[AIRoles::SHARE_ROLES] ) const
{
	for (int r = 0; r < AIRoles::SHARE_ROLES; ++r)
		have[r] = 0.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ) || obj->isEffectivelyDead())
			continue;
		const unsigned roles = unitRoles( obj->getTemplate() );
		const float value = static_cast<float>( obj->getTemplate()->calcCostToBuild( m_player ) );
		for (int r = 0; r < AIRoles::SHARE_ROLES; ++r)
		{
			if (roles & AIRoles::ROLE_BIT[r])
				have[r] += value;
		}
	}
}

// Once per template and side: the roles the classification gave, so they can be checked against the game data.
void AICommanderPlayer::logRoles( const ThingTemplate *t )
{
	const Int profile = m_planner.profileOf( t );
	if (profile < 0 || std::find( m_rolesLogged.begin(), m_rolesLogged.end(), profile ) != m_rolesLogged.end())
		return;
	m_rolesLogged.push_back( profile );
	const unsigned roles = unitRoles( t );
	char line[224];
	WWFormat::Into(line, "AIROLES {:d} player {:d} template {} roles {}{}{}{}{}{}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), t->getName().str(),
		(roles & AIRoles::ROLE_FRONT) ? "front " : "", (roles & AIRoles::ROLE_ANTI_VEHICLE) ? "anti_vehicle " : "",
		(roles & AIRoles::ROLE_ANTI_INFANTRY) ? "anti_infantry " : "", (roles & AIRoles::ROLE_ANTI_AIR) ? "anti_air " : "",
		(roles & AIRoles::ROLE_SIEGE) ? "siege " : "", (roles & AIRoles::ROLE_SUPPORT) ? "support" : "");
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// Posts
// ------------------------------------------------------------------------------------------------
Bool AICommanderPlayer::isPosted( ObjectID id ) const
{
	return std::find( m_posted.begin(), m_posted.end(), id ) != m_posted.end();
}

void AICommanderPlayer::unpost( ObjectID id )
{
	std::vector<ObjectID>::iterator it = std::find( m_posted.begin(), m_posted.end(), id );
	if (it != m_posted.end())
		m_posted.erase( it );
}

Bool AICommanderPlayer::isAvailable( Object *obj ) const
{
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (ai->isIdle() || isPosted( obj->getID() ))
		return TRUE;
	// A script team that took a unit off its post and gave it back leaves it on guard; it is as free as one on a post.
	return !partOff( AI_PART_GUARDS ) && ai->getCurrentStateID() == AI_GUARD && obj->getTeam() == m_player->getDefaultTeam();
}

// Moves a post to the nearest cell the locomotors can stand on (not in a building, not in water), searching rings of 80.
void AICommanderPlayer::makeWalkable( const LocomotorSet &locomotors, AIPosts::Point *post ) const
{
	static const Real DIRS[8][2] = { {1.0f, 0.0f}, {0.7071f, 0.7071f}, {0.0f, 1.0f}, {-0.7071f, 0.7071f}, {-1.0f, 0.0f}, {-0.7071f, -0.7071f}, {0.0f, -1.0f}, {0.7071f, -0.7071f} };
	for (Int ring = 0; ring <= 6; ++ring)
	{
		const Int steps = (ring == 0) ? 1 : 8;
		for (Int k = 0; k < steps; ++k)
		{
			Coord3D pos;
			pos.x = post->x + DIRS[k][0] * 80.0f * static_cast<Real>( ring );
			pos.y = post->y + DIRS[k][1] * 80.0f * static_cast<Real>( ring );
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
			if (TheAI->pathfinder()->validMovementPosition( FALSE, LAYER_GROUND, locomotors, &pos ))
			{
				post->x = pos.x;
				post->y = pos.y;
				return;
			}
		}
	}
}

// A factory that builds army units (not the dozers and harvesters of a supply centre): its rally point goes to a post.
Bool AICommanderPlayer::producesArmy( Object *factory ) const
{
	const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
	if (set == nullptr)
		return FALSE;
	for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
	{
		const CommandButton *button = set->getCommandButton( j );
		if (button != nullptr && button->getCommandType() == GUI_COMMAND_UNIT_BUILD && isArmyTemplate( button->getThingTemplate() ))
			return TRUE;
	}
	return FALSE;
}

// Every POST_INTERVAL: posts from the known enemies (front) and the outlying economy buildings (object), the free units
// of the default team spread over them, units farther than POST_RADIUS from their post (or not yet standing guard) are
// sent to guard it. Units that the command layer sends elsewhere leave the list (unpost) and come back when idle again.
void AICommanderPlayer::updatePosts( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (partOff( AI_PART_POSTS ) || !m_baseCenterSet || now < m_nextPostFrame)
		return;
	m_nextPostFrame = now + POST_INTERVAL;

	// Directions to the enemies: centre of the known buildings per enemy player, else the start positions away from home.
	std::vector<AIPosts::Point> directions;
	std::vector<std::pair<Int, std::pair<Real, std::pair<Real, Int>>>> sums;	// owner, x, y, count
	for (size_t i = 0; i < m_known.size(); ++i)
	{
		if (!m_known[i].structure)
			continue;
		size_t j = 0;
		while (j < sums.size() && sums[j].first != m_known[i].owner)
			++j;
		if (j == sums.size())
			sums.push_back( std::make_pair( m_known[i].owner, std::make_pair( 0.0f, std::make_pair( 0.0f, 0 ) ) ) );
		sums[j].second.first += m_known[i].pos.x;
		sums[j].second.second.first += m_known[i].pos.y;
		++sums[j].second.second.second;
	}
	std::sort( sums.begin(), sums.end() );
	for (size_t j = 0; j < sums.size(); ++j)
	{
		const Real count = static_cast<Real>( sums[j].second.second.second );
		AIPosts::Point d;
		d.x = sums[j].second.first / count - m_baseCenter.x;
		d.y = sums[j].second.second.first / count - m_baseCenter.y;
		directions.push_back( d );
	}
	if (directions.empty())
	{
		const std::vector<std::pair<Int, Coord3D>> &starts = startPositions();
		for (size_t s = 0; s < starts.size(); ++s)
		{
			if (distSqr2D( &starts[s].second, &m_baseCenter ) < 4.0f * m_baseRadius * m_baseRadius)
				continue;
			AIPosts::Point d;
			d.x = starts[s].second.x - m_baseCenter.x;
			d.y = starts[s].second.y - m_baseCenter.y;
			directions.push_back( d );
		}
	}
	std::vector<AIPosts::Point> objects;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_STRUCTURE ))
			continue;
		if (!obj->isKindOf( KINDOF_FS_SUPPLY_CENTER ) && !obj->isKindOf( KINDOF_CASH_GENERATOR ))
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) <= m_baseRadius * m_baseRadius)
			continue;
		AIPosts::Point o;
		o.x = obj->getPosition()->x;
		o.y = obj->getPosition()->y;
		objects.push_back( o );
	}
	AIPosts::Point base;
	base.x = m_baseCenter.x;
	base.y = m_baseCenter.y;
	std::vector<AIPosts::Post> posts;
	AIPosts::choosePosts( base, m_baseRadius, directions, objects, POST_MAX_FRONT, &posts );

	// Free units: of the default team (the classic AI's teams keep theirs), no mission, idle or already on guard.
	Team *defaultTeam = m_player->getDefaultTeam();
	std::vector<Object *> free;
	std::vector<AIPosts::Unit> units;
	Real armyValue = 0.0f, idleHome = 0.0f, idleField = 0.0f, inScript = 0.0f, onMission = 0.0f;
	const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	std::vector<std::pair<ObjectID, UnsignedInt>> idleNow;
	std::vector<std::pair<AsciiString, Real>> scriptTeams;	// what binds the army in script teams (log)
	Int released = 0;
	Real releasedValue = 0.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ) || obj->isEffectivelyDead() || obj->isKindOf( KINDOF_AIRCRAFT )
			|| obj->getAIUpdateInterface() == nullptr)
			continue;
		const Real v = unitValue( obj );
		armyValue += v;
		if (isOnMission( obj->getID() ))
		{
			onMission += v;
			continue;
		}
		if (obj->getTeam() != defaultTeam)
		{
			inScript += v;
			Team *scriptTeam = obj->getTeam();
			if (scriptTeam != nullptr)
			{
				const AsciiString &teamName = scriptTeam->getPrototype()->getName();
				size_t k = 0;
				while (k < scriptTeams.size() && scriptTeams[k].first != teamName)
					++k;
				if (k == scriptTeams.size())
					scriptTeams.push_back( std::make_pair( teamName, 0.0f ) );
				scriptTeams[k].second += v;
			}
			// A unit that stands idle at home in a script team for a minute does nothing for it: the command layer takes it.
			if ((!partOff( AI_PART_RELEASE ) || m_finishing) && scriptTeam != nullptr && scriptTeam->isActive()
				&& (obj->getAIUpdateInterface()->isIdle() || (m_finishing && obj->getAIUpdateInterface()->getCurrentStateID() == AI_GUARD))
				&& !obj->isContained() && obj->getContain() == nullptr && !obj->isKindOf( KINDOF_TRANSPORT )
				&& (m_finishing || distSqr2D( obj->getPosition(), &m_baseCenter ) <= homeRadius * homeRadius) && !isOwnTaskTeam( scriptTeam ))
			{
				UnsignedInt since = now;
				for (size_t k = 0; k < m_idleSince.size(); ++k)
				{
					if (m_idleSince[k].first == obj->getID())
						since = m_idleSince[k].second;
				}
				if (now - since >= RELEASE_IDLE)
				{
					obj->getAIUpdateInterface()->setIsRecruitable( FALSE );
					obj->setTeam( defaultTeam );
					obj->getAIUpdateInterface()->aiIdle( CMD_FROM_AI );
					++released;
					releasedValue += v;
				}
				else
					idleNow.push_back( std::make_pair( obj->getID(), since ) );
			}
			continue;
		}
		if (!isHelperCandidate( obj ) || isSuperweaponGuard( obj->getID() ) || !isAvailable( obj ))
			continue;
		if (!isPosted( obj->getID() ))
		{
			if (distSqr2D( obj->getPosition(), &m_baseCenter ) <= homeRadius * homeRadius)
				idleHome += v;
			else
				idleField += v;
		}
		AIPosts::Unit u;
		u.pos.x = obj->getPosition()->x;
		u.pos.y = obj->getPosition()->y;
		u.roles = unitRoles( obj->getTemplate() );
		u.value = static_cast<float>( v );
		free.push_back( obj );
		units.push_back( u );
	}
	// Posts must be standable ground for the units that go there.
	if (!free.empty())
	{
		const LocomotorSet &locomotors = free[0]->getAIUpdateInterface()->getLocomotorSet();
		for (size_t i = 0; i < posts.size(); ++i)
			makeWalkable( locomotors, &posts[i].pos );
	}
	std::vector<int> assigned;
	AIPosts::assignPosts( units, posts, m_baseRadius, &assigned );
	std::vector<AIGroup *> groups( posts.size(), nullptr );
	std::vector<ObjectID> posted;
	Real postedValue = 0.0f;
	for (size_t i = 0; i < free.size(); ++i)
	{
		if (assigned[i] < 0)
			continue;
		Object *obj = free[i];
		const size_t post = static_cast<size_t>( assigned[i] );
		const Real dx = units[i].pos.x - posts[post].pos.x, dy = units[i].pos.y - posts[post].pos.y;
		const Bool there = dx * dx + dy * dy <= POST_RADIUS * POST_RADIUS;
		if (!isPosted( obj->getID() ) || !there)
		{
			if (!there || obj->getAIUpdateInterface()->isIdle())
				addToGroup( &groups[post], obj );
		}
		posted.push_back( obj->getID() );
		postedValue += units[i].value;
	}
	for (size_t post = 0; post < posts.size(); ++post)
	{
		if (groups[post] == nullptr)
			continue;
		Coord3D pos;
		pos.x = posts[post].pos.x;
		pos.y = posts[post].pos.y;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
		groups[post]->groupGuardPosition( &pos, GUARDMODE_NORMAL, CMD_FROM_AI );
	}
	m_posted.swap( posted );
	m_idleSince.swap( idleNow );
	if (released > 0)
	{
		char line[160];
		WWFormat::Into(line, "AIRELEASE {:d} player {:d} units {:d} value {:.0f}", now, m_player->getPlayerIndex(), released, releasedValue);
		GameEngine_RunnerLog( line );
	}
	// every minute: the five script teams that hold the most army value
	if (++m_scriptLogPass % 2 == 0 && !scriptTeams.empty())
	{
		std::stable_sort( scriptTeams.begin(), scriptTeams.end(),
			[]( const std::pair<AsciiString, Real> &a, const std::pair<AsciiString, Real> &b ) { return a.second > b.second; } );
		char line[320];
		std::string names;
		for (size_t k = 0; k < scriptTeams.size() && k < 5; ++k)
		{
			char part[96];
			WWFormat::Into(part, "{}={:.0f};", scriptTeams[k].first.str(), scriptTeams[k].second);
			names += part;
		}
		WWFormat::Into(line, "AISCRIPT {:d} player {:d} teams {:d} value {:.0f} top {}", now, m_player->getPlayerIndex(), static_cast<Int>( scriptTeams.size() ), inScript, names.c_str());
		GameEngine_RunnerLog( line );
	}

	// New units gather at the nearest front post instead of standing at the factory.
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead()
			|| factory->getProductionUpdateInterface() == nullptr || factory->getObjectExitInterface() == nullptr || !producesArmy( factory ))
			continue;
		const AIPosts::Post *nearest = nullptr;
		Real best = 0.0f;
		for (size_t i = 0; i < posts.size(); ++i)
		{
			if (posts[i].kind != AIPosts::POST_FRONT)
				continue;
			const Real dx = posts[i].pos.x - factory->getPosition()->x, dy = posts[i].pos.y - factory->getPosition()->y;
			if (nearest == nullptr || dx * dx + dy * dy < best)
			{
				nearest = &posts[i];
				best = dx * dx + dy * dy;
			}
		}
		if (nearest == nullptr)
			continue;
		Coord3D rally;
		rally.x = nearest->pos.x;
		rally.y = nearest->pos.y;
		rally.z = TheTerrainLogic->getGroundHeight( rally.x, rally.y );
		const Coord3D *current = factory->getObjectExitInterface()->getRallyPoint();
		if (current == nullptr || distSqr2D( current, &rally ) > POST_RADIUS * POST_RADIUS)
			factory->getObjectExitInterface()->setRallyPoint( &rally );
	}

	char line[256];
	WWFormat::Into(line, "AIPOSTS {:d} player {:d} posts {:d} army {:.0f} posted {:.0f} idle_home {:.0f} idle_field {:.0f} script_team {:.0f} mission {:.0f}", now,
		m_player->getPlayerIndex(), static_cast<Int>( posts.size() ), armyValue, postedValue, idleHome, idleField, inScript, onMission);
	GameEngine_RunnerLog( line );
}

// Measurement: seconds in which a threat below HELD_LOG_THREAT halted the leadership; every 30 s one line. It must not fill
// the cache of baseUnderThreat(): when it runs is not saved, and the value depends on the moment within the frame.
void AICommanderPlayer::logThreat( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const Real raw = ownBaseThreat();
	if (m_lastThreatSampleFrame != 0 && raw >= MIN_THREAT && raw < HELD_LOG_THREAT && findBaseUnderThreat())
		m_heldFrames += now - m_lastThreatSampleFrame;
	m_lastThreatSampleFrame = now;
	if (now < m_nextThreatLogFrame)
		return;
	m_nextThreatLogFrame = now + 30 * LOGICFRAMES_PER_SECOND;
	char line[192];
	WWFormat::Into(line, "AITHREAT {:d} player {:d} threat {:.0f} emergency {:d} held_seconds {:d}", now, m_player->getPlayerIndex(), raw,
		findBaseUnderThreat() ? 1 : 0, static_cast<Int>( m_heldFrames / LOGICFRAMES_PER_SECOND ));
	GameEngine_RunnerLog( line );
}

// Measurement: every 30 s own share and wanted share per role (per mille) and the distance between them.
void AICommanderPlayer::logMix( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextMixLogFrame)
		return;
	m_nextMixLogFrame = now + 30 * LOGICFRAMES_PER_SECOND;
	float have[AIRoles::SHARE_ROLES], shares[AIRoles::SHARE_ROLES];
	collectRoleValues( have );
	currentShares( shares );
	float total = 0.0f;
	for (int r = 0; r < AIRoles::SHARE_ROLES; ++r)
		total += have[r];
	if (total <= 0.0f)
		return;
	Int own[AIRoles::SHARE_ROLES];
	float distance = 0.0f;
	for (int r = 0; r < AIRoles::SHARE_ROLES; ++r)
	{
		own[r] = static_cast<Int>( have[r] * 1000.0f / total );
		distance += std::fabs( have[r] / total - shares[r] );
	}
	char line[256];
	WWFormat::Into(line, "AIMIX {:d} player {:d} front {:d}/{:d} anti_vehicle {:d}/{:d} anti_infantry {:d}/{:d} anti_air {:d}/{:d} siege {:d}/{:d} distance {:d}",
		now, m_player->getPlayerIndex(), own[0], static_cast<Int>( shares[0] * 1000.0f ), own[1], static_cast<Int>( shares[1] * 1000.0f ),
		own[2], static_cast<Int>( shares[2] * 1000.0f ), own[3], static_cast<Int>( shares[3] * 1000.0f ), own[4], static_cast<Int>( shares[4] * 1000.0f ),
		static_cast<Int>( distance * 1000.0f ));
	GameEngine_RunnerLog( line );
}

Int AICommanderPlayer::produceUnits( void )
{
	const Bool mixOn = !partOff( AI_PART_MIX );
	const UnsignedInt now = TheGameLogic->getFrame();
	float roleHave[AIRoles::SHARE_ROLES], roleShares[AIRoles::SHARE_ROLES];
	collectRoleValues( roleHave );
	currentShares( roleShares );
	// Count per template (lookup only, no order over pointers).
	std::vector<std::pair<const ThingTemplate *, Int>> have;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !isMobileCombatUnit( obj ))
			continue;
		const ThingTemplate *t = obj->getTemplate();
		Bool found = FALSE;
		for (size_t i = 0; i < have.size(); ++i)
		{
			if (have[i].first->isEquivalentTo( t ))
			{
				++have[i].second;
				found = TRUE;
				break;
			}
		}
		if (!found)
			have.push_back( std::make_pair( t, 1 ) );
	}

	// Share of the own army (by cost) that can hit aircraft.
	Real armyValue = 0.0f, airDefenseValue = 0.0f;
	for (size_t i = 0; i < have.size(); ++i)
	{
		const Real value = static_cast<Real>( have[i].first->calcCostToBuild( m_player ) * have[i].second );
		armyValue += value;
		if (hitsAir( have[i].first ))
			airDefenseValue += value;
	}
	Real airDefenseShare = (armyValue > 0.0f) ? airDefenseValue / armyValue : 0.0f;
	Int detectorUnits = 0;
	for (size_t i = 0; i < have.size(); ++i)
	{
		if (isDetectorTemplate( have[i].first ))
			detectorUnits += have[i].second;
	}

	Int queued = 0;
	// money that lies around is spent into deeper queues (late game pressure)
	const Int queueDepth = latePressure().queueDepth;
	const Int maxUnits = paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).lateMaxUnits;
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (maxUnits > 0 && queued >= maxUnits)
			break;
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead())
			continue;
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		if (pu == nullptr || pu->getProductionCount() >= static_cast<UnsignedInt>(queueDepth))
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		Int money = freeMoney();
		// Two choices: by the planner's counter score against the enemy mix, and by cost (the
		// strongest units of the side) when the planner ranks none of this factory's units.
		const ThingTemplate *best = nullptr;
		Real bestScore = 0.0f;
		const ThingTemplate *bestCounter = nullptr;
		Real bestCounterScore = 0.0f;
		const ThingTemplate *bestAir = nullptr;
		Real bestAirScore = 0.0f;
		const ThingTemplate *bestDetector = nullptr;
		std::vector<AIRoles::Candidate> mixCandidates;
		std::vector<const ThingTemplate *> mixTemplates;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD)
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (!isArmyTemplate( t ) || !isButtonAllowed( button, factory ))
				continue;
			Int cost = t->calcCostToBuild( m_player );
			if (cost <= 0 || money - cost < scaledMoney( LATE_KEEP_MONEY ))
				continue;
			if (!mixOn && t->isKindOf( KINDOF_INFANTRY ) && money < scaledMoney( LATE_INFANTRY_MONEY ))
				continue;	// vehicles first; infantry only with a full account (the role shares decide with the mix on)
			if (TheBuildAssistant->canMakeUnit( factory, t ) != CanMakeType::CANMAKE_OK)
				continue;
			Int count = 0;
			for (size_t i = 0; i < have.size(); ++i)
			{
				if (have[i].first->isEquivalentTo( t ))
				{
					count = have[i].second;
					break;
				}
			}
			Real score = static_cast<Real>(cost);
			Real counter = m_planner.counterScoreOf( m_planner.profileOf( t ) );
			if (mixOn)
			{
				logRoles( t );
				AIRoles::Candidate mc;
				mc.roles = unitRoles( t );
				mc.cost = static_cast<float>( cost );
				mc.counter = counter > 0.0f ? static_cast<float>( counter ) : 0.0f;
				mc.damping = (count >= LATE_SAME_TYPE_CAP) ? 1.0f / 3.0f : 1.0f;
				if (m_squadWant != 0 && now - m_squadWantFrame < SQUAD_WANT_TIME && (mc.roles & m_squadWant) != 0)
					mc.damping *= 2.0f;	// the last squad lacked this role
				mixCandidates.push_back( mc );
				mixTemplates.push_back( t );
			}
			if (m_modelAir && hitsAir( t ))
			{
				score *= AIR_PREFERENCE;
				counter *= AIR_PREFERENCE;
				if (bestAir == nullptr || score > bestAirScore)
				{
					bestAir = t;
					bestAirScore = score;
				}
			}
			if (m_modelStealth && bestDetector == nullptr && isDetectorTemplate( t ))
				bestDetector = t;
			if (count >= LATE_SAME_TYPE_CAP)
			{
				score /= 3.0f;
				counter /= 3.0f;
			}
			if (best == nullptr || score > bestScore)
			{
				best = t;
				bestScore = score;
			}
			if (counter > 0.0f && (bestCounter == nullptr || counter > bestCounterScore))
			{
				bestCounter = t;
				bestCounterScore = counter;
			}
		}
		const char *why = "cost";
		if (bestCounter && !partOff( AI_PART_COUNTERS ))
		{
			best = bestCounter;
			why = "counter";
		}
		if (mixOn && !mixCandidates.empty())
		{
			const int pick = AIRoles::chooseNextUnit( roleHave, mixCandidates, roleShares );
			if (pick >= 0)
			{
				best = mixTemplates[static_cast<size_t>( pick )];
				why = "role";
			}
		}
		if (bestAir && airDefenseShare < std::min( m_enemyAirShare, AIR_DEFENSE_MAX ))
		{
			best = bestAir;
			why = "anti_air";
		}
		if (bestDetector && detectorUnits < STEALTH_DETECTOR_UNITS)
		{
			best = bestDetector;
			why = "detector";
		}
		if (best == nullptr)
			continue;
		Int cost = best->calcCostToBuild( m_player );
		if (pu->queueCreateUnit( best, pu->requestUniqueUnitID() ))
		{
			++queued;
			++m_unitsBuilt;
			noteSpend( SPEND_UNIT, cost );
			Bool found = FALSE;
			for (size_t i = 0; i < have.size(); ++i)
			{
				if (have[i].first->isEquivalentTo( best ))
				{
					++have[i].second;
					found = TRUE;
					break;
				}
			}
			if (!found)
				have.push_back( std::make_pair( best, 1 ) );
			armyValue += static_cast<Real>( cost );
			const unsigned bestRoles = unitRoles( best );
			for (int r = 0; r < AIRoles::SHARE_ROLES; ++r)
			{
				if (bestRoles & AIRoles::ROLE_BIT[r])
					roleHave[r] += static_cast<float>( cost );
			}
			if (hitsAir( best ))
				airDefenseValue += static_cast<Real>( cost );
			if (isDetectorTemplate( best ))
				++detectorUnits;
			airDefenseShare = airDefenseValue / armyValue;
			char line[224];
			WWFormat::Into(line, "AIBUILD {:d} player {:d} unit {} cost {:d} money {:d} choice {}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), best->getName().str(), cost, money, why);
			GameEngine_RunnerLog( line );
		}
	}
	return queued;
}

// Late game: after its last wave the classic AI only replaces destroyed teams and money piles up.
// From the late game start of the difficulty (LATE_GAME_START for Brutal) on, the command layer spends money above LATE_PRODUCE_MONEY itself: first
// upgrades, then units in idle factories. The new units stand at the factory without a team and
// join the attacks.
void AICommanderPlayer::updateLateGame( void )
{
	if (m_headquartersWait)
		return;		// the command center comes before every unit purchase
	const Pace &pace = paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() );
	UnsignedInt start = pace.lateStart;
	if (pace.lateMaxUnits == 0 && !partOff( AI_PART_EARLY_PRODUCTION ))
		start = std::min( start, EARLY_PRODUCTION_START );
	// With start protection the army is built up during its last minutes, whatever the usual start.
	const UnsignedInt graceEnd = TheGameLogic->getGraceEndFrame();
	if (graceEnd > GRACE_ARMY_LEAD)
		start = std::min( start, graceEnd - GRACE_ARMY_LEAD );
	// With a rich start the money is there from the first minute.
	if (pace.lateMaxUnits == 0 && cashClass() == CashClass::RICH)
		start = std::min( start, OPENING_RICH_PRODUCTION );
	if (TheGameLogic->getFrame() < start)
		return;
	// Money for planned economy buildings (new depot, permanent income) comes first.
	if (freeMoney() < scaledMoney( LATE_PRODUCE_MONEY ) + m_economyNeed)
		return;
	buyUpgrade();
	if (graceLeft() > GRACE_ARMY_LEAD)
		return;
	produceUnits();
}

// Late game pressure of Brutal: from minute 20 on, money that piles up goes into more war factories and deeper queues
// (AITier.h). Easy and Medium and -aiOff latepressure run without it.
AITierRules::Pressure AICommanderPlayer::latePressure( void ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt third = (cashClass() == CashClass::RICH) ? RICH_FACTORY_THIRD : FACTORY_THIRD_START;
	const Int base = (now >= third) ? 3 : 2;
	if (getAIDifficulty() != DIFFICULTY_HARD || partOff( AI_PART_LATE_PRESSURE ))
		return AITierRules::latePressure( 0, 0, 0, 0, base );
	return AITierRules::latePressure( static_cast<Int>( now / LOGICFRAMES_PER_SECOND ), freeMoney(), scaledMoney( LATE_PRODUCE_MONEY ),
		partOff( AI_PART_TIER ) ? 0 : m_tier, base );
}

// Production breadth: a second war factory from FACTORY_SECOND_START, a third from FACTORY_THIRD_START,
// as priority builds of the classic AI once its first one stands. Like growth: not while the base
// is attacked, not while another priority build waits, only with the money left after the budget.
void AICommanderPlayer::logFactoryGates( void )
{
	if (TheGlobalData->m_aiStatsInterval <= 0)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	static constexpr UnsignedInt REPORT_FRAMES = 30 * LOGICFRAMES_PER_SECOND;
	if (now < m_nextFactoryLogFrame)
		return;
	m_nextFactoryLogFrame = now + REPORT_FRAMES;
	Int total = 0;
	for (Int i = 0; i < FG_COUNT; ++i)
		total += m_factoryGate[i];
	if (total == 0)
		return;
	char line[640];
	WWFormat::Into( line, "AIFACTORY {:d} player {:d} have {:d} wanted {:d} free {:d} off {:d} grace {:d} no_tpl {:d} zero {:d} enough {:d} threat {:d} pending {:d} money {:d} no_site {:d} queued {:d} early {:d} stuck {:d} own_tpl {:d} list_tpl {:d} nt_dozer {:d} nt_button {:d} nt_prereq {:d} blocked {} reserve {:d} holder {} holder_age {:d}",
		now, m_player->getPlayerIndex(), m_factoryLastHave, m_factoryLastWanted, m_factoryLastFree,
		m_factoryGate[FG_OFF], m_factoryGate[FG_GRACE], m_factoryGate[FG_NO_TEMPLATE], m_factoryGate[FG_HAVE_ZERO],
		m_factoryGate[FG_HAVE_ENOUGH], m_factoryGate[FG_THREAT], m_factoryGate[FG_PENDING], m_factoryGate[FG_MONEY],
		m_factoryGate[FG_NO_SITE], m_factoryGate[FG_QUEUED],
		m_factoryGate[FG_EARLY], m_factoryGate[FG_STUCK], m_factoryGate[FG_OWN_TEMPLATE],
		m_factoryGate[FG_LIST_TEMPLATE], m_factoryGate[FG_NT_NO_DOZER], m_factoryGate[FG_NT_NO_BUTTON], m_factoryGate[FG_NT_PREREQ],
		m_blockedName.isEmpty() ? "-" : m_blockedName.str(), m_factoryReserve,
		m_holderName.isEmpty() ? "-" : m_holderName.str(), m_holderName.isEmpty() ? 0 : static_cast<Int>( (now - m_holderSince) / LOGICFRAMES_PER_SECOND ) );
	GameEngine_RunnerLog( line );
	for (Int i = 0; i < FG_COUNT; ++i)
		m_factoryGate[i] = 0;
}

void AICommanderPlayer::updateFactories( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	// The reserve is set anew below, only while the factory waits for money; the pressure and the free money are judged without it.
	m_factoryReserve = 0;
	const Bool rich = cashClass() == CashClass::RICH;
	const UnsignedInt second = rich ? RICH_FACTORY_SECOND : FACTORY_SECOND_START;
	const UnsignedInt third = rich ? RICH_FACTORY_THIRD : FACTORY_THIRD_START;
	const AITierRules::Pressure pressure = latePressure();
	const Int wanted = std::max( (now >= third) ? 3 : 2, pressure.factoriesWanted );
	const Int free = freeMoney();
	m_factoryLastWanted = wanted;
	m_factoryLastFree = free;
	auto record = [&]( FactoryGate gate )
	{
		++m_factoryGate[gate];
		logFactoryGates();
	};
	// Remember which priority build holds growth back and since when (saved, so a loaded game decides the same).
	const BuildListInfo *holder = growthBuildHolder();
	// The span counts without a break: a chain of different priority builds (supply center, power plant, defence) must not
	// restart the patience with every new holder, otherwise the factories wait for the whole chain.
	if (holder == nullptr)
		m_holderName.clear();
	else if (m_holderName.isEmpty())
	{
		m_holderName = holder->getTemplateName();
		m_holderSince = now;
	}
	else if (m_holderName != holder->getTemplateName())
		m_holderName = holder->getTemplateName();
	// the late game pressure builds more war factories even where the early ones are off
	const Bool pressureOn = pressure.factoriesWanted > ((now >= third) ? 3 : 2);
	if (now < second)
		return record( FG_EARLY );
	if ((partOff( AI_PART_FACTORIES ) && !rich && !pressureOn) || paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, now ).lateMaxUnits != 0)
		return record( FG_OFF );
	if (graceLeft() > GRACE_ARMY_LEAD + GRACE_FACTORY_LEAD)
		return record( FG_GRACE );
	Bool fromOwn = FALSE;
	const ThingTemplate *t = findConstructable( KINDOF_FS_WARFACTORY );
	if (t == nullptr)
	{
		// the dozers' build buttons offer none (command set, science or prerequisite); an own war factory still names the template
		t = findOwnTemplate( KINDOF_FS_WARFACTORY );
		fromOwn = (t != nullptr);
	}
	Bool fromList = FALSE;
	if (t == nullptr)
	{
		// no own war factory either: the build list of the faction still names one the player may build
		t = findListTemplate( KINDOF_FS_WARFACTORY );
		fromList = (t != nullptr);
	}
	if (t == nullptr)
	{
		++m_factoryGate[ explainNoTemplate( KINDOF_FS_WARFACTORY, &m_blockedName ) ];
		return record( FG_NO_TEMPLATE );
	}
	const Int have = countOwnOrPlanned( t );
	m_factoryLastHave = have;
	// no war factory at all: the classic list builds the first one only while it still has an entry for it
	if (have == 0 && buildListHas( t ))
		return record( FG_HAVE_ZERO );
	if (have >= wanted)
		return record( FG_HAVE_ENOUGH );
	if (baseUnderThreat())
		return record( FG_THREAT );
	Bool stuck = FALSE;
	if (holder != nullptr)
	{
		// An open priority build is waiting for its site, a dozer or the classic AI's timer. Only while it waits for
		// money may it hold the factories back: freeMoney() already deducts its price, so enough free money means it is stuck.
		if (now - m_holderSince < FACTORY_PENDING_PATIENCE)
			return record( FG_PENDING );
		stuck = TRUE;
	}
	// updateLateGame runs immediately after and spends free money from LATE_PRODUCE_MONEY on,
	// so the factory threshold must not sit above it (otherwise unit purchases drain the account first).
	const Int cost = t->calcCostToBuild( m_player );
	// Under the late pressure the price alone is enough: once queued, the factory is a priority build and baseReserve keeps its
	// money back from the classic layer too, so the margin only delays the order while the account stays low.
	const Int minMoney = std::min( pressureOn ? cost : cost + FACTORY_KEEP_MONEY, scaledMoney( LATE_PRODUCE_MONEY ) );
	if (free < minMoney)
	{
		// Under the late pressure the factory comes before further purchases: keep the money back, or the units and upgrades
		// of updateLateGame (from LATE_PRODUCE_MONEY on) spend it down again before it reaches the price.
		if (pressureOn)
			m_factoryReserve = minMoney;
		return record( FG_MONEY );
	}
	if (queueBaseBuilding( t ))
	{
		++m_economyOrders;
		noteSpend( SPEND_FACTORY, cost );
		char line[224];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason {}", now, m_player->getPlayerIndex(), t->getName().str(), have, wanted, 0.0f, "unit_production");
		GameEngine_RunnerLog( line );
		if (stuck)
			++m_factoryGate[FG_STUCK];
		if (fromOwn)
			++m_factoryGate[FG_OWN_TEMPLATE];
		if (fromList)
			++m_factoryGate[FG_LIST_TEMPLATE];
		return record( FG_QUEUED );
	}
	record( FG_NO_SITE );
}

// ------------------------------------------------------------------------------------------------
// Sustainable economy
// ------------------------------------------------------------------------------------------------

// Remaining value of the supply depots the AI is harvesting: depots (SupplyWarehouseDockUpdate)
// within SUPPLY_NEAR_RADIUS of own supply centers. centers = number of own centers, depots (optional)
// = number of those depots that still hold something.
Real AICommanderPlayer::supplyReserve( Int *centers, Int *depots ) const
{
	static const NameKeyType key_warehouseUpdate = NAMEKEY( "SupplyWarehouseDockUpdate" );	// as in AIPlayer::findSupplyCenter
	std::vector<Coord3D> own;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && isEconomyKind( obj->getTemplate(), KINDOF_FS_SUPPLY_CENTER ))
			own.push_back( *obj->getPosition() );
	}
	*centers = static_cast<Int>(own.size());
	if (depots)
		*depots = 0;
	if (own.empty())
		return 0.0f;
	Real radiusSqr = SUPPLY_NEAR_RADIUS * SUPPLY_NEAR_RADIUS;
	Real reserve = 0.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_SUPPLY_SOURCE ) || obj->isEffectivelyDead())
			continue;
		SupplyWarehouseDockUpdate *warehouse = static_cast<SupplyWarehouseDockUpdate *>( obj->findUpdateModule( key_warehouseUpdate ) );
		if (warehouse == nullptr)
			continue;
		for (size_t i = 0; i < own.size(); ++i)
		{
			if (distSqr2D( obj->getPosition(), &own[i] ) <= radiusSqr)
			{
				reserve += static_cast<Real>(warehouse->getBoxesStored() * TheGlobalData->m_baseValuePerSupplyBox);
				if (depots && warehouse->getBoxesStored() > 0)
					++*depots;
				break;
			}
		}
	}
	return reserve;
}

// Buildable building of one kind from the build commands of an own dozer (button order, first
// dozer in the object list); only what the player may build given the prerequisites.
const ThingTemplate *AICommanderPlayer::findConstructable( KindOfType kind ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_DOZER ))
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT)
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (t == nullptr || !isEconomyKind( t, kind ) || t->getBuildable() == BSTATUS_NO)
				continue;
			for (size_t s = 0; s < button->getScienceVec().size(); ++s)
			{
				if (!m_player->hasScience( button->getScienceVec()[s] ))
				{
					t = nullptr;
					break;
				}
			}
			if (t && m_player->canBuild( t ))
				return t;
		}
	}
	return nullptr;
}

// Own buildings of this template (including under construction) plus build list entries not yet started.
Int AICommanderPlayer::countOwnOrPlanned( const ThingTemplate *t ) const
{
	Int count = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && obj->getTemplate()->isEquivalentTo( t ))
			++count;
	}
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (info->getTemplateName() == t->getName() && TheGameLogic->findObjectByID( info->getObjectID() ) == nullptr && info->isPriorityBuild()
			&& info->isBuildable())
			++count;
	}
	return count;
}

// Building site near the base: rings around the base center, starting on the side facing away
// from the enemy, fixed angle steps; the first legal site wins. Adds it to the classic AI's build
// list as a priority build (like AIPlayer::buildBySupplies); its dozer then builds it.
Bool AICommanderPlayer::queueBaseBuilding( const ThingTemplate *t, Coord3D *site )
{
	if (!m_baseCenterSet || t == nullptr)
		return FALSE;
	Real away = 0.0f;
	if (m_currentEnemy)
	{
		Coord3D enemyPos;
		ObjectID id = INVALID_ID;
		if (findObjective( m_currentEnemy, m_baseCenter, &enemyPos, &id ))
			away = LogicMath::atan2f( m_baseCenter.y - enemyPos.y, m_baseCenter.x - enemyPos.x );
	}
	Real angle = t->getPlacementViewAngle();
	const Real rings[] = { 0.5f, 0.8f, 1.0f, 1.25f, 1.55f, 1.85f };
	const Int STEPS = 16;
	for (size_t r = 0; r < sizeof( rings ) / sizeof( rings[0] ); ++r)
	{
		Real radius = m_baseRadius * rings[r] + 60.0f;
		for (Int k = 0; k < STEPS; ++k)
		{
			// alternate left and right of the direction facing away
			Int step = (k + 1) / 2;
			Real dir = away + ((k % 2) ? 1.0f : -1.0f) * static_cast<Real>(step) * (2.0f * PI / STEPS);
			Coord3D pos = m_baseCenter;
			pos.x += LogicMath::cosf( dir ) * radius;
			pos.y += LogicMath::sinf( dir ) * radius;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
			LegalBuildCode code = TheBuildAssistant->isLocationLegalToBuild( &pos, t, angle,
				BuildAssistant::CLEAR_PATH | BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP, nullptr, m_player );
			if (code != LegalBuildCode::LBC_OK)
				continue;
			TheTerrainVisual->removeAllBibs();	// isLocationLegalToBuild leaves build footprint feedback behind (as in AIPlayer)
			pos.z = 0.0f;	// build list positions are relative to the ground
			const BuildListInfo *headBefore = m_player->getBuildList();
			m_player->addToPriorityBuildList( t->getName(), &pos, angle );
			noteOwnOrder( headBefore );
			m_buildDelay = 0;
			if (site)
				*site = pos;
			return TRUE;
		}
	}
	TheTerrainVisual->removeAllBibs();
	return FALSE;
}

// Gather rate of the own depots (money per minute, measured over a minute; a new depot raises the
// reserve and only restarts the measurement) and the minutes until they run dry.
Real AICommanderPlayer::forecastSupplies( Real reserve, UnsignedInt now )
{
	if (m_reserveMarkFrame == 0 || reserve > m_reserveMark)
	{
		m_reserveMark = reserve;
		m_reserveMarkFrame = now;
	}
	else if (now - m_reserveMarkFrame >= RATE_WINDOW)
	{
		const Real sample = (m_reserveMark - reserve) * static_cast<Real>(60 * LOGICFRAMES_PER_SECOND) / static_cast<Real>(now - m_reserveMarkFrame);
		m_gatherRate = (m_gatherRate > 0.0f) ? 0.5f * (m_gatherRate + sample) : sample;
		m_reserveMark = reserve;
		m_reserveMarkFrame = now;
	}
	if (m_gatherRate < 1.0f)
		return NO_FORECAST;
	return std::min( NO_FORECAST, reserve / m_gatherRate );
}

// Hacker template: that of an own hacker, otherwise the first one an own factory can build.
const ThingTemplate *AICommanderPlayer::findHackerTemplate( void ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && isHackerObject( obj ))
			return obj->getTemplate();
	}
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead())
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button && button->getCommandType() == GUI_COMMAND_UNIT_BUILD && button->getThingTemplate()
				&& isHackerTemplate( button->getThingTemplate() ))
				return button->getThingTemplate();
		}
	}
	return nullptr;
}

// China: build hackers up to the target and put idle hackers to work: into the own internet center
// while there is room, otherwise hack the internet on the spot (hackers beyond the center's slots
// are the free ones outside).
Int AICommanderPlayer::manageHackers( Int wanted )
{
	Int hackers = 0;
	AIGroup *hackGroup = nullptr;
	std::vector<Object *> idle;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !isHackerObject( obj ))
			continue;
		++hackers;
		if (!obj->isContained() && obj->getAIUpdateInterface() && obj->getAIUpdateInterface()->isIdle())
			idle.push_back( obj );
		// Hackers stay at work: the classic AI must not pull them into combat teams.
		if (obj->getAIUpdateInterface())
			obj->getAIUpdateInterface()->setIsRecruitable( FALSE );
	}
	if (!idle.empty())
	{
		// internet center with free slots (first in the object list)
		Object *center = nullptr;
		Int freeSlots = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj && center == nullptr; obj = obj->getNextObject())
		{
			if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !isEconomyKind( obj->getTemplate(), KINDOF_FS_INTERNET_CENTER )
				|| obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ))
				continue;
			ContainModuleInterface *contain = obj->getContain();
			if (contain && contain->getContainMax() > 0 && static_cast<Int>(contain->getContainCount()) < contain->getContainMax())
			{
				center = obj;
				freeSlots = contain->getContainMax() - static_cast<Int>(contain->getContainCount());
			}
		}
		AIGroup *enterGroup = nullptr;
		for (size_t i = 0; i < idle.size(); ++i)
		{
			if (center && freeSlots > 0)
			{
				addToGroup( &enterGroup, idle[i] );
				--freeSlots;
			}
			else
				addToGroup( &hackGroup, idle[i] );
		}
		if (enterGroup)
			enterGroup->groupEnter( center, CMD_FROM_AI );
		if (hackGroup)
			hackGroup->groupHackInternet( CMD_FROM_AI );
	}
	if (hackers >= wanted)
		return hackers;

	if (hackers >= wanted)
		return hackers;
	queueEconomyUnit( isHackerTemplate, "hacker", hackers, wanted );
	return hackers;
}

// Supply trucks: the classic AI builds its gatherers through the scripts; this only tops up when
// fewer are left than the depots in reach justify (destroyed trucks, new depots).
Int AICommanderPlayer::manageSupplyTrucks( Int centers, Int depots )
{
	Int trucks = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && obj->isKindOf( KINDOF_HARVESTER ))
			++trucks;
	}
	Int wanted = 0;
	if (centers > 0 && depots > 0)
	{
		wanted = std::min( TRUCKS_PER_CENTER * centers, TRUCKS_PER_DEPOT * depots + 1 );
		if (trucks < wanted)
			queueEconomyUnit( isHarvesterTemplate, "harvester", trucks, wanted );
	}
	return trucks;
}

// Queue units the match function accepts in idle factories (first in object order that can build
// them), until have + ordered reaches wanted; stops when the money would fall below ECONOMY_KEEP_MONEY.
Int AICommanderPlayer::queueEconomyUnit( Bool (*match)( const ThingTemplate * ), const char *what, Int have, Int wanted )
{
	Int ordered = 0;
	for (Object *factory = TheGameLogic->getFirstObject(); factory && have + ordered < wanted; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead())
			continue;
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		if (pu == nullptr || pu->getProductionCount() > 0)
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		Int money = static_cast<Int>(m_player->getMoney()->countMoney());
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD)
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (t == nullptr || !match( t ) || !isButtonAllowed( button, factory ))
				continue;
			if (money - t->calcCostToBuild( m_player ) < ECONOMY_KEEP_MONEY + m_unitReserve)
				return ordered;
			if (TheBuildAssistant->canMakeUnit( factory, t ) != CanMakeType::CANMAKE_OK)
				continue;
			if (pu->queueCreateUnit( t, pu->requestUniqueUnitID() ))
			{
				++ordered;
				++m_economyOrders;
				char line[192];
				WWFormat::Into(line, "AIECONOMY {:d} player {:d} {} {} have {:d} target {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(), what, t->getName().str(), have + ordered - 1, wanted);
				GameEngine_RunnerLog( line );
			}
			break;
		}
	}
	return ordered;
}

// "Capture building" button of a unit (its command set); allowed is set if the AI may already
// use it (otherwise the upgrade is usually missing).
const CommandButton *AICommanderPlayer::findCaptureButton( Object *unit, Bool *allowed ) const
{
	*allowed = FALSE;
	const CommandSet *set = TheControlBar->findCommandSet( unit->getCommandSetString() );
	if (set == nullptr)
		return nullptr;
	for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
	{
		const CommandButton *button = set->getCommandButton( j );
		if (button == nullptr || button->getCommandType() != GUI_COMMAND_SPECIAL_POWER || button->getSpecialPowerTemplate() == nullptr)
			continue;
		if (button->getSpecialPowerTemplate()->getSpecialPowerType() != SPECIAL_INFANTRY_CAPTURE_BUILDING)
			continue;
		*allowed = isButtonAllowed( button, unit );
		return button;
	}
	return nullptr;
}

// Capture tech buildings: oil derricks and other tech buildings near the base that belong to no
// alliance and are unguarded are captured by an idle own infantry unit. If the upgrade is missing,
// the AI buys it. One mission at a time.
void AICommanderPlayer::updateTechCapture( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	const Bool growth = !partOff( AI_PART_GROWTH );
	if (now < (growth ? CAPTURE_START : CAPTURE_START_SLOW) || !m_baseCenterSet)
		return;

	if (m_captureTarget != INVALID_ID)
	{
		Object *target = TheGameLogic->findObjectByID( m_captureTarget );
		Object *unit = findOwnUnit( m_captureUnit );
		const char *result = nullptr;
		if (target && target->getControllingPlayer() == m_player)
		{
			result = "captured";
			++m_captures;
		}
		else if (target == nullptr || target->isEffectivelyDead())
			result = "target_gone";
		else if (unit == nullptr)
			result = "unit_gone";
		else if (now - m_captureFrame > CAPTURE_TIMEOUT)
			result = "time";
		if (result == nullptr)
			return;
		if (unit && unit->getAIUpdateInterface())
			unit->getAIUpdateInterface()->setIsRecruitable( TRUE );
		char line[192];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} tech_end {} duration {:d}", now, m_player->getPlayerIndex(), result, (now - m_captureFrame) / LOGICFRAMES_PER_SECOND);
		GameEngine_RunnerLog( line );
		m_captureTarget = INVALID_ID;
		m_captureUnit = INVALID_ID;
		return;
	}

	// Target: a free, unguarded tech building in range -- those that pay money (oil derricks: an
	// AutoDepositUpdate module) first, then the nearest.
	static const NameKeyType key_autoDeposit = NAMEKEY( "AutoDepositUpdate" );
	Object *target = nullptr;
	Real targetDist = 0.0f;
	Bool targetPays = FALSE;
	const Real range = growth ? CAPTURE_RANGE : CAPTURE_RANGE_SLOW;
	Real rangeSqr = range * range;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_TECH_BUILDING ) || !obj->isKindOf( KINDOF_CAPTURABLE ) || obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == m_player || (owner && owner->getDefaultTeam() && m_player->getRelationship( owner->getDefaultTeam() ) != NEUTRAL))
			continue;	// own, allied or enemy building
		Real d = distSqr2D( obj->getPosition(), &m_baseCenter );
		if (d > rangeSqr)
			continue;
		const Bool pays = growth && obj->findUpdateModule( key_autoDeposit ) != nullptr;
		if (target && ((targetPays && !pays) || (pays == targetPays && d >= targetDist)))
			continue;
		if (enemyStrengthNear( m_player, obj->getPosition(), CAPTURE_SAFE_RADIUS, nullptr ) >= CAPTURE_SAFE_THREAT)
			continue;
		target = obj;
		targetDist = d;
		targetPays = pays;
	}
	if (target == nullptr)
		return;

	// Unit: the nearest idle own infantry with an allowed capture button.
	Object *unit = nullptr;
	const CommandButton *unitButton = nullptr;
	const UpgradeTemplate *missing = nullptr;
	Real unitDist = 0.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_INFANTRY ) || !isHelperCandidate( obj ))
			continue;
		if (!obj->getAIUpdateInterface()->isIdle())
			continue;
		Bool allowed = FALSE;
		const CommandButton *button = findCaptureButton( obj, &allowed );
		if (button == nullptr)
			continue;
		if (!allowed)
		{
			if (missing == nullptr && button->getUpgradeTemplate() && BitTest( button->getOptions(), NEED_UPGRADE ))
				missing = button->getUpgradeTemplate();
			continue;
		}
		Real d = distSqr2D( obj->getPosition(), target->getPosition() );
		if (unit && d >= unitDist)
			continue;
		unit = obj;
		unitButton = button;
		unitDist = d;
	}
	if (unit == nullptr)
	{
		// "Capture building" upgrade missing: buy it if there is money (AIPlayer::buildUpgrade, as the scripts do).
		if (missing && missing->getUpgradeType() == UPGRADE_TYPE_PLAYER && !m_player->hasUpgradeComplete( missing )
			&& !m_player->hasUpgradeInProduction( missing )
			&& static_cast<Int>(m_player->getMoney()->countMoney()) >= missing->calcCostToBuild( m_player ) + ECONOMY_KEEP_MONEY)
		{
			buildUpgrade( missing->getUpgradeName() );
			if (m_player->hasUpgradeInProduction( missing ))
			{
				char line[192];
				WWFormat::Into(line, "AIECONOMY {:d} player {:d} tech_upgrade {}", now, m_player->getPlayerIndex(), missing->getUpgradeName().str());
				GameEngine_RunnerLog( line );
			}
		}
		return;
	}
	unit->getAIUpdateInterface()->setIsRecruitable( FALSE );
	unit->doCommandButtonAtObject( unitButton, target, CMD_FROM_AI );
	m_captureUnit = unit->getID();
	m_captureTarget = target->getID();
	m_captureFrame = now;
	char line[224];
	WWFormat::Into(line, "AIECONOMY {:d} player {:d} tech {} unit {} pos {:.0f} {:.0f}", now, m_player->getPlayerIndex(), target->getTemplate()->getName().str(), unit->getTemplate()->getName().str(), target->getPosition()->x, target->getPosition()->y);
	GameEngine_RunnerLog( line );
}

// Sustainable economy: supply depots run dry; after that, money only comes from new depots,
// permanent income (USA drop zone, GLA black market, China hackers and internet center) and tech
// buildings. The command layer measures the remaining value of its depots and changes course in time:
//   - from ECONOMY_START with the remainder below EXPAND_RESERVE: another supply center at the
//     nearest rich depot (AIPlayer::buildBySupplies as the scripts do; the classic AI assigns
//     harvesters), at most every EXPAND_INTERVAL;
//   - from ECONOMY_START with the remainder below PERMANENT_RESERVE, at the latest from
//     PERMANENT_START: permanent income, whatever the faction's dozer can build; more of it below
//     DEPLETED_RESERVE. These builds go into the build list as priority builds without a money
//     check; until they are started, the late game logic holds back their money.
// Budget: the classic AI's base comes first. It builds one building of its build list at a time and
// takes priority builds first, so every extra building of the command layer delays its factories
// and defences, and every extra purchase may leave it without the money for the next one.
// The skirmish scripts build the base by marking build list entries as priority builds
// (buildSpecificAIBuilding); the command layer's own priority builds are economy buildings.
// baseReserve = cost of the next missing base building: the first unstarted priority build that is
// not an economy building, else the first missing automatic entry. The extra programs (growth,
// raids, late army, hackers) spend only what is left. 0 with -aiOff haushalt.
Int AICommanderPlayer::baseReserve( void ) const
{
	if (partOff( AI_PART_BUDGET ))
		return 0;
	Int automatic = 0;
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		const Object *built = TheGameLogic->findObjectByID( info->getObjectID() );
		if (built && !built->isEffectivelyDead())
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t == nullptr || !m_player->canBuild( t ))	// not yet allowed (prerequisites): would block everything
			continue;
		if (TheGameLogic->getSuperweaponRestriction() > 0 && !m_player->canBuildMoreOfType( t ))
			continue;	// a further superweapon under the limit is never built
		if (info->isPriorityBuild())
		{
			if (!info->isBuildable())
				continue;	// used up: built once, the building is gone
			if (!isEconomyKind( t, KINDOF_FS_SUPPLY_CENTER ) && !isEconomyKind( t, KINDOF_FS_SUPPLY_DROPZONE )
				&& !isEconomyKind( t, KINDOF_FS_BLACK_MARKET ) && !isEconomyKind( t, KINDOF_FS_INTERNET_CENTER ))
				return t->calcCostToBuild( m_player );
		}
		else if (automatic == 0 && info->isAutomaticBuild() && info->isBuildable())
			automatic = t->calcCostToBuild( m_player );
	}
	return automatic;
}

Int AICommanderPlayer::freeMoney( void ) const
{
	return static_cast<Int>( m_player->getMoney()->countMoney() ) - baseReserve() - m_factoryReserve
		- ((m_superweaponFundFree || m_superweaponOpenFrame != 0) ? 0 : m_superweaponFund)	// an open order already is the baseReserve
		- ((m_airOpenFrame != 0) ? 0 : airReserve());
}

// Money the classic layer's team purchases leave alone (AISkirmishPlayer::startTraining): under the late pressure the price of the
// war factory while it waits for money, and the price of any open priority build (war factory once ordered, economy building)
// until it is started. The classic layer buys without looking at freeMoney(), so without this it spends the whole income and
// neither reaches its price.
Int AICommanderPlayer::classicReserve( void ) const
{
	const Int funds = (m_superweaponFundFree ? 0 : m_superweaponFund) + airReserve();
	if (m_factoryReserve > 0)
		return std::max( m_factoryReserve, funds );
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt third = (cashClass() == CashClass::RICH) ? RICH_FACTORY_THIRD : FACTORY_THIRD_START;
	if (latePressure().factoriesWanted <= ((now >= third) ? 3 : 2))
		return funds;
	const BuildListInfo *holder = growthBuildHolder();
	if (holder == nullptr)
		return funds;
	// a fund that has just begun must not open the way to the price of the waiting build
	const ThingTemplate *t = TheThingFactory->findTemplate( holder->getTemplateName() );
	return t ? std::max( funds, t->calcCostToBuild( m_player ) ) : funds;
}

// A priority build (the classic AI's next base building or an own economy building) is planned but
// not yet started. With the budget, growth adds no further one then, so the classic AI's own list
// is not pushed back by a queue of extra buildings.
const BuildListInfo *AICommanderPlayer::growthBuildHolder( void ) const
{
	if (partOff( AI_PART_BUDGET ))
		return nullptr;
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
			continue;	// a used-up entry (built once, building gone) is no open order
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t == nullptr || !m_player->canBuild( t ))
			continue;	// prerequisites missing: classic AI and baseReserve skip this entry too
		if (TheGameLogic->getSuperweaponRestriction() > 0 && !m_player->canBuildMoreOfType( t ))
			continue;	// a further superweapon under the limit is never built
		return info;
	}
	return nullptr;
}

Bool AICommanderPlayer::growthBuildPending( void ) const
{
	return growthBuildHolder() != nullptr;
}

// Template of an own building of this kind that the player may build again; the fallback where no dozer button offers one.
const ThingTemplate *AICommanderPlayer::findOwnTemplate( KindOfType kind ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_STRUCTURE ))
			continue;
		const ThingTemplate *t = obj->getTemplate();
		if (isEconomyKind( t, kind ) && t->getBuildable() != BSTATUS_NO && m_player->canBuild( t ))
			return t;
	}
	return nullptr;
}

// Template of a build list entry of this kind that the player may build now; the fallback where neither a dozer button nor an own
// building names one.
const ThingTemplate *AICommanderPlayer::findListTemplate( KindOfType kind ) const
{
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t != nullptr && isEconomyKind( t, kind ) && t->getBuildable() != BSTATUS_NO && m_player->canBuild( t ))
			return t;
	}
	return nullptr;
}

// Why findConstructable finds no template of this kind: no dozer, no build button of the kind, or a button whose science or
// prerequisites are missing (blocked = its template). Measurement for the -aiStats line AIFACTORY.
AICommanderPlayer::FactoryGate AICommanderPlayer::explainNoTemplate( KindOfType kind, AsciiString *blocked ) const
{
	Bool dozer = FALSE;
	blocked->clear();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_DOZER ))
			continue;
		dozer = TRUE;
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT)
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (t != nullptr && isEconomyKind( t, kind ) && t->getBuildable() != BSTATUS_NO)
			{
				*blocked = t->getName();
				return FG_NT_PREREQ;
			}
		}
	}
	return dozer ? FG_NT_NO_BUTTON : FG_NT_NO_DOZER;
}

// An entry of the build list for this template that has no building yet and may still be built.
Bool AICommanderPlayer::buildListHas( const ThingTemplate *t ) const
{
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (info->getTemplateName() == t->getName() && info->isBuildable() && TheGameLogic->findObjectByID( info->getObjectID() ) == nullptr)
			return TRUE;
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
// Energy
// ------------------------------------------------------------------------------------------------

// Energy of the finished buildings plus what is ordered or under construction (positive: produces).
// A consumer that waits is judged without its own open order, or its use would be deducted twice.
Int AICommanderPlayer::energyBalance( const ThingTemplate *waiting ) const
{
	std::vector<Int> pending;
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (info->getTemplateName().isEmpty())
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t == nullptr)
			continue;
		const Object *bldg = TheGameLogic->findObjectByID( info->getObjectID() );
		if (bldg == nullptr)
		{
			// an order the classic AI has not started yet
			if (info->isPriorityBuild() && info->isBuildable())
			{
				if (waiting != nullptr && t == waiting)
					waiting = nullptr;
				else
					pending.push_back( t->getEnergyProduction() );
			}
		}
		else if (bldg->getControllingPlayer() == m_player && bldg->getStatusBits().test( OBJECT_STATUS_UNDER_CONSTRUCTION ))
			pending.push_back( t->getEnergyProduction() );
	}
	const Energy *energy = m_player->getEnergy();
	return AIEconomy::energyAfter( energy->getProduction(), energy->getConsumption(), pending.empty() ? nullptr : &pending[0],
		static_cast<Int>( pending.size() ) );
}

// The power plant the dozers can build; the lookup walks the objects and command sets, so it is kept for a few seconds.
const ThingTemplate *AICommanderPlayer::findPowerPlant( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_powerPlantFrame == 0 || now - m_powerPlantFrame >= 5 * LOGICFRAMES_PER_SECOND)
	{
		m_powerPlantFrame = now;
		m_powerPlant = findConstructable( KINDOF_FS_POWER );
		if (m_powerPlant && (m_powerPlant->isKindOf( KINDOF_CASH_GENERATOR ) || m_powerPlant->getEnergyProduction() <= 0))
			m_powerPlant = nullptr;
	}
	return m_powerPlant;
}

// May this building be ordered now? A consumer only if the energy still suffices afterwards. Without a power plant the
// side can build there is nothing to wait for.
Bool AICommanderPlayer::energyAllows( const ThingTemplate *t )
{
	if (partOff( AI_PART_ENERGY ) || t == nullptr || t->getEnergyProduction() >= 0 || findPowerPlant() == nullptr)
		return TRUE;
	return AIEconomy::energyAllows( energyBalance( partOff( AI_PART_POWER_NEED ) ? nullptr : t ), t->getEnergyProduction() );
}

// A power plant is ordered (at the head of the build list) when the balance, with everything ordered, falls below the yield
// of half a plant: the plant stands before the consumer that would have tipped it. For a waiting consumer the plants go
// up to its use, one at a time, so that a big consumer does not tie up the money of several plants at once.
void AICommanderPlayer::updateEnergy( const ThingTemplate *waiting )
{
	if (partOff( AI_PART_ENERGY ) || !m_baseCenterSet)
		return;
	const ThingTemplate *plant = findPowerPlant();
	if (plant == nullptr)
		return;
	if (partOff( AI_PART_POWER_NEED ))
		waiting = nullptr;
	if (waiting != nullptr && powerPlantOrdered())
		return;
	const Int balance = energyBalance( waiting );
	const Int margin = AIEconomy::targetBalance( plant->getEnergyProduction() / 2, waiting ? waiting->getEnergyProduction() : 0 );
	if (AIEconomy::powerPlantsNeeded( balance, margin, plant->getEnergyProduction() ) == 0)
		return;
	if (queueBaseBuilding( plant ))
	{
		++m_economyOrders;
		char line[224];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason {}", TheGameLogic->getFrame(),
			m_player->getPlayerIndex(), plant->getName().str(), balance, margin, 0.0f, "power");
		GameEngine_RunnerLog( line );
	}
}

// An own power plant is ordered and not started yet.
Bool AICommanderPlayer::powerPlantOrdered( void ) const
{
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t != nullptr && t->isKindOf( KINDOF_FS_POWER ) && !t->isKindOf( KINDOF_CASH_GENERATOR ) && t->getEnergyProduction() > 0)
			return TRUE;
	}
	return FALSE;
}

// The classic AI picked a building from its list: a consumer waits while the energy does not suffice, the power plant is
// ordered meanwhile.
Bool AICommanderPlayer::allowBaseBuilding( const ThingTemplate *t )
{
	if (energyAllows( t ))
		return TRUE;
	updateEnergy( t );
	logPowerBlock( t );
	return FALSE;
}

// The same while the classic AI walks its list: the waiting consumer is passed over, the rest of the list goes on.
Bool AICommanderPlayer::skipsBuildListEntry( const ThingTemplate *t )
{
	return !partOff( AI_PART_POWER_NEED ) && !allowBaseBuilding( t );
}

// One line per building and 10 s, so the log shows how long each one waited.
void AICommanderPlayer::logPowerBlock( const ThingTemplate *t )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	std::vector<PowerBlock>::iterator it = m_powerBlocks.begin();
	while (it != m_powerBlocks.end() && it->thing != t)
		++it;
	if (it == m_powerBlocks.end())
		it = m_powerBlocks.insert( it, PowerBlock{ t, 0 } );
	if (now < it->nextLog)
		return;
	it->nextLog = now + 10 * LOGICFRAMES_PER_SECOND;
	char line[224];
	WWFormat::Into(line, "AIECONOMY {:d} player {:d} blocked {} balance {:d} reason {}", now, m_player->getPlayerIndex(), t->getName().str(),
		energyBalance( partOff( AI_PART_POWER_NEED ) ? nullptr : t ), "power");
	GameEngine_RunnerLog( line );
}

// ------------------------------------------------------------------------------------------------
// Workers, headquarters, guarding the workers
// ------------------------------------------------------------------------------------------------
namespace
{
	constexpr UnsignedInt WORKER_CHECK				= LOGICFRAMES_PER_SECOND;				///< worker count check
	constexpr UnsignedInt PARALLEL_CHECK			= 2 * LOGICFRAMES_PER_SECOND;		///< second building start while the classic loop waits
	constexpr UnsignedInt WORKER_LOG					= 30 * LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt GUARD_CHECK					= LOGICFRAMES_PER_SECOND;
	constexpr UnsignedInt HQ_SITE_PATIENCE		= 10 * LOGICFRAMES_PER_SECOND;	///< the old site may be unsafe this long, then a new one is searched
	constexpr Int WORKER_MIN									= 2;
	constexpr Int WORKER_CAP									= 4;
	constexpr Int WORKER_CAP_CHEAP						= 5;						///< workers that cost less than WORKER_CHEAP_COST (GLA)
	constexpr Int WORKER_CHEAP_COST						= 500;
	constexpr Real WORKER_INCOME_STEP					= 5000.0f;			///< one more worker per this much income per minute
	constexpr Real GUARD_DEFENDER_REACH				= 1500.0f;			///< defenders this close to the attacked worker answer
	constexpr Int GUARD_MAX_DEFENDERS					= 6;
	constexpr Real FAR_SITE_FACTOR						= 1.2f;					///< sites beyond this many base radii count as outlying
}

// Living workers and dozers, the ones in production, and one without a task.
Int AICommanderPlayer::countWorkers( Int *queued, Object **idle ) const
{
	Int have = 0, waiting = 0;
	Object *free = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead())
			continue;
		if (obj->isKindOf( KINDOF_DOZER ) && obj->getAIUpdateInterface() != nullptr)
		{
			++have;
			DozerAIInterface *dozerAI = obj->getAIUpdateInterface()->getDozerAIInterface();
			if (free == nullptr && dozerAI != nullptr && !dozerAI->isAnyTaskPending() && !obj->isContained())
				free = obj;
		}
		else if (obj->isKindOf( KINDOF_STRUCTURE ))
		{
			ProductionUpdateInterface *pu = obj->getProductionUpdateInterface();
			if (pu == nullptr)
				continue;
			for (const ProductionEntry *e = pu->firstProduction(); e; e = pu->nextProduction( e ))
			{
				// an upgrade entry holds its upgrade template in the same field
				if (e->getProductionType() == PRODUCTION_UNIT && e->getProductionObject() != nullptr && e->getProductionObject()->isKindOf( KINDOF_DOZER ))
					++waiting;
			}
		}
	}
	if (queued)
		*queued = waiting;
	if (idle)
		*idle = free;
	return have;
}

// Target number of workers: two, three after a rich start; a cheap worker (GLA) may go up to five. More income, more workers.
Int AICommanderPlayer::wantedWorkers( void ) const
{
	if (getAIDifficulty() != DIFFICULTY_HARD)
		return WORKER_MIN;
	Int cost = 1000;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_DOZER ) && !obj->isEffectivelyDead())
		{
			cost = obj->getTemplate()->calcCostToBuild( m_player );
			break;
		}
	}
	const Bool cheap = cost < WORKER_CHEAP_COST;
	Int wanted = WORKER_MIN;
	if (cashClass() == CashClass::RICH)
		wanted = cheap ? WORKER_CAP_CHEAP : 3;
	else if (cheap)
		wanted = 3;
	wanted += static_cast<Int>( m_gatherRate / WORKER_INCOME_STEP );
	return std::min( wanted, cheap ? WORKER_CAP_CHEAP : WORKER_CAP );
}

// Orders one worker where it is needed: in any own producing building (also those not in the build list, the GLA supply
// stash), the one nearest to the next open build, an idle one first.
Bool AICommanderPlayer::orderWorker( const char *why )
{
	Coord3D target = m_baseCenter;
	if (const BuildListInfo *open = growthBuildHolder())
		target = *open->getLocation();
	Object *bestFactory = nullptr;
	const ThingTemplate *bestTemplate = nullptr;
	Bool bestIdle = FALSE;
	Real bestDist = 0.0f;
	const Bool canBuildUnits = m_player->getCanBuildUnits();
	m_player->setCanBuildUnits( TRUE );
	for (Object *factory = TheGameLogic->getFirstObject(); factory; factory = factory->getNextObject())
	{
		if (factory->getControllingPlayer() != m_player || !factory->isKindOf( KINDOF_STRUCTURE ) || factory->isEffectivelyDead()
			|| factory->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || factory->testStatus( OBJECT_STATUS_SOLD ))
			continue;
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		if (pu == nullptr)
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
		if (set == nullptr)
			continue;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			if (button == nullptr || button->getCommandType() != GUI_COMMAND_UNIT_BUILD || button->getThingTemplate() == nullptr
				|| !button->getThingTemplate()->isKindOf( KINDOF_DOZER ))
				continue;
			const ThingTemplate *t = button->getThingTemplate();
			if (TheBuildAssistant->canMakeUnit( factory, t ) != CanMakeType::CANMAKE_OK)
				continue;
			const Bool idle = pu->getProductionCount() == 0;
			const Real d = distSqr2D( factory->getPosition(), &target );
			if (bestFactory == nullptr || (idle && !bestIdle) || (idle == bestIdle && d < bestDist))
			{
				bestFactory = factory;
				bestTemplate = t;
				bestIdle = idle;
				bestDist = d;
			}
			break;
		}
	}
	Bool ordered = FALSE;
	if (bestFactory != nullptr)
	{
		ProductionUpdateInterface *pu = bestFactory->getProductionUpdateInterface();
		ordered = pu->queueCreateUnit( bestTemplate, pu->requestUniqueUnitID() );
	}
	m_player->setCanBuildUnits( canBuildUnits );
	if (ordered)
	{
		++m_workersOrdered;
		noteSpend( SPEND_WORKER, bestTemplate->calcCostToBuild( m_player ) );
		char line[224];
		WWFormat::Into(line, "AIWORKERS {:d} player {:d} order {} at {} reason {} ordered {:d} lost {:d}", TheGameLogic->getFrame(), m_player->getPlayerIndex(),
			bestTemplate->getName().str(), bestFactory->getTemplate()->getName().str(), why, m_workersOrdered, m_workersLost);
		GameEngine_RunnerLog( line );
	}
	return ordered;
}

// The first open priority build (the command center first) starts at once with an idle worker while the classic loop
// still waits for its timer, so several workers build side by side.
void AICommanderPlayer::startParallelBuild( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_readyToBuildStructure || now < m_nextParallelFrame || !m_player->getCanBuildBase())
		return;
	m_nextParallelFrame = now + PARALLEL_CHECK;
	Object *idle = nullptr;
	countWorkers( nullptr, &idle );
	if (idle == nullptr)
		return;
	BuildListInfo *info = const_cast<BuildListInfo *>( growthBuildHolder() );
	if (info == nullptr)
		return;
	const ThingTemplate *plan = TheThingFactory->findTemplate( info->getTemplateName() );
	if (plan == nullptr || !info->isAutomaticBuild() || !isLocationSafe( info->getLocation(), plan ) || !allowBaseBuildingAt( plan, info->getLocation() )
		|| TheBuildAssistant->canMakeUnit( idle, plan ) != CanMakeType::CANMAKE_OK)
		return;
	Object *bldg = buildStructureWithDozer( plan, info );
	if (bldg == nullptr)
		return;
	info->setObjectID( bldg->getID() );
	info->decrementNumRebuilds();
	m_frameLastBuildingBuilt = TheGameLogic->getFrame();
	char line[192];
	WWFormat::Into(line, "AIWORKERS {:d} player {:d} parallel_build {}", now, m_player->getPlayerIndex(), plan->getName().str());
	GameEngine_RunnerLog( line );
}

void AICommanderPlayer::updateWorkers( void )
{
	if (partOff( AI_PART_WORKERS ) || !m_baseCenterSet)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextWorkerFrame)
		return;
	m_nextWorkerFrame = now + WORKER_CHECK;
	Int queued = 0;
	Object *idle = nullptr;
	const Int have = countWorkers( &queued, &idle );
	if (have < m_workersLast)
		m_workersLost += m_workersLast - have;
	m_workersLast = have;
	const Int wanted = wantedWorkers();
	if (have + queued < wanted)
	{
		// The first two come whatever the base needs; further ones only from money beyond the reserve and not while the
		// command center waits for it.
		Bool allowed = have + queued < WORKER_MIN;
		if (!allowed && !m_headquartersWait)
			allowed = freeMoney() > 0;
		if (allowed)
			orderWorker( have == 0 ? "none_left" : (have + queued < WORKER_MIN ? "replace" : "more") );
	}
	startParallelBuild();
	if (now >= m_nextWorkerLogFrame)
	{
		m_nextWorkerLogFrame = now + WORKER_LOG;
		char line[192];
		WWFormat::Into(line, "AIWORKERS {:d} player {:d} have {:d} queued {:d} wanted {:d} ordered {:d} lost {:d}", now, m_player->getPlayerIndex(), have, queued, wanted, m_workersOrdered, m_workersLost);
		GameEngine_RunnerLog( line );
	}
}

// No command center stands (none under construction either) although the build list has one: its template and old place.
Bool AICommanderPlayer::headquartersMissing( const ThingTemplate **t, Coord3D *oldSite, Real *angle ) const
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() == m_player && obj->isKindOf( KINDOF_COMMANDCENTER ) && !obj->isEffectivelyDead()
			&& !obj->testStatus( OBJECT_STATUS_SOLD ))
			return FALSE;
	}
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		const ThingTemplate *plan = TheThingFactory->findTemplate( info->getTemplateName() );
		if (plan != nullptr && plan->isKindOf( KINDOF_COMMANDCENTER ))
		{
			*t = plan;
			*oldSite = *info->getLocation();
			*angle = info->getAngle();
			return TRUE;
		}
	}
	return FALSE;
}

// A priority build of a command center that is not built yet.
Bool AICommanderPlayer::headquartersOrdered( void ) const
{
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
			continue;
		const ThingTemplate *plan = TheThingFactory->findTemplate( info->getTemplateName() );
		if (plan != nullptr && plan->isKindOf( KINDOF_COMMANDCENTER ))
			return TRUE;
	}
	return FALSE;
}

// Without a command center and with a worker alive, a new one is ordered as the first priority build (the classic loop
// takes the first priority entry; baseReserve keeps its money back). Its old site if that is safe, else after a while
// one of the sites near the base centre. Until it stands, unit purchases wait while the money is short.
void AICommanderPlayer::updateHeadquarters( void )
{
	if (partOff( AI_PART_HEADQUARTERS ) || !m_baseCenterSet)
	{
		m_headquartersWait = FALSE;
		return;
	}
	const ThingTemplate *plan = nullptr;
	Coord3D oldSite;
	Real angle = 0.0f;
	if (!headquartersMissing( &plan, &oldSite, &angle ))
	{
		m_headquartersLostFrame = 0;
		m_headquartersWait = FALSE;
		return;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_headquartersLostFrame == 0)
		m_headquartersLostFrame = now;
	Int queued = 0;
	if (countWorkers( &queued, nullptr ) + queued == 0)
	{
		m_headquartersWait = FALSE;		// nothing could build it; the workers come first
		return;
	}
	const Int cost = plan->calcCostToBuild( m_player );
	m_headquartersWait = static_cast<Int>( m_player->getMoney()->countMoney() ) < cost;
	if (headquartersOrdered())
		return;
	Bool placed = FALSE;
	oldSite.z = 0.0f;
	if (isLocationSafe( &oldSite, plan ))
	{
		const BuildListInfo *headBefore = m_player->getBuildList();
		m_player->addToPriorityBuildList( plan->getName(), &oldSite, angle );
		noteOwnOrder( headBefore );
		m_buildDelay = 0;
		placed = TRUE;
	}
	else if (now - m_headquartersLostFrame >= HQ_SITE_PATIENCE)
	{
		Coord3D site;
		placed = queueBaseBuilding( plan, &site );
	}
	if (!placed)
		return;
	// The old entry would build a second one.
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		const ThingTemplate *entry = TheThingFactory->findTemplate( info->getTemplateName() );
		if (entry != nullptr && entry->isKindOf( KINDOF_COMMANDCENTER ) && !info->isPriorityBuild())
			info->setNumRebuilds( 0 );
	}
	++m_headquartersOrders;
	char line[192];
	WWFormat::Into(line, "AIHEADQUARTERS {:d} player {:d} order {} lost_for {:d} money {:d} cost {:d}", now, m_player->getPlayerIndex(), plan->getName().str(),
		static_cast<Int>( now - m_headquartersLostFrame ), static_cast<Int>( m_player->getMoney()->countMoney() ), cost);
	GameEngine_RunnerLog( line );
}

// An armed mobile enemy in sight within the radius of the position (the nearest is returned in where).
Bool AICommanderPlayer::enemyNear( const Coord3D &pos, Real radius, Coord3D *where ) const
{
	const std::vector<Object *> &seen = passLists().seen;
	Real best = radius * radius;
	Bool found = FALSE;
	for (size_t i = 0; i < seen.size(); ++i)
	{
		Object *obj = seen[i];
		if (obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr || owner == m_player || owner->getDefaultTeam() == nullptr || m_player->getRelationship( owner->getDefaultTeam() ) != ENEMIES)
			continue;
		const Real d = distSqr2D( obj->getPosition(), &pos );
		if (d <= best)
		{
			best = d;
			found = TRUE;
			if (where)
				*where = *obj->getPosition();
		}
	}
	return found;
}

// A hurt or threatened worker falls back to the base centre (also inside the base and without a threat group); free
// defenders at home attack the enemy that is after it.
void AICommanderPlayer::protectWorkers( void )
{
	if (partOff( AI_PART_GUARD ) || !m_baseCenterSet)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextGuardFrame)
		return;
	m_nextGuardFrame = now + GUARD_CHECK;
	AIGroup *retreat = nullptr;
	Int moved = 0;
	Coord3D attacker;
	Coord3D victim = m_baseCenter;
	Bool haveAttacker = FALSE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || obj->isContained() || obj->getAIUpdateInterface() == nullptr
			|| !obj->isKindOf( KINDOF_DOZER ))
			continue;
		Bool hurt = FALSE;
		if (const BodyModuleInterface *body = obj->getBodyModule())
		{
			const UnsignedInt stamp = body->getLastDamageTimestamp();
			const DamageInfo *info = body->getLastDamageInfo();
			hurt = stamp != 0xffffffff && stamp + ATTACK_RECENT >= now && info != nullptr && !info->out.m_noEffect
				&& info->in.m_sourcePlayerMask != 0 && (info->in.m_sourcePlayerMask & m_player->getPlayerMask()) == 0;
		}
		Coord3D where;
		const Bool threatened = enemyNear( *obj->getPosition(), EVADE_RADIUS, &where );
		if (!hurt && !threatened)
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) > 100.0f * 100.0f)
		{
			addToGroup( &retreat, obj );
			++moved;
		}
		if (threatened && !haveAttacker)
		{
			haveAttacker = TRUE;
			attacker = where;
			victim = *obj->getPosition();
		}
	}
	if (retreat)
		retreat->groupMoveToPosition( &m_baseCenter, FALSE, CMD_FROM_AI );
	if (!haveAttacker)
	{
		if (moved > 0)
		{
			char line[160];
			WWFormat::Into(line, "AIGUARD {:d} player {:d} workers_back {:d}", now, m_player->getPlayerIndex(), moved);
			GameEngine_RunnerLog( line );
		}
		return;
	}
	// Defenders: the free combat units at home nearest to the victim.
	const Real homeRadius = m_baseRadius + HOME_RADIUS_MARGIN;
	std::vector<std::pair<Real, Object *>> candidates;
	const std::vector<Object *> &ownUnits = passLists().own;
	for (size_t u = 0; u < ownUnits.size(); ++u)
	{
		Object *obj = ownUnits[u];
		if (obj->isEffectivelyDead() || isOnMission( obj->getID() ) || isRaider( obj->getID() ) || !isHelperCandidate( obj ) || !isAvailable( obj ))
			continue;
		if (distSqr2D( obj->getPosition(), &m_baseCenter ) > homeRadius * homeRadius)
			continue;
		const Real d = distSqr2D( obj->getPosition(), &victim );
		if (d <= GUARD_DEFENDER_REACH * GUARD_DEFENDER_REACH)
			candidates.push_back( std::make_pair( d, obj ) );
	}
	std::sort( candidates.begin(), candidates.end(), []( const std::pair<Real, Object *> &a, const std::pair<Real, Object *> &b )
	{
		return a.first != b.first ? a.first < b.first : a.second->getID() < b.second->getID();
	} );
	AIGroup *defenders = nullptr;
	Int sent = 0;
	for (size_t i = 0; i < candidates.size() && sent < GUARD_MAX_DEFENDERS; ++i, ++sent)
	{
		unpost( candidates[i].second->getID() );
		addToGroup( &defenders, candidates[i].second );
	}
	if (defenders)
		defenders->groupAttackMoveToPosition( &attacker, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	if (moved > 0 || sent > 0)
	{
		++m_guardOrders;
		char line[192];
		WWFormat::Into(line, "AIGUARD {:d} player {:d} workers_back {:d} defenders {:d} pos {:.0f} {:.0f}", now, m_player->getPlayerIndex(), moved, sent, attacker.x, attacker.y);
		GameEngine_RunnerLog( line );
	}
}

// Outlying sites are built at only while no armed enemy is in sight there.
Bool AICommanderPlayer::allowBaseBuildingAt( const ThingTemplate *t, const Coord3D *site )
{
	if (!partOff( AI_PART_GUARD ) && m_baseCenterSet && site != nullptr
		&& distSqr2D( site, &m_baseCenter ) > FAR_SITE_FACTOR * FAR_SITE_FACTOR * m_baseRadius * m_baseRadius
		&& enemyNear( *site, EVADE_RADIUS, nullptr ))
		return FALSE;
	return allowBaseBuilding( t );
}

// The scripts' sell-off of every building: not while a factory or combat units are left.
Bool AICommanderPlayer::refusesSellOff( void ) const
{
	if (partOff( AI_PART_SELLOFF ))
		return FALSE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead())
			continue;
		if (obj->isKindOf( KINDOF_STRUCTURE ))
		{
			if (obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ))
				continue;
			if (obj->isKindOf( KINDOF_FS_FACTORY ) || obj->isKindOf( KINDOF_COMMANDCENTER ))
				return TRUE;
		}
		else if (isMobileCombatUnit( obj ))
			return TRUE;
	}
	return FALSE;
}

// Measurement: every 10 s the energy and the power plants and defences standing (the seconds without sufficient power
// count from the first check).
void AICommanderPlayer::logPower( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_lastPowerSampleFrame != 0 && !m_player->getEnergy()->hasSufficientPower())
		m_underpoweredFrames += now - m_lastPowerSampleFrame;
	m_lastPowerSampleFrame = now;
	if (now < m_nextPowerLogFrame)
		return;
	m_nextPowerLogFrame = now + 10 * LOGICFRAMES_PER_SECOND;
	Int plants = 0, defences = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_STRUCTURE ))
			continue;
		if (obj->isKindOf( KINDOF_FS_POWER ) && !obj->isKindOf( KINDOF_CASH_GENERATOR ))
			++plants;
		if (obj->isKindOf( KINDOF_FS_BASE_DEFENSE ))
			++defences;
	}
	char line[224];
	WWFormat::Into(line, "AIPOWER {:d} player {:d} production {:d} consumption {:d} underpowered_s {:d} power_plants {:d} defence {:d}", now,
		m_player->getPlayerIndex(), m_player->getEnergy()->getProduction(), m_player->getEnergy()->getConsumption(),
		static_cast<Int>( m_underpoweredFrames / LOGICFRAMES_PER_SECOND ), plants, defences);
	GameEngine_RunnerLog( line );
}

// Measurement: the shape of the attack force at its first contact (an attacker fights) and what is lost in the 30 s after.
void AICommanderPlayer::logMarch( void )
{
	static constexpr UnsignedInt AFTER_CONTACT = 30 * LOGICFRAMES_PER_SECOND;
	static constexpr Real NEAR_FRONT = 300.0f;
	if (TheGlobalData->m_aiStatsInterval <= 0)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	char line[256];
	if (m_marchContactFrame != 0 && !m_marchUnits.empty() && now - m_marchContactFrame >= AFTER_CONTACT)
	{
		Real start = 0.0f, lost = 0.0f;
		for (const MarchUnit &u : m_marchUnits)
		{
			start += u.value;
			const Object *obj = TheGameLogic->findObjectByID( u.id );
			if (obj == nullptr || obj->isEffectivelyDead())
				lost += u.value;
		}
		WWFormat::Into(line, "AIMARCH {:d} player {:d} after_s {:d} value {:.0f} lost_value {:.0f}", now, m_player->getPlayerIndex(),
			static_cast<Int>( (now - m_marchContactFrame) / LOGICFRAMES_PER_SECOND ), start, lost);
		GameEngine_RunnerLog( line );
		m_marchUnits.clear();
	}
	if (m_attackPhase != CommanderAttackPhase::ATTACK)
		return;
	if (m_marchMission != m_attackPhaseFrame)
	{
		m_marchMission = m_attackPhaseFrame;
		m_marchContactFrame = 0;
		m_marchUnits.clear();
	}
	if (m_marchContactFrame != 0)
		return;
	std::vector<AIMarch::Unit> units;
	std::vector<MarchUnit> ids;
	Bool contact = FALSE;
	Real slowest = 0.0f, fastest = 0.0f;
	for (ObjectID id : m_attackers)
	{
		Object *obj = TheGameLogic->findObjectByID( id );
		if (obj == nullptr || obj->isEffectivelyDead() || obj->getAIUpdateInterface() == nullptr)
			continue;
		const Real value = unitValue( obj );
		units.push_back( AIMarch::Unit{ obj->getPosition()->x, obj->getPosition()->y, value } );
		ids.push_back( MarchUnit{ id, value } );
		contact = contact || obj->getAIUpdateInterface()->isAttacking();
		const Real speed = obj->getAIUpdateInterface()->getCurLocomotorSpeed();
		if (speed > 0.0f)
		{
			slowest = (slowest == 0.0f) ? speed : std::min( slowest, speed );
			fastest = std::max( fastest, speed );
		}
	}
	if (!contact)
		return;
	m_marchContactFrame = now;
	m_marchUnits.swap( ids );
	const AIMarch::Shape shape = AIMarch::shapeOf( units, m_objectivePos.x, m_objectivePos.y, NEAR_FRONT );
	WWFormat::Into(line, "AIMARCH {:d} player {:d} contact units {:d} value {:.0f} near_front {:d} spread {:.0f} to_target {:.0f} march_s {:d} slowest {:.1f} fastest {:.1f}", now,
		m_player->getPlayerIndex(), static_cast<Int>( units.size() ), shape.value, static_cast<Int>( shape.nearShare * 100.0f + 0.5f ), shape.spread,
		shape.frontDistance, static_cast<Int>( (now - m_attackPhaseFrame) / LOGICFRAMES_PER_SECOND ), slowest * LOGICFRAMES_PER_SECONDS_REAL, fastest * LOGICFRAMES_PER_SECONDS_REAL);
	GameEngine_RunnerLog( line );
}

// Measurement: once a minute the own armed aircraft, how many wait on the ground, and the take-offs of the minute.
void AICommanderPlayer::logAircraft( void )
{
	if (TheGlobalData->m_aiStatsInterval <= 0)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	std::vector<ObjectID> airborne;
	Int count = 0, waiting = 0;
	Real value = 0.0f;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_DRONE ) || obj->isEffectivelyDead()
			|| !isMobileCombatUnit( obj ) || obj->getAIUpdateInterface() == nullptr)
			continue;
		++count;
		value += unitValue( obj );
		if (obj->isAirborneTarget())
		{
			airborne.push_back( obj->getID() );
			if (std::find( m_airborne.begin(), m_airborne.end(), obj->getID() ) == m_airborne.end())
				++m_sorties;
		}
		else if (obj->getAIUpdateInterface()->isIdle())
			++waiting;
	}
	m_airborne.swap( airborne );
	if (now < m_nextAirLogFrame)
		return;
	m_nextAirLogFrame = now + 60 * LOGICFRAMES_PER_SECOND;
	if (count == 0 && m_sorties == 0)
		return;
	char line[192];
	WWFormat::Into(line, "AIAIR {:d} player {:d} aircraft {:d} value {:.0f} waiting {:d} airborne {:d} sorties {:d}", now, m_player->getPlayerIndex(),
		count, value, waiting, static_cast<Int>( m_airborne.size() ), m_sorties);
	GameEngine_RunnerLog( line );
	m_sorties = 0;
}

// Measurement: once a minute per special power of the own buildings (superweapons, powers of the command center) how long
// it stood ready and how often that ended. isReady() and getReadyFrame() would start the timer of a shared power, so that
// one is only peeked at.
void AICommanderPlayer::logPowers( void )
{
	if (TheGlobalData->m_aiStatsInterval <= 0)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt passed = (m_lastPowersSample != 0) ? now - m_lastPowersSample : 0;
	m_lastPowersSample = now;
	std::vector<const SpecialPowerTemplate *> ready;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->getControllingPlayer() != m_player || !obj->isKindOf( KINDOF_STRUCTURE ) || obj->isEffectivelyDead()
			|| obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->isDisabled())
			continue;
		for (BehaviorModule **m = obj->getBehaviorModules(); *m; ++m)
		{
			const SpecialPowerModuleInterface *module = (*m)->getSpecialPower();
			if (module == nullptr || module->isScriptOnly())
				continue;
			const SpecialPowerTemplate *power = module->getSpecialPowerTemplate();
			if (power == nullptr || !TheSpecialPowerStore->canUseSpecialPower( obj, power ))
				continue;
			// a chosen battle plan works on while the power reads as ready
			if (power->getSpecialPowerType() == SPECIAL_CHANGE_BATTLE_PLANS && battlePlanOf( obj ) != nullptr && battlePlanOf( obj )->getDesiredBattlePlan() != PLANSTATUS_NONE)
				continue;
			UnsignedInt frame = 0;
			if (power->isSharedNSync())
				m_player->peekSpecialPowerReadyFrame( power, &frame );	// no timer yet: it would be ready at the first request
			else
				frame = module->getReadyFrame();
			std::vector<PowerWatch>::iterator w = m_powerWatch.begin();
			while (w != m_powerWatch.end() && w->power != power)
				++w;
			if (w == m_powerWatch.end())
				m_powerWatch.push_back( PowerWatch{ power, 0, 0, 0 } );
			if (now >= frame && std::find( ready.begin(), ready.end(), power ) == ready.end())
				ready.push_back( power );
		}
	}
	const Bool report = now >= m_nextPowersLogFrame;
	if (report)
		m_nextPowersLogFrame = now + 60 * LOGICFRAMES_PER_SECOND;
	for (PowerWatch &w : m_powerWatch)
	{
		if (std::find( ready.begin(), ready.end(), w.power ) != ready.end())
		{
			if (w.readySince == 0)
				w.readySince = now;
			else
				w.readyFrames += passed;
		}
		else if (w.readySince != 0)
		{
			w.readySince = 0;		// went off (or its building is gone or disabled)
			++w.fired;
		}
		if (!report)
			continue;
		char line[224];
		WWFormat::Into(line, "AIPOWERS {:d} player {:d} special_power {} ready_s {:d} waiting_s {:d} ended {:d}", now, m_player->getPlayerIndex(),
			w.power->getName().str(), static_cast<Int>( w.readyFrames / LOGICFRAMES_PER_SECOND ),
			(w.readySince != 0) ? static_cast<Int>( (now - w.readySince) / LOGICFRAMES_PER_SECOND ) : 0, w.fired);
		GameEngine_RunnerLog( line );
		w.readyFrames = 0;
		w.fired = 0;
	}
}

void AICommanderPlayer::updateEconomy( void )
{
	UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_nextEconomyFrame)
		return;
	m_nextEconomyFrame = now + ECONOMY_INTERVAL;

	Int centers = 0;
	Int depots = 0;
	Real reserve = supplyReserve( &centers, &depots );
	Int money = static_cast<Int>(m_player->getMoney()->countMoney());
	const Real minutesLeft = forecastSupplies( reserve, now );
	Bool depleting = (now >= ECONOMY_START && (reserve < PERMANENT_RESERVE || minutesLeft <= PERMANENT_LEAD)) || now >= PERMANENT_START;
	Bool depleted = reserve < DEPLETED_RESERVE;
	// Balance: everything put into the economy is missing in the army. Growth investments wait while
	// the base is attacked or the own army is forecast clearly weaker than the enemy's seen one;
	// what replaces running-dry depots goes on regardless.
	const Bool armyBehind = armyIsBehind();
	const Bool invest = !baseUnderThreat() && !armyBehind && !m_modelRush && !partOff( AI_PART_GROWTH );
	// Growth steps by game time; during the start protection as at its end (the army comes later).
	const UnsignedInt growthNow = now + graceLeft();

	// Open up new depots: when the own run low (planned without a money check), and for growth from
	// minute 3 when the money is there and a safe depot with enough content is free.
	const ThingTemplate *growthCenter = (growthNow >= GROWTH_EXPAND_START && now >= m_nextExpandFrame) ? findConstructable( KINDOF_FS_SUPPLY_CENTER ) : nullptr;
	// findSupplyCenter lowers its minimum until it finds a depot, so the content is checked here.
	const auto depotHolding = [this](Int minCash) -> Object * {
		Object *depot = findSupplyCenter( minCash );
		static const NameKeyType key_warehouse = NAMEKEY( "SupplyWarehouseDockUpdate" );
		SupplyWarehouseDockUpdate *warehouse = depot ? static_cast<SupplyWarehouseDockUpdate *>( depot->findUpdateModule( key_warehouse ) ) : nullptr;
		return (warehouse && warehouse->getBoxesStored() * TheGlobalData->m_baseValuePerSupplyBox >= minCash) ? depot : nullptr;
	};
	Bool growth = FALSE;
	if (invest && growthCenter && growthCenter->isKindOf( KINDOF_CASH_GENERATOR ) && !growthBuildPending()
		&& freeMoney() - growthCenter->calcCostToBuild( m_player ) >= GROWTH_EXPAND_RESERVE)
	{
		Object *depot = depotHolding( GROWTH_EXPAND_MIN_CASH );
		growth = depot && enemyStrengthNear( m_player, depot->getPosition(), GROWTH_SAFE_RADIUS, nullptr ) < GROWTH_SAFE_THREAT;
	}
	if (now >= m_nextExpandFrame && ((now >= ECONOMY_START && reserve < EXPAND_RESERVE) || growth))
	{
		m_nextExpandFrame = now + (growth ? GROWTH_EXPAND_INTERVAL : EXPAND_INTERVAL);
		const ThingTemplate *center = findConstructable( KINDOF_FS_SUPPLY_CENTER );
		// Plan without a money check: the classic AI builds priority builds as soon as the money is
		// there, and the late game logic holds back money until then (m_economyNeed).
		// Only one planned expansion at a time: while an unstarted supply center is still in the
		// build list, that one first (otherwise the entries pile up).
		Bool planned = FALSE;
		for (BuildListInfo *info = m_player->getBuildList(); info && !planned; info = info->getNext())
		{
			if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
				continue;
			planned = isEconomyKind( TheThingFactory->findTemplate( info->getTemplateName() ), KINDOF_FS_SUPPLY_CENTER );
		}
		if (center && center->isKindOf( KINDOF_CASH_GENERATOR ) && !planned && (growth || depotHolding( EXPAND_MIN_CASH )))
		{
			Int before = countOwnOrPlanned( center );
			const BuildListInfo *headBefore = m_player->getBuildList();
			buildBySupplies( growth ? GROWTH_EXPAND_MIN_CASH : EXPAND_MIN_CASH, center->getName() );
			noteOwnOrder( headBefore );
			if (countOwnOrPlanned( center ) > before)
			{
				++m_economyOrders;
				char line[224];
				WWFormat::Into(line, "AIECONOMY {:d} player {:d} expansion {} reserve {:.0f} centres {:d} reason {}", now, m_player->getPlayerIndex(), center->getName().str(), reserve, centers, growth ? "growth" : "scarce");
				GameEngine_RunnerLog( line );
			}
		}
	}

	// Hacker target: base growing with time, more with weak supplies, plus extra with at most one
	// depot with content or without a supply center; scaled by the difficulty.
	Int hackerTarget = 0;
	if (growthNow >= HACKER_START)
	{
		hackerTarget = (growthNow >= HACKER_MORE_START) ? HACKERS_BASE_LATE : HACKERS_BASE;
		if (depleted)
			hackerTarget += HACKERS_DEPLETING_EXTRA + HACKERS_DEPLETED_EXTRA;
		else if (depleting)
			hackerTarget += HACKERS_DEPLETING_EXTRA;
		if (depots <= 1)
			hackerTarget += HACKERS_FEW_DEPOTS_EXTRA;
		if (centers == 0)
			hackerTarget += HACKERS_NO_CENTER_EXTRA;
	}
	// Hackers as investment: while one pays back its cost soon enough at the lowest rank, the target
	// grows with the game time (they rank up by hacking and pay more and more).
	Int hackerCap = HACKERS_MAX;
	const ThingTemplate *hacker = (growthNow >= HACKER_INVEST_START) ? findHackerTemplate() : nullptr;
	Bool hasCenter = FALSE;
	for (Object *obj = TheGameLogic->getFirstObject(); obj && !hasCenter && hacker; obj = obj->getNextObject())
		hasCenter = obj->getControllingPlayer() == m_player && !obj->isEffectivelyDead() && isEconomyKind( obj->getTemplate(), KINDOF_FS_INTERNET_CENTER );
	const HackerEconomy he = hackerEconomy( hacker, m_player, hasCenter );
	if (he.valid && he.incomePerMinute[LEVEL_REGULAR] > 0.0f)
	{
		const Real payback = static_cast<Real>( hacker->calcCostToBuild( m_player ) ) / he.incomePerMinute[LEVEL_REGULAR];
		if (invest && payback <= HACKER_PAYBACK_MAX)
		{
			const Int hackerInvest = std::min( HACKERS_INVEST_MAX, HACKER_INVEST_BASE + static_cast<Int>( (growthNow - HACKER_INVEST_START) / HACKER_INVEST_STEP ) );
			hackerTarget = std::max( hackerTarget, hackerInvest );
			hackerCap = std::max( hackerCap, hackerInvest );
		}
	}
	// Lead time: enough hackers to replace the depot income at the elite rank, started early enough
	// to reach that rank before the depots run dry.
	if (now >= HACKER_LEAD_START)
	{
		if (he.valid && he.incomePerMinute[LEVEL_ELITE] > 0.0f && m_gatherRate > 0.0f)
		{
			const Real eliteMinutes = static_cast<Real>(he.framesToElite) / static_cast<Real>(60 * LOGICFRAMES_PER_SECOND);
			const Int need = std::min( HACKERS_MAX, static_cast<Int>(m_gatherRate / he.incomePerMinute[LEVEL_ELITE] + 0.999f) );
			const Bool lead = depleted || minutesLeft <= eliteMinutes + HACKER_LEAD_MARGIN;
			if (lead && !m_hackerLead)
			{
				char line[256];
				WWFormat::Into(line, "AIECONOMY {:d} player {:d} lead minutes_left {:.1f} gather_rate {:.0f} elite_min {:.1f} yield_elite {:.0f} need {:d}", now, m_player->getPlayerIndex(), minutesLeft, m_gatherRate, eliteMinutes, he.incomePerMinute[LEVEL_ELITE], need);
				GameEngine_RunnerLog( line );
			}
			m_hackerLead = lead;
			if (lead)
				hackerTarget = std::max( hackerTarget, need );
		}
	}
	if (hackerTarget > 0)
	{
		hackerTarget = std::min( hackerTarget, hackerCap );
		hackerTarget = static_cast<Int>(static_cast<Real>(hackerTarget) * paceFor( getAIDifficulty(), m_personality, m_tier, m_partsOff, TheGameLogic->getFrame() ).economyScale + 0.5f);
	}

	// Growth buildings wait while another one waits in the build list (budget).
	auto growthSlot = [&]() { return invest && !growthBuildPending(); };

	// Permanent income: when the depots run low (planned without a money check), and as investment
	// from minute 3 (a second from minute 6) when the money is there. Internet centres follow the
	// hacker target.
	{
		const KindOfType kinds[] = { KINDOF_FS_SUPPLY_DROPZONE, KINDOF_FS_BLACK_MARKET, KINDOF_FS_INTERNET_CENTER };
		for (size_t k = 0; k < sizeof( kinds ) / sizeof( kinds[0] ); ++k)
		{
			const ThingTemplate *t = findConstructable( kinds[k] );
			if (t == nullptr)
				continue;
			const Bool center = kinds[k] == KINDOF_FS_INTERNET_CENTER;
			const Int cost = t->calcCostToBuild( m_player );
			Int wanted = 0;
			if (depleting)
				wanted = (depleted && !center) ? 2 : 1;
			if (center)
			{
				if (growthSlot() && growthNow >= GROWTH_PERMANENT_START && hackerTarget > 0 && freeMoney() - cost >= GROWTH_PERMANENT_RESERVE)
					wanted = std::max( wanted, (hackerTarget + HACKERS_PER_CENTER - 1) / HACKERS_PER_CENTER );
			}
			else
			{
				if (growthSlot() && growthNow >= GROWTH_PERMANENT_START && freeMoney() - cost >= GROWTH_PERMANENT_RESERVE)
					wanted = std::max( wanted, 1 );
				if (growthSlot() && growthNow >= GROWTH_SECOND_START && freeMoney() - cost >= GROWTH_SECOND_RESERVE)
					wanted = std::max( wanted, 2 );
			}
			Int have = countOwnOrPlanned( t );
			if (have >= wanted)
				continue;
			if (queueBaseBuilding( t ))
			{
				++m_economyOrders;
				noteSpend( SPEND_ECONOMY, cost );
				char line[224];
				WWFormat::Into(line, "AIECONOMY {:d} player {:d} build {} have {:d} target {:d} reserve {:.0f} reason {}", now, m_player->getPlayerIndex(), t->getName().str(), have, wanted, reserve, depleting ? "scarce" : "growth");
				GameEngine_RunnerLog( line );
			}
		}
	}
	Int trucks = 0;
	if (now >= ((cashClass() == CashClass::LOW) ? LOW_TRUCK_START : HACKER_START / 2))
		trucks = manageSupplyTrucks( centers, depots );
	m_unitReserve = baseReserve();
	Int hackers = manageHackers( hackerTarget );
	m_unitReserve = 0;
	updateTechCapture();

	// Cost of planned, not yet started economy buildings: the late game logic holds back this much.
	m_economyNeed = 0;
	for (BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext())
	{
		if (!info->isPriorityBuild() || !info->isBuildable() || TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (isEconomyKind( t, KINDOF_FS_SUPPLY_CENTER ) || isEconomyKind( t, KINDOF_FS_SUPPLY_DROPZONE ) || isEconomyKind( t, KINDOF_FS_BLACK_MARKET )
			|| isEconomyKind( t, KINDOF_FS_INTERNET_CENTER ))
			m_economyNeed += t->calcCostToBuild( m_player );
	}

	// Status report every minute (income per minute is measured from AISTAT).
	if (now >= m_nextEconomyReportFrame)
	{
		m_nextEconomyReportFrame = now + 60 * LOGICFRAMES_PER_SECOND;
		// plus own income buildings, own and free tech buildings
		Int incomeBuildings = 0, ownTech = 0, freeTech = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->isEffectivelyDead())
				continue;
			const ThingTemplate *t = obj->getTemplate();
			if (obj->getControllingPlayer() == m_player && (isEconomyKind( t, KINDOF_FS_SUPPLY_DROPZONE ) || isEconomyKind( t, KINDOF_FS_BLACK_MARKET )
				|| isEconomyKind( t, KINDOF_FS_INTERNET_CENTER )))
				++incomeBuildings;
			if (obj->isKindOf( KINDOF_TECH_BUILDING ) && obj->isKindOf( KINDOF_CAPTURABLE ))
			{
				Player *owner = obj->getControllingPlayer();
				if (owner == m_player)
					++ownTech;
				else if (owner == nullptr || owner->getDefaultTeam() == nullptr || m_player->getRelationship( owner->getDefaultTeam() ) == NEUTRAL)
					++freeTech;
			}
		}
		if (!partOff( AI_PART_BUDGET ))
		{
			char budget[160];
			WWFormat::Into(budget, "AIBUDGET {:d} player {:d} money {:d} base {:d} free {:d} priority_open {:d}", now, m_player->getPlayerIndex(), money, baseReserve(), freeMoney(), growthBuildPending() ? 1 : 0);
			GameEngine_RunnerLog( budget );
		}
		// Where the money goes: balance, change since the last line, orders per purpose. income and spent are the exact deposits and
		// withdrawals of the minute; other = spent minus the orders above = the classic layer's purchases (build list, teams, scripts).
		const UnsignedInt withdrawn = m_player->getMoney()->totalWithdrawn();
		const UnsignedInt deposited = m_player->getMoney()->totalDeposited();
		const Int spentTotal = static_cast<Int>( withdrawn - m_withdrawnMark );
		Int ordered = 0;
		for (Int i = 0; i < SPEND_COUNT; ++i)
			ordered += m_spent[i];
		char moneyLine[448];
		WWFormat::Into(moneyLine, "AIMONEY {:d} player {:d} money {:d} delta {:d} free {:d} reserve {:d} base {:d} need {:d} unit {:d} upgrade {:d} defence {:d} factory {:d} economy {:d} worker {:d} income {:d} spent {:d} other {:d} harvesters {:d} gather_rate {:.0f}",
			now, m_player->getPlayerIndex(), money, money - m_moneyMark, freeMoney(), m_factoryReserve, baseReserve(), m_economyNeed,
			m_spent[SPEND_UNIT], m_spent[SPEND_UPGRADE], m_spent[SPEND_DEFENCE], m_spent[SPEND_FACTORY], m_spent[SPEND_ECONOMY], m_spent[SPEND_WORKER],
			static_cast<Int>( deposited - m_depositedMark ), spentTotal, spentTotal - ordered, trucks, m_gatherRate);
		GameEngine_RunnerLog( moneyLine );
		m_moneyMark = money;
		m_withdrawnMark = withdrawn;
		m_depositedMark = deposited;
		for (Int i = 0; i < SPEND_COUNT; ++i)
			m_spent[i] = 0;
		char line[320];
		WWFormat::Into(line, "AIECONOMY {:d} player {:d} situation reserve {:.0f} centres {:d} money {:d} hackers {:d} harvesters {:d} need {:d} income_buildings {:d} tech {:d} free {:d} gather_rate {:.0f} minutes_left {:.1f} invest {:d}", now, m_player->getPlayerIndex(), reserve, centers, money, hackers, trucks, m_economyNeed, incomeBuildings, ownTech, freeTech, m_gatherRate, minutesLeft, invest ? 1 : 0);
		GameEngine_RunnerLog( line );
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::crc( Xfer *xfer )
{
	AISkirmishPlayer::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info;
	* 1: Initial version
	* 2: common enemy and attack mission
	* 3: late game, counters
	* 4: sustainable economy
	* 5: planner
	* 6: supply forecast
	* 7: attack target from the planner
	* 8: raids
	* 9: fight control
	* 10: forecast confirmation, regrow after a broken-off attack
	* 11: memory of seen enemies, scout
	* 12: enemy model (time of the last early rush)
	* 13: enemy model (last frames of the fortified, air and stealth patterns)
	* 14: superweapon waiting since
	* 15: personality, defences ordered
	* 16: beacons with human partners
	* 17: sites of the turtle's defences instead of their count
	* 18: own priority builds waiting
	* 19: kind and end of the own beacon
	* 24: tier above Brutal
	* 25: priority build that holds growth back, since when
	* 26: money reserved for a factory
	* 27: command center lost since, purchases waiting for it, timers of the workers
	* 28: next posting pass, script-team units idle at home, gate reason of the last squad
	* 29: march in legs, reinforcement wave, retreat, units under repair
	* 30: powers fired by the command layer, fund for an own superweapon
	* 31: missions, repairs and money of the aircraft
	* 32: combined assault, next look at known places and at the science lists
	* 33: air share of the enemy, home of the last squad, focus of the last volley
	* 34: last choice of a battle plan
	* 35: waiting superweapons, each with its own time
	* 36: enemy army once seen, looks at his base, chances and the end of a won game
	* 37: known objects: last in sight, aircraft on the ground */
// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 38;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	AISkirmishPlayer::xfer( xfer );

	xfer->xferInt( &m_assistAlly );
	xfer->xferCoord3D( &m_assistPos );
	xfer->xferCoord3D( &m_assistAnchor );
	xfer->xferUnsignedInt( &m_lastReinforceFrame );
	xfer->xferReal( &m_assistThreat );
	xfer->xferUnsignedInt( &m_assistStartFrame );
	xfer->xferUnsignedInt( &m_assistLastThreatFrame );
	xfer->xferUnsignedInt( &m_nextAssistCheckFrame );
	xfer->xferUnsignedInt( &m_assistCooldownFrame );
	xfer->xferInt( &m_assistMissions );

	UnsignedShort count = static_cast<UnsignedShort>(m_helpers.size());
	xfer->xferUnsignedShort( &count );
	if (xfer->getXferMode() == XFER_LOAD)
		m_helpers.assign( count, INVALID_ID );
	for (UnsignedShort i = 0; i < count; ++i)
		xfer->xferObjectID( &m_helpers[i] );

	if (version >= 2)
	{
		xfer->xferUnsignedInt( &m_enemyChosenFrame );
		Int phase = static_cast<Int>(m_attackPhase);
		xfer->xferInt( &phase );
		m_attackPhase = static_cast<CommanderAttackPhase>(phase);
		xfer->xferInt( &m_attackEnemy );
		xfer->xferCoord3D( &m_stagePos );
		xfer->xferCoord3D( &m_objectivePos );
		xfer->xferObjectID( &m_objectiveID );
		xfer->xferUnsignedInt( &m_attackPhaseFrame );
		xfer->xferReal( &m_attackStartValue );
		xfer->xferUnsignedInt( &m_attackReinforceFrame );
		xfer->xferUnsignedInt( &m_attackCooldownFrame );
		xfer->xferBool( &m_gatherReady );
		xfer->xferInt( &m_attackMissions );
		UnsignedShort attackers = static_cast<UnsignedShort>(m_attackers.size());
		xfer->xferUnsignedShort( &attackers );
		if (xfer->getXferMode() == XFER_LOAD)
			m_attackers.assign( attackers, INVALID_ID );
		for (UnsignedShort i = 0; i < attackers; ++i)
			xfer->xferObjectID( &m_attackers[i] );
	}
	if (version >= 3)
	{
		xfer->xferInt( &m_unitsBuilt );
		xfer->xferInt( &m_upgradesBought );
	}
	if (version >= 4)
	{
		xfer->xferUnsignedInt( &m_nextEconomyFrame );
		xfer->xferUnsignedInt( &m_nextExpandFrame );
		xfer->xferUnsignedInt( &m_nextEconomyReportFrame );
		xfer->xferInt( &m_economyOrders );
		xfer->xferInt( &m_economyNeed );
		xfer->xferObjectID( &m_captureUnit );
		xfer->xferObjectID( &m_captureTarget );
		xfer->xferUnsignedInt( &m_captureFrame );
		xfer->xferInt( &m_captures );
	}
	if (version >= 5)
		m_planner.xfer( xfer );
	if (version >= 6)
	{
		xfer->xferReal( &m_reserveMark );
		xfer->xferUnsignedInt( &m_reserveMarkFrame );
		xfer->xferReal( &m_gatherRate );
		xfer->xferBool( &m_hackerLead );
	}
	if (version >= 7)
		xfer->xferUnsignedInt( &m_objectiveFrame );
	if (version >= 8)
	{
		Int phase = static_cast<Int>( m_raidPhase );
		xfer->xferInt( &phase );
		m_raidPhase = static_cast<CommanderRaidPhase>( phase );
		xfer->xferObjectID( &m_raidTransport );
		UnsignedShort riders = static_cast<UnsignedShort>( m_raiders.size() );
		xfer->xferUnsignedShort( &riders );
		if (xfer->getXferMode() == XFER_LOAD)
			m_raiders.assign( riders, INVALID_ID );
		for (UnsignedShort i = 0; i < riders; ++i)
			xfer->xferObjectID( &m_raiders[i] );
		xfer->xferObjectID( &m_raidTarget );
		xfer->xferUnsignedInt( &m_raidPhaseFrame );
		xfer->xferUnsignedInt( &m_raidCooldownFrame );
		xfer->xferUnsignedInt( &m_raidTargetFrame );
		xfer->xferInt( &m_raidRidersWanted );
		xfer->xferAsciiString( &m_raidTransportName );
		xfer->xferAsciiString( &m_raidRiderName );
		xfer->xferInt( &m_raids );
	}
	if (version >= 9)
	{
		xfer->xferUnsignedInt( &m_nextMicroFrame );
		xfer->xferUnsignedInt( &m_nextSpreadFrame );
		xfer->xferInt( &m_microFocus );
		xfer->xferInt( &m_microKite );
		xfer->xferInt( &m_microSpread );
		xfer->xferUnsignedInt( &m_nextMicroReportFrame );
	}
	if (version >= 10)
	{
		xfer->xferUnsignedInt( &m_forecastPlanFrame );
		xfer->xferInt( &m_forecastBad );
		xfer->xferReal( &m_regrowValue );
		xfer->xferUnsignedInt( &m_regrowUntil );
	}
	if (version >= 11)
	{
		UnsignedInt known = static_cast<UnsignedInt>( m_known.size() );
		xfer->xferUnsignedInt( &known );
		if (xfer->getXferMode() == XFER_LOAD)
			m_known.assign( known, KnownObject() );
		for (UnsignedInt i = 0; i < known; ++i)
		{
			KnownObject &k = m_known[i];
			xfer->xferObjectID( &k.id );
			xfer->xferInt( &k.owner );
			xfer->xferCoord3D( &k.pos );
			xfer->xferUnsignedInt( &k.frame );
			xfer->xferReal( &k.value );
			xfer->xferBool( &k.structure );
			if (version >= 20)
			{
				xfer->xferAsciiString( &k.tmpl );
				xfer->xferInt( &k.health );
			}
			else if (xfer->getXferMode() == XFER_LOAD)
				k.health = 1000;
			if (version >= 37)
			{
				xfer->xferUnsignedInt( &k.seen );
				xfer->xferBool( &k.parked );
			}
			else if (xfer->getXferMode() == XFER_LOAD)
			{
				k.seen = k.frame;
				k.parked = FALSE;
			}
		}
		xfer->xferObjectID( &m_scout );
		xfer->xferCoord3D( &m_scoutTarget );
		xfer->xferUnsignedInt( &m_scoutFrame );
		xfer->xferUnsignedInt( &m_startsSeen );
	}
	if (version >= 12)
		xfer->xferUnsignedInt( &m_rushSeenFrame );
	if (version >= 13)
	{
		xfer->xferUnsignedInt( &m_turtleSeenFrame );
		xfer->xferUnsignedInt( &m_airSeenFrame );
		xfer->xferUnsignedInt( &m_stealthSeenFrame );
	}
	if (version >= 14)
	{
		UnsignedInt oldHeld = 0;	// one time for all powers; kept per power since version 35
		xfer->xferUnsignedInt( &oldHeld );
	}
	if (version >= 15)
	{
		xfer->xferInt( &m_personality );
		if (version < 17)
		{
			Int ordered = 0;	// the old count; the sites are not known, so the turtle orders anew
			xfer->xferInt( &ordered );
		}
	}
	if (version >= 16)
	{
		xfer->xferObjectID( &m_markSeen );
		xfer->xferObjectID( &m_markBeacon );
		xfer->xferCoord3D( &m_markPos );
		xfer->xferUnsignedInt( &m_markFrame );
		xfer->xferInt( &m_markEnemy );
		xfer->xferObjectID( &m_ownBeacon );
		Bool help = m_ownBeaconKind == OWN_BEACON_HELP;
		xfer->xferBool( &help );
		if (xfer->getXferMode() == XFER_LOAD)
			m_ownBeaconKind = help ? OWN_BEACON_HELP : OWN_BEACON_ATTACK;
	}
	if (version >= 17)
	{
		UnsignedShort sites = static_cast<UnsignedShort>( m_defenceSites.size() );
		xfer->xferUnsignedShort( &sites );
		if (xfer->getXferMode() == XFER_LOAD)
			m_defenceSites.resize( sites );
		for (UnsignedShort i = 0; i < sites; ++i)
		{
			xfer->xferCoord3D( &m_defenceSites[i].pos );
			xfer->xferUnsignedInt( &m_defenceSites[i].frame );
		}
	}
	if (version >= 18)
	{
		UnsignedShort orders = static_cast<UnsignedShort>( m_ownOrders.size() );
		xfer->xferUnsignedShort( &orders );
		if (xfer->getXferMode() == XFER_LOAD)
			m_ownOrders.resize( orders );
		for (UnsignedShort i = 0; i < orders; ++i)
		{
			xfer->xferAsciiString( &m_ownOrders[i].name );
			xfer->xferCoord3D( &m_ownOrders[i].pos );
			xfer->xferUnsignedInt( &m_ownOrders[i].frame );
		}
	}
	if (version >= 19)
	{
		xfer->xferInt( &m_ownBeaconKind );
		xfer->xferUnsignedInt( &m_ownBeaconUntil );
	}
	if (version >= 21)
		xfer->xferUnsignedInt( &m_raidRepairSince );
	if (version >= 22)
	{
		xfer->xferInt( &m_raidRepairHealth );
		UnsignedShort posted = static_cast<UnsignedShort>( m_posted.size() );
		xfer->xferUnsignedShort( &posted );
		if (xfer->getXferMode() == XFER_LOAD)
			m_posted.assign( posted, INVALID_ID );
		for (UnsignedShort i = 0; i < posted; ++i)
			xfer->xferObjectID( &m_posted[i] );
	}
	if (version >= 23)
	{
		xfer->xferUnsignedInt( &m_squadWant );
		xfer->xferUnsignedInt( &m_squadWantFrame );
	}
	if (version >= 24)
	{
		xfer->xferInt( &m_tier );
		xfer->xferUnsignedInt( &m_nextBonusFrame );
	}
	if (version >= 25)
	{
		xfer->xferAsciiString( &m_holderName );
		xfer->xferUnsignedInt( &m_holderSince );
	}
	if (version >= 26)
		xfer->xferInt( &m_factoryReserve );
	if (version >= 27)
	{
		xfer->xferUnsignedInt( &m_headquartersLostFrame );
		xfer->xferBool( &m_headquartersWait );
		xfer->xferUnsignedInt( &m_nextWorkerFrame );
		xfer->xferUnsignedInt( &m_nextParallelFrame );
		xfer->xferUnsignedInt( &m_nextGuardFrame );
	}
	if (version >= 28)
	{
		// Without these a loaded game runs the posting pass at once, restarts the idle clock of script-team
		// units (their release comes later) and rates the last squad with the default gate reason.
		xfer->xferUnsignedInt( &m_nextPostFrame );
		xfer->xferInt( &m_squadFail );
		UnsignedShort idle = static_cast<UnsignedShort>( m_idleSince.size() );
		xfer->xferUnsignedShort( &idle );
		if (xfer->getXferMode() == XFER_LOAD)
			m_idleSince.assign( idle, std::make_pair( INVALID_ID, 0u ) );
		for (UnsignedShort i = 0; i < idle; ++i)
		{
			xfer->xferObjectID( &m_idleSince[i].first );
			xfer->xferUnsignedInt( &m_idleSince[i].second );
		}
	}
	if (version >= 29)
	{
		Int march = static_cast<Int>( m_march );
		xfer->xferInt( &march );
		m_march = static_cast<CommanderMarch>( march );
		UnsignedShort legs = static_cast<UnsignedShort>( m_legs.size() );
		xfer->xferUnsignedShort( &legs );
		if (xfer->getXferMode() == XFER_LOAD)
			m_legs.resize( legs );
		for (UnsignedShort i = 0; i < legs; ++i)
			xfer->xferCoord3D( &m_legs[i] );
		xfer->xferInt( &m_leg );
		xfer->xferUnsignedInt( &m_legFrame );
		xfer->xferUnsignedInt( &m_legArrivedFrame );
		xfer->xferCoord3D( &m_marchTarget );
		xfer->xferCoord3D( &m_rallyPos );
		UnsignedShort departures = static_cast<UnsignedShort>( m_departures.size() );
		xfer->xferUnsignedShort( &departures );
		if (xfer->getXferMode() == XFER_LOAD)
			m_departures.assign( departures, std::make_pair( INVALID_ID, 0u ) );
		for (UnsignedShort i = 0; i < departures; ++i)
		{
			xfer->xferObjectID( &m_departures[i].first );
			xfer->xferUnsignedInt( &m_departures[i].second );
		}
		xfer->xferCoord3D( &m_departGoal );
		UnsignedShort standing = static_cast<UnsignedShort>( m_standing.size() );
		xfer->xferUnsignedShort( &standing );
		if (xfer->getXferMode() == XFER_LOAD)
			m_standing.assign( standing, Standing() );
		for (UnsignedShort i = 0; i < standing; ++i)
		{
			xfer->xferObjectID( &m_standing[i].id );
			xfer->xferCoord3D( &m_standing[i].pos );
			xfer->xferUnsignedInt( &m_standing[i].since );
		}
		xfer->xferUnsignedInt( &m_contactFrame );
		xfer->xferUnsignedInt( &m_fallBackUntil );
		UnsignedShort followers = static_cast<UnsignedShort>( m_followers.size() );
		xfer->xferUnsignedShort( &followers );
		if (xfer->getXferMode() == XFER_LOAD)
			m_followers.assign( followers, INVALID_ID );
		for (UnsignedShort i = 0; i < followers; ++i)
			xfer->xferObjectID( &m_followers[i] );
		xfer->xferBool( &m_followersSet );
		xfer->xferUnsignedInt( &m_followersFrame );
		xfer->xferCoord3D( &m_followersPos );
		xfer->xferBool( &m_retreatHome );
		xfer->xferInt( &m_reattacks );
		xfer->xferUnsignedInt( &m_nextRepairFrame );
		UnsignedShort repairing = static_cast<UnsignedShort>( m_repairing.size() );
		xfer->xferUnsignedShort( &repairing );
		if (xfer->getXferMode() == XFER_LOAD)
			m_repairing.assign( repairing, INVALID_ID );
		for (UnsignedShort i = 0; i < repairing; ++i)
			xfer->xferObjectID( &m_repairing[i] );
	}
	if (version >= 30)
	{
		UnsignedShort powers = static_cast<UnsignedShort>( m_ownPowers.size() );
		xfer->xferUnsignedShort( &powers );
		if (xfer->getXferMode() == XFER_LOAD)
			m_ownPowers.assign( powers, OwnPower() );
		for (UnsignedShort i = 0; i < powers; ++i)
		{
			xfer->xferAsciiString( &m_ownPowers[i].name );
			xfer->xferUnsignedInt( &m_ownPowers[i].readySince );
			xfer->xferUnsignedInt( &m_ownPowers[i].checkedFrame );
			xfer->xferUnsignedInt( &m_ownPowers[i].firedFrame );
		}
		UnsignedShort hits = static_cast<UnsignedShort>( m_hits.size() );
		xfer->xferUnsignedShort( &hits );
		if (xfer->getXferMode() == XFER_LOAD)
			m_hits.assign( hits, AIPowers::Hit() );
		for (UnsignedShort i = 0; i < hits; ++i)
		{
			xfer->xferReal( &m_hits[i].x );
			xfer->xferReal( &m_hits[i].y );
			xfer->xferReal( &m_hits[i].radius );
			xfer->xferUnsignedInt( &m_hits[i].frame );
		}
		xfer->xferUnsignedInt( &m_nextPowerFrame );
		xfer->xferInt( &m_superweaponFund );
		xfer->xferBool( &m_superweaponFundFree );
		xfer->xferUnsignedInt( &m_superweaponIncomeMark );
		xfer->xferUnsignedInt( &m_superweaponOpenFrame );
	}
	if (version >= 31)
	{
		UnsignedShort missions = static_cast<UnsignedShort>( m_airMissions.size() );
		xfer->xferUnsignedShort( &missions );
		if (xfer->getXferMode() == XFER_LOAD)
			m_airMissions.assign( missions, AirMission() );
		for (AirMission &m : m_airMissions)
		{
			xfer->xferBool( &m.intercept );
			xfer->xferBool( &m.recalled );
			xfer->xferObjectID( &m.target );
			xfer->xferUnsignedInt( &m.start );
			xfer->xferReal( &m.worth );
			xfer->xferReal( &m.each );
			UnsignedShort aircraft = static_cast<UnsignedShort>( m.ids.size() );
			xfer->xferUnsignedShort( &aircraft );
			if (xfer->getXferMode() == XFER_LOAD)
				m.ids.assign( aircraft, INVALID_ID );
			for (UnsignedShort i = 0; i < aircraft; ++i)
				xfer->xferObjectID( &m.ids[i] );
		}
		UnsignedShort idle = static_cast<UnsignedShort>( m_airIdle.size() );
		xfer->xferUnsignedShort( &idle );
		if (xfer->getXferMode() == XFER_LOAD)
			m_airIdle.assign( idle, std::make_pair( INVALID_ID, 0u ) );
		for (UnsignedShort i = 0; i < idle; ++i)
		{
			xfer->xferObjectID( &m_airIdle[i].first );
			xfer->xferUnsignedInt( &m_airIdle[i].second );
		}
		UnsignedShort hurt = static_cast<UnsignedShort>( m_airHurt.size() );
		xfer->xferUnsignedShort( &hurt );
		if (xfer->getXferMode() == XFER_LOAD)
			m_airHurt.assign( hurt, INVALID_ID );
		for (UnsignedShort i = 0; i < hurt; ++i)
			xfer->xferObjectID( &m_airHurt[i] );
		xfer->xferBool( &m_escorting );
		xfer->xferCoord3D( &m_escortPos );
		xfer->xferReal( &m_airLost );
		xfer->xferReal( &m_airDestroyed );
		xfer->xferInt( &m_airFund );
		xfer->xferBool( &m_airFundFree );
		xfer->xferUnsignedInt( &m_airIncomeMark );
		xfer->xferUnsignedInt( &m_airOpenFrame );
	}
	if (version >= 32)
	{
		xfer->xferUnsignedInt( &m_zeroFrame );
		xfer->xferUnsignedInt( &m_zeroImpact );
		xfer->xferInt( &m_zeroPowers );
		xfer->xferInt( &m_zeroFlights );
		xfer->xferUnsignedInt( &m_rescoutFrame );
		xfer->xferUnsignedInt( &m_nextSkillFrame );
	}
	if (version >= 33)
	{
		xfer->xferReal( &m_enemyAirShare );
		UnsignedShort home = static_cast<UnsignedShort>( m_squadHome.size() );
		xfer->xferUnsignedShort( &home );
		if (xfer->getXferMode() == XFER_LOAD)
			m_squadHome.assign( home, INVALID_ID );
		for (UnsignedShort i = 0; i < home; ++i)
			xfer->xferObjectID( &m_squadHome[i] );
		UnsignedShort focus = static_cast<UnsignedShort>( m_focusPrevious.size() );
		xfer->xferUnsignedShort( &focus );
		if (xfer->getXferMode() == XFER_LOAD)
			m_focusPrevious.assign( focus, AICombat::FocusAssignment() );
		for (UnsignedShort i = 0; i < focus; ++i)
		{
			xfer->xferUnsignedInt( &m_focusPrevious[i].shooter );
			xfer->xferUnsignedInt( &m_focusPrevious[i].target );
		}
	}
	if (version >= 34)
		xfer->xferUnsignedInt( &m_planFrame );
	if (version >= 35)
	{
		UnsignedShort held = static_cast<UnsignedShort>( m_strikeHeldSince.size() );
		xfer->xferUnsignedShort( &held );
		if (xfer->getXferMode() == XFER_LOAD)
		{
			m_strikeHeldSince.clear();
			for (UnsignedShort i = 0; i < held; ++i)
			{
				Int type = 0;
				UnsignedInt since = 0;
				xfer->xferInt( &type );
				xfer->xferUnsignedInt( &since );
				m_strikeHeldSince[ type ] = since;
			}
		}
		else
		{
			for (std::map<Int, UnsignedInt>::iterator it = m_strikeHeldSince.begin(); it != m_strikeHeldSince.end(); ++it)
			{
				Int type = it->first;
				xfer->xferInt( &type );
				xfer->xferUnsignedInt( &it->second );
			}
		}
	}
	if (version >= 36)
	{
		const Bool load = xfer->getXferMode() == XFER_LOAD;
		UnsignedInt entries = static_cast<UnsignedInt>( m_seenArmy.size() );
		xfer->xferUnsignedInt( &entries );
		std::map<ObjectID, SeenUnit>::iterator it = m_seenArmy.begin();
		if (load)
			m_seenArmy.clear();
		for (UnsignedInt i = 0; i < entries; ++i)
		{
			ObjectID id = load ? INVALID_ID : it->first;
			SeenUnit unit = load ? SeenUnit() : it->second;
			xfer->xferObjectID( &id );
			xfer->xferInt( &unit.owner );
			xfer->xferCoord3D( &unit.pos );
			xfer->xferUnsignedInt( &unit.frame );
			xfer->xferReal( &unit.value );
			xfer->xferAsciiString( &unit.tmpl );
			xfer->xferInt( &unit.health );
			if (version >= 37)
				xfer->xferBool( &unit.parked );
			if (load)
				m_seenArmy[id] = unit;
			else
				++it;
		}
		entries = static_cast<UnsignedInt>( m_fallen.size() );
		xfer->xferUnsignedInt( &entries );
		if (load)
			m_fallen.assign( entries, Fallen() );
		for (Fallen &f : m_fallen)
		{
			xfer->xferInt( &f.owner );
			xfer->xferUnsignedInt( &f.frame );
			xfer->xferReal( &f.value );
		}
		entries = static_cast<UnsignedInt>( m_looks.size() );
		xfer->xferUnsignedInt( &entries );
		std::map<Int, Look>::iterator at = m_looks.begin();
		if (load)
			m_looks.clear();
		for (UnsignedInt i = 0; i < entries; ++i)
		{
			Int owner = load ? -1 : at->first;
			Look look = load ? Look() : at->second;
			xfer->xferInt( &owner );
			xfer->xferReal( &look.covered );
			xfer->xferUnsignedInt( &look.frame );
			if (version >= 38)
			{
				xfer->xferReal( &look.peak );
				xfer->xferUnsignedInt( &look.peakFrame );
				xfer->xferUnsignedInt( &look.shownFrame );
			}
			if (load)
				m_looks[owner] = look;
			else
				++at;
		}
		xfer->xferUnsignedInt( &m_superiorSince );
		xfer->xferReal( &m_wavePeak );
		xfer->xferUnsignedInt( &m_waveFrame );
		xfer->xferUnsignedInt( &m_counterUntil );
		xfer->xferUnsignedInt( &m_lastAttackFrame );
		xfer->xferBool( &m_finishing );
		xfer->xferBool( &m_opening );
		xfer->xferInt( &m_sweepCell );
		xfer->xferUnsignedInt( &m_sweepFrame );
		xfer->xferCoord3D( &m_sweepPos );
	}
	if (version >= 38)
	{
		UnsignedInt searchers = static_cast<UnsignedInt>( m_searchers.size() );
		xfer->xferUnsignedInt( &searchers );
		if (xfer->getXferMode() == XFER_LOAD)
			m_searchers.assign( searchers, Searcher() );
		for (Searcher &searcher : m_searchers)
		{
			xfer->xferObjectID( &searcher.id );
			xfer->xferInt( &searcher.cell );
			xfer->xferUnsignedInt( &searcher.frame );
			xfer->xferCoord3D( &searcher.pos );
		}
	}

}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void AICommanderPlayer::loadPostProcess( void )
{
	AISkirmishPlayer::loadPostProcess();
	m_planner.loadPostProcess();
}
