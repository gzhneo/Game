/*
**	Command & Conquer Generals(tm) / Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**	Modified by GZH Neo, Copyright (C) 2026 GZH Neo
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// AIPathfindInternal.h -- what the AIPathfind*.cpp files share and nobody else needs.

#pragma once

#define no_INTENSE_DEBUG

#define DEBUG_QPF

static inline Bool IS_IMPASSABLE(PathfindCell::CellType type) {
	// Return true if cell is impassable to ground units. jba. [8/18/2003]
	if (type==PathfindCell::CELL_IMPASSABLE) {
		return true;
	}
	if (type==PathfindCell::CELL_OBSTACLE) {
		return true;
	}
	if (type==PathfindCell::CELL_BRIDGE_IMPASSABLE) {
		return true;
	}
	return false;
}


struct TCheckMovementInfo
{
	// Input
	ICoord2D					cell;
	PathfindLayerEnum layer;
	Int								radius;	
	Bool							centerInCell;
	Bool							considerTransient;
	LocomotorSurfaceTypeMask acceptableSurfaces;
	// Output 
	Int								allyFixedCount;
	Bool							enemyFixed;
	Bool							allyMoving;
	Bool							allyGoal;
};

inline Int IABS(Int x) {	if (x>=0) return x; return -x;};

extern Int frameToShowObstacles;

const Int COST_ORTHOGONAL = 10;
const Int COST_DIAGONAL = 14;
const Real COST_TO_DISTANCE_FACTOR = 1.0f/10.0f;
const Real COST_TO_DISTANCE_FACTOR_SQR = COST_TO_DISTANCE_FACTOR*COST_TO_DISTANCE_FACTOR;

inline Bool typesMatch(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if (targetType == srcType) return true;
	
	return false;
}

inline Bool waterGround(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if ( (targetType==PathfindCell::CELL_CLEAR && 
		(srcType==PathfindCell::CELL_WATER ))) {
			return true;
	}
	if ( (srcType==PathfindCell::CELL_CLEAR && 
		(targetType==PathfindCell::CELL_WATER ))) {
			return true;
	}

	return false;
}

inline Bool groundRubble(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if ( (targetType==PathfindCell::CELL_CLEAR && 
		(srcType==PathfindCell::CELL_RUBBLE ))) {
			return true;
	}
	if ( (srcType==PathfindCell::CELL_CLEAR && 
		(targetType==PathfindCell::CELL_RUBBLE ))) {
			return true;
	}

	return false;
}

inline Bool terrain(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	Int targetType = targetCell.getType();
	Int srcType = sourceCell.getType();
	if (targetType == PathfindCell::CELL_OBSTACLE) targetType = PathfindCell::CELL_CLEAR;
	if (srcType == PathfindCell::CELL_OBSTACLE) srcType = PathfindCell::CELL_CLEAR;
	if (targetType==srcType) {
		return true;
	}
	return false;
}

inline Bool crusherGround(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	Int targetType = targetCell.getType();
	Int srcType = sourceCell.getType();
	if (targetType==PathfindCell::CELL_OBSTACLE) {
		if (targetCell.isObstacleFence()) {
			if (srcType == PathfindCell::CELL_CLEAR) {
				return true;
			}
		}
	}
	if (srcType==PathfindCell::CELL_OBSTACLE) {
		if (sourceCell.isObstacleFence()) {
			if (targetType == PathfindCell::CELL_CLEAR) {
				return true;
			}
		}
	}
	return false;
}

inline Bool groundCliff(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	
	if ( (targetType==PathfindCell::CELL_CLIFF ) && 
			 (srcType==PathfindCell::CELL_CLEAR) ) {
			return true;
	}
	if ( (targetType==PathfindCell::CELL_CLEAR ) && 
			 (srcType==PathfindCell::CELL_CLIFF) ) {
			return true;
	}
	return false;
}

/// An attack search between its start and its end, so that it can go on after a success.
struct Pathfinder::AttackSearch
{
	Bool isActive = FALSE;								///< its cells are still on the lists of the context
	const Object *obj = nullptr;
	const LocomotorSet *locomotorSet = nullptr;
	const Object *victim = nullptr;
	Coord3D victimPos{};
	const Weapon *weapon = nullptr;
	Coord3D objPos{};
	ICoord2D startCellNdx{};
	const PathfindCell *startCell = nullptr;
	PathfindCell *goalCell = nullptr;			///< the victim's cell
	PathfindCell *accepted = nullptr;			///< the cell to attack from that was found last
	Int radius = 0;
	Int attackDistance = 0;
	Int cellCount = 0;
	Bool centerInCell = FALSE;
	Bool isHuman = FALSE;
	Bool isCrusher = FALSE;
	Bool checkLOS = FALSE;
};

// Around every search. The outermost one is counted and timed (nested searches add to it) and takes all nodes back at
// its end, however the search was left: a search never sees anything of the one before it. The exception is a search to go
// on with later: while keep points to true, its nodes stay.
class Pathfinder::SearchScope
{
public:
	SearchScope( Pathfinder &pathfinder, PathfindSearchKind kind, const Bool *keep = nullptr ) : m_pathfinder(pathfinder),
		m_context(pathfinder.currentContext()), m_kind(kind), m_keep(keep),
		m_outermost(m_context.counters().depth++ == 0), m_cellsBefore(m_context.counters().cells) {}
	SearchScope( const SearchScope & ) = delete;
	SearchScope &operator=( const SearchScope & ) = delete;
	~SearchScope()
	{
		PathfindCounters &counters = m_context.counters();
		--counters.depth;
		if (!m_outermost)
			return;
		if (m_keep == nullptr || !*m_keep)
		{
			if (!m_context.listsAreEmpty())
				m_pathfinder.cleanOpenAndClosedLists();
			m_context.reclaimAll();
		}
		PathfindCounters::Search &s = counters.search[m_kind];
		const double ms = m_timer.elapsedMilliseconds();
		++s.searches;
		s.cells += counters.cells - m_cellsBefore;
		s.ms += ms;
		if (ms > s.maxMs)
			s.maxMs = ms;
	}
private:
	Pathfinder &m_pathfinder;
	PathfindContext &m_context;
	const PathfindSearchKind m_kind;
	const Bool *const m_keep;
	const Bool m_outermost;
	const double m_cellsBefore;
	const Engine::ScopedTimer m_timer;
};

/**
 * One request of a batch. While searching, the unit runs its searches on this object from any thread, with the slot's own
 * context; the calls and their results are kept. While the unit takes them over (in its doPathfind), the same calls get
 * the kept results and everything else is searched there and then.
 */
class Pathfinder::BatchSlot : public PathfindServicesInterface
{
public:
	explicit BatchSlot( Pathfinder &pathfinder );
	~BatchSlot() override;
	BatchSlot( const BatchSlot & ) = delete;
	BatchSlot &operator=( const BatchSlot & ) = delete;

	PathfindContext &context( void ) { return m_context; }

	void search( ObjectID unit );									///< the only method for other threads
	Bool isGoalTaken( void );											///< true if another unit has taken the goal since the search
	Bool takeNextGoal( void );										///< look for another goal instead, if that is possible
	void discard( void );													///< delete the results nobody took
	Bool hasSameResults( const BatchSlot &other ) const;

	Path *findPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to ) override;
	Path *findClosestPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		Coord3D *to, Bool blocked, Real pathCostMultiplier, Bool moveAllies ) override;
	Path *findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		const Object *victim, const Coord3D* victimPos, const Weapon *weapon ) override;
	Path *patchPath( const Object *obj, const LocomotorSet& locomotorSet, Path *originalPath, Bool blocked ) override;
	Path *findSafePath( const Object *obj, const LocomotorSet& locomotorSet,
		const Coord3D *from, const Coord3D* repulsorPos1, const Coord3D* repulsorPos2, Real repulsorRadius ) override;
	Bool wasSearchedInVain( void ) const override { return m_searchedInVain; }

private:
	/// Arguments of a search by value. No addresses: they depend on the order in which threads allocate, and what is
	/// taken over must not.
	struct Arguments
	{
		PathfindSearchKind kind = SEARCH_KINDS;
		ObjectID unit = INVALID_ID, victim = INVALID_ID, ignoreObstacle = INVALID_ID;
		LocomotorSurfaceTypeMask surfaces = 0;
		Coord3D from{}, to{}, to2{};
		Real factor = 0.0f;
		Bool blocked = FALSE, moveAllies = FALSE;
		const WeaponTemplate *weapon = nullptr;
		UnsignedInt originalPath = 0;								///< checksum of the path to patch
		Bool operator==( const Arguments &o ) const;
	};
	struct Call
	{
		Arguments arguments;
		Path *result = nullptr;
		Coord3D adjustedTo{};												///< findClosestPath moves the goal
		Bool searchedInVain = FALSE;
	};
	enum { MAX_CALLS = 2 };

	template <class Search> Path *answer( const Arguments &arguments, Coord3D *to, Search search );
	Arguments argumentsFor( PathfindSearchKind kind, const Object *obj, const LocomotorSet &locomotorSet, const Coord3D *from );
	Bool isGoalFree( void );

	Pathfinder &m_pathfinder;
	PathfindContext m_context;
	Bool m_searching = FALSE;
	ObjectID m_unit = INVALID_ID;
	Bool m_goalWasFree = FALSE;
	Call m_calls[MAX_CALLS];
	Int m_callCount = 0;
	Int m_nextCall = 0;
	Bool m_searchedInVain = FALSE;
	AttackSearch m_attack;
};

#define dont_forceRefreshCalling
#ifdef forceRefreshCalling
extern Bool s_stopForceCalling;
#endif
