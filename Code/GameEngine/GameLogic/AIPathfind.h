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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// AIPathfind.h
// AI pathfinding system
// Author: Michael S. Booth, October 2001

#pragma once

#ifndef _PATHFIND_H_
#define _PATHFIND_H_												 

#include <memory>
#include <vector>
#include "Common/GameType.h"
#include "Common/GameMemory.h"
#include "Common/Snapshot.h"
//#include "GameLogic/Locomotor.h"	// no, do not include this, unless you like long recompiles
#include "GameLogic/LocomotorSet.h"
#include "GameLogic/GameLogic.h"

class Bridge;
class Object;
class Weapon;
class PathfindZoneManager;
class PathfindCell;

// How close is close enough when moving.

constexpr auto PATHFIND_CLOSE_ENOUGH = 1.0f;
#define PATH_MAX_PRIORITY 0x7FFFFFFF

#define INFANTRY_MOVES_THROUGH_INFANTRY


  using zoneStorageType = UnsignedShort;


//----------------------------------------------------------------------------------------------------------

/**
 * PathNodes are used to create a final Path to return from the
 * pathfinder.  Note that these are not used during the A* search.
 */
class PathNode : public MemoryPoolObject
{
public:
	PathNode();

	Coord3D *getPosition( void ) { return &m_pos; }			///< return position of this node
	const Coord3D *getPosition( void ) const { return &m_pos; }			///< return position of this node
	void setPosition( const Coord3D *pos ) { m_pos = *pos; }	///< set the position of this path node

	const Coord3D *computeDirectionVector( void );			///< compute direction to next node

	PathNode *getNext( void ) { return m_next; }				///< return next node in the path
	PathNode *getPrevious( void ) { return m_prev; }		///< return previous node in the path
	const PathNode *getNext( void ) const { return m_next; }				///< return next node in the path
	const PathNode *getPrevious( void ) const { return m_prev; }		///< return previous node in the path

	PathfindLayerEnum getLayer( void ) const { return m_layer; }				///< return layer of this node.
	void setLayer( PathfindLayerEnum layer ) { m_layer = layer; }	///< set the layer of this path node

	void setNextOptimized( PathNode *node );

	PathNode *getNextOptimized(Coord2D* dir = nullptr, Real* dist = nullptr)  	///< return next node in optimized path
	{ 
		if (dir)
			*dir = m_nextOptiDirNorm2D;
		if (dist)
			*dist = m_nextOptiDist2D;
		return m_nextOpti; 
	}

	const PathNode *getNextOptimized(Coord2D* dir = nullptr, Real* dist = nullptr) const  	///< return next node in optimized path
	{ 
		if (dir)
			*dir = m_nextOptiDirNorm2D;
		if (dist)
			*dist = m_nextOptiDist2D;
		return m_nextOpti; 
	}

	void setCanOptimize(Bool canOpt) { m_canOptimize = canOpt;}
	Bool getCanOptimize( void ) const { return m_canOptimize;}

	/// given a list, prepend this node, return new list
	PathNode *prependToList( PathNode *list );

	/// given a list, append this node, return new list.  slow implementation.
	/// @todo optimize this
	PathNode *appendToList( PathNode *list );
	
	/// given a node, append to this node
	void append( PathNode *list );
	
public:
	mutable Int					m_id; // Used in Path::xfer() to save & recreate the path list.

private:
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( PathNode, "PathNodePool"  );		///< @todo Set real numbers for mem alloc

	PathNode*						m_nextOpti;													///< next node in the optimized path
	PathNode*						m_next;															///< next node in the path
	PathNode*						m_prev;															///< previous node in the path
	Coord3D							m_pos;															///< position of node in space
	PathfindLayerEnum		m_layer;														///< Layer for this section.
	Bool								m_canOptimize;											///< True if this cell can be optimized out.

	Real								m_nextOptiDist2D;										///< if nextOpti is nonnull, the dist to it.
	Coord2D							m_nextOptiDirNorm2D;								///< if nextOpti is nonnull, normalized dir vec towards it.

};

// this doesn't actually seem to be a particularly useful win, 
// performance-wise, so I didn't enable it. (srj)
#define NO_CPOP_STARTS_FROM_PREV_SEG

struct ClosestPointOnPathInfo
{
	Real								distAlongPath;
	Coord3D							posOnPath;
	PathfindLayerEnum		layer;
};

/**
 * This class encapsulates a "path" returned by the Pathfinder.
 */
class Path : public MemoryPoolObject, public Snapshot
{
public:
	Path();
	
	PathNode *getFirstNode( void ) { return m_path; }
	PathNode *getLastNode( void ) const { return m_pathTail; }

	void updateLastNode( const Coord3D *pos );

	void prependNode( const Coord3D *pos, PathfindLayerEnum layer );				///< Create a new node at the head of the path
	void appendNode( const Coord3D *pos, PathfindLayerEnum layer );				///< Create a new node at the end of the path
	void setBlockedByAlly(Bool blocked) {m_blockedByAlly = blocked;}
	Bool getBlockedByAlly(void) {return m_blockedByAlly;}
	void optimize( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, Bool blocked );			///< Optimize the path to discard redundant nodes

	void optimizeGroundPath( Bool crusher, Int diameter );			///< Optimize the ground path to discard redundant nodes

	/// Given a location, return nearest location on path, and along-path dist to end as function result
	void computePointOnPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D& pos, ClosestPointOnPathInfo& out);

	/// Given a location, return nearest location on path, and along-path dist to end as function result
	void peekCachedPointOnPath( Coord3D& pos ) const {pos = m_cpopOut.posOnPath;}

	/// Given a flight path, compute the distance to goal (0 if we are past it) & return the goal pos.
	Real computeFlightDistToGoal( const Coord3D *pos, Coord3D& goalPos );

	/// Given a location, return closest location on path, and along-path dist to end as function result
	void markOptimized(void) {m_isOptimized = true;}

protected:
	// snapshot interface
	virtual void crc( Xfer *xfer ) override;
	virtual void xfer( Xfer *xfer ) override;
	virtual void loadPostProcess() override;

protected:
	enum {MAX_CPOP=20};			///< Max times we will return the cached cpop.
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( Path, "PathPool" );							///< @todo Set real numbers for mem alloc

	PathNode*		m_path;															///< The list of PathNode objects that define the path
	PathNode*		m_pathTail;
	Bool				m_isOptimized;											///< True if the path has been optimized
	Bool				m_blockedByAlly;										///< An ally needs to move off of this path.
	// caching info for computePointOnPath.
	Bool										m_cpopValid;
	Int											m_cpopCountdown;				///< We only return the same cpop MAX_CPOP times.  It is occasionally possible to get stuck.
	Coord3D									m_cpopIn;
	ClosestPointOnPathInfo	m_cpopOut;
	const PathNode*					m_cpopRecentStart;
};

//----------------------------------------------------------------------------------------------------------

// See GameType.h for
// enum {LAYER_INVALID = 0, LAYER_GROUND = 1, LAYER_TOP=2 };

// Fits in 4 bits for now
enum {MAX_WALL_PIECES = 128};

class PathfindContext;

/**
 * This represents one cell in the pathfinding grid.
 * These cells categorize the world into idealized cellular states,
 * and are also used for efficient A* pathfinding.
 * The cell holds what lies on the map: terrain, obstacle and the units that stand on it or head for it. What a search
 * notes about a cell (costs, parent, open and closed list) is in PathfindContext.
 */
class PathfindCell
{
public:

	enum CellType
	{
		CELL_CLEAR		= 0x00,									///< clear, unobstructed ground
		CELL_WATER		= 0x01,									///< water area
		CELL_CLIFF		= 0x02,									///< steep altitude change
		CELL_RUBBLE		= 0x03,									///< Cell is occupied by rubble.
		CELL_OBSTACLE	= 0x04,									///< Occupied by a structure
		CELL_BRIDGE_IMPASSABLE = 0x05,				///< Piece of a bridge that is impassable.
		CELL_IMPASSABLE = 0x06								///< Just plain impassable except for aircraft.
	};

	enum CellFlags
	{
		NO_UNITS		= 0x00,						///< No units in this cell.
		UNIT_GOAL		= 0x01,						///< A unit is heading to this cell.
		UNIT_PRESENT_MOVING	= 0x02,		///< A unit is moving through this cell.
		UNIT_PRESENT_FIXED	= 0x03,		///< A unit is stationary in this cell.
		UNIT_GOAL_OTHER_MOVING	= 0x05		///< A unit is moving through this cell, and another unit has this as it's goal.
	};

	/// reset the cell
	void reset( );

	PathfindCell(void);

	Bool setTypeAsObstacle( Object *obstacle, Bool isFence );				///< flag this cell as an obstacle, from the given one
	Bool removeObstacle( Object *obstacle );				///< unflag this cell as an obstacle, from the given one
	void setType( CellType type );	///< set the cell type
	CellType getType( void ) const { return static_cast<CellType>(m_type); }				///< get the cell type
	CellFlags getFlags( void ) const { return static_cast<CellFlags>(m_flags); }				///< get the cell type
	/// Whether a unit, an aircraft or an obstacle has claimed the cell. Such cells do not count for the limits of a search,
	/// which would otherwise give up earlier the more units stand around.
	inline Bool isClaimed(void) const {return m_flags != NO_UNITS || m_aircraftGoal || m_obstacleID != INVALID_ID;}
	Bool isAircraftGoal( void) const {return m_aircraftGoal != 0;}

	Bool isObstaclePresent( ObjectID objID ) const;					///< return true if the given object ID is registered as an obstacle in this cell

	Bool isObstacleTransparent( ) const{return m_obstacleIsTransparent; }					///< return true if the obstacle in the cell is KINDOF_CAN_SEE_THROUGHT_STRUCTURE

	Bool isObstacleFence( void ) const {return m_obstacleIsFence; }///< return true if the given obstacle in the cell is a fence.

	Bool getPinched(void) const {return m_pinched;}
	void setPinched(Bool pinch) {m_pinched = pinch;	}

	/// Save game: replace the unit markings (goal, position, aircraft goal) without the checks of the setters
	void friend_setUnitMarks(ObjectID goalUnit, ObjectID posUnit, ObjectID goalAircraft, Int flags);
	enum { ZONE_BITS = 14, MAX_ZONE = (1 << ZONE_BITS) - 1 };
	zoneStorageType getZone(void) const {return m_zone;}
	void setZone(zoneStorageType zone) {m_zone = zone;}
	void setGoalUnit(ObjectID unit);
	void setGoalAircraft(ObjectID unit);
	void setPosUnit(ObjectID unit);
	ObjectID getGoalUnit(void) const {return m_goalUnitID;}
	ObjectID getGoalAircraft(void) const {return m_goalAircraftID;}
	ObjectID getPosUnit(void) const {return m_posUnitID;}

	ObjectID getObstacleID(void) const {return m_obstacleID;}

	void setLayer( PathfindLayerEnum layer ) { m_layer = layer; }	///< set the cell layer
	PathfindLayerEnum getLayer( void ) const { return static_cast<PathfindLayerEnum>(m_layer); }				///< get the cell layer

	void setConnectLayer( PathfindLayerEnum layer ) { m_connectsToLayer = layer; }	///< set the cell layer	connect id
	PathfindLayerEnum getConnectLayer( void ) const { return static_cast<PathfindLayerEnum>(m_connectsToLayer); }				///< get the cell layer connect id

private:
	friend class PathfindContext;
	void clearObstacle(void);

	// What every step of a search reads comes first.
	UnsignedInt m_index;		///< number of the cell in PathfindContext
	ObjectID m_posUnitID;  ///< The objectID of the ground unit that is occupying this cell.
	zoneStorageType m_zone:ZONE_BITS;			///< Zone. Each zone is a set of adjacent terrain type.  If from & to in the same zone, you can successfully pathfind.  If not,
														// you still may be able to if you can cross multiple terrain types.
	UnsignedShort m_aircraftGoal:1; //< This is an aircraft goal cell.
	UnsignedShort m_pinched:1; //< This cell is surrounded by obstacle cells.
	UnsignedByte m_type:4;			///< what type of cell terrain this is.  
	UnsignedByte m_flags:4;			///< what type of units are in or moving through this cell.
	UnsignedByte m_connectsToLayer:4;	///< This cell can pathfind onto this layer, if > LAYER_TOP.
	UnsignedByte m_layer:4;					 ///< Layer of this cell.
	ObjectID m_goalUnitID; ///< The objectID of the ground unit whose goal this is.
	ObjectID m_goalAircraftID; ///< The objectID of the aircraft whose goal this is.
	ObjectID m_obstacleID;	///< the object ID who overlaps this cell
	UnsignedByte m_obstacleIsFence:1;///< True if occupied by a fence.
	UnsignedByte m_obstacleIsTransparent:1;///< True if obstacle is transparent
};

using PathfindCellP = PathfindCell *;

enum PathfindSearchKind { SEARCH_PATH, SEARCH_CLOSEST, SEARCH_ATTACK, SEARCH_SAFE, SEARCH_PATCH, SEARCH_COST,
	SEARCH_GROUND, SEARCH_HIERARCHICAL, SEARCH_MOVE_AWAY, SEARCH_KINDS };

/// What the searches of a context count. Statistics (not saved, not in the CRC), except for the number of cells: it
/// also counts towards the cell budget per tick.
struct PathfindCounters
{
	struct Search
	{
		UnsignedInt searches = 0;
		double cells = 0.0;
		double ms = 0.0;
		double maxMs = 0.0;
	};
	Search search[SEARCH_KINDS];				///< outermost searches only
	UnsignedInt depth = 0;							///< nesting of searches
	double cells = 0.0;									///< cells released from the lists after searches
	double lineCalls = 0.0;							///< line of sight towards the goal, one per expansion
	double lineSteps = 0.0;
	double lineAborts = 0.0;
	UnsignedInt exhausted = 0;					///< requests for a node while none was left
	UnsignedInt pathFailed = 0;					///< failed searches of findPath, and those of them that ran out of nodes
	UnsignedInt pathFailedExhausted = 0;

	void add( const PathfindCounters &from );
};

/**
 * What a search notes about the cells, apart from the map itself: a fixed supply of nodes, which cell has which node,
 * and the open and closed lists. A second context allows a second search on the same map at the same time.
 *
 * A cell "has info" while it holds a node. A search stops when no node is left. After each search all nodes are free
 * again, so its result depends only on the map and its arguments, not on the context or on earlier searches.
 *
 * The open list is an indexed binary heap. The key is (cost at insertion, running insertion number), so cells of
 * equal cost come out in insertion order (FIFO). Path results depend on this order and must stay deterministic.
 * Nothing here is part of the CRC or the save game.
 */
class PathfindContext
{
public:
	PathfindContext( void );

	enum { NODE_COUNT = 30000 };

	enum : UnsignedShort { NO_NODE = NODE_COUNT };		///< also the number of an empty node that stands for "no info"
	enum : UnsignedInt { NO_CELL = 0xFFFFFFFFu };

	/// What a search notes about one cell.
	struct Node
	{
		Bool isListed( void ) const { return (open | closed) != 0; }

		/// Remembered result of the fixed checks of a line-of-sight step into this cell (Pathfinder::lineStepBlocked);
		/// only valid for the generation it was stored with.
		Bool getLineMemo( UnsignedInt generation, Bool &blocked ) const
		{
			if ((lineMemo >> 1) != generation)
				return false;
			blocked = (lineMemo & 1) != 0;
			return true;
		}
		void setLineMemo( UnsignedInt generation, Bool blocked ) { lineMemo = (generation << 1) | (blocked ? 1u : 0u); }

		UnsignedInt cell;							///< number of the cell that holds the node or held it last
		UnsignedInt lineMemo;					///< line-of-sight step into this cell: generation << 1 | blocked; 0 = none
		UnsignedInt totalCost, costSoFar;	///< cost estimates for A* search, at most MAX_COST
		UnsignedShort heapIndex;			///< position in the open list, valid only while open
		UnsignedShort parent;					///< node of the "parent" cell from pathfinder; next free node while free
		UnsignedShort next, prev;			///< links of the closed list
		Short x, y;										///< position given when the cell got its info
		UnsignedByte open;						///< bytes, not bits: compilers pack bits after the shorts differently
		UnsignedByte closed;
		UnsignedByte blockedByAlly;		///< True if this cell is blocked by an allied unit.
	};

	static_assert(sizeof(Node) == 32, "addressed by a shift, two to a cache line");

	/// The node of a cell, valid until the cell gets or loses its info; an empty one that must not be changed if the cell
	/// has none. Loops that need several values of a cell look it up once.
	Node &node( const PathfindCell *cell ) { return m_nodes[nodeOf(cell)]; }
	const Node &node( const PathfindCell *cell ) const { return m_nodes[nodeOf(cell)]; }
	Bool isEmpty( const Node &n ) const { return &n == &m_nodes[NO_NODE]; }

	void clear( void );																		///< forget all cells
	void addCells( PathfindCell *cells, Int count );			///< number the cells of a new grid or layer
	void shareCells( const PathfindContext &from );				///< work on the same map as another context, which must outlive this one

	/// The context the searches of this thread use; null: that of the pathfinder.
	static PathfindContext *getActive( void );
	class Activate
	{
	public:
		explicit Activate( PathfindContext &context );
		~Activate();
		Activate( const Activate & ) = delete;
		Activate &operator=( const Activate & ) = delete;
	private:
		PathfindContext *m_previous;
	};

	PathfindCounters &counters( void ) { return m_counters; }
	const PathfindCounters &counters( void ) const { return m_counters; }

	Bool hasInfo( const PathfindCell *cell ) const { return m_nodeOf[cell->m_index] != NO_NODE; }
	Bool allocateInfo( PathfindCell *cell, const ICoord2D &pos );	///< false if no node is left
	void releaseInfo( PathfindCell *cell );								///< does nothing while the cell is on a list
	void reclaimAll( void );															///< at the end of a search; the lists must be empty

	// All of the following need a cell with info.
	UnsignedShort getX( const PathfindCell *cell ) const { return static_cast<UnsignedShort>(node(cell).x); }
	UnsignedShort getY( const PathfindCell *cell ) const { return static_cast<UnsignedShort>(node(cell).y); }
	Bool isOpen( const PathfindCell *cell ) const { return node(cell).open != 0; }
	Bool isClosed( const PathfindCell *cell ) const { return node(cell).closed != 0; }
	Bool isListed( const PathfindCell *cell ) const 	///< also without info
	{
		const Bool listed = (m_nodeOf[cell->m_index] & LISTED) != 0;
		DEBUG_ASSERTCRASH(listed == node(cell).isListed(), ("The mark does not match the node."));
		return listed;
	}
	Bool isBlockedByAlly( const PathfindCell *cell ) const { return node(cell).blockedByAlly != 0; }
	void setBlockedByAlly( const PathfindCell *cell, Bool blocked ) { node(cell).blockedByAlly = blocked ? 1 : 0; }

	UnsignedInt getCostSoFar( const PathfindCell *cell ) const { return node(cell).costSoFar; }
	UnsignedInt getTotalCost( const PathfindCell *cell ) const { return node(cell).totalCost; }
	/// Highest cost the key of the open list can hold. Costs stop there: if they wrapped around, a detour would look
	/// cheap, and two cells could end up as each other's parent.
	static constexpr UnsignedInt COST_BITS = 24, MAX_COST = (1u << COST_BITS) - 1;
	static UnsignedInt clampCost( UnsignedInt cost ) { return cost < MAX_COST ? cost : MAX_COST; }
	void setCostSoFar( const PathfindCell *cell, UnsignedInt cost ) { node(cell).costSoFar = clampCost(cost); }
	void setTotalCost( const PathfindCell *cell, UnsignedInt cost ) { node(cell).totalCost = clampCost(cost); }

	UnsignedInt costToGoal( const PathfindCell *cell, const PathfindCell *goal ) const;	///< estimated cost to reach the goal cell
	UnsignedInt costToHierGoal( const PathfindCell *cell, const PathfindCell *goal ) const;

	/// What the cost of a step depends on at the parent cell; the same for all neighbors.
	struct StepOrigin
	{
		Int x, y;
		Int costSoFar;
		Bool hasPrevious;		///< false for the first cell of the path
		ICoord2D direction;	///< from the parent to the cell before it
	};
	StepOrigin getStepOrigin( const PathfindCell *parent ) const;
	static UnsignedInt stepCost( const PathfindCell *cell, const Node &n, const StepOrigin &origin );	///< cost so far when coming from the origin
	UnsignedInt costFromParent( const PathfindCell *cell, const PathfindCell *parent ) const { return stepCost(cell, node(cell), getStepOrigin(parent)); }

	PathfindCell *getParent( const PathfindCell *cell ) const { return cellAt(node(cell).parent); }	///< also without info
	void setParent( const PathfindCell *cell, const PathfindCell *parent ) { setParent(node(cell), parent); }
	void setParent( Node &n, const PathfindCell *parent );		///< parent is a neighbor or on another layer
	void setParentHierarchical( const PathfindCell *cell, const PathfindCell *parent ) { node(cell).parent = nodeOf(parent); }
	void clearParent( const PathfindCell *cell ) { node(cell).parent = NO_NODE; }

	void startWith( PathfindCell *startCell, const PathfindCell *goalCell );	///< reset the values of the start cell and mark it open; goalCell may be null
	Bool listsAreEmpty( void ) const { return m_heap.empty() && m_closed == NO_NODE; }
	Int releaseLists( void );															///< empty both lists and release their cells; returns their number

	Bool openIsEmpty( void ) const { return m_heap.empty(); }
	PathfindCell *getOpenHead( void ) const { return m_heap.empty() ? nullptr : cellAt(static_cast<UnsignedShort>(m_heap[0])); }	///< cheapest cell, null if empty; the node number is the lowest 16 bits of the key
	void initOpen( PathfindCell *startCell );							///< drop any previous content and start with the start cell
	void insertOpen( PathfindCell *cell );								///< insert in cost order, behind cells of equal cost
	void removeOpen( PathfindCell *cell );								///< remove from anywhere in the list
	Int getOpenCount( void ) const { return static_cast<Int>(m_heap.size()); }
	PathfindCell *getOpenAt( Int ndx ) const;							///< heap order, not sorted (debug display only)

	void dropClosed( void ) { m_closed = NO_NODE; }				///< forget the list without releasing its cells
	void insertClosed( PathfindCell *cell );
	void removeClosed( PathfindCell *cell );
	PathfindCell *getFirstClosed( void ) const { return cellAt(m_closed); }
	PathfindCell *getNextClosed( const PathfindCell *cell ) const { return cellAt(node(cell).next); }

	Bool isTunneling( void ) const { return m_isTunneling; }		///< true if the search started in an obstacle
	void setTunneling( Bool tunneling ) { m_isTunneling = tunneling; }
	ObjectID getIgnoreObstacleID( void ) const { return m_ignoreObstacleID; }
	void setIgnoreObstacleID( ObjectID id ) { m_ignoreObstacleID = id; }
	Bool isSearchedInVain( void ) const { return m_searchedInVain; }		///< the last findPath examined cells and found no way
	void setSearchedInVain( Bool inVain ) { m_searchedInVain = inVain; }

	// Zone blocks the search may enter, set by the hierarchical search. All cells are given in map coordinates.
	void setBlockExtent( const ICoord2D &extent );				///< sets all blocks passable
	void setAllPassable( Bool passable );
	void setPassable( Int cellX, Int cellY, Bool passable );
	Bool isPassable( Int cellX, Int cellY ) const;
	Bool clipIsPassable( Int cellX, Int cellY ) const;		///< false off the map
	void setBlockPassable( Int block, Bool passable ) { m_passable[block] = passable != 0; }	///< block: x * extent.y + y
	Bool isBlockPassable( Int block ) const { return m_passable[block] != 0; }

	// The fixed checks of a line-of-sight step depend only on the search and on map state that does not change
	// during a search; their result is remembered per cell for one generation. A new generation starts after
	// every search and whenever what the checks depend on changes.
	struct LineMemoContext
	{
		const Object *obj = nullptr;
		ObjectID objID = INVALID_ID;
		Int radius = 0;
		Bool centerInCell = FALSE;
		Bool isHuman = FALSE;
		Bool isCrusher = FALSE;
		LocomotorSurfaceTypeMask surfaces = 0;
		ObjectID ignoreObstacleID = INVALID_ID;
		IRegion2D logicalExtent{};
		Bool sameAs(const LineMemoContext &o) const
		{
			return obj == o.obj && objID == o.objID && radius == o.radius && centerInCell == o.centerInCell
				&& isHuman == o.isHuman && isCrusher == o.isCrusher && surfaces == o.surfaces
				&& ignoreObstacleID == o.ignoreObstacleID
				&& logicalExtent.lo.x == o.logicalExtent.lo.x && logicalExtent.lo.y == o.logicalExtent.lo.y
				&& logicalExtent.hi.x == o.logicalExtent.hi.x && logicalExtent.hi.y == o.logicalExtent.hi.y;
		}
	};
	void useLineMemoFor( const LineMemoContext &what );
	void nextLineMemoGeneration( void );
	UnsignedInt getLineMemoGeneration( void ) const { return m_lineMemoGeneration; }

private:
	// The highest bit of an entry of m_nodeOf repeats whether the node is on a list: most neighbors a search looks at are,
	// and this way their nodes need not be read.
	static constexpr UnsignedShort LISTED = 0x8000;
	static_assert(NO_NODE < LISTED, "node numbers and the mark share an entry");
	UnsignedShort nodeOf( const PathfindCell *cell ) const { return static_cast<UnsignedShort>(m_nodeOf[cell->m_index] & (LISTED - 1)); }
	/// Call after every change of open or closed.
	void updateListed( const Node &n ) { m_nodeOf[n.cell] = static_cast<UnsignedShort>((m_nodeOf[n.cell] & (LISTED - 1)) | (n.isListed() ? LISTED : 0)); }

	PathfindCell *cellAt( UnsignedShort ndx ) const { return ndx == NO_NODE ? nullptr : m_cellTable[m_nodes[ndx].cell]; }

	void push( UnsignedShort ndx );
	void release( UnsignedShort ndx );
	void siftUp( size_t ndx );
	void siftDown( size_t ndx );

	std::vector<Node> m_nodes;						///< NODE_COUNT nodes and the empty one
	std::vector<UnsignedShort> m_nodeOf;	///< node of each cell, with the mark LISTED
	std::vector<PathfindCell *> m_cells;	///< the cells in the order of their numbers; empty if shared
	PathfindCell *const *m_cellTable = nullptr;	///< own or shared cells
	std::vector<UnsignedInt64> m_heap;		///< open list: cost, insertion number, node number
	UnsignedInt m_nextSeq;								///< insertion number of the next cell in the open list
	UnsignedShort m_closed;								///< first node of the closed list
	UnsignedShort m_used;									///< nodes handed out so far in this search
	UnsignedShort m_firstFree;						///< first of the nodes given back
	PathfindCounters m_counters;

	Bool m_isTunneling;
	Bool m_searchedInVain = FALSE;
	ObjectID m_ignoreObstacleID;
	std::vector<UnsignedByte> m_passable;	///< by zone block
	ICoord2D m_blockExtent;
	LineMemoContext m_lineMemoContext;
	UnsignedInt m_lineMemoGeneration;
};


// how close a unit has to be in z to interact with the layer.
constexpr auto LAYER_Z_CLOSE_ENOUGH_F = 10.0f;
/**
 * This class represents a bridge in the map. This is effectively
 * a sub-rectangle of the big pathfind map.
 */
class PathfindLayer
{
public:
	PathfindLayer();
	~PathfindLayer();
public:
	void reset(void);
	Bool init(Bridge *theBridge, PathfindLayerEnum layer);
	void allocateCells(const IRegion2D *extent);
	void allocateCellsForWallLayer(const IRegion2D *extent, ObjectID *wallPieces, Int numPieces);
	void classifyCells();
	void classifyWallCells(ObjectID *wallPieces, Int numPieces);
	Bool setDestroyed(Bool destroyed);
	Bool isUnused(void); // True if it doesn't contain a bridge.
	Bool isDestroyed(void) {return m_destroyed;} // True if it has been destroyed.
	PathfindCell *getCell(Int x, Int y);
	void addCellsTo(PathfindContext &context) {if (m_blockOfMapCells) context.addCells(m_blockOfMapCells, m_width*m_height);}
	PathfindCell *friend_getCellAtIndex(Int i, Int j) {return (m_layerCells && i>=0 && i<m_width && j>=0 && j<m_height) ? &m_layerCells[i][j] : nullptr;}
	Int friend_getWidth(void) const {return m_layerCells ? m_width : 0;}
	Int friend_getHeight(void) const {return m_layerCells ? m_height : 0;}
	ICoord2D friend_getOrigin(void) const {ICoord2D o; o.x = m_xOrigin; o.y = m_yOrigin; return o;}
	Int getZone(void) {return m_zone;}
	void setZone(Int zone) {m_zone = zone;}
	void applyZone(void); // Propagates m_zone to all cells.
	void getStartCellIndex(ICoord2D *start) {*start = m_startCell;}
	void getEndCellIndex(ICoord2D *end) {*end = m_endCell;}

	ObjectID getBridgeID(void);
	Bool connectsZones(PathfindZoneManager *zm, const LocomotorSet& locomotorSet,Int zone1, Int zone2);
	Bool isPointOnWall(ObjectID *wallPieces, Int numPieces, const Coord3D *pt);

#if defined _DEBUG
	void doDebugIcons(void) ;
#endif
protected:
	void classifyLayerMapCell( Int i, Int j , PathfindCell *cell, Bridge *theBridge);
	void classifyWallMapCell( Int i, Int j, PathfindCell *cell , ObjectID *wallPieces, Int numPieces);

private:
	PathfindCell *m_blockOfMapCells;		///< Pathfinding map - contains iconic representation of the map
	PathfindCell **m_layerCells;		///< Pathfinding map indexes - contains matrix indexing into the map.
	Int m_width;		// Number of cells in x
	Int m_height;		// Number of cells in y
	Int m_xOrigin;	// Index of first cell in x
	Int m_yOrigin;	// Index of first cell in y
	ICoord2D m_startCell; // pathfind cell indexes for center cell on the from side.
	ICoord2D m_endCell; // pathfind cell indexes for center cell on the to side.

	PathfindLayerEnum m_layer;
	Int m_zone;			// Whole bridge is in same zone.
	Bridge *m_bridge; // Corresponding bridge in TerrainLogic.
	Bool m_destroyed;


};


constexpr auto PATHFIND_CELL_SIZE = 10;
#define PATHFIND_CELL_SIZE_F	10.0f

enum { PATHFIND_QUEUE_LEN=512};

struct TCheckMovementInfo;

/** 
 * This class is a helper class for zone manager.  It maintains information regarding the 
 * LocomotorSurfaceTypeMask equivalencies within a ZONE_BLOCK_SIZE x ZONE_BLOCK_SIZE area of 
 * cells.  This is used in hierarchical pathfinding to find the best coarse path at the 
 * block level.
 */
class ZoneBlock
{
public: 

	ZoneBlock();
	~ZoneBlock();  // not virtual, please don't override without making virtual.  jba.

	void blockCalculateZones(	PathfindCell **map, PathfindLayer layers[], const IRegion2D &bounds);	///< Does zone calculations.  
	zoneStorageType getEffectiveZone(LocomotorSurfaceTypeMask acceptableSurfaces, Bool crusher, zoneStorageType zone) const;

	Bool getInteractsWithBridge(void) const {return m_interactsWithBridge;}
	void setInteractsWithBridge(Bool interacts) {m_interactsWithBridge = interacts;}

	void xferZones(Xfer *xfer, Bool &passable);	///< save game: the zones and equivalency tables of this block; passable: its flag in PathfindContext

protected:
	void allocateZones(void);
	void freeZones(void);

protected:
	ICoord2D		m_cellOrigin;

	zoneStorageType m_firstZone; // First zone in this block.
	UnsignedShort m_numZones;	 // Number of zones in this block.  If == 1, there is only one zone, and 
														 // no zone equivalency arrays will be allocated.


	UnsignedShort m_zonesAllocated;
	zoneStorageType *m_groundCliffZones;
	zoneStorageType *m_groundWaterZones;
	zoneStorageType *m_groundRubbleZones;
	zoneStorageType *m_crusherZones;
	Bool					m_interactsWithBridge;
};
using ZoneBlockP = ZoneBlock *;

/**
 * This class manages the zones in the map.  A zone is an area in the map that
 * is one contiguous type of terrain (clear, cliff, water, building).  If 
 * a unit is in a zone, and wants to move to another location, the destination 
 * zone has to be the same, or it can't get there.
 * There are equivalency tables for meta-zones.  For example, an amphibious craft can 
 * travel through water and clear cells. 
 */
class PathfindZoneManager
{
public:
	enum {INITIAL_ZONES = 256};
	enum {ZONE_BLOCK_SIZE = 10};	// Zones are calculated in blocks of 20x20.  This way, the raw zone numbers can be used to 
	enum {UNINITIALIZED_ZONE = 0};
																// compute hierarchically between the 20x20 blocks of cells. jba.
	PathfindZoneManager();
	~PathfindZoneManager();

	void reset(void);

	Bool needToCalculateZones(void) const {return m_nextFrameToCalculateZones <= TheGameLogic->getFrame() ;} ///< Returns true if the zones need to be recalculated.
 	void markZonesDirty( Bool insert ) ; ///< Called when the zones need to be recalculated.
 	void updateZonesForModify( PathfindCell **map,  PathfindLayer layers[], const IRegion2D &structureBounds, const IRegion2D &globalBounds ) ; ///< Called to recalculate an area when a structure has been removed.
	void calculateZones(	PathfindCell **map, PathfindLayer layers[], const IRegion2D &bounds);	///< Does zone calculations.  
	zoneStorageType getEffectiveZone(LocomotorSurfaceTypeMask acceptableSurfaces, Bool crusher, zoneStorageType zone) const;
	zoneStorageType getEffectiveTerrainZone(zoneStorageType zone) const;

	zoneStorageType getNextZone(void);

	void getExtent(ICoord2D &extent) const {extent = m_zoneBlockExtent;}

	/// return zone relative the the block zone that this cell resides in.
	zoneStorageType getBlockZone(LocomotorSurfaceTypeMask acceptableSurfaces, Bool crusher, Int cellX, Int cellY, PathfindCell **map) const;
	void allocateBlocks(const IRegion2D &globalBounds);

	/// Save game: zones are only recalculated now and then and patched in between, so a recalculation on
	/// load would give other zones than the running game has.
	void xferZones(Xfer *xfer, PathfindContext &context);
	Int friend_getZonesAllocated(void) const {return m_groundCliffZones ? m_zonesAllocated : 0;}

	void setBridge(Int cellX, Int cellY, Bool bridge);
	Bool interactsWithBridge(Int cellX, Int cellY) const; 

private:
	void allocateZones(void);
	void freeZones(void);
	void freeBlocks(void);

private:
	ZoneBlock			*m_blockOfZoneBlocks;			///< Zone blocks - Info for hierarchical pathfinding at a "blocky" level.
	ZoneBlock			**m_zoneBlocks;						///< Zone blocks as a matrix - contains matrix indexing into the map.
	ICoord2D			m_zoneBlockExtent;				///< Zone block extents. Not the same scale as the pathfind extents.

	UnsignedShort m_maxZone;								///< Max zone used.
	UnsignedInt		m_nextFrameToCalculateZones;		///< WHen should I recalculate, next?.
	UnsignedShort m_zonesAllocated;
	zoneStorageType *m_groundCliffZones;
	zoneStorageType *m_groundWaterZones;
	zoneStorageType *m_groundRubbleZones;
	zoneStorageType *m_terrainZones;
	zoneStorageType *m_crusherZones;
	zoneStorageType *m_hierarchicalZones;
};

/** 
 * The pathfinding services interface provides access to the 3 expensive path find calls:
 * findPath, findClosestPath, and findAttackPath.
 * It is only available to units when their ai interface doPathfind method is called.
 * This allows the pathfinder to spread out the pathfinding over a number of frames 
 * when a lot of units are trying to pathfind all at the same time.
 */
class PathfindServicesInterface {
public:
	virtual ~PathfindServicesInterface() = default;
	virtual Path *findPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
		const Coord3D *to )=0;	///< Find a short, valid path between given locations
	/** Find a short, valid path to a location NEAR the to location.
		This succeds when the destination is unreachable (like inside a building).
		If the destination is unreachable, it will adjust the to point.  */
	virtual Path *findClosestPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		Coord3D *to, Bool blocked, Real pathCostMultiplier, Bool moveAllies )=0;	

	/** Find a short, valid path to a location that obj can attack victim from.  */
	virtual Path *findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		const Object *victim, const Coord3D* victimPos, const Weapon *weapon )=0;	

	/** Patch to the exiting path from the current position, either because we became blocked, 
  or because we had to move off the path to avoid other units. */
	virtual Path *patchPath( const Object *obj, const LocomotorSet& locomotorSet, 
		Path *originalPath, Bool blocked ) = 0;

	/** Find a short, valid path to a location that is away from the repulsors.  */
	virtual Path *findSafePath( const Object *obj, const LocomotorSet& locomotorSet, 
		const Coord3D *from, const Coord3D* repulsorPos1, const Coord3D* repulsorPos2, Real repulsorRadius ) = 0;	

	/** Whether the last findPath looked through the map and found no way, rather than giving up at once. */
	virtual Bool wasSearchedInVain( void ) const = 0;
};

/**
 * The Pathfinding engine itself.
 */
struct ExamineCellsStruct;

class Pathfinder : PathfindServicesInterface, public Snapshot
{
// The following routines are private, but available through the doPathfind callback to aiInterface. jba.
private:
	virtual Path *findPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to) override;	///< Find a short, valid path between given locations
	/** Find a short, valid path to a location NEAR the to location.
		This succeds when the destination is unreachable (like inside a building).
		If the destination is unreachable, it will adjust the to point.  */
	virtual Path *findClosestPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		Coord3D *to, Bool blocked, Real pathCostMultiplier, Bool moveAllies ) override;	

	/** Find a short, valid path to a location that obj can attack victim from.  */
	virtual Path *findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		const Object *victim, const Coord3D* victimPos, const Weapon *weapon ) override;	

	/** Find a short, valid path to a location that is away from the repulsors.  */
	virtual Path *findSafePath( const Object *obj, const LocomotorSet& locomotorSet, 
		const Coord3D *from, const Coord3D* repulsorPos1, const Coord3D* repulsorPos2, Real repulsorRadius ) override;	

	/** Patch to the exiting path from the current position, either because we became blocked, 
  or because we had to move off the path to avoid other units. */
	virtual Path *patchPath( const Object *obj, const LocomotorSet& locomotorSet, 
		Path *originalPath, Bool blocked ) override;

public:
	Pathfinder( void );
	~Pathfinder() ;

	void reset( void );														///< Reset system in preparation for new map

	// --------------- inherited from Snapshot interface --------------
	void crc( Xfer *xfer ) override;
	void xfer( Xfer *xfer ) override;
	void loadPostProcess( void ) override;

	/// Unit and obstacle markings of the ground cells, for deep CRC dumps only
	void xferCellsForDiagnosis( Xfer *xfer );

	/// Restore the unit markings of a loaded save game; call after everything else has been loaded
	void friend_applyLoadedUnitMarks( void );
	void checkLoadedZones( void );		///< throws if a loaded cell zone is outside the zone tables

	Bool clientSafeQuickDoesPathExist( const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to );  ///< Can we build any path at all between the locations	(terrain & buildings check - fast)
	Bool clientSafeQuickDoesPathExistForUI( const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to );  ///< Can we build any path at all between the locations	(terrain onlyk - fast)
	Bool slowDoesPathExist( Object *obj, const Coord3D *from, 
		const Coord3D *to, ObjectID ignoreObject=INVALID_ID );  ///< Can we build any path at all between the locations	(terrain, buildings & units check - slower)

	Bool queueForPath(ObjectID id);	 ///< The object wants to request a pathfind, so put it on the list to process.
	void processPathfindQueue(void); ///< Process some or all of the queued pathfinds.
	Bool wasSearchedInVain( void ) const override;
	UnsignedInt getWayOpenedFrame( void ) const { return m_wayOpenedFrame; }	///< when an obstacle went or a bridge was repaired last
	/// PATHFINDING line of the runner log: time of the queue per tick with requests, requests, cells, queue length,
	/// requests per tick and the longest batch (empty if there were none).
	void formatStatistics( char *text, size_t size ) const;
	/// PATHFINDING_KINDS line: per kind of search (outermost call only) count, cells and time; the line of sight at
	/// the start of each expansion (calls, steps, aborts) and searches that ran out of cell infos.
	void formatSearchStatistics( char *text, size_t size ) const;
	class SearchScope;
	void forceMapRecalculation( );	///< Force pathfind map recomputation. If region is given, only that area is recomputed

	/** Returns an aircraft path to the goal.  */
	Path *getAircraftPath( const Object *obj, const Coord3D *to); 
	Path *findGroundPath( const Coord3D *from, const Coord3D *to, Int pathRadius,
		Bool crusher);	///< Find a short, valid path of the desired width on the ground.

	void addObjectToPathfindMap( class Object *obj );				///< Classify the given object's cells in the map
	void removeObjectFromPathfindMap( class Object *obj );	///< De-classify the given object's cells in the map

	void removeUnitFromPathfindMap( Object *obj );	///< De-classify the given mobile unit's cells in the map
	void updateGoal( Object *obj, const Coord3D *newGoalPos, PathfindLayerEnum layer);		///< Update the given mobile unit's cells in the map
	void updateAircraftGoal( Object *obj, const Coord3D *newGoalPos);		///< Update the given aircraft unit's cells in the map
	void removeGoal( Object *obj);		///< Removes the given mobile unit's goal cells in the map
	void updatePos( Object *obj, const Coord3D *newPos);		///< Update the given mobile unit's cells in the map
	void removePos( Object *obj);		///< Removes the unit's position cells from the map

	Bool moveAllies(Object *obj, Path *path);

	// NOTE - The object MUST NOT MOVE between the call to createAWall... and removeWall...
	// or BAD THINGS will happen.  jba.
	void createAWallFromMyFootprint( Object *obj ) {internal_classifyObjectFootprint(obj, true);}  // Temporarily treat this object as an obstacle.
	void removeWallFromMyFootprint( Object *obj ){internal_classifyObjectFootprint(obj, false);}   // Undo createAWallFromMyFootprint.

	Path *getMoveAwayFromPath(Object *obj, Object *otherObj, Path *pathToAvoid, Object *otherObj2, Path *pathToAvoid2);

	void changeBridgeState( PathfindLayerEnum layer, Bool repaired );

	Bool findBrokenBridge(const LocomotorSet &locomotorSet, const Coord3D *from, const Coord3D *to, ObjectID *bridgeID);

	void newMap(void);

	PathfindCell *getCell( PathfindLayerEnum layer, Int x, Int y );							///< Return the cell at grid coords (x,y)
	PathfindCell *getCell( PathfindLayerEnum layer, const Coord3D *pos );				///< Given a position, return associated grid cell
	PathfindCell *getClippedCell( PathfindLayerEnum layer, const Coord3D *pos );				///< Given a position, return associated grid cell
	void clip(Coord3D *from, Coord3D *to);
	Bool worldToCell( const Coord3D *pos, ICoord2D *cell );	///< Given a world position, return grid cell coordinate

	const ICoord2D *getExtent(void) const {return &m_extent.hi;}
	
	void setIgnoreObstacleID( ObjectID objID );					///< if non-zero, the pathfinder will ignore the given obstacle

	Bool validMovementPosition( Bool isCrusher, LocomotorSurfaceTypeMask acceptableSurfaces, PathfindCell *toCell, PathfindCell *fromCell = nullptr );		///< Return true if given position is a valid movement location
	Bool validMovementPosition( Bool isCrusher, PathfindLayerEnum layer, const LocomotorSet& locomotorSet, Int x, Int y );					///< Return true if given position is a valid movement location
	Bool validMovementPosition( Bool isCrusher, PathfindLayerEnum layer, const LocomotorSet& locomotorSet, const Coord3D *pos );		///< Return true if given position is a valid movement location
	Bool validMovementTerrain( PathfindLayerEnum layer, const Locomotor* locomotor, const Coord3D *pos );		///< Return true if given position is a valid movement location

	Locomotor* chooseBestLocomotorForPosition(PathfindLayerEnum layer,  LocomotorSet* locomotorSet, const Coord3D* pos );

	Bool isViewBlockedByObstacle(const Object* obj, const Object* objOther);	///< Return true if the straight line between the given points contains any obstacle, and thus blocks vision

	Bool isAttackViewBlockedByObstacle(const Object* obj, const Coord3D& attackerPos,  const Object* victim, const Coord3D& victimPos);	///< Return true if the straight line between the given points contains any obstacle, and thus blocks vision

	Bool isLinePassable( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, 
		PathfindLayerEnum layer, const Coord3D& startWorld, const Coord3D& endWorld, 
		Bool blocked, Bool allowPinched );	///< Return true if the straight line between the given points is passable

	void moveAlliesAwayFromDestination( Object *obj,const Coord3D& destination);	

	Bool isGroundPathPassable( Bool isCrusher, const Coord3D& startWorld, PathfindLayerEnum startLayer, 
		const Coord3D& endWorld, Int pathDiameter);	///< Return true if the straight line between the given points is passable

	// for debugging
	const Coord3D *getDebugPathPosition( void );
	void setDebugPathPosition( const Coord3D *pos );
	Path *getDebugPath( void );
	void setDebugPath( Path *debugpath );

	void cleanOpenAndClosedLists(void);

	// Adjusts the destination to a spot near dest that is not occupied by other units.
	Bool adjustDestination(Object *obj, const LocomotorSet& locomotorSet, 
		Coord3D *dest, const Coord3D *groupDest=nullptr);

	// Adjusts the destination to a spot near dest for landing that is not occupied by other units.
	Bool adjustToLandingDestination(Object *obj, Coord3D *dest);

	// Adjusts the destination to a spot that can attack target that is not occupied by other units.
	Bool adjustTargetDestination(const Object *obj, const Object *target, const Coord3D *targetPos, 
		const Weapon *weapon, Coord3D *dest);

	// Adjusts destination to a spot near dest that is possible to path to.
	Bool adjustToPossibleDestination(Object *obj, const LocomotorSet& locomotorSet, Coord3D *dest);

	void snapPosition(Object *obj, Coord3D *pos); // Snaps the current position to it's grid location.
	void snapClosestGoalPosition(Object *obj, Coord3D *pos); // Snaps the current position to a good goal position.
	Bool goalPosition(Object *obj, Coord3D *pos); // Returns the goal position on the grid.

	PathfindLayerEnum addBridge(Bridge *theBridge); // Adds a bridge layer, and returns the layer id.

	void addWallPiece(Object *wallPiece); // Adds a wall piece.
	void removeWallPiece(Object *wallPiece);  // Removes a wall piece.
	Real getWallHeight(void) {return m_wallHeight;}
	Bool isPointOnWall(const Coord3D *pos);

	void updateLayer(Object *obj, PathfindLayerEnum layer); ///< Updates object's layer.

	void classifyMapCell( Int x, Int y, PathfindCell *cell);					///< Classify the given map cell
	Int clearCellForDiameter( Bool crusher, Int cellX, Int cellY, PathfindLayerEnum layer, Int pathDiameter );		///< Return true if given position is a valid movement location

protected:
	Path *internalFindGroundPath( const Coord3D *from, const Coord3D *to, Int pathDiameter, Bool crusher );	///< findGroundPath within the blocks marked passable
	virtual Path *internalFindPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to);	///< Find a short, valid path between given locations
	Path *findHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to, Bool crusher);	
	Path *findClosestHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to, Bool crusher);	
	Path *internal_findHierarchicalPath( Bool isHuman, const LocomotorSurfaceTypeMask locomotorSurface, const Coord3D *from, const Coord3D *to, Bool crusher, Bool closestOK);	
	void processHierarchicalCell( LocomotorSurfaceTypeMask locomotorSurface,
																const ICoord2D &scanCell, const ICoord2D &deltaPathfindCell,
																PathfindCell *parentCell, 
																PathfindCell *goalCell, zoneStorageType parentZone, 
																zoneStorageType *examinedZones, Int &numExZones,
																Bool crusher);
	void openHierarchicalCell( PathfindCell *cell, const ICoord2D &pos, PathfindCell *parentCell, PathfindCell *goalCell, UnsignedInt extraCost );
	Bool checkForAdjust(Object *, const LocomotorSet& locomotorSet, Bool isHuman, Int cellX, Int cellY, 
		PathfindLayerEnum layer, Int iRadius, Bool center,Coord3D *dest, const Coord3D *groupDest) ;
	Bool checkForLanding(Int cellX, Int cellY, 
		PathfindLayerEnum layer, Int iRadius, Bool center,Coord3D *dest) ;
	Bool checkForTarget(const Object *obj, 	Int cellX, Int cellY, const Weapon *weapon,
																const Object *victim, const Coord3D *victimPos,
																Int iRadius, Bool center,Coord3D *dest) ;
	Bool checkForPossible(Bool isCrusher, Int fromZone,  Bool center, const LocomotorSet& locomotorSet, 
		Int cellX, Int cellY, PathfindLayerEnum layer, Coord3D *dest, Bool startingInObstacle) ;
	void getRadiusAndCenter(const Object *obj, Int &iRadius, Bool &center);
	void adjustCoordToCell(Int cellX, Int cellY, Bool centerInCell, Coord3D &pos, PathfindLayerEnum layer);
	Bool checkDestination(const Object *obj, Int cellX, Int cellY, PathfindLayerEnum layer, Int iRadius, Bool centerInCell);
	Bool checkForMovement(const Object *obj, TCheckMovementInfo &info);
	Bool segmentIntersectsTallBuilding(const PathNode *curNode, PathNode *nextNode,  
		ObjectID ignoreBuilding, Coord3D *insertPos1, Coord3D *insertPos2, Coord3D *insertPos3);	///< Return true if the straight line between the given points intersects a tall building.
	Bool circleClipsTallBuilding(const Coord3D *from, const Coord3D *to, Real radius, ObjectID ignoreBuilding, Coord3D *adjustTo);	///< Return true if the circle at the end of the line between the given points intersects a tall building.

	enum {NO_ATTACK=0};
	Int examineNeighboringCells(PathfindCell *parentCell, PathfindCell *goalCell,
										const LocomotorSet& locomotorSet, Bool isHumanPlayer, 
										Bool centerInCell, Int radius, const ICoord2D &startCellNdx,
										const Object *obj, Int attackDistance);

 	Bool pathDestination( Object *obj, const LocomotorSet& locomotorSet, Coord3D *dest, 
		PathfindLayerEnum layer, const Coord3D *groupDest);	///< Checks cost between given locations

	Int checkPathCost(Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
		const Coord3D *to);

	void tightenPath(Object *obj, const LocomotorSet& locomotorSet, Coord3D *from, 
		const Coord3D *to);

	/**
		return 0 to continue iterating the line, nonzero to terminate the iteration. 
		the nonzero result will be returned as the result of iterateCellsAlongLine().
		iterateCellsAlongLine will return zero if it completes.
	*/
	using CellAlongLineProc = Int (*)(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	Int iterateCellsAlongLine(const Coord3D& startWorld, const Coord3D& endWorld, 
		PathfindLayerEnum layer, CellAlongLineProc proc, void* userData);

	Int iterateCellsAlongLine(const ICoord2D &start, const ICoord2D &end, 
		PathfindLayerEnum layer, CellAlongLineProc proc, void* userData);

	static Int linePassableCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	static Int groundPathPassableCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	static Int lineBlockedByObstacleCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	static Int tightenPathCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	static Int attackBlockedByObstacleCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
 	static Int examineCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
	static Int examineCellsStep(PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, ExamineCellsStruct* d);
	static Bool lineStepBlocked(PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, ExamineCellsStruct* d);
 	static Int groundCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);
 	static Int moveAlliesDestinationCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);

	static Int segmentIntersectsBuildingCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData);

	void classifyMap( void );					///< Classify all cells in grid as obstacles, etc
	void classifyObjectFootprint( Object *obj, Bool insert );	/** Classify the cells under the given object
																																If 'insert' is true, object is being added 
																																If 'insert' is false, object is being removed */
	void internal_classifyObjectFootprint( Object *obj, Bool insert );	/** Classify the cells under the given object
																																If 'insert' is true, object is being added 
																																If 'insert' is false, object is being removed */
	void classifyFence( Object *obj, Bool insert );	/** Classify the cells under the given fence object. */
	void classifyUnitFootprint( Object *obj, Bool insert, Bool remove, Bool update );	/** Classify the cells under the given object If 'insert' is true, object is being added */
	/// Convert world coordinate to array index
	void worldToGrid( const Coord3D *pos, ICoord2D *cellIndex );

	Bool evaluateCell(PathfindCell* newCell, PathfindCell *parentCell,
									const LocomotorSet& locomotorSet, 
									 Bool centerInCell, Int radius, 
									 const Object *obj, Int attackDistance);

	Path *buildActualPath( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, 
		const Coord3D *fromPos, PathfindCell *goalCell, Bool center, Bool blocked );	///< Work backwards from goal cell to construct final path
	Path *buildGroundPath( Bool isCrusher,const Coord3D *fromPos, PathfindCell *goalCell, 
		Bool center, Int pathDiameter );	///< Work backwards from goal cell to construct final path
	Path *buildHierachicalPath( const Coord3D *fromPos, PathfindCell *goalCell);	///< Work backwards from goal cell to construct final path

	void  prependCells( Path *path, const Coord3D *fromPos, 
																	PathfindCell *goalCell, Bool center ); ///< Add pathfind cells to a path.

	void debugShowSearch( Bool pathFound );				///< Show all cells touched in the last search
	static LocomotorSurfaceTypeMask validLocomotorSurfacesForCellType(PathfindCell::CellType t);

	void checkChangeLayers(PathfindCell *parentCell);

#if defined _DEBUG
	void doDebugIcons(void) ;
#endif

private:
	/// This uses WAY too much memory.  Should at least be array of pointers to cells w/ many fewer cells
	PathfindCell *m_blockOfMapCells;		///< Pathfinding map - contains iconic representation of the map
	PathfindCell **m_map;		///< Pathfinding map indexes - contains matrix indexing into the map.
	IRegion2D m_extent;														///< Grid extent limits
	IRegion2D m_logicalExtent;										///< Logical grid extent limits

	/// Notes of a search about the cells: this one, or the one the calling thread has activated.
	PathfindContext m_context;
	PathfindContext &currentContext( void ) { PathfindContext *active = PathfindContext::getActive(); return active ? *active : m_context; }

	Bool m_isMapReady;														///< True if all cells of map have been classified

	Int m_frameToShowObstacles;										///< Time to redraw obstacles.  For debug output.

	Coord3D debugPathPos;													///< Used for visual debugging
	Path *debugPath;															///< Used for visual debugging

	PathfindZoneManager m_zoneManager;						///< Handles the pathfind zones.
	UnsignedInt m_wayOpenedFrame = 0;							///< saved: units forget their failed searches by it

	PathfindLayer m_layers[LAYER_LAST+1];

	ObjectID			m_wallPieces[MAX_WALL_PIECES];
	Int						m_numWallPieces;
	Real					m_wallHeight;

	Int						m_moveAlliesDepth;


	// Pathfind queue
	ObjectID			m_queuedPathfindRequests[PATHFIND_QUEUE_LEN];
	Int						m_queuePRHead;
	Int						m_queuePRTail;
	Int						m_cumulativeCellsAllocated;

	// The requests at the head of the queue are searched in batches: all searches of a batch at the same
	// time on the resting map, each in its own slot, then the units take over their results in the order of the queue. The
	// size must not depend on the number of cores, since it decides what the searches see of the requests before them.
	enum { PATHFIND_BATCH_SIZE = 16 };	///< most requests in one batch
	class BatchSlot;
	std::vector<std::unique_ptr<BatchSlot>> m_batch;
	void createBatchSlots( void );
	UnsignedInt processBatch( Int count );		///< returns the number of requests taken from the queue

	// Statistics of the pathfind queue over the whole run (not saved, not in the CRC).
	double				m_statQueueMs;			///< time in processPathfindQueue on ticks with requests
	double				m_statMaxMs;
	double				m_statCells;
	double				m_statQueueLength;		///< queue length at the start of the ticks with requests, summed
	double				m_statBatchMaxMs;		///< longest batch
	UnsignedInt		m_statBatches = 0;
	UnsignedInt		m_statGoalTaken = 0;		///< searches repeated because their goal was taken within the batch
	double				m_statSearchMs = 0.0;			///< time of the searches ahead; the rest of a batch is taking over
	UnsignedInt		m_statResumed = 0;				///< attack searches that went on to the next free goal instead
	UnsignedInt		m_statSearchedAgain = 0;	///< searches that were not foreseen or had other arguments by then
	UnsignedInt		m_statQueueMax;
	UnsignedInt		m_statLeftOver;			///< requests still queued after the ticks, summed
	UnsignedInt		m_statPerTick[4];		///< ticks with 1, 2-3, 4-7, 8 and more requests
	UnsignedInt		m_statTicks;
	UnsignedInt		m_statRequests;
	static constexpr UnsignedInt STAT_WAIT_TICKS = 601;
	static constexpr UnsignedInt STAT_WAIT_UNKNOWN = 0xFFFFFFFFu;	///< request from a save game
	UnsignedInt		m_statQueuedAt[PATHFIND_QUEUE_LEN] = {};	///< frame in which the request of a slot was queued
	UnsignedInt		m_statWait[STAT_WAIT_TICKS] = {};	///< requests by ticks in the queue; the last entry: that long or longer
	UnsignedInt		m_statQueueFull = 0;		///< requests refused because the queue was full
	void addCounters( PathfindCounters &from );

	// Unit markings of the cells from a save game. Where units overlap, the last one to mark a cell wins, so loading
	// (which marks in load order) would give other markings than the running game.
	struct SavedUnitMark
	{
		Int layer = 0, i = 0, j = 0;
		ObjectID goalUnit = INVALID_ID, posUnit = INVALID_ID, goalAircraft = INVALID_ID;
		Int flags = 0;
	};
	std::vector<SavedUnitMark> m_loadedUnitMarks;
	Bool m_loadedUnitMarksPending = FALSE;
	PathfindCell *cellForSave( Int layer, Int i, Int j );
	void xferUnitMarks( Xfer *xfer );
	void markZonesDirty( Bool insert );						///< insert: something was added; otherwise ways may have opened

	void noteFailedPath( Bool exhausted );
	struct AttackSearch;
	Path *findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		const Object *victim, const Coord3D* victimPos, const Weapon *weapon, AttackSearch *kept );	///< kept: may be resumed after a success
	Path *resumeAttackSearch( AttackSearch &search );
	Path *runAttackSearch( AttackSearch &search, Bool keep );
	void examineAttackNeighbors( AttackSearch &search, PathfindCell *cell );
};


inline void Pathfinder::setIgnoreObstacleID( ObjectID objID )
{
	currentContext().setIgnoreObstacleID(objID);
}

inline void Pathfinder::worldToGrid( const Coord3D *pos, ICoord2D *cellIndex ) 
{ 
	cellIndex->x = REAL_TO_INT(pos->x/PATHFIND_CELL_SIZE); 
	cellIndex->y = REAL_TO_INT(pos->y/PATHFIND_CELL_SIZE); 
}

inline Bool Pathfinder::validMovementPosition( Bool isCrusher, PathfindLayerEnum layer, const LocomotorSet& locomotorSet, Int x, Int y )
{
	return validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), getCell( layer, x, y ) );
}

inline Bool Pathfinder::validMovementPosition( Bool isCrusher, PathfindLayerEnum layer, const LocomotorSet& locomotorSet, const Coord3D *pos )
{

	Int x = REAL_TO_INT(pos->x/PATHFIND_CELL_SIZE);
	Int y = REAL_TO_INT(pos->y/PATHFIND_CELL_SIZE);

	return validMovementPosition( isCrusher, layer, locomotorSet, x, y );
}

inline const Coord3D *Pathfinder::getDebugPathPosition( void ) 
{ 
	return &debugPathPos; 
}

inline void Pathfinder::setDebugPathPosition( const Coord3D *pos ) 
{ 
	debugPathPos = *pos; 
}

inline Path *Pathfinder::getDebugPath( void ) 
{ 
	return debugPath; 
}

inline void Pathfinder::addObjectToPathfindMap( class Object *obj ) 
{ 
	classifyObjectFootprint( obj, true ); 
}

inline void Pathfinder::removeObjectFromPathfindMap( class Object *obj ) 
{ 
	classifyObjectFootprint( obj, false ); 
}

inline PathfindCell *Pathfinder::getCell( PathfindLayerEnum layer, Int x, Int y ) 
{ 
	if (x >= m_extent.lo.x && x <= m_extent.hi.x &&
		y >= m_extent.lo.y && y <= m_extent.hi.y)	
	{
		PathfindCell *cell = nullptr;
		if (layer > LAYER_GROUND && layer <= LAYER_LAST) 
		{
			cell = m_layers[layer].getCell(x, y);
			if (cell) 
				return cell;
		}
		return &m_map[x][y]; 
	}
	else
	{
		return nullptr;
	}
}

inline PathfindCell *Pathfinder::getCell( PathfindLayerEnum layer, const Coord3D *pos ) 
{
	ICoord2D cell;
	Bool overflow = worldToCell( pos, &cell );
	if (overflow) return nullptr;
	return getCell( layer, cell.x, cell.y );
}

inline PathfindCell *Pathfinder::getClippedCell( PathfindLayerEnum layer, const Coord3D *pos)
{
	ICoord2D cell;
	worldToCell( pos, &cell );
	return getCell( layer, cell.x, cell.y );
}

inline Bool Pathfinder::worldToCell( const Coord3D *pos, ICoord2D *cell )
{
	cell->x = REAL_TO_INT_FLOOR(pos->x/PATHFIND_CELL_SIZE);
	cell->y = REAL_TO_INT_FLOOR(pos->y/PATHFIND_CELL_SIZE);
	Bool overflow = false;
	if (cell->x < m_extent.lo.x) {overflow = true; cell->x = m_extent.lo.x;}
	if (cell->y < m_extent.lo.y) {overflow = true; cell->y = m_extent.lo.y;}
	if (cell->x > m_extent.hi.x) {overflow = true; cell->x = m_extent.hi.x;}
	if (cell->y > m_extent.hi.y) {overflow = true; cell->y = m_extent.hi.y;}
	return overflow;
}

/**
 * Return true if the given object ID is registered as an obstacle in this cell
 */
inline Bool PathfindCell::isObstaclePresent( ObjectID objID ) const
{
	if (objID != INVALID_ID && (getType() == PathfindCell::CELL_OBSTACLE))
	{
		return m_obstacleID == objID;
	}

	return false;
}


#endif // _PATHFIND_H_
