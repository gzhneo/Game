/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Batches of path requests: searches at the same time on several threads, results taken over in the order of the queue

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameLogic/AIPathfind.h"

#include "Common/GlobalData.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/Weapon.h"
#include "Engine/Clock.h"
#include "Engine/JobSystem.h"
#include <algorithm>
#include <cstring>

#include "AIPathfindInternal.h"

static UnsignedInt addToChecksum( UnsignedInt sum, const void *data, size_t size )
{
	const UnsignedByte *bytes = static_cast<const UnsignedByte *>(data);
	for (size_t i = 0; i < size; i++)
		sum = (sum ^ bytes[i]) * 16777619u;
	return sum;
}

static UnsignedInt checksumOf( Path *path )
{
	UnsignedInt sum = 2166136261u;
	if (path == nullptr)
		return sum;
	for (const PathNode *node = path->getFirstNode(); node != nullptr; node = node->getNext())
	{
		const Int layer = node->getLayer();
		sum = addToChecksum(sum, node->getPosition(), sizeof(Coord3D));
		sum = addToChecksum(sum, &layer, sizeof(layer));
	}
	const Int blocked = path->getBlockedByAlly() ? 1 : 0;
	return addToChecksum(sum, &blocked, sizeof(blocked));
}

static Bool isSame( const Coord3D &a, const Coord3D &b )
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

Bool Pathfinder::BatchSlot::Arguments::operator==( const Arguments &o ) const
{
	return kind == o.kind && unit == o.unit && victim == o.victim && ignoreObstacle == o.ignoreObstacle
		&& surfaces == o.surfaces && isSame(from, o.from) && isSame(to, o.to) && isSame(to2, o.to2)
		&& factor == o.factor && blocked == o.blocked && moveAllies == o.moveAllies && weapon == o.weapon
		&& originalPath == o.originalPath;
}

Pathfinder::BatchSlot::BatchSlot( Pathfinder &pathfinder ) : m_pathfinder(pathfinder)
{
	m_context.shareCells(pathfinder.m_context);
}

Pathfinder::BatchSlot::~BatchSlot()
{
	discard();
}

void Pathfinder::BatchSlot::discard( void )
{
	for (Int i = 0; i < m_callCount; i++)
	{
		if (m_calls[i].result != nullptr)
			deleteInstanceOf(m_calls[i].result);
		m_calls[i] = Call();
	}
	m_callCount = 0;
	m_nextCall = 0;
	if (m_attack.isActive)
	{
		const PathfindContext::Activate active(m_context);
		PathfindCounters &counters = m_context.counters();
		const double cellsBefore = counters.cells;
		m_pathfinder.cleanOpenAndClosedLists();
		m_context.reclaimAll();
		counters.search[SEARCH_ATTACK].cells += counters.cells - cellsBefore;
	}
	m_attack = AttackSearch();
}

void Pathfinder::BatchSlot::search( ObjectID unit )
{
	discard();
	m_unit = unit;
	m_goalWasFree = FALSE;
	const Object *obj = TheGameLogic->findObjectByID(unit);
	const AIUpdateInterface *ai = obj != nullptr ? obj->getAIUpdateInterface() : nullptr;
	if (ai == nullptr)
		return;

	const PathfindContext::Activate active(m_context);
	m_context.setIgnoreObstacleID(INVALID_ID);
	m_context.setTunneling(false);
	m_searching = TRUE;
	ai->searchPathAhead(this);
	m_searching = FALSE;
	m_goalWasFree = isGoalFree();
}

/// Whether the unit could still stop at the end of the path found last.
Bool Pathfinder::BatchSlot::isGoalFree( void )
{
	Path *path = m_callCount > 0 ? m_calls[m_callCount - 1].result : nullptr;
	const Object *obj = TheGameLogic->findObjectByID(m_unit);
	if (path == nullptr || obj == nullptr)
		return FALSE;
	const PathNode *last = path->getLastNode();
	Bool centerInCell;
	Int radius;
	m_pathfinder.getRadiusAndCenter(obj, radius, centerInCell);
	Coord3D position = *last->getPosition();
	if (!centerInCell)
	{
		position.x += PATHFIND_CELL_SIZE_F/2;
		position.y += PATHFIND_CELL_SIZE_F/2;
	}
	ICoord2D cell;
	m_pathfinder.worldToCell(&position, &cell);
	return m_pathfinder.checkDestination(obj, cell.x, cell.y, last->getLayer(), radius, centerInCell);
}

Bool Pathfinder::BatchSlot::isGoalTaken( void )
{
	return m_goalWasFree && !isGoalFree();
}

Bool Pathfinder::BatchSlot::takeNextGoal( void )
{
	if (!m_attack.isActive || m_callCount == 0 || m_calls[m_callCount - 1].arguments.kind != SEARCH_ATTACK)
		return FALSE;
	Call &call = m_calls[m_callCount - 1];
	deleteInstanceOf(call.result);
	const PathfindContext::Activate active(m_context);
	call.result = m_pathfinder.resumeAttackSearch(m_attack);
	return TRUE;
}

Bool Pathfinder::BatchSlot::hasSameResults( const BatchSlot &other ) const
{
	if (m_callCount != other.m_callCount || m_goalWasFree != other.m_goalWasFree)
		return FALSE;
	for (Int i = 0; i < m_callCount; i++)
	{
		const Call &a = m_calls[i];
		const Call &b = other.m_calls[i];
		if (!(a.arguments == b.arguments) || !isSame(a.adjustedTo, b.adjustedTo) || checksumOf(a.result) != checksumOf(b.result))
			return FALSE;
	}
	return TRUE;
}

Pathfinder::BatchSlot::Arguments Pathfinder::BatchSlot::argumentsFor( PathfindSearchKind kind, const Object *obj,
	const LocomotorSet &locomotorSet, const Coord3D *from )
{
	Arguments arguments;
	arguments.kind = kind;
	arguments.unit = obj->getID();
	arguments.ignoreObstacle = m_pathfinder.currentContext().getIgnoreObstacleID();
	arguments.surfaces = locomotorSet.getValidSurfaces();
	arguments.from = *from;
	return arguments;
}

/**
 * Searches and keeps the result, or hands out the result kept for the same call. to is the argument that the search may
 * change, or null.
 */
template <class Search>
Path *Pathfinder::BatchSlot::answer( const Arguments &arguments, Coord3D *to, Search search )
{
	if (m_searching)
	{
		Path *path = search();
		m_searchedInVain = m_pathfinder.wasSearchedInVain();
		if (m_callCount >= MAX_CALLS)
		{
			DEBUG_CRASH(("More searches ahead than a slot can keep."));
			if (path != nullptr)
				deleteInstanceOf(path);
			return nullptr;
		}
		Call &call = m_calls[m_callCount++];
		call.arguments = arguments;
		call.result = path;
		call.searchedInVain = m_searchedInVain;
		if (to != nullptr)
			call.adjustedTo = *to;
		return path;
	}

	if (m_nextCall < m_callCount && m_calls[m_nextCall].arguments == arguments)
	{
		Call &call = m_calls[m_nextCall++];
		Path *path = call.result;
		call.result = nullptr;
		m_searchedInVain = call.searchedInVain;
		if (to != nullptr)
			*to = call.adjustedTo;
		return path;
	}
	m_nextCall = m_callCount;
	++m_pathfinder.m_statSearchedAgain;
	Path *path = search();
	m_searchedInVain = m_pathfinder.wasSearchedInVain();
	return path;
}

Path *Pathfinder::BatchSlot::findPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, const Coord3D *to )
{
	Arguments arguments = argumentsFor(SEARCH_PATH, obj, locomotorSet, from);
	arguments.to = *to;
	return answer(arguments, nullptr, [&] { return m_pathfinder.findPath(obj, locomotorSet, from, to); });
}

Path *Pathfinder::BatchSlot::findClosestPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
	Coord3D *to, Bool blocked, Real pathCostMultiplier, Bool moveAllies )
{
	Arguments arguments = argumentsFor(SEARCH_CLOSEST, obj, locomotorSet, from);
	arguments.to = *to;
	arguments.blocked = blocked;
	arguments.factor = pathCostMultiplier;
	arguments.moveAllies = moveAllies;
	return answer(arguments, to, [&] {
		return m_pathfinder.findClosestPath(obj, locomotorSet, from, to, blocked, pathCostMultiplier, moveAllies); });
}

Path *Pathfinder::BatchSlot::findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
	const Object *victim, const Coord3D* victimPos, const Weapon *weapon )
{
	Arguments arguments = argumentsFor(SEARCH_ATTACK, obj, locomotorSet, from);
	arguments.victim = victim != nullptr ? victim->getID() : INVALID_ID;
	arguments.to = *victimPos;
	arguments.weapon = weapon->getTemplate();
	return answer(arguments, nullptr, [&] {
		return m_pathfinder.findAttackPath(obj, locomotorSet, from, victim, victimPos, weapon, m_searching ? &m_attack : nullptr); });
}

Path *Pathfinder::BatchSlot::patchPath( const Object *obj, const LocomotorSet& locomotorSet, Path *originalPath, Bool blocked )
{
	Arguments arguments = argumentsFor(SEARCH_PATCH, obj, locomotorSet, obj->getPosition());
	arguments.blocked = blocked;
	arguments.originalPath = checksumOf(originalPath);
	return answer(arguments, nullptr, [&] { return m_pathfinder.patchPath(obj, locomotorSet, originalPath, blocked); });
}

Path *Pathfinder::BatchSlot::findSafePath( const Object *obj, const LocomotorSet& locomotorSet,
	const Coord3D *from, const Coord3D* repulsorPos1, const Coord3D* repulsorPos2, Real repulsorRadius )
{
	Arguments arguments = argumentsFor(SEARCH_SAFE, obj, locomotorSet, from);
	arguments.to = *repulsorPos1;
	arguments.to2 = *repulsorPos2;
	arguments.factor = repulsorRadius;
	return answer(arguments, nullptr, [&] {
		return m_pathfinder.findSafePath(obj, locomotorSet, from, repulsorPos1, repulsorPos2, repulsorRadius); });
}

//-----------------------------------------------------------------------------
Pathfinder::~Pathfinder( void )
{
}

void Pathfinder::createBatchSlots( void )
{
	m_batch.clear();
	// One more to repeat a search for comparison (-verifyParallel).
	for (Int i = 0; i < PATHFIND_BATCH_SIZE + 1; i++)
		m_batch.push_back(std::make_unique<BatchSlot>(*this));
}

/// Searches for the first count requests of the queue and takes the results over. Returns how many are done.
UnsignedInt Pathfinder::processBatch( Int count )
{
	DEBUG_ASSERTCRASH(count > 0 && count <= PATHFIND_BATCH_SIZE, ("Bad size of a batch of path requests."));
	const auto queueIndex = [this](Int i) { return (m_queuePRHead + i) % PATHFIND_QUEUE_LEN; };
	const auto searchRange = [&](size_t begin, size_t end) {
		for (size_t i = begin; i < end; i++)
			m_batch[i]->search(m_queuedPathfindRequests[queueIndex(static_cast<Int>(i))]);
	};
	Engine::JobSystem &jobs = Engine::JobSystem::get();
	const Engine::ScopedTimer searchTimer;
	// The debug display of searches is not made for several threads.
	if (count == 1 || TheGlobalData->m_debugAI)
		searchRange(0, count);
	else
		jobs.parallelFor(count, 1, searchRange);
	m_statSearchMs += searchTimer.elapsedMilliseconds();
	if (jobs.isVerifyParallel())
	{
		BatchSlot &again = *m_batch[PATHFIND_BATCH_SIZE];
		for (Int i = 0; i < count; i++)
		{
			again.search(m_queuedPathfindRequests[queueIndex(i)]);
			if (!again.hasSameResults(*m_batch[i]))
				jobs.reportVerifyMismatch("Pathfinder::processBatch", i);
			again.discard();
		}
	}
	++m_statBatches;

	ObjectID putBack[PATHFIND_BATCH_SIZE];
	UnsignedInt putBackSince[PATHFIND_BATCH_SIZE];
	Int putBackCount = 0;
	for (Int i = 0; i < count; i++)
	{
		BatchSlot &slot = *m_batch[i];
		const Int ndx = queueIndex(i);
		const ObjectID id = m_queuedPathfindRequests[ndx];
		// The first request sees the map as it was searched, so every batch gets on.
		Bool again = i > 0 && slot.isGoalTaken();
		if (again && slot.takeNextGoal())
		{
			++m_statResumed;
			again = FALSE;
		}
		if (again)
			++m_statGoalTaken;
		else
		{
			Object *obj = TheGameLogic->findObjectByID(id);
			AIUpdateInterface *ai = obj != nullptr ? obj->getAIUpdateInterface() : nullptr;
			m_queuedPathfindRequests[ndx] = INVALID_ID;
			if (ai != nullptr)
				again = ai->doPathfind(&slot);
		}
		slot.discard();
		addCounters(slot.context().counters());
		if (again)
		{
			// Requests to put back stay in place until the end of the batch, so that queueForPath finds them.
			m_queuedPathfindRequests[ndx] = id;
			putBack[putBackCount] = id;
			putBackSince[putBackCount] = m_statQueuedAt[ndx];
			++putBackCount;
			continue;
		}
		++m_statRequests;
		if (m_statQueuedAt[ndx] != STAT_WAIT_UNKNOWN)
		{
			const UnsignedInt waited = TheGameLogic->getFrame() - m_statQueuedAt[ndx];
			++m_statWait[std::min<UnsignedInt>(waited, STAT_WAIT_TICKS - 1)];
		}
	}

	for (Int i = 0; i < count; i++)
		m_queuedPathfindRequests[queueIndex(i)] = INVALID_ID;
	m_queuePRHead = queueIndex(count - putBackCount);
	for (Int i = 0; i < putBackCount; i++)
	{
		m_queuedPathfindRequests[queueIndex(i)] = putBack[i];
		m_statQueuedAt[queueIndex(i)] = putBackSince[i];
	}
	return static_cast<UnsignedInt>(count - putBackCount);
}
