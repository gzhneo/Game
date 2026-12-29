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

// PathfindContext: what a search notes about the cells, with the open and closed lists

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameLogic/AIPathfind.h"
#include "Engine/Clock.h"
#include <algorithm>

#include "AIPathfindInternal.h"

// Key of the open list: the cost at the top, a running insertion number below it, and the node number at the bottom,
// used only to find the node. The insertion number is unique per list, so the node number never decides. The cost is
// copied into the key on insertion, so callers may change the total cost before removing a cell.
enum
{
	OPEN_KEY_INDEX_BITS = 16,
	OPEN_KEY_COST_SHIFT = 64 - PathfindContext::COST_BITS
};
static_assert(PathfindContext::NODE_COUNT < (1 << OPEN_KEY_INDEX_BITS), "node number does not fit the heap key");

static inline UnsignedShort nodeOfKey( UnsignedInt64 key )
{
	return static_cast<UnsignedShort>(key & ((1u << OPEN_KEY_INDEX_BITS) - 1));
}

static thread_local PathfindContext *t_activeContext = nullptr;

PathfindContext *PathfindContext::getActive( void )
{
	return t_activeContext;
}

PathfindContext::Activate::Activate( PathfindContext &context ) : m_previous(t_activeContext)
{
	t_activeContext = &context;
}

PathfindContext::Activate::~Activate()
{
	t_activeContext = m_previous;
}

void PathfindCounters::add( const PathfindCounters &from )
{
	for (Int i = 0; i < SEARCH_KINDS; i++)
	{
		search[i].searches += from.search[i].searches;
		search[i].cells += from.search[i].cells;
		search[i].ms += from.search[i].ms;
		search[i].maxMs = std::max(search[i].maxMs, from.search[i].maxMs);
	}
	cells += from.cells;
	lineCalls += from.lineCalls;
	lineSteps += from.lineSteps;
	lineAborts += from.lineAborts;
	exhausted += from.exhausted;
	pathFailed += from.pathFailed;
	pathFailedExhausted += from.pathFailedExhausted;
}

PathfindContext::PathfindContext( void ) : m_lineMemoGeneration(1)
{
	m_heap.reserve(NODE_COUNT);
	clear();
}

void PathfindContext::clear( void )
{
	m_nodeOf.clear();
	m_cells.clear();
	m_heap.clear();
	m_nextSeq = 0;
	m_closed = NO_NODE;

	Node none = {};
	none.cell = NO_CELL;
	none.parent = none.next = none.prev = NO_NODE;
	m_nodes.assign(NODE_COUNT + 1, none);
	m_used = 0;
	m_firstFree = NO_NODE;

	m_isTunneling = false;
	m_ignoreObstacleID = INVALID_ID;
	m_passable.clear();
	m_blockExtent.x = m_blockExtent.y = 0;
}

void PathfindContext::addCells( PathfindCell *cells, Int count )
{
	const size_t first = m_cells.size();
	m_cells.resize(first + count);
	m_nodeOf.resize(first + count, NO_NODE);
	for (Int i = 0; i < count; i++)
	{
		cells[i].m_index = static_cast<UnsignedInt>(first + i);
		m_cells[first + i] = &cells[i];
	}
	m_cellTable = m_cells.data();
}

void PathfindContext::shareCells( const PathfindContext &from )
{
	clear();
	m_cellTable = from.m_cellTable;
	m_nodeOf.assign(from.m_nodeOf.size(), NO_NODE);
	setBlockExtent(from.m_blockExtent);
}

/**
 * Gives a node to a cell that has none.
 */
Bool PathfindContext::allocateInfo( PathfindCell *cell, const ICoord2D &pos )
{
	if (hasInfo(cell))
		return true;
	UnsignedShort ndx = m_firstFree;
	if (ndx != NO_NODE)
		m_firstFree = m_nodes[ndx].parent;
	else if (m_used < NODE_COUNT)
		ndx = m_used++;
	else
	{
		++m_counters.exhausted;
		return false;
	}
	Node &n = m_nodes[ndx];
	n = {};
	n.cell = cell->m_index;
	n.parent = n.next = n.prev = NO_NODE;
	n.x = static_cast<Short>(pos.x);
	n.y = static_cast<Short>(pos.y);
	m_nodeOf[cell->m_index] = ndx;
	return true;
}

/**
 * Takes the node back from a cell.
 */
void PathfindContext::releaseInfo( PathfindCell *cell )
{
	if (hasInfo(cell) && !isListed(cell))
		release(nodeOf(cell));
}

void PathfindContext::release( UnsignedShort ndx )
{
	Node &n = m_nodes[ndx];
	m_nodeOf[n.cell] = NO_NODE;
	n.parent = m_firstFree;
	m_firstFree = ndx;
}

/**
 * Takes back all nodes, also those of a search that was left early.
 */
void PathfindContext::reclaimAll( void )
{
	DEBUG_ASSERTCRASH(listsAreEmpty(), ("Dangling lists."));
	for (UnsignedShort i = 0; i < m_used; i++)
	{
		// The cell of a node released before may have another node by now.
		UnsignedShort &entry = m_nodeOf[m_nodes[i].cell];
		if ((entry & (LISTED - 1)) == i)
			entry = NO_NODE;
	}
	m_used = 0;
	m_firstFree = NO_NODE;
}

UnsignedInt PathfindContext::costToGoal( const PathfindCell *cell, const PathfindCell *goal ) const
{
	DEBUG_ASSERTCRASH(hasInfo(cell), ("Has to have info."));
	const Node &from = node(cell);
	const Node &to = node(goal);
	Int dx = from.x - static_cast<UnsignedShort>(to.x);
	Int dy = from.y - static_cast<UnsignedShort>(to.y);
	if (dx<0) dx = -dx;
	if (dy<0) dy = -dy;
	if (dx>dy)
		return COST_ORTHOGONAL*dx + (COST_ORTHOGONAL*dy)/2;
	return COST_ORTHOGONAL*dy + (COST_ORTHOGONAL*dx)/2;
}

UnsignedInt PathfindContext::costToHierGoal( const PathfindCell *cell, const PathfindCell *goal ) const
{
	if( !hasInfo(cell) )
	{
		DEBUG_CRASH( ("Has to have info.") );
		return 100000; //...patch hack 1.01
	}
	const Int dx = node(cell).x - getX(goal);
	const Int dy = node(cell).y - getY(goal);
	return REAL_TO_INT_FLOOR(static_cast<Real>(COST_ORTHOGONAL*sqrt(dx*dx + dy*dy) + 0.5f));
}

PathfindContext::StepOrigin PathfindContext::getStepOrigin( const PathfindCell *parent ) const
{
	const Node &p = node(parent);
	StepOrigin origin;
	origin.x = static_cast<UnsignedShort>(p.x);
	origin.y = static_cast<UnsignedShort>(p.y);
	origin.costSoFar = p.costSoFar;
	const PathfindCell *previous = cellAt(p.parent);
	origin.hasPrevious = previous != nullptr;
	origin.direction.x = previous ? getX(previous) - origin.x : 0;
	origin.direction.y = previous ? getY(previous) - origin.y : 0;
	return origin;
}

UnsignedInt PathfindContext::stepCost( const PathfindCell *cell, const Node &n, const StepOrigin &origin )
{
	ICoord2D prevDir;
	prevDir.x = origin.x - n.x;
	prevDir.y = origin.y - n.y;

	// diagonal moves cost a bit more than orthogonal ones
	Int cost = origin.costSoFar;
	if (prevDir.x == 0 || prevDir.y == 0)
		cost += COST_ORTHOGONAL;
	else
		cost += COST_DIAGONAL;
	if (cell->getPinched())
		cost += 1*COST_DIAGONAL;

	// Increase cost of turns.
	const ICoord2D &dir = origin.direction;
	if (origin.hasPrevious && (dir.x != prevDir.x || dir.y != prevDir.y))
	{
		const Int dot = dir.x * prevDir.x + dir.y * prevDir.y;
		if (dot > 0)
			cost += 4;				// 45 degree turn
		else if (dot == 0)
			cost += 8;		// 90 degree turn
		else
			cost += 16;		// 135 degree turn
	}
	return cost;
}

void PathfindContext::setParent( Node &n, const PathfindCell *parent )
{
	DEBUG_ASSERTCRASH(!isEmpty(n) && hasInfo(parent), ("Has to have info."));
	n.parent = nodeOf(parent);
#ifdef _DEBUG
	const Int dx = n.x - node(parent).x;
	const Int dy = n.y - node(parent).y;
	DEBUG_ASSERTCRASH(dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1, ("Invalid parent index."));
#endif
}

void PathfindContext::startWith( PathfindCell *startCell, const PathfindCell *goalCell )
{
	Node &n = node(startCell);
	DEBUG_ASSERTCRASH(hasInfo(startCell), ("Has to have info."));
	n.next = NO_NODE;
	n.prev = NO_NODE;
	n.parent = NO_NODE;
	n.costSoFar = 0;		// start node, no cost to get here
	n.totalCost = 0;
	if (goalCell) {
		n.totalCost = clampCost(costToGoal( startCell, goalCell ));
	}
	n.open = 1;
	n.closed = 0;
	updateListed(n);
}

PathfindCell *PathfindContext::getOpenAt( Int ndx ) const
{
	return cellAt(nodeOfKey(m_heap[ndx]));
}

void PathfindContext::siftUp( size_t ndx )
{
	const UnsignedInt64 key = m_heap[ndx];
	while (ndx > 0)
	{
		const size_t parent = (ndx - 1) >> 1;
		const UnsignedInt64 parentKey = m_heap[parent];
		if (parentKey < key)
			break;
		m_heap[ndx] = parentKey;
		m_nodes[nodeOfKey(parentKey)].heapIndex = static_cast<UnsignedShort>(ndx);
		ndx = parent;
	}
	m_heap[ndx] = key;
	m_nodes[nodeOfKey(key)].heapIndex = static_cast<UnsignedShort>(ndx);
}

void PathfindContext::siftDown( size_t ndx )
{
	const size_t count = m_heap.size();
	const UnsignedInt64 key = m_heap[ndx];
	for (;;)
	{
		size_t child = 2*ndx + 1;
		if (child >= count)
			break;
		if (child + 1 < count && m_heap[child + 1] < m_heap[child])
			child++;
		const UnsignedInt64 childKey = m_heap[child];
		if (key < childKey)
			break;
		m_heap[ndx] = childKey;
		m_nodes[nodeOfKey(childKey)].heapIndex = static_cast<UnsignedShort>(ndx);
		ndx = child;
	}
	m_heap[ndx] = key;
	m_nodes[nodeOfKey(key)].heapIndex = static_cast<UnsignedShort>(ndx);
}

void PathfindContext::push( UnsignedShort ndx )
{
	if (m_heap.size() >= NODE_COUNT)
	{
		// Only possible if a cell was inserted twice.
		DEBUG_CRASH(("Pathfind open list overflow."));
		return;
	}
	m_heap.push_back((static_cast<UnsignedInt64>(m_nodes[ndx].totalCost) << OPEN_KEY_COST_SHIFT)
		| (static_cast<UnsignedInt64>(m_nextSeq) << OPEN_KEY_INDEX_BITS)
		| ndx);
	m_nextSeq++;
	DEBUG_ASSERTCRASH(m_nextSeq < (1u << (OPEN_KEY_COST_SHIFT - OPEN_KEY_INDEX_BITS)), ("Pathfind open list: insertion number overflow."));
	siftUp(m_heap.size() - 1);
}

/// start the list with startCell, right after startWith()
void PathfindContext::initOpen( PathfindCell *startCell )
{
	DEBUG_ASSERTCRASH(hasInfo(startCell), ("Has to have info."));
	DEBUG_ASSERTCRASH(isOpen(startCell) && !isClosed(startCell), ("Serious error - Invalid flags. jba"));
	// A stale list is dropped, not released.
	m_heap.clear();
	m_nextSeq = 0;
	push(nodeOf(startCell));
}

void PathfindContext::insertOpen( PathfindCell *cell )
{
	Node &n = node(cell);
	DEBUG_ASSERTCRASH(hasInfo(cell), ("Has to have info."));
	DEBUG_ASSERTCRASH(!n.closed && !n.open, ("Serious error - Invalid flags. jba"));
	push(nodeOf(cell));
	// The open list does not use the links; they belong to the closed list only.
	n.prev = NO_NODE;
	n.next = NO_NODE;
	n.open = 1;
	n.closed = 0;
	updateListed(n);
}

void PathfindContext::removeOpen( PathfindCell *cell )
{
	Node &n = node(cell);
	DEBUG_ASSERTCRASH(hasInfo(cell), ("Has to have info."));
	DEBUG_ASSERTCRASH(!n.closed && n.open, ("Serious error - Invalid flags. jba"));
	const size_t ndx = n.heapIndex;
	if (ndx < m_heap.size() && nodeOfKey(m_heap[ndx]) == nodeOf(cell))
	{
		const UnsignedInt64 last = m_heap.back();
		m_heap.pop_back();
		if (ndx < m_heap.size())
		{
			m_heap[ndx] = last;
			if (ndx > 0 && last < m_heap[(ndx - 1) >> 1])
				siftUp(ndx);
			else
				siftDown(ndx);
		}
	}
	else
	{
		DEBUG_CRASH(("The cell is marked open but is not in the list."));
	}
	n.open = 0;
	n.next = NO_NODE;
	n.prev = NO_NODE;
	updateListed(n);
}

void PathfindContext::insertClosed( PathfindCell *cell )
{
	Node &n = node(cell);
	DEBUG_ASSERTCRASH(hasInfo(cell), ("Has to have info."));
	DEBUG_ASSERTCRASH(!n.closed && !n.open, ("Serious error - Invalid flags. jba"));
	// only put on list if not already on it
	if (n.closed)
		return;
	n.closed = 1;
	updateListed(n);
	n.prev = NO_NODE;
	n.next = m_closed;
	if (m_closed != NO_NODE)
		m_nodes[m_closed].prev = nodeOf(cell);
	m_closed = nodeOf(cell);
}

void PathfindContext::removeClosed( PathfindCell *cell )
{
	Node &n = node(cell);
	DEBUG_ASSERTCRASH(hasInfo(cell), ("Has to have info."));
	DEBUG_ASSERTCRASH(n.closed && !n.open, ("Serious error - Invalid flags. jba"));
	if (n.next != NO_NODE)
		m_nodes[n.next].prev = n.prev;
	if (n.prev != NO_NODE)
		m_nodes[n.prev].next = n.next;
	else
		m_closed = n.next;
	n.closed = 0;
	n.next = NO_NODE;
	n.prev = NO_NODE;
	updateListed(n);
}

Int PathfindContext::releaseLists( void )
{
	Int count = static_cast<Int>(m_heap.size());
	for (const UnsignedInt64 key : m_heap)
	{
		const UnsignedShort ndx = nodeOfKey(key);
		Node &n = m_nodes[ndx];
		DEBUG_ASSERTCRASH(nodeOf(m_cellTable[n.cell]) == ndx, ("Node belongs to another cell."));
		DEBUG_ASSERTCRASH(!n.closed && n.open, ("Serious error - Invalid flags. jba"));
		n.next = NO_NODE;
		n.prev = NO_NODE;
		n.open = 0;
		updateListed(n);
		release(ndx);
	}
	m_heap.clear();
	m_nextSeq = 0;

	while (m_closed != NO_NODE)
	{
		const UnsignedShort ndx = m_closed;
		Node &n = m_nodes[ndx];
		DEBUG_ASSERTCRASH(nodeOf(m_cellTable[n.cell]) == ndx, ("Node belongs to another cell."));
		DEBUG_ASSERTCRASH(n.closed && !n.open, ("Serious error - Invalid flags. jba"));
		m_closed = n.next;
		n.next = NO_NODE;
		n.prev = NO_NODE;
		n.closed = 0;
		updateListed(n);
		release(ndx);
		count++;
	}
	return count;
}

void PathfindContext::setBlockExtent( const ICoord2D &extent )
{
	m_blockExtent = extent;
	m_passable.assign(static_cast<size_t>(extent.x) * extent.y, 1);
}

void PathfindContext::setAllPassable( Bool passable )
{
	std::fill(m_passable.begin(), m_passable.end(), static_cast<UnsignedByte>(passable ? 1 : 0));
}

void PathfindContext::setPassable( Int cellX, Int cellY, Bool passable )
{
	const Int blockX = cellX/PathfindZoneManager::ZONE_BLOCK_SIZE;
	const Int blockY = cellY/PathfindZoneManager::ZONE_BLOCK_SIZE;
	if (blockX<0 || blockX>=m_blockExtent.x || blockY<0 || blockY>=m_blockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return;
	}
	setBlockPassable(blockX*m_blockExtent.y + blockY, passable);
}

Bool PathfindContext::isPassable( Int cellX, Int cellY ) const
{
	const Int blockX = cellX/PathfindZoneManager::ZONE_BLOCK_SIZE;
	const Int blockY = cellY/PathfindZoneManager::ZONE_BLOCK_SIZE;
	if (blockX<0 || blockX>=m_blockExtent.x || blockY<0 || blockY>=m_blockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return false;
	}
	return isBlockPassable(blockX*m_blockExtent.y + blockY);
}

Bool PathfindContext::clipIsPassable( Int cellX, Int cellY ) const
{
	const Int blockX = cellX/PathfindZoneManager::ZONE_BLOCK_SIZE;
	const Int blockY = cellY/PathfindZoneManager::ZONE_BLOCK_SIZE;
	if (blockX<0 || blockX>=m_blockExtent.x || blockY<0 || blockY>=m_blockExtent.y)
		return false;
	return isBlockPassable(blockX*m_blockExtent.y + blockY);
}

void PathfindContext::useLineMemoFor( const LineMemoContext &what )
{
	if (!what.sameAs(m_lineMemoContext)) {
		m_lineMemoContext = what;
		nextLineMemoGeneration();
	}
}

void PathfindContext::nextLineMemoGeneration( void )
{
	// 31 bits; 0 means "no memo"
	m_lineMemoGeneration = (m_lineMemoGeneration + 1) & 0x7FFFFFFFu;
	if (m_lineMemoGeneration == 0)
		m_lineMemoGeneration = 1;
}
