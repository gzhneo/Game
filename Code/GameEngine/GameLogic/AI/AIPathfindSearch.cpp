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

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameLogic/AIPathfind.h"
#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/CRCDebug.h"
#include "Common/GlobalData.h"
#include "Common/LatchRestore.h"	 
#include "Common/ThingTemplate.h"
#include "Common/ThingFactory.h"							 
#include "GameClient/Line2D.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/ScriptEngine.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"
#include "Common/PerfMetrics.h"
#include "Common/PerfTimer.h"
#include "Engine/Clock.h"
#include "Engine/GridLine.h"
#include <algorithm>

#include "AIPathfindInternal.h"

enum { PATHFIND_CELLS_PER_FRAME=10000}; // No further batch of requests starts in a tick after this many cells.
enum { PATHFIND_FIRST_BATCH=8, PATHFIND_MIN_BATCH=4 }; // Requests in the first batch of a tick, and the fewest in a later one.

// Path queue and searches: A*, ground and hierarchical paths, closest paths, path building

/**
 * Queues an object to do a pathfind.
 * It will call the object's ai update->doPathfind() during processPathfindQueue().
 */
Bool Pathfinder::queueForPath(ObjectID id)
{
#if defined(_DEBUG)
	{
		Object *tmpObj = TheGameLogic->findObjectByID(id);
		if (tmpObj) {
			AIUpdateInterface *tmpAI = tmpObj->getAIUpdateInterface();
			if (tmpAI) {
				const Coord3D* pos = tmpAI->friend_getRequestedDestination();
				DEBUG_ASSERTLOG(pos->x != 0.0 && pos->y != 0.0, ("Queueing pathfind to (0, 0), usually a bug. (Unit Name: '%s', Type: '%s' \n", tmpObj->getName().str(), tmpObj->getTemplate()->getName().str()));
			}
		}
	}
#endif
	
	/* Check & see if we are already queued. */
	Int slot = m_queuePRHead;
	while (slot != m_queuePRTail) {
		if (m_queuedPathfindRequests[slot] == id) {
			return true;
		}
		slot++;
		if (slot >= PATHFIND_QUEUE_LEN) {
			slot = 0;
		}
	}

	// Tail is the first available slot.
	Int nextSlot = m_queuePRTail+1;
	if (nextSlot >= PATHFIND_QUEUE_LEN) {
		nextSlot = 0;
	}
	if (nextSlot==m_queuePRHead) {
		++m_statQueueFull;
		DEBUG_CRASH(("Ran out of pathfind queue slots."));
		return false;
	}
	m_queuedPathfindRequests[m_queuePRTail] = id;
	m_statQueuedAt[m_queuePRTail] = TheGameLogic->getFrame();
	m_queuePRTail = nextSlot;
	return true;
}

#if defined _DEBUG
void Pathfinder::doDebugIcons(void) {
	const Int FRAMES_TO_SHOW_OBSTACLES = 100;
	extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
	// render AI debug information
	if (TheGlobalData->m_debugAI!=AI_DEBUG_CELLS && TheGlobalData->m_debugAI!=AI_DEBUG_TERRAIN) {
		return;
	}

		RGBColor color;
		color.red = color.green = color.blue = 0;	
		addIcon(nullptr, 0, 0, color);	 // clear.
		Coord3D topLeftCorner;
		Bool showCells = TheGlobalData->m_debugAI==AI_DEBUG_CELLS;
		Int i;
		for (i=0; i<=LAYER_LAST; i++) {
			m_layers[i].doDebugIcons();
		}
		if (!showCells)	{
			frameToShowObstacles = TheGameLogic->getFrame()+FRAMES_TO_SHOW_OBSTACLES;
			//return;
		}	
		// show the pathfind grid
		for( int j=0; j<getExtent()->y; j++ )
		{
			topLeftCorner.y = static_cast<Real>(j) * PATHFIND_CELL_SIZE_F;

			for( int i3=0; i3<getExtent()->x; i3++ )
			{
				topLeftCorner.x = static_cast<Real>(i3) * PATHFIND_CELL_SIZE_F;
				
				color.red = color.green = color.blue = 0;	
				Bool empty = true;
				
				const PathfindCell *cell = TheAI->pathfinder()->getCell( LAYER_GROUND, i3, j );
				if (cell)
				{
					switch (cell->getType())
					{
						case PathfindCell::CELL_CLIFF:
							color.red = 1;
							empty = false;
							break;
						case PathfindCell::CELL_BRIDGE_IMPASSABLE:
							color.blue = color.red = 1;
							empty = false;
							break;
						case PathfindCell::CELL_IMPASSABLE:
							color.green = 1;
							empty = false;
							break;

						case PathfindCell::CELL_WATER:
							color.blue = 1;
							empty = false;
							break;

						case PathfindCell::CELL_RUBBLE:
							color.red = 1;
							color.green = 0.5;
							empty = false;
							break;

						case PathfindCell::CELL_OBSTACLE:
							color.red = color.green = 1;
							empty = false;
							break;
						default:
							if (cell->getPinched()) {
								color.blue = color.green = 0.7f;
								empty = false;
							}
							break;
					}
				}
				if (showCells) {
					empty = true;
					color.red = color.green = color.blue = 0;	
					if (empty && cell) {
						if (cell->getFlags()!=PathfindCell::NO_UNITS) {
							empty = false;
							if (cell->getFlags() == PathfindCell::UNIT_GOAL) {
								color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_FIXED) {
								color.green = color.blue = color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_MOVING) {
								color.green = 1;
							}	else {
								color.green = color.red = 1;
							}
						}
						if (cell->isAircraftGoal()) {
							empty = false;
							color.red = 0;
							color.green = color.blue = 1;
						}
					}
				}
				if (!empty) {
					Coord3D loc;
					loc.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F/2.0f;
					loc.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F/2.0f;
					loc.z = TheTerrainLogic->getGroundHeight(loc.x , loc.y);
					addIcon(&loc, PATHFIND_CELL_SIZE_F*0.8f, FRAMES_TO_SHOW_OBSTACLES-1, color);
				}
			}

	}
}
#endif

//-------------------------------------------------------------------------------------------------
/**
 * Create an aircraft path.  Just jogs around tall buildings marked with KINDOF_AIRCRAFT_PATH_AROUND.
 */
Path *Pathfinder::getAircraftPath( const Object *obj, const Coord3D *to )
{
	// for now, quick path objects don't pathfind, generally airborne units
	// build a trivial one-node path containing destination, then avoid buildings.
	

	Path *thePath = newInstance(Path);
	const AIUpdateInterface *ai = obj->getAI();
	ObjectID avoidObject = INVALID_ID;
	if (ai) {
		avoidObject = ai->getBuildingToNotPathAround();
	}

	// If it is an aircraft that circles (like raptors & migs) we need to adjust the destination
	// to one that doesn't clip buildings.
	Bool checkClips = false;
	if (ai && ai->getCurLocomotor()) {
		if (ai->getCurLocomotor()->getAppearance() == LOCO_WINGS) {
			checkClips = true;
		}
	}

	Real radius = 100;
	Coord3D adjDest = *to;
	if (checkClips) {
		circleClipsTallBuilding(obj->getPosition(), to, radius, avoidObject, &adjDest);
	}
	thePath->prependNode(&adjDest, LAYER_GROUND);
	Coord3D pos = *obj->getPosition();
	pos.z = to->z;
	thePath->prependNode( &pos, LAYER_GROUND );
	Int limit = 20;
	PathNode *curNode = thePath->getFirstNode();
	while (curNode && curNode->getNext()) {
		Coord3D newPos1, newPos2, newPos3;
		if (segmentIntersectsTallBuilding(curNode, curNode->getNext(), avoidObject, &newPos1, &newPos2, &newPos3)) {
			PathNode *newNode3 = newInstance(PathNode);
			newNode3->setPosition( &newPos3 );
			newNode3->setLayer(LAYER_GROUND);	
			curNode->append(newNode3);
			PathNode *newNode2 = newInstance(PathNode);
			newNode2->setPosition( &newPos2 );
			newNode2->setLayer(LAYER_GROUND);	
			curNode->append(newNode2);
			PathNode *newNode1 = newInstance(PathNode);
			newNode1->setPosition( &newPos1 );
			newNode1->setLayer(LAYER_GROUND);	
			curNode->append(newNode1);
			curNode = newNode2;
		}
		curNode = curNode->getNext();
		limit--;
		if (limit<0) break;
	}

	curNode = thePath->getFirstNode();
	while (curNode && curNode->getNext()) {
		curNode->setNextOptimized(curNode->getNext());
		curNode = curNode->getNext();
	}
	thePath->markOptimized();
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) {
		TheAI->pathfinder()->setDebugPath(thePath);
	}

	return thePath;
}

//-------------------------------------------------------------------------------------------------
void Pathfinder::formatStatistics( char *text, size_t size ) const
{
	text[0] = 0;
	if (m_statTicks == 0)
		return;
	const double ticks = static_cast<double>(m_statTicks);
	// ticks between request and search: mean, 95th percentile, longest
	double waitSum = 0.0;
	UnsignedInt waitCount = 0, waitP95 = 0, waitMax = 0;
	for (UnsignedInt i = 0; i < STAT_WAIT_TICKS; ++i) {
		waitSum += static_cast<double>(m_statWait[i]) * i;
		waitCount += m_statWait[i];
		if (m_statWait[i] > 0) waitMax = i;
	}
	for (UnsignedInt seen = 0; waitP95 < STAT_WAIT_TICKS - 1; ++waitP95) {
		seen += m_statWait[waitP95];
		if (seen >= waitCount * 0.95) break;
	}
	snprintf(text, size, "PATHFINDING %.4f ms per tick with requests (%u ticks, max %.3f ms) requests %u cells %.0f "
		"queue %.1f max %u rest %.2f requests_per_tick %u %u %u %u batch_max %.3f ms "
		"wait_ticks mean %.1f p95 %u max %u queue_full %u batches %u goal_taken %u resumed %u searched_again %u search_ahead %.4f ms",
		m_statQueueMs / ticks, m_statTicks, m_statMaxMs, m_statRequests, m_statCells,
		m_statQueueLength / ticks, m_statQueueMax, m_statLeftOver / ticks,
		m_statPerTick[0], m_statPerTick[1], m_statPerTick[2], m_statPerTick[3], m_statBatchMaxMs,
		waitCount ? waitSum / waitCount : 0.0, waitP95, waitMax, m_statQueueFull,
		m_statBatches, m_statGoalTaken, m_statResumed, m_statSearchedAgain, m_statSearchMs / ticks);
}

Bool Pathfinder::wasSearchedInVain( void ) const
{
	const PathfindContext *active = PathfindContext::getActive();
	return (active != nullptr ? *active : m_context).isSearchedInVain();
}

void Pathfinder::noteFailedPath( Bool exhausted )
{
	PathfindCounters &counters = currentContext().counters();
	++counters.pathFailed;
	if (exhausted)
		++counters.pathFailedExhausted;
}

/// Adds the counters of a search to those of the whole run.
void Pathfinder::addCounters( PathfindCounters &from )
{
	m_context.counters().add(from);
	m_cumulativeCellsAllocated += static_cast<Int>(from.cells);
	from = PathfindCounters();
}

void Pathfinder::formatSearchStatistics( char *text, size_t size ) const
{
	static const char *const names[SEARCH_KINDS] = { "path", "nearest", "attack", "safe", "patch", "cost",
		"ground", "hierarchical", "evade" };
	size_t used = static_cast<size_t>(snprintf(text, size, "PATHFINDING_KINDS"));
	const PathfindCounters &counters = m_context.counters();
	for (Int i = 0; i < SEARCH_KINDS && used < size; ++i)
	{
		const PathfindCounters::Search &s = counters.search[i];
		if (s.searches == 0)
			continue;
		used += static_cast<size_t>(snprintf(text + used, size - used, " %s %u cells %.0f ms %.1f max %.2f",
			names[i], s.searches, s.cells, s.ms, s.maxMs));
	}
	if (used < size)
		snprintf(text + used, size - used, " line_of_sight %.0f steps %.0f aborts %.0f pool_empty %u"
			" path_failures %u of_pool_empty %u",
			counters.lineCalls, counters.lineSteps, counters.lineAborts, counters.exhausted,
			counters.pathFailed, counters.pathFailedExhausted);
}

/** 
 * Process some path requests in the pathfind queue.
 */
//DECLARE_PERF_TIMER(processPathfindQueue)
void Pathfinder::processPathfindQueue(void)
{
	//USE_PERF_TIMER(processPathfindQueue)
	if (!m_isMapReady) {
		return;
	}
#ifdef DEBUG_QPF
#if defined _DEBUG
	Int startTimeMS = Engine::Clock::milliseconds();
	__int64 startTime64;
	double timeToUpdate=0.0f;
	__int64 endTime64,freq64;
	QueryPerformanceFrequency(reinterpret_cast<LARGE_INTEGER *>(&freq64));
	QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&startTime64));
#endif
#endif



	if (  
#ifdef forceRefreshCalling
#pragma message("AHHHH!, forced calls to pathzonerefresh still in code...  notify M Lorenzen")
    s_stopForceCalling==FALSE || 
#endif
    m_zoneManager.needToCalculateZones()) 
  {
		m_zoneManager.calculateZones(m_map, m_layers, m_extent);
		return;
	}

	// Get the current logical extent.
	Region3D terrainExtent;
	TheTerrainLogic->getExtent( &terrainExtent );
	IRegion2D bounds;
	bounds.lo.x = REAL_TO_INT_FLOOR(terrainExtent.lo.x / PATHFIND_CELL_SIZE_F);
	bounds.hi.x = REAL_TO_INT_FLOOR(terrainExtent.hi.x / PATHFIND_CELL_SIZE_F);
	bounds.lo.y = REAL_TO_INT_FLOOR(terrainExtent.lo.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.y = REAL_TO_INT_FLOOR(terrainExtent.hi.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.x--;
	bounds.hi.y--;
	m_logicalExtent = bounds;

	m_cumulativeCellsAllocated = 0;	// Number of pathfind cells examined.
#ifdef DEBUG_QPF
	Int pathsFound = 0;
#endif
	const Engine::ScopedTimer queueTimer;
	const Bool anyRequest = m_queuePRTail != m_queuePRHead;
	const UnsignedInt queueLength = static_cast<UnsignedInt>((m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN);
	UnsignedInt requestsThisTick = 0;
	while (m_cumulativeCellsAllocated < PATHFIND_CELLS_PER_FRAME && m_queuePRTail != m_queuePRHead) {
		const Engine::ScopedTimer batchTimer;
		const Int queued = (m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN;
		// The first batch of a tick is small, since nothing is known yet about the length of its searches: this bounds the
		// longest tick. Later ones take as many requests as the rest of the budget is likely to pay for.
		Int size = PATHFIND_FIRST_BATCH;
		if (requestsThisTick > 0) {
			const Int cellsEach = std::max<Int>(1, m_cumulativeCellsAllocated / static_cast<Int>(requestsThisTick));
			size = std::clamp<Int>((PATHFIND_CELLS_PER_FRAME - m_cumulativeCellsAllocated) / cellsEach, PATHFIND_MIN_BATCH, PATHFIND_BATCH_SIZE);
		}
		requestsThisTick += processBatch(std::min<Int>(queued, size));
		const double batchMs = batchTimer.elapsedMilliseconds();
		if (batchMs > m_statBatchMaxMs) m_statBatchMaxMs = batchMs;
	}
#ifdef DEBUG_QPF
	pathsFound = static_cast<Int>(requestsThisTick);
#endif
	if (anyRequest) {
		const double ms = queueTimer.elapsedMilliseconds();
		m_statQueueMs += ms;
		if (ms > m_statMaxMs) m_statMaxMs = ms;
		m_statCells += m_cumulativeCellsAllocated;
		m_statQueueLength += queueLength;
		if (queueLength > m_statQueueMax) m_statQueueMax = queueLength;
		m_statLeftOver += static_cast<UnsignedInt>((m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN);
		++m_statPerTick[requestsThisTick <= 1 ? 0 : requestsThisTick <= 3 ? 1 : requestsThisTick <= 7 ? 2 : 3];
		++m_statTicks;
	}
	if (pathsFound>0) {
#ifdef DEBUG_QPF
#if defined _DEBUG
		QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&endTime64));
		timeToUpdate = (static_cast<double>(endTime64-startTime64) / static_cast<double>(freq64));
		if (timeToUpdate>0.01f) 
		{
			DEBUG_LOG(("%d Pathfind queue: %d paths, %d cells", TheGameLogic->getFrame(), pathsFound, m_cumulativeCellsAllocated));
			DEBUG_LOG(("Time %f (%f)", timeToUpdate, (Engine::Clock::milliseconds()-startTimeMS)/1000.0f));
			DEBUG_LOG(("\n"));
		}
#endif
#endif
	}
#if defined _DEBUG
	doDebugIcons();
#endif

}

void Pathfinder::checkChangeLayers(PathfindCell *parentCell)
{
	PathfindContext &context = currentContext();
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		if (parentCell->getConnectLayer() != LAYER_INVALID) {
			newCellCoord.x = context.getX(parentCell);
			newCellCoord.y = context.getY(parentCell);

			if (parentCell->getConnectLayer() == LAYER_GROUND) {
				newCell = getCell(LAYER_GROUND, newCellCoord.x, newCellCoord.y );
			}	else {
				newCell = getCell(parentCell->getConnectLayer(), newCellCoord.x, newCellCoord.y);
			}
			DEBUG_ASSERTCRASH(newCell, ("Couldn't find cell."));
			if (newCell) {
				Bool onList = false;
				if (context.hasInfo(newCell)) {
					if (context.isOpen(newCell) || context.isClosed(newCell))
					{
						// already on one of the lists 
						onList = true;
					}
				}
				if (!onList) {
					if (!context.allocateInfo(newCell, newCellCoord)) {
						// Out of cells for pathing...
						return;
					}
					// compute cost of path thus far
					// keep track of path we're building - point back to cell we moved here from
					context.setParent(newCell, parentCell) ;
					// store cost of this path
					context.setCostSoFar(newCell, context.getCostSoFar(parentCell)); // same as parent cost
					context.setTotalCost(newCell, context.getTotalCost(parentCell)) ;
					// insert newCell in open list such that open list is sorted, smallest total path cost first
					context.insertOpen(newCell);

				}
			}
		}
}

struct ExamineCellsStruct
{
	Pathfinder					*thePathfinder;
	PathfindContext			*context;
	const LocomotorSet	*theLoco;
	Bool								centerInCell;
	Bool								isHuman;
	Int									radius;
	const Object				*obj;
	PathfindCell				*goalCell;
	// The cell the line reached last and its node: the origin of the next step.
	const PathfindCell	*lastCell = nullptr;
	PathfindContext::Node	*lastNode = nullptr;
};

// Pathfinder::iterateCellsAlongLine with the step as a template argument, so the work per cell is inlined: the line
// toward the goal in examineNeighboringCells runs billions of steps on large maps. Same cells, same order, same stop.
template <class Step>
static void walkCellsAlongLine(Pathfinder &pathfinder, const ICoord2D &start, const ICoord2D &end, PathfindLayerEnum layer,
	Step step)
{
	PathfindCell* from = nullptr;
	Engine::walkGridLine(start.x, start.y, end.x, end.y, [&](Int x, Int y)
	{
		PathfindCell* to = pathfinder.getCell( layer, x, y );
		if (to == nullptr || step(from, to, x, y) != 0)
			return false;
		from = to;
		return true;
	});
}

/*static*/ Int Pathfinder::examineCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	ExamineCellsStruct* d = static_cast<ExamineCellsStruct*>(userData);
	const Int result = examineCellsStep(from, to, to_x, to_y, d);
	PathfindCounters &counters = d->context->counters();
	++counters.lineSteps;
	if (result != 0)
		++counters.lineAborts;
	return result;
}

// The checks of a line-of-sight step that end the line; none of them changes anything, and within one search they
// give the same answer for the same cell (validMovementPosition does not use the origin cell).
/*static*/ Bool Pathfinder::lineStepBlocked(PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, ExamineCellsStruct* d)
{
	Bool isCrusher = d->obj ? d->obj->getCrusherLevel() > 0 : false;
	if (!d->thePathfinder->validMovementPosition( isCrusher, d->theLoco->getValidSurfaces(), to, from )) {
		return true;
	}
	if ( (to->getLayer() == LAYER_GROUND) && !d->context->isPassable(to_x, to_y) ) {
		return true;
	}
	if (to->getPinched()) {
		return true;
	}
	if (d->isHuman) {
		// check if new cell is in logical map.	(computer can move off logical map)
		if (to_x < d->thePathfinder->m_logicalExtent.lo.x) return true;
		if (to_y < d->thePathfinder->m_logicalExtent.lo.y) return true;
		if (to_x > d->thePathfinder->m_logicalExtent.hi.x) return true;
		if (to_y > d->thePathfinder->m_logicalExtent.hi.y) return true;
	}
	TCheckMovementInfo info;
	info.cell.x = to_x;
	info.cell.y = to_y;
	info.layer = from->getLayer();
	info.centerInCell = d->centerInCell;
	info.radius = d->radius;
	info.considerTransient = false;
	info.acceptableSurfaces = d->theLoco->getValidSurfaces();
	if (!d->thePathfinder->checkForMovement(d->obj, info) || info.enemyFixed) {
		return true;
	}
	if (to->getType() == PathfindCell::CELL_CLIFF ) {
		return true;
	}
	if (info.allyFixedCount) {
		return true;
	}
	return false;
}

/*static*/ Int Pathfinder::examineCellsStep(PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, ExamineCellsStruct* d)
{
	PathfindContext &context = *d->context;
	if (context.isTunneling()) return 1; // abort.
	if (from && to) {
			// The same cells are walked again from many parents; the memo needs the layer of the origin to be the
			// cell's own, since checkForMovement looks around on the origin's layer.
			const UnsignedInt generation = context.getLineMemoGeneration();
			const Bool sameLayer = from->getLayer() == to->getLayer();
			Bool blocked = false;
			PathfindContext::Node *toNode = &context.node(to);
			const Bool hadInfo = !context.isEmpty(*toNode);
			if (!(sameLayer && toNode->getLineMemo(generation, blocked))) {
				blocked = lineStepBlocked(from, to, to_x, to_y, d);
				if (sameLayer && hadInfo)
					toNode->setLineMemo(generation, blocked);
			}
			if (blocked) {
				return 1; // abort.
			}
			const Bool onList = toNode->isListed();
			ICoord2D newCellCoord;
			newCellCoord.x = to_x;
			newCellCoord.y = to_y;

			UnsignedInt newCostSoFar = (from == d->lastCell ? *d->lastNode : context.node(from)).costSoFar + COST_ORTHOGONAL/2;

			if (!hadInfo) {
				if (!context.allocateInfo(to, newCellCoord)) {
					// Out of cells for pathing...
					return 1;
				}
				toNode = &context.node(to);
			}
			d->lastCell = to;
			d->lastNode = toNode;
			if (sameLayer)
				toNode->setLineMemo(generation, false);
			toNode->blockedByAlly = 0;
			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (toNode->costSoFar <= newCostSoFar)
					return 0; // keep going.
			}
			const Int costRemaining = context.costToGoal(to, d->goalCell );
			toNode->costSoFar = PathfindContext::clampCost(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			context.setParent(*toNode, from);
			toNode->totalCost = PathfindContext::clampCost(toNode->costSoFar + costRemaining);

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	context.getX(to), context.getY(to), 
			//	context.costFromParent(to, from), newCostSoFar, costRemaining, context.getCostSoFar(to) + costRemaining));

			// if to was on closed list, remove it from the list
			if (toNode->closed)
				context.removeClosed(to);

			// if the to was already on the open list, remove it so it can be re-inserted in order
			if (toNode->open)
				context.removeOpen(to);

			// insert to in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(to);
	}

	return 0;	// keep going
}

Int Pathfinder::examineNeighboringCells(PathfindCell *parentCell, PathfindCell *goalCell, const LocomotorSet& locomotorSet, 
																				 Bool isHuman, Bool centerInCell, Int radius, const ICoord2D &startCellNdx,
																				 const Object *obj, Int attackDistance)
{
	PathfindContext &context = currentContext();
		Bool canPathThroughUnits = false;
		if (obj && obj->getAIUpdateInterface()) {
			canPathThroughUnits = obj->getAIUpdateInterface()->canPathThroughUnits();
		}
		Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
		if (attackDistance==NO_ATTACK && !context.isTunneling() && !locomotorSet.isDownhillOnly() && goalCell) {
			PathfindContext::LineMemoContext what;
			what.obj = obj;
			what.objID = obj ? obj->getID() : INVALID_ID;
			what.radius = radius;
			what.centerInCell = centerInCell;
			what.isHuman = isHuman;
			what.isCrusher = isCrusher;
			what.surfaces = locomotorSet.getValidSurfaces();
			what.ignoreObstacleID = context.getIgnoreObstacleID();
			what.logicalExtent = m_logicalExtent;
			context.useLineMemoFor(what);
			ExamineCellsStruct info;
			info.thePathfinder = this;
			info.context = &context;
			info.theLoco = &locomotorSet;
			info.centerInCell = centerInCell;
			info.radius = radius;
			info.obj = obj;
			info.isHuman = isHuman;
			info.goalCell = goalCell;
			ICoord2D start, end;
			start.x = context.getX(parentCell);
			start.y = context.getY(parentCell);
			end.x = context.getX(goalCell);
			end.y = context.getY(goalCell);
			++context.counters().lineCalls;
			walkCellsAlongLine(*this, start, end, parentCell->getLayer(),
				[&info](PathfindCell* from, PathfindCell* to, Int x, Int y) { return examineCellsCallback(nullptr, from, to, x, y, &info); });
		}

		Int cellCount = 0;
		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;



		const Int parentX = context.getX(parentCell);
		const Int parentY = context.getY(parentCell);
		// Read at the first neighbor that gets a cost: often all of them are listed already.
		PathfindContext::StepOrigin origin;
		Bool haveOrigin = false;
		const Int goalX = goalCell ? context.getX(goalCell) : 0;
		const Int goalY = goalCell ? context.getY(goalCell) : 0;
		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = parentX + delta[i].x;
			newCellCoord.y = parentY + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == nullptr)
				continue;

			// Most neighbors are on the open (waiting to be tried) or closed (already tried) list already.
			if (context.isListed(newCell))
				continue;

			Bool notZonePassable = false;
			if ((newCell->getLayer()==LAYER_GROUND) && !context.isPassable(newCellCoord.x, newCellCoord.y)) {
				notZonePassable = true;
			}
			if (isHuman) {
				// check if new cell is in logical map.	(computer can move off logical map)
				if (newCellCoord.x < m_logicalExtent.lo.x) continue;
				if (newCellCoord.y < m_logicalExtent.lo.y) continue; 
				if (newCellCoord.x > m_logicalExtent.hi.x) continue; 
				if (newCellCoord.y > m_logicalExtent.hi.y) continue; 
			}

			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}

			// do the gravity check here
			if ( locomotorSet.isDownhillOnly() )
			{
				Coord3D fromPos;
				fromPos.x = parentX * PATHFIND_CELL_SIZE_F ;
				fromPos.y = parentY * PATHFIND_CELL_SIZE_F ;
				fromPos.z = TheTerrainLogic->getGroundHeight(fromPos.x , fromPos.y);

				Coord3D toPos;
				toPos.x = newCellCoord.x * PATHFIND_CELL_SIZE_F ;
				toPos.y = newCellCoord.y * PATHFIND_CELL_SIZE_F ;
				toPos.z = TheTerrainLogic->getGroundHeight(toPos.x , toPos.y);

				if ( fromPos.z < toPos.z )
					continue;
			}



			Bool movementValid = true;
			Bool dozerHack = false;
			if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
			}	else {
				movementValid = false;
				if (obj && obj->isKindOf(KINDOF_DOZER)) {
					if (newCell->getType()==PathfindCell::CELL_OBSTACLE) {
						Object *obstacle = TheGameLogic->findObjectByID(newCell->getObstacleID());
						if (obstacle && !(obj->getRelationship(obstacle)==ENEMIES)) {
							movementValid = true;
							dozerHack = true;
						}
					}
				}
				if (!movementValid && !context.isTunneling()) {
					continue;
				}
			}	
			if (!dozerHack) 
				neighborFlags[i] = true;

			TCheckMovementInfo info;
			info.cell = newCellCoord;
			info.layer = parentCell->getLayer();
			info.centerInCell = centerInCell;
			info.radius = radius;
			info.considerTransient = false;
			info.acceptableSurfaces = locomotorSet.getValidSurfaces();
			Int dx = newCellCoord.x-startCellNdx.x;
			Int dy = newCellCoord.y-startCellNdx.y;
			if (dx<0) dx = -dx;
			if (dy<0) dy = -dy;
			if (dx>1+radius) info.considerTransient = false;
			if (dy>1+radius) info.considerTransient = false;
			if (!checkForMovement(obj, info) || info.enemyFixed) {
				if (!context.isTunneling()) {
					continue;
				}
				movementValid = false;
			}	
			if (movementValid && !newCell->getPinched()) {
				//Note to self - only turn off tunneling after check for movement.jba. 
				context.setTunneling(false);
			}
			if (!context.hasInfo(newCell)) {
				if (!context.allocateInfo(newCell, newCellCoord)) {
					// Out of cells for pathing...
 					return cellCount;
				}								
				if (!newCell->isClaimed())
					cellCount++;
			}
			PathfindContext::Node *newNode = &context.node(newCell);

			if (!haveOrigin) {
				origin = context.getStepOrigin(parentCell);
				haveOrigin = true;
			}
			newCostSoFar = PathfindContext::stepCost(newCell, *newNode, origin);
			if (info.allyMoving && dx<10 && dy<10) {
				newCostSoFar += 3*COST_DIAGONAL;
			}
			if (newCell->getType() == PathfindCell::CELL_CLIFF && !newCell->getPinched() ) {
				Coord3D fromPos;
				fromPos.x = parentX * PATHFIND_CELL_SIZE_F ;
				fromPos.y = parentY * PATHFIND_CELL_SIZE_F ;
				fromPos.z = TheTerrainLogic->getGroundHeight(fromPos.x , fromPos.y);

				Coord3D toPos;
				toPos.x = newCellCoord.x * PATHFIND_CELL_SIZE_F ;
				toPos.y = newCellCoord.y * PATHFIND_CELL_SIZE_F ;
				toPos.z = TheTerrainLogic->getGroundHeight(toPos.x , toPos.y);

				if ( fabs(fromPos.z - toPos.z)<PATHFIND_CELL_SIZE_F) {
					newCostSoFar += 7*COST_DIAGONAL;
				}
			} else if (newCell->getPinched()) {
				newCostSoFar += COST_ORTHOGONAL;
			}
			newNode->blockedByAlly = 0;
			if (info.allyFixedCount>0) {
				Int costFactor = 3*COST_DIAGONAL;
				if (attackDistance != NO_ATTACK) {
					costFactor = 3*COST_DIAGONAL;
				}
				if (canPathThroughUnits) {
					newCostSoFar += costFactor;
				}	else {
					newNode->blockedByAlly = 1;
					newCostSoFar += costFactor;
				}
			} 
			Int costRemaining = 0;
			if (goalCell) {
				if (attackDistance == NO_ATTACK)  {
					costRemaining = context.costToGoal(newCell, goalCell );
				}	else {
					dx = newCellCoord.x - goalX;
					dy = newCellCoord.y - goalY;
					costRemaining = static_cast<Int>(COST_ORTHOGONAL*sqrt(dx*dx + dy*dy));
					costRemaining -= attackDistance/2;
					if (costRemaining<0) costRemaining=0;
					if (info.allyGoal) {
						if (obj && obj->isKindOf(KINDOF_VEHICLE)) {
							newCostSoFar += 3*COST_ORTHOGONAL; 
						}	else {
							// Infantry can pass through infantry.
							newCostSoFar += COST_ORTHOGONAL;
						}
					}
				}
			}
			if (notZonePassable) {
				newCostSoFar += 100*COST_ORTHOGONAL;
			}
			if (newCell->getType()==PathfindCell::CELL_OBSTACLE) {
				newCostSoFar += 100*COST_ORTHOGONAL;
			}
			if (context.isTunneling()) {
				if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
					newCostSoFar += 10*COST_ORTHOGONAL;
				}
			}
			newNode->costSoFar = PathfindContext::clampCost(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			context.setParent(*newNode, parentCell);
			if (context.isTunneling()) {
				costRemaining = 0; // find the closest valid cell.
			}
			newNode->totalCost = PathfindContext::clampCost(newNode->costSoFar + costRemaining);

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	context.getX(newCell), context.getY(newCell), 
			//	context.costFromParent(newCell, parentCell), newCostSoFar, costRemaining, context.getCostSoFar(newCell) + costRemaining));

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(newCell);
		}
	return cellCount;
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *rawTo)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_PATH );
	context.setSearchedInVain(false);
	if (!clientSafeQuickDoesPathExist(locomotorSet, from, rawTo)) {
		return nullptr;
	}
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	context.setAllPassable(false);
	Path *hPat = findHierarchicalPath(isHuman, locomotorSet, from, rawTo, false);
	if (hPat) {
		deleteInstanceOf(hPat);
	}	else {
		context.setAllPassable(true);
	}

	Path *pat = internalFindPath(obj, locomotorSet, from, rawTo);
	if (pat!=nullptr) {
		return pat;
	}

/* hierarchical build path code.
	if (pat) {

		Path *path = newInstance(Path);
		PathNode *prior = NULL;
		for (PathNode *node = pat->getLastNode(); node; node=node->getPrevious()) {
			Bool unobstructed = true;
			if (prior!=NULL) {
				unobstructed = isLinePassable( obj, locomotorSet.getValidSurfaces(), 
				prior->getLayer(), *prior->getPosition(), *node->getPosition(), false, true);
			}
			if (unobstructed) {
				path->prependNode( node->getPosition(), node->getLayer() );
				path->getFirstNode()->setCanOptimize(node->getCanOptimize());	
				path->getFirstNode()->setNextOptimized(path->getFirstNode()->getNext());
			} else {
				Path *linkPath = findClosestPath(obj, locomotorSet, node->getPosition(), 
					prior->getPosition(), false, 0, true);
				if (linkPath==NULL) {
					DEBUG_LOG(("Couldn't find path - unexpected. jba.\n"));
					continue;
				}
				PathNode *linkNode = linkPath->getLastNode();
				if (linkNode==NULL) {
					DEBUG_LOG(("Empty path - unexpected. jba.\n"));
					continue;
				}
				for (linkNode=linkNode->getPrevious(); linkNode; linkNode=linkNode->getPrevious()) {
					path->prependNode( linkNode->getPosition(), linkNode->getLayer() );
					path->getFirstNode()->setCanOptimize(linkNode->getCanOptimize());
					path->getFirstNode()->setNextOptimized(path->getFirstNode()->getNext());
				}
				deleteInstanceOf(linkPath);
			}
			prior = node;
		}
		deleteInstanceOf(pat);
		path->optimize(obj, locomotorSet.getValidSurfaces(), false);
		if (TheGlobalData->m_debugAI) {
			setDebugPath(path);
		}
		return path;
	}
*/
	return nullptr; 
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::internalFindPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *rawTo)
{
	PathfindContext &context = currentContext();
	const UnsignedInt exhaustedBefore = context.counters().exhausted;
	//CRCDEBUG_LOG(("Pathfinder::findPath()\n"));
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("internal find path...\n"));
#endif

#if defined _DEBUG
	Int startTimeMS = Engine::Clock::milliseconds();
#endif
	Bool centerInCell = true;
	Int radius = 0;
	if (obj) {
		getRadiusAndCenter(obj, radius, centerInCell);
	}
	
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return nullptr;
	}
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	if (m_isMapReady == false) {
		return nullptr;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D clipFrom = *from;
	clip(&clipFrom, &adjustTo);

	if (!centerInCell) {
		adjustTo.x += PATHFIND_CELL_SIZE_F/2;
		adjustTo.y += PATHFIND_CELL_SIZE_F/2;
	}

	context.setTunneling(false);

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, to );
	if (goalCell == nullptr) {
		return nullptr;
	}
	
	ICoord2D cell;
	worldToCell( to, &cell );

	if (!checkDestination(obj, cell.x, cell.y, destinationLayer, radius, centerInCell)) {
		return nullptr;
	}
	// determine start cell
	ICoord2D startCellNdx;
	worldToCell(&clipFrom, &startCellNdx);
	PathfindLayerEnum layer = LAYER_GROUND;
	if (obj) {
		layer = obj->getLayer();
	}
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == nullptr) {
		return nullptr;
	}

	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!context.allocateInfo(goalCell, pos2d)) {
		return nullptr;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &pos2d);
		if (!context.allocateInfo(parentCell, pos2d)) {
			context.releaseInfo(goalCell);
			return nullptr;
		}
	}
	//
	// Determine if this pathfind is "tunneling" or not.
	// A tunneling pathfind starts from within an obstacle, and is allowed
	// to ignore obstacle cells until it reaches a cell that is no longer
	// classified as an obstacle.  At that point, the pathfind behaves normally.
	//
	if (parentCell->getType() == PathfindCell::CELL_OBSTACLE)	{
		context.setTunneling(true);
	}
	else {
		context.setTunneling(false);
	}

	Int zone1, zone2;
	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, goalCell->getZone());

	if (layer==LAYER_WALL && zone1 == 0) {
		return nullptr;
	}

	if (destinationLayer==LAYER_WALL && zone2 == 0) {
		return nullptr;
	}

	if (goalCell->isObstaclePresent(context.getIgnoreObstacleID()) || context.isTunneling()) {
		// Use terrain zones instead of building zones, since we are moving into or out of a building.
		zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));
		zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, static_cast<zoneStorageType>(zone2));
		zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
		zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, static_cast<zoneStorageType>(zone1)); 
	}																																 

	//DEBUG_LOG(("Zones %d to %d\n", zone1, zone2));

	if ( zone1 != zone2) {
		//DEBUG_LOG(("Intense Debug Info - Pathfind Zone screen failed-cannot reach desired location.\n"));
		context.releaseInfo(goalCell);
		context.releaseInfo(parentCell);
		return nullptr;
	}

	// sanity check - if destination is invalid, can't path there
	if (validMovementPosition( isCrusher, destinationLayer, locomotorSet, to ) == false)	{
		context.setTunneling(false);
		context.releaseInfo(goalCell);
		context.releaseInfo(parentCell);
		return nullptr;
	}

	// sanity check - if source is invalid, we have to cheat
	if (validMovementPosition( isCrusher, layer, locomotorSet, from ) == false)	{
		// somehow we got to an impassable location.
		context.setTunneling(true);
	}

	context.startWith(parentCell, goalCell);

	// initialize "open" list to contain start cell
	context.initOpen(parentCell);

	// "closed" list is initially empty
	context.dropClosed();

	Int cellCount = 0;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( !context.openIsEmpty() )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_PATHS;
#ifdef INTENSE_DEBUG
			DEBUG_LOG(("internal find path SUCCESS...\n"));
			Int count = 0;
			if (cellCount>1000 && obj) {
				show = true;
				DEBUG_LOG(("cells %d obj %s %x from (%f,%f) to(%f, %f)\n", count, obj->getTemplate()->getName().str(), obj, from->x, from->y, to->x, to->y));
#ifdef STATE_MACHINE_DEBUG
				if( obj->getAIUpdateInterface() )
				{
					DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
				}
#endif
				TheScriptEngine->AppendDebugMessage("Big path", false);
			}
#endif
			if (show)
				debugShowSearch(true);

			context.setTunneling(false);
			// construct and return path
			Path *path =  buildActualPath( obj, locomotorSet.getValidSurfaces(), from, goalCell, centerInCell, false );
			context.releaseInfo(parentCell);
			cleanOpenAndClosedLists();
			return path;
		}	

		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		cellCount += examineNeighboringCells(parentCell, goalCell, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);

	}

	// failure - goal cannot be reached
#if defined _DEBUG
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("internal find path FAILURE...\n"));
#endif
	if (TheGlobalData->m_debugAI == AI_DEBUG_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(nullptr, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = static_cast<Int>(sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2));
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	if (obj) {
		Bool valid;
		valid = validMovementPosition( isCrusher, obj->getLayer(), locomotorSet, to ) ;

		DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
		DEBUG_LOG(("Pathfind failed from (%f,%f) to (%f,%f), OV %d\n", from->x, from->y, to->x, to->y, valid));
		DEBUG_LOG(("Unit '%s', time %f, cells %d\n", obj->getTemplate()->getName().str(), (Engine::Clock::milliseconds()-startTimeMS)/1000.0f,cellCount));
#ifdef DUMP_PERF_STATS
		TheGameLogic->incrementOverallFailedPathfinds();
#endif
#ifdef STATE_MACHINE_DEBUG
		if( obj->getAIUpdateInterface() )
		{
			DEBUG_LOG(("state %s\n", obj->getAIUpdateInterface()->getCurrentStateName().str()));
		}
#endif
	}
#endif
	context.setTunneling(false);
	noteFailedPath(context.counters().exhausted != exhaustedBefore);
	context.setSearchedInVain(true);
	context.releaseInfo(goalCell);
	cleanOpenAndClosedLists();
	return nullptr;
}

/**
 * Checks to see if there is enough path width at this cell for ground
 * movement.  Returns the width available.
 */
Int Pathfinder::clearCellForDiameter(Bool crusher, Int cellX, Int cellY, PathfindLayerEnum layer, Int pathDiameter)	  
{
	Int radius = pathDiameter/2;
	Int numCellsAbove = radius;
	if (radius==0) numCellsAbove++;
	Int i, j;
	Bool clear = true;
	Bool cutCorners = false;
	if (radius>1) {
		cutCorners = true;
		// We remove the outside corner cells from the check.
	}
	for (i=cellX-radius; i<cellX+numCellsAbove; i++) {
		Bool xMinOrMax = (i==cellX-radius) || (i==cellX+numCellsAbove-1);
		for (j=cellY-radius; j<cellY+numCellsAbove; j++) {
			Bool yMinOrMax = (j==cellY-radius) || (j==cellY+numCellsAbove-1);
			if (xMinOrMax && yMinOrMax && cutCorners) {
				continue; // this is an outside corner cell, and we are cutting corners. jba. :)
			}
			PathfindCell	*cell = getCell(layer, i, j);
			if (cell) {
				if (cell->getType() != PathfindCell::CELL_CLEAR) {
					if (cell->getType() == PathfindCell::CELL_OBSTACLE) {
						if (cell->isObstacleFence()) {
							if (!crusher) {
								clear = false;
							}
						} else {
							clear = false;
						}
					} else {
						clear = false;
					}
				}
				if (cell->getFlags() == PathfindCell::UNIT_PRESENT_FIXED && pathDiameter>=2) {
					Object *obj = TheGameLogic->findObjectByID(cell->getPosUnit());
					if (obj) {
						if (crusher) {
							if (obj->getCrushableLevel()>1) {
								clear = false;
							}
						} else {
							if (obj->getCrushableLevel()>0) {
								clear = false;
							}
						}
					}
				}
			} else {
				return false; // off the map.
			}
			if (!clear) break;
		}
	}
	if (clear) {
		if (radius==0) return 1;
		return 2*radius;
	}
	if (pathDiameter < 2) return 0;
	return clearCellForDiameter(crusher, cellX, cellY, layer, pathDiameter-2);
}

/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildGroundPath(Bool isCrusher, const Coord3D *fromPos, PathfindCell *goalCell, Bool center, Int pathDiameter )
{
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildActualPath: goalCell == NULL") );

	Path *path = newInstance(Path);

	prependCells(path, fromPos, goalCell, center);

	// cleanup the path by checking line of sight
	path->optimizeGroundPath( isCrusher, pathDiameter );


#if defined _DEBUG
	if (TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		PathNode *node;
		for( node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			color.red = color.green = 1;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.25f, 200, color);
		}

		// show optimized path
		for( node = path->getFirstNode(); node; node = node->getNextOptimized() )
		{
			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.8f, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 

/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildHierachicalPath( const Coord3D *fromPos, PathfindCell *goalCell )
{
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildHierachicalPath: goalCell == NULL") );

	Path *path = newInstance(Path);

	prependCells(path, fromPos, goalCell, true);

	// Expand the hierarchical path around the starting point. jba [8/24/2003]
	// This allows the unit to get around friendly units that may be near it.
	// The same goes for the end, where units with a common destination spread out.
	const Int margin = PathfindZoneManager::ZONE_BLOCK_SIZE;
	for (const PathNode *endNode : { path->getFirstNode(), path->getLastNode() }) {
		ICoord2D center;
		worldToCell(endNode->getPosition(), &center);
		for (Int i=center.x-margin; i<=center.x+margin; i++) {
			for (Int j=center.y-margin; j<=center.y+margin; j++) {
				if (i>=m_extent.lo.x && i<=m_extent.hi.x && j>=m_extent.lo.y && j<=m_extent.hi.y) {
					currentContext().setPassable(i, j, true);
				}
			}
		}
	}

#if defined _DEBUG
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos2;
		Int i2;
		for (i2=0; i2<3; i2++)
		for( PathNode *node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos2 = *node->getPosition();
			color.red = 1;
			color.green = 0.4f;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos2, PATHFIND_CELL_SIZE_F, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 

struct MADStruct
{
	Pathfinder					*thePathfinder;
	Object							*obj;
	ObjectID						ignoreID;
};

/*static*/ Int Pathfinder::moveAlliesDestinationCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	MADStruct* d = static_cast<MADStruct*>(userData);
	if (to) {
		if (to->getPosUnit()==INVALID_ID) {
			return 0;
		}
		if (to->getPosUnit()==d->obj->getID()) { 
			return 0;	// It's us.
		}
		if (to->getPosUnit()==d->ignoreID) { 
			return 0;	 // It's the one we are ignoring.
		}
		Object *otherObj = TheGameLogic->findObjectByID(to->getPosUnit());
		if (otherObj==nullptr) return 0;
		if (d->obj->getRelationship(otherObj)!=ALLIES) {
			return 0;  // Only move allies.
		}
		if( otherObj && otherObj->getAI() && !otherObj->getAI()->isMoving() ) 
		{
			//Kris: Patch 1.01 November 3, 2003
			//Black Lotus exploit fix -- moving while hacking.
			if( otherObj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) || otherObj->getAI()->isBusy() )
			{
				return 0; // Packing or unpacking objects for example 
			}
			//DEBUG_LOG(("Moving ally\n"));
			otherObj->getAI()->aiMoveAwayFromUnit(d->obj, CMD_FROM_AI);
		}
	}

	return 0;	// keep going
}

void Pathfinder::moveAlliesAwayFromDestination(Object *obj,const Coord3D& destination)
{
	MADStruct info;
	info.obj = obj;
	info.ignoreID = obj->getAI()->getIgnoredObstacleID();
	info.thePathfinder = this;
	PathfindLayerEnum layer = obj->getLayer();
	if (layer==LAYER_GROUND) {
		layer = TheTerrainLogic->getLayerForDestination(&destination);
	}
	iterateCellsAlongLine(*obj->getPosition(), destination, layer, moveAlliesDestinationCallback, &info);

}

struct GroundCellsStruct
{
	Pathfinder					*thePathfinder;
	PathfindContext			*context;
	Bool								centerInCell;
	Int									pathDiameter;
	PathfindCell				*goalCell;
	Bool								crusher;
};

/*static*/ Int Pathfinder::groundCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	GroundCellsStruct* d = static_cast<GroundCellsStruct*>(userData);
	PathfindContext &context = *d->context;
	if (from && to) {
			if (context.hasInfo(to)) {
				if (context.isOpen(to) || context.isClosed(to))
				{
					// already on one of the lists 
					return 1; // abort.
				}
			}
			// See how wide the cell is.
			Int clearDiameter = d->thePathfinder->clearCellForDiameter(d->crusher, to_x, to_y, to->getLayer(), d->pathDiameter); 
			if (clearDiameter != d->pathDiameter) {
				return 1;
			}
			ICoord2D newCellCoord;
			newCellCoord.x = to_x;
			newCellCoord.y = to_y;
			if (!context.allocateInfo(to, newCellCoord)) {
				// Out of cells for pathing...
 				return 1;
			}								

			UnsignedInt newCostSoFar = static_cast<UnsignedInt>(context.getCostSoFar(from) + 0.5f*COST_ORTHOGONAL);
			context.setBlockedByAlly(to, false);

			Int costRemaining = 0;
			costRemaining = context.costToGoal(to, d->goalCell );
			context.setCostSoFar(to, newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			context.setParent(to, from) ;
			context.setTotalCost(to, context.getCostSoFar(to) + costRemaining) ;

			// insert to in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(to);
	}

	return 0;	// keep going
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findGroundPath( const Coord3D *from, 
													 const Coord3D *rawTo, Int pathDiameter, Bool crusher)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_GROUND );
	context.setAllPassable(false);
	Bool isHuman = true;

	Path *hPat = internal_findHierarchicalPath(isHuman, LOCOMOTORSURFACE_GROUND, from, rawTo, false, false);
	if (hPat) {
		deleteInstanceOf(hPat);
		Path *path = internalFindGroundPath(from, rawTo, pathDiameter, crusher);
		if (path) {
			return path;
		}
		// The coarse path ignores the width, so it may lead through a gap that is too narrow for the group.
	}
	context.setAllPassable(true);
	return internalFindGroundPath(from, rawTo, pathDiameter, crusher);
}

Path *Pathfinder::internalFindGroundPath( const Coord3D *from, 
													 const Coord3D *rawTo, Int pathDiameter, Bool crusher)
{
	PathfindContext &context = currentContext();
	//CRCDEBUG_LOG(("Pathfinder::findGroundPath()\n"));
#if defined _DEBUG
	Int startTimeMS = Engine::Clock::milliseconds();
#endif
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("Find ground path..."));
#endif	
	Bool centerInCell = false;

	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return nullptr;
	}
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	if (m_isMapReady == false) {
		return nullptr;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D clipFrom = *from;
	clip(&clipFrom, &adjustTo);

	context.setTunneling(false);

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	
	ICoord2D cell;
	worldToCell( to, &cell );

	if (pathDiameter!=clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)) {
		Int offset=1;
		ICoord2D newCell;
		const Int MAX_OFFSET = 8;
		while (offset<MAX_OFFSET) {
			newCell = cell;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			offset++;
			cell = newCell;
		}
		if (offset >= MAX_OFFSET) {
			return nullptr;
		}
	}

	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, cell.x, cell.y );
	if (goalCell == nullptr) {
		return nullptr;
	}
	if (!context.allocateInfo(goalCell, cell)) {
		return nullptr;
	}

	// determine start cell
	ICoord2D startCellNdx;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == nullptr) {
		return nullptr;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &startCellNdx);
		if (!context.allocateInfo(parentCell, startCellNdx)) {
			context.releaseInfo(goalCell);
			return nullptr;
		}
	}


	Int zone1, zone2;
	// m_isCrusher = false;
	zone1 = m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, false, goalCell->getZone());

	//DEBUG_LOG(("Zones %d to %d\n", zone1, zone2));

	if ( zone1 != zone2) {
		context.releaseInfo(goalCell);
		context.releaseInfo(parentCell);
		return nullptr;
	}
	context.startWith(parentCell, goalCell);

	// initialize "open" list to contain start cell
	context.initOpen(parentCell);

	// "closed" list is initially empty
	context.dropClosed();

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	Int cellCount = 0;
	while( !context.openIsEmpty() )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal	 
#ifdef INTENSE_DEBUG
	DEBUG_LOG((" time %d msec %d cells", (Engine::Clock::milliseconds()-startTimeMS), cellCount));
	DEBUG_LOG((" SUCCESS\n"));
#endif	
#if defined _DEBUG
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS;
			if (show)
				debugShowSearch(true);
#endif
			context.setTunneling(false);
			// construct and return path
			Path *path =  buildGroundPath(crusher, from, goalCell, centerInCell, pathDiameter );
			context.releaseInfo(parentCell);
			cleanOpenAndClosedLists();
			return path;
		}	

		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		GroundCellsStruct info;
		info.thePathfinder = this;
		info.context = &context;
		info.centerInCell = centerInCell;
		info.pathDiameter = pathDiameter;
		info.goalCell = goalCell;
		info.crusher = crusher;
		ICoord2D start, end;
		start.x = context.getX(parentCell);
		start.y = context.getY(parentCell);
		end.x = context.getX(goalCell);
		end.y = context.getY(goalCell);
		iterateCellsAlongLine(start, end, parentCell->getLayer(), groundCellsCallback, &info);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = context.getX(parentCell) + delta[i].x;
			newCellCoord.y = context.getY(parentCell) + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == nullptr)
				continue;

			if ((newCell->getLayer()==LAYER_GROUND) && !context.isPassable(newCellCoord.x, newCellCoord.y)) {
				// check if we are within 3.
				Bool passable = false;
				if (context.clipIsPassable(newCellCoord.x+3, newCellCoord.y+3)) passable = true;
				if (context.clipIsPassable(newCellCoord.x-3, newCellCoord.y+3)) passable = true;
				if (context.clipIsPassable(newCellCoord.x+3, newCellCoord.y-3)) passable = true;
				if (context.clipIsPassable(newCellCoord.x-3, newCellCoord.y-3)) passable = true;
				if (!passable) continue;
			}

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (context.hasInfo(newCell)) {
				if (context.isOpen(newCell) || context.isClosed(newCell))
				{
					// already on one of the lists 
					onList = true;
				}
			}
			Int clearDiameter = 0;
			if (newCell!=goalCell) {

				if (i>=firstDiagonal) {
					// make sure one of the adjacent sides is open.
					if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
						continue;
					}
				}

				// See how wide the cell is.
				clearDiameter = clearCellForDiameter(crusher, newCellCoord.x, newCellCoord.y, newCell->getLayer(), pathDiameter); 
				if (newCell->getType() != PathfindCell::CELL_CLEAR) {
					continue;
				}
				if (newCell->getPinched()) {
					continue;
				}
				neighborFlags[i] = true;

				if (!context.allocateInfo(newCell, newCellCoord)) {
					// Out of cells for pathing...
 					continue;
				}								
				cellCount++;

				newCostSoFar = context.costFromParent(newCell, parentCell );
				if (clearDiameter<pathDiameter) {
					int delta2 = pathDiameter-clearDiameter;
					newCostSoFar = static_cast<UnsignedInt>(newCostSoFar + (0.6f*(delta2*COST_ORTHOGONAL)));
				}
				context.setBlockedByAlly(newCell, false);
			}
			else
			{
				// newCostSoFar is not set for the goal cell, but it is read right below
				newCostSoFar = context.costFromParent(newCell, parentCell );
			}
			Int costRemaining = 0;
			costRemaining = context.costToGoal(newCell, goalCell );

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (context.getCostSoFar(newCell) <= newCostSoFar)
					continue;
			}
			//DEBUG_LOG(("CELL(%d,%d)L%d CD%d CSF %d, CR%d // ",context.getX(newCell), context.getY(newCell), 
			//	newCell->getLayer(), clearDiameter, newCostSoFar, costRemaining));
			//if ((cellCount&7)==0) DEBUG_LOG(("\n"));
			context.setCostSoFar(newCell, newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			context.setParent(newCell, parentCell) ;
			context.setTotalCost(newCell, context.getCostSoFar(newCell) + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	context.getX(newCell), context.getY(newCell), 
			//	context.costFromParent(newCell, parentCell), newCostSoFar, costRemaining, context.getCostSoFar(newCell) + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (context.isClosed(newCell))
				context.removeClosed(newCell);

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (context.isOpen(newCell))
				context.removeOpen(newCell);

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(newCell);
		}


	}
	// failure - goal cannot be reached
#ifdef INTENSE_DEBUG
	DEBUG_LOG((" FAILURE\n"));
#endif	
#if defined _DEBUG
	if (TheGlobalData->m_debugAI)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(nullptr, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = static_cast<Int>(sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2));
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("FindGroundPath failed from (%f,%f) to (%f,%f)\n", from->x, from->y, to->x, to->y));
	DEBUG_LOG(("time %f\n", (Engine::Clock::milliseconds()-startTimeMS)/1000.0f));
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	context.setTunneling(false);
	context.releaseInfo(goalCell);
	cleanOpenAndClosedLists();
	return nullptr;
}

/**
 * Puts the cell through which the coarse search enters a zone of a block on the open list, or gives it the cheaper
 * way if it is there already.
 */
void Pathfinder::openHierarchicalCell( PathfindCell *cell, const ICoord2D &pos, PathfindCell *parentCell,
																			 PathfindCell *goalCell, UnsignedInt extraCost )
{
	PathfindContext &context = currentContext();
	if (!context.allocateInfo(cell, pos)) {
		return; // Out of nodes for pathing...
	}
	if (context.isClosed(cell)) {
		return;
	}
	const UnsignedInt cost = context.getCostSoFar(parentCell) + context.costToHierGoal(cell, parentCell) + extraCost;
	if (context.isOpen(cell)) {
		if (context.getCostSoFar(cell) <= cost) {
			return;
		}
		context.removeOpen(cell);
	}
	context.setCostSoFar(cell, cost);
	context.setTotalCost(cell, cost + context.costToHierGoal(cell, goalCell));
	context.setParentHierarchical(cell, parentCell);
	context.insertOpen(cell);
}

/**
 * Coarse search: steps from scanCell, a border cell of the block of parentCell, into the neighboring block.
 * examinedZones are the zones of the neighbor already reached over this border.
 */
void Pathfinder::processHierarchicalCell( LocomotorSurfaceTypeMask locomotorSurface,
																				 const ICoord2D &scanCell, const ICoord2D &delta, PathfindCell *parentCell, 
																				 PathfindCell *goalCell, zoneStorageType parentZone, 
																				 zoneStorageType *examinedZones, Int &numExZones,
																				 Bool crusher)
{
	const ICoord2D adjacentCell = { scanCell.x + delta.x, scanCell.y + delta.y };
	for (const ICoord2D &pos : { scanCell, adjacentCell }) {
		if (pos.x<m_extent.lo.x || pos.x>m_extent.hi.x || pos.y<m_extent.lo.y || pos.y>m_extent.hi.y) {
			return;
		}
	}
	if (parentZone == PathfindZoneManager::UNINITIALIZED_ZONE ||
			parentZone != m_zoneManager.getBlockZone(locomotorSurface, crusher, scanCell.x, scanCell.y, m_map)) {
		return;
	}
	const zoneStorageType newZone = m_zoneManager.getBlockZone(locomotorSurface,
		crusher, adjacentCell.x, adjacentCell.y, m_map);
	if (m_zoneManager.getEffectiveZone(locomotorSurface, crusher, newZone) !=
			m_zoneManager.getEffectiveZone(locomotorSurface, crusher, parentZone)) {
		return; // can't step over. jba.
	}
	for (Int i=0; i<numExZones; i++) {
		if (examinedZones[i] == newZone) {
			return;
		}
	}

	// A pinched way costs more, and a better one into the same zone may follow.
	UnsignedInt extraCost = 0;
	PathfindCell *adjNewCell = getCell(LAYER_GROUND, adjacentCell.x, adjacentCell.y); 
	if (adjNewCell->getPinched() || getCell(LAYER_GROUND, scanCell.x, scanCell.y)->getPinched()) {
		extraCost = 2*COST_ORTHOGONAL;
	}	else {
		examinedZones[numExZones] = newZone;
		numExZones++;
	}
	openHierarchicalCell(adjNewCell, adjacentCell, parentCell, goalCell, extraCost);
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *to, Bool crusher)
{
	return internal_findHierarchicalPath(isHuman, locomotorSet.getValidSurfaces(), from, to, crusher, FALSE);
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findClosestHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *to, Bool crusher)
{
	return internal_findHierarchicalPath(isHuman, locomotorSet.getValidSurfaces(), from, to, crusher, TRUE);
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::internal_findHierarchicalPath( Bool isHuman, const LocomotorSurfaceTypeMask locomotorSurface, const Coord3D *from, 
													 const Coord3D *rawTo, Bool crusher, Bool closestOK)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_HIERARCHICAL );
	//CRCDEBUG_LOG(("Pathfinder::findGroundPath()\n"));
#if defined _DEBUG
	Int startTimeMS = Engine::Clock::milliseconds();
#endif
	
	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return nullptr;
	}
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	if (m_isMapReady == false) {
		return nullptr;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D clipFrom = *from;
	clip(&clipFrom, &adjustTo);

	context.setTunneling(false);

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	
	ICoord2D cell;
	worldToCell( to, &cell );

	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, cell.x, cell.y );
	if (goalCell == nullptr) {
		return nullptr;
	}
	if (!context.allocateInfo(goalCell, cell)) {
		return nullptr;
	}

	// determine start cell
	ICoord2D startCellNdx;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == nullptr) {
		return nullptr;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &startCellNdx);
		if (!context.allocateInfo(parentCell, startCellNdx)) {
			context.releaseInfo(goalCell);
			return nullptr;
		}
	}

	Int zone1, zone2;
	// m_isCrusher = false;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSurface, false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSurface, false, goalCell->getZone());

	if ( zone1 != zone2) {
		context.releaseInfo(goalCell);
		context.releaseInfo(parentCell);
		return nullptr;
	}

	context.startWith(parentCell, goalCell);

	// "closed" list is initially empty
	context.dropClosed();

	zoneStorageType goalBlockZone;
	ICoord2D goalBlockNdx;
	if (goalCell->getLayer()==LAYER_GROUND) {
		goalBlockZone = m_zoneManager.getBlockZone(locomotorSurface,
			crusher, context.getX(goalCell), context.getY(goalCell), m_map);
		
		goalBlockNdx.x = context.getX(goalCell)/PathfindZoneManager::ZONE_BLOCK_SIZE;
		goalBlockNdx.y = context.getY(goalCell)/PathfindZoneManager::ZONE_BLOCK_SIZE;
	}	else {
		goalBlockZone = goalCell->getZone();
		goalBlockNdx.x = -1;
		goalBlockNdx.y = -1;
	}

	if (parentCell->getLayer()==LAYER_GROUND) {
		// initialize "open" list to contain start cell
		context.initOpen(parentCell);
	}	else {
		context.initOpen(parentCell);
		PathfindLayerEnum layer2 = parentCell->getLayer();
		// We're starting on a bridge, so link to land at the bridge end points.
		ICoord2D ndx;
		ICoord2D toNdx;
		m_layers[layer2].getStartCellIndex(&ndx);
		m_layers[layer2].getEndCellIndex(&toNdx);
 		PathfindCell *cell7 = getCell(LAYER_GROUND, toNdx.x, toNdx.y);
		PathfindCell *startCell = getCell(LAYER_GROUND, ndx.x, ndx.y);
		Bool gotNodes = cell7 && startCell && context.allocateInfo(startCell, ndx);
		if (gotNodes && !context.allocateInfo(cell7, toNdx)) {
			context.releaseInfo(startCell);
			gotNodes = false;
		}
		if (gotNodes) {
			// Close parent cell;
			context.removeOpen(parentCell);
			context.insertClosed(parentCell);
			openHierarchicalCell(startCell, ndx, parentCell, goalCell, 0);
			openHierarchicalCell(cell7, toNdx, parentCell, goalCell, 0);
		}
	}

	PathfindCell *closestCell = nullptr;
	Real closestDistSqr = sqr(HUGE_DIST);

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( !context.openIsEmpty() )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		zoneStorageType parentZone;
		if (parentCell->getLayer()==LAYER_GROUND) {
			parentZone = m_zoneManager.getBlockZone(locomotorSurface,
				crusher, context.getX(parentCell), context.getY(parentCell), m_map);
		}	else {
			parentZone = parentCell->getZone();
		}

		Bool reachedGoal = false;
		
		Int blockX = context.getX(parentCell)/PathfindZoneManager::ZONE_BLOCK_SIZE;
		Int blockY = context.getY(parentCell)/PathfindZoneManager::ZONE_BLOCK_SIZE;
		if (parentZone == goalBlockZone) {
			if (goalBlockNdx.x == -1 || (blockX==goalBlockNdx.x && blockY == goalBlockNdx.y)) {
				reachedGoal = true;
			}
		}

		ICoord2D zoneBlockExtent;
		m_zoneManager.getExtent(zoneBlockExtent);
		
		if (!reachedGoal && m_zoneManager.interactsWithBridge(context.getX(parentCell), context.getY(parentCell))) {
			Int i;
			for (i=0; i<=LAYER_LAST; i++) {
				if (m_layers[i].isUnused() || m_layers[i].isDestroyed()) {
					continue;
				}
				ICoord2D ndx;
				ICoord2D toNdx;
				m_layers[i].getStartCellIndex(&ndx);
				m_layers[i].getEndCellIndex(&toNdx);
				if (ndx.x/PathfindZoneManager::ZONE_BLOCK_SIZE != blockX ||
						ndx.y/PathfindZoneManager::ZONE_BLOCK_SIZE != blockY) {
					m_layers[i].getStartCellIndex(&toNdx);
					m_layers[i].getEndCellIndex(&ndx);
				}
				if (ndx.x<0 || ndx.y<0) continue;
				if (toNdx.x<0 || toNdx.y<0) continue;
				if (ndx.x/PathfindZoneManager::ZONE_BLOCK_SIZE == blockX &&
						ndx.y/PathfindZoneManager::ZONE_BLOCK_SIZE == blockY) {
					// Bridge connects to this block.
					Int bridgeZone = m_zoneManager.getBlockZone(locomotorSurface, crusher, ndx.x, ndx.y, m_map);
					if (bridgeZone != parentZone) {
						continue;
					}
					// We have a winner.
					if (m_layers[i].getZone() == goalBlockZone) {
						reachedGoal = true;
						break;
					}
 					PathfindCell *cell6 = getCell(LAYER_GROUND, toNdx.x, toNdx.y);
					if (cell6==nullptr) continue;
					openHierarchicalCell(cell6, toNdx, parentCell, goalCell, 0);
				}
			}
		}

		if (reachedGoal)
		{
			if (parentCell != goalCell) {
				context.setParentHierarchical(goalCell, parentCell);
			}
			// success - found a path to the goal	 

			context.setTunneling(false);
			// construct and return path
			Path *path =  buildHierachicalPath( from, goalCell );
#if defined _DEBUG
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_PATHS;
			show |= (TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS);
			if (show)	{
				debugShowSearch(true);
			}
#endif
			if (context.hasInfo(goalCell) && !context.isClosed(goalCell) && !context.isOpen(goalCell)) {
				context.releaseInfo(goalCell);
			}
			context.releaseInfo(parentCell);
			cleanOpenAndClosedLists();
			return path;
		}	

#if defined _DEBUG
#endif
		Real dx = static_cast<Real>(IABS(context.getX(goalCell)-context.getX(parentCell)));
		Real dy = static_cast<Real>(IABS(context.getY(goalCell)-context.getY(parentCell)));
		Real distSqr = dx*dx+dy*dy;
		if (distSqr < closestDistSqr) {
			closestCell = parentCell;
			closestDistSqr = distSqr;
		}

		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);

		// Step over the borders of the block: left, right, top, bottom.
		const ICoord2D borders[] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
		for (const ICoord2D &delta : borders) {
			if (blockX+delta.x<0 || blockX+delta.x>=zoneBlockExtent.x ||
					blockY+delta.y<0 || blockY+delta.y>=zoneBlockExtent.y) {
				continue;
			}
			zoneStorageType examinedZones[PathfindZoneManager::ZONE_BLOCK_SIZE];
			Int numExZones = 0;
			for (Int i=1; i<=PathfindZoneManager::ZONE_BLOCK_SIZE; i++) {
				// From the middle of the border outward: 0, -1, 1, -2, ...
				const Int offset = (i&1) ? i>>1 : -(i>>1);
				ICoord2D scanCell;
				scanCell.x = blockX*PathfindZoneManager::ZONE_BLOCK_SIZE + PathfindZoneManager::ZONE_BLOCK_SIZE/2 + offset;
				scanCell.y = blockY*PathfindZoneManager::ZONE_BLOCK_SIZE + PathfindZoneManager::ZONE_BLOCK_SIZE/2 + offset;
				if (delta.x != 0) {
					scanCell.x = blockX*PathfindZoneManager::ZONE_BLOCK_SIZE + (delta.x>0 ? PathfindZoneManager::ZONE_BLOCK_SIZE-1 : 0);
				}	else {
					scanCell.y = blockY*PathfindZoneManager::ZONE_BLOCK_SIZE + (delta.y>0 ? PathfindZoneManager::ZONE_BLOCK_SIZE-1 : 0);
				}
				if (isHuman) {
					if (scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
							scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y) {
						continue;
					}
				}
				processHierarchicalCell(locomotorSurface, scanCell, delta, parentCell, 
					goalCell, parentZone, examinedZones, numExZones, crusher);
			}
		}
	}

	if (closestOK && closestCell) {
		context.setTunneling(false);
		// construct and return path
		Path *path =  buildHierachicalPath( from, closestCell );
#if defined _DEBUG
#endif
		if (context.hasInfo(goalCell) && !context.isClosed(goalCell) && !context.isOpen(goalCell)) {
			context.releaseInfo(goalCell);
		}
		cleanOpenAndClosedLists();
		return path;
	}

	// failure - goal cannot be reached
#if defined _DEBUG
	if (TheGlobalData->m_debugAI)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(nullptr, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = static_cast<Int>(sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2));
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("FindHierarchicalPath failed from (%f,%f) to (%f,%f)\n", from->x, from->y, to->x, to->y));
	DEBUG_LOG(("time %f\n", (Engine::Clock::milliseconds()-startTimeMS)/1000.0f));
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	context.setTunneling(false);
	context.releaseInfo(goalCell);
	cleanOpenAndClosedLists();
	return nullptr;
}

/**
 * Does any broken bridge join from and to?  
 * True means that if bridge BridgeID is repaired, there is a land path from to to..
 */
Bool Pathfinder::findBrokenBridge(const LocomotorSet& locoSet, 
																	const Coord3D *from, const Coord3D *to, ObjectID *bridgeID) 
{
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);

	Int zone1, zone2;
	*bridgeID = INVALID_ID;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	zone1 = m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, goalCell->getZone());
	zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
	zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));
	zone1 = m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone1)); 
	zone2 =  m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone2));

	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return false;
	}

	// Check broken bridges.
	Int i;
	for (i=0; i<=LAYER_LAST; i++) {
		if (m_layers[i].isDestroyed()) {
			if (m_layers[i].connectsZones(&m_zoneManager, locoSet, zone1, zone2)) {
				*bridgeID = m_layers[i].getBridgeID();
				return true;
			}
		}
	}
	return false;
}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the quick check, only looks at whether the terrain is possible or
 * impossible to path over.  Doesn't take other units into account.
 * False means it is impossible to path.
 * True means it is possible given the terrain, but there may be units in the way.
 */
Bool Pathfinder::clientSafeQuickDoesPathExist( const LocomotorSet& locomotorSet, 
																const Coord3D *from, 
																const Coord3D *to ) 
{
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	if (!validMovementPosition(false, destinationLayer, locomotorSet, to)) {
		return false;
	}
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	Int zone1, zone2;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	if (goalCell->getType()==PathfindCell::CELL_CLIFF) {
		return false; // No goals on cliffs.
	}
	Bool doingTerrainZone = false;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, parentCell->getZone()); 

	if (parentCell->getType() == PathfindCell::CELL_OBSTACLE) {
		doingTerrainZone = true;
		if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE) {
			// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
			// It is better to return a false positive than a false negative. jba.
			return true;
		}
	}
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, goalCell->getZone());
	if (goalCell->getType() == PathfindCell::CELL_OBSTACLE) {
		doingTerrainZone = true;
	}
	if (doingTerrainZone) {
		zone1 = parentCell->getZone();
		zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
		zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone1)); 
		zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
		zone2 = goalCell->getZone();
		zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));
		zone2 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone2)); 
		zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));
	}
	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return true;
	}
	return FALSE;  // no path exists

}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the quick check, only looks at whether the terrain is possible or
 * impossible to path over.  Doesn't take other units into account.
 * False means it is impossible to path.
 * True means it is possible given the terrain, but there may be units in the way.
 */
Bool Pathfinder::clientSafeQuickDoesPathExistForUI( const LocomotorSet& locomotorSet, 
																const Coord3D *from, 
																const Coord3D *to ) 
{
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	Int zone1, zone2;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	if (goalCell->getType()==PathfindCell::CELL_CLIFF) {
		return false; // No goals on cliffs.
	}

	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, goalCell->getZone());

	if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE ||
			zone2 == PathfindZoneManager::UNINITIALIZED_ZONE) {
		// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
		// It is better to return a false positive than a false negative. jba.
		return true;
	}
	/* Do the effective terrain zone.  This feedback is for the ui, so we won't take structures into account, 
		beacuse if they are visible it will be obvious, and if they are stealthed they should be invisible to the 
		pathing as well. jba. */
	zone1 = parentCell->getZone();
	zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone1)); 
	zone1 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone1));
	zone2 = goalCell->getZone();
	zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));
	zone2 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, static_cast<zoneStorageType>(zone2)); 
	zone2 = m_zoneManager.getEffectiveTerrainZone(static_cast<zoneStorageType>(zone2));

	if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE) {
		// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
		// It is better to return a false positive than a false negative. jba.
		return true;
	}
	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return true;
	}
	return FALSE;  // no path exists

}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the careful check, looks at whether the terrain, buindings and units are possible or
 * impossible to path over.  Takes other units into account.
 * False means it is impossible to path.
 * True means it is possible to path.
 */
Bool Pathfinder::slowDoesPathExist( Object *obj, 
																const Coord3D *from, 
																const Coord3D *to,
																ObjectID ignoreObject)
{
	PathfindContext &context = currentContext();
	AIUpdateInterface *ai = obj->getAI();
	if (ai==nullptr) {
		return false;
	}
	const LocomotorSet &locoSet = ai->getLocomotorSet();
	context.setIgnoreObstacleID(ignoreObject);
	Path *path = findPath(obj, locoSet, from, to);
	context.setIgnoreObstacleID(INVALID_ID);
	Bool found = (path!=nullptr);
	if (path) {
		deleteInstanceOf(path);
		path = nullptr;
	}
	return found;
}

void Pathfinder::clip( Coord3D *from, Coord3D *to )
{
	ICoord2D fromCell, toCell;
	ICoord2D clipFromCell, clipToCell;
	fromCell.x = REAL_TO_INT_FLOOR(from->x/PATHFIND_CELL_SIZE);
	fromCell.y = REAL_TO_INT_FLOOR(from->y/PATHFIND_CELL_SIZE);
	toCell.x = REAL_TO_INT_FLOOR(to->x/PATHFIND_CELL_SIZE);
	toCell.y = REAL_TO_INT_FLOOR(to->y/PATHFIND_CELL_SIZE);
	if (ClipLine2D(&fromCell, &toCell, &clipFromCell, &clipToCell,&m_extent)) {
		if (fromCell.x!=clipFromCell.x || fromCell.y != clipFromCell.y) {
			from->x = clipFromCell.x*PATHFIND_CELL_SIZE_F + 0.05f;
			from->y = clipFromCell.y*PATHFIND_CELL_SIZE_F + 0.05f;
		}
		if (toCell.x!=clipToCell.x || toCell.y != clipToCell.y) {
			to->x = clipToCell.x*PATHFIND_CELL_SIZE_F + 0.05f;
			to->y = clipToCell.y*PATHFIND_CELL_SIZE_F + 0.05f;
		}
	}

}

Bool Pathfinder::pathDestination( 	Object *obj, const LocomotorSet& locomotorSet, Coord3D *dest, 
		PathfindLayerEnum layer, const Coord3D *groupDest)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_COST );
	//CRCDEBUG_LOG(("Pathfinder::pathDestination()\n"));
	if (m_isMapReady == false) return NULL;
	
	if (!obj) return false;

	Int cellCount = 0;
#define MAX_CELL_COUNT 500

	Coord3D adjustTo = *groupDest;
	Coord3D *to = &adjustTo;
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;

	PathfindLayerEnum desiredLayer = TheTerrainLogic->getLayerForDestination(dest);
	// determine desired
	PathfindCell *desiredCell = getClippedCell( desiredLayer,  dest );
	if (desiredCell == nullptr)
		return FALSE;

	PathfindLayerEnum goalLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( goalLayer,  to );
	if (goalCell == nullptr)
		return FALSE;


	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}
	Bool center;
	Int radius;
	getRadiusAndCenter(obj, radius, center);

	// determine start cell
	ICoord2D startCellNdx; 
	worldToCell(dest, &startCellNdx);
	PathfindCell *parentCell = getCell( layer, startCellNdx.x, startCellNdx.y );
	if (parentCell == nullptr)
		return FALSE;
	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!context.allocateInfo(goalCell, pos2d)) {
		return FALSE;
	}

	if (parentCell!=goalCell) {
		if (!context.allocateInfo(parentCell, startCellNdx)) {
			context.releaseInfo(desiredCell);
			context.releaseInfo(goalCell);
			return FALSE;
		}
	}

	PathfindCell *closestCell = nullptr;
	Real closestDistanceSqr = FLT_MAX;
	Coord3D closestPos = {};

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		context.releaseInfo(parentCell);
		context.releaseInfo(goalCell);
		return FALSE;
	}

	context.startWith(parentCell, goalCell);

	// initialize "open" list to contain start cell
	context.initOpen(parentCell);

	// "closed" list is initially empty
	context.dropClosed();

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( !context.openIsEmpty() )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		Coord3D pos;
		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);
		if (checkForAdjust(obj, locomotorSet, isHuman, context.getX(parentCell), context.getY(parentCell), parentCell->getLayer(), 
			radius, center, &pos, groupDest)) { 
			Int dx = IABS(context.getX(goalCell)-context.getX(parentCell));
			Int dy = IABS(context.getY(goalCell)-context.getY(parentCell));
			Real distSqr = static_cast<Real>(dx*dx+dy*dy);
			//Real cost = (context.getCostSoFar(parentCell)*(context.getCostSoFar(parentCell)*COST_TO_DISTANCE_FACTOR))*0.5f;
			//distSqr += sqr(cost);
			if (distSqr < closestDistanceSqr) {
				closestCell = parentCell;
				closestDistanceSqr = distSqr;
				closestPos = pos;
			} else {
				continue;
			}
		} else {
			continue;
		}

		if (cellCount > MAX_CELL_COUNT) {
			continue;
		}
		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = context.getX(parentCell) + delta[i].x;
			newCellCoord.y = context.getY(parentCell) + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == nullptr)
				continue;

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (context.hasInfo(newCell)) {
				if (context.isOpen(newCell) || context.isClosed(newCell))
				{
					// already on one of the lists 
					onList = true;
				}
			}
			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}

			if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
				continue;
			}	

			neighborFlags[i] = true;

			if (!context.allocateInfo(newCell, newCellCoord)) {
				// Out of cells for pathing...
 				return cellCount;
			}								
			cellCount++;

			newCostSoFar = context.costFromParent(newCell, parentCell );
			context.setBlockedByAlly(newCell, false);

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (context.getCostSoFar(newCell) <= newCostSoFar)
					continue;
			}

			// keep track of path we're building - point back to cell we moved here from
			context.setParent(newCell, parentCell) ;

			// store cost of this path
			context.setCostSoFar(newCell, newCostSoFar);
			
			Int costRemaining = 0;
			if (goalCell) {
				costRemaining = context.costToGoal(newCell, goalCell );
			}

			context.setTotalCost(newCell, context.getCostSoFar(newCell) + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	context.getX(newCell), context.getY(newCell), 
			//	context.costFromParent(newCell, parentCell), newCostSoFar, costRemaining, context.getCostSoFar(newCell) + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (context.isClosed(newCell))
				context.removeClosed(newCell);

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (context.isOpen(newCell))
				context.removeOpen(newCell);

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(newCell);
		}
	}

#if defined _DEBUG
	if (closestCell) {
		debugShowSearch(true);
		*dest = closestPos;
	} else {
		debugShowSearch(true);
	}
#endif
	context.setTunneling(false);
	cleanOpenAndClosedLists();
	context.releaseInfo(goalCell);
	return false;
}

struct TightenPathStruct
{
	Object *obj;
	const LocomotorSet *locomotorSet;
	PathfindLayerEnum layer;
	Int		radius;
	Bool	center;
	Bool	foundDest;
	Coord3D destPos;
};

/*static*/ Int Pathfinder::tightenPathCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	TightenPathStruct* d = static_cast<TightenPathStruct*>(userData);
	if (from == nullptr || to==nullptr) return 0;
	if (d->layer != to->getLayer()) {
		return 0; // abort.
	}
	// checkForAdjust reads it as the destination the cell stands in for: the last one accepted on the line.
	Coord3D pos = d->destPos;
	if (!TheAI->pathfinder()->checkForAdjust(d->obj, *d->locomotorSet, true, to_x, to_y, to->getLayer(), d->radius, d->center, &pos, nullptr)) 
	{
		return 0;	// bail early
	}
	d->foundDest = true; 
	d->destPos = pos;

	return 0;	// keep going
}

/* Returns the cost, which is in the same units as coord3d distance. */
void Pathfinder::tightenPath(Object *obj, const LocomotorSet& locomotorSet, Coord3D *from, 
		const Coord3D *to)
{
	TightenPathStruct info;

	getRadiusAndCenter(obj, info.radius, info.center);
	info.layer = TheTerrainLogic->getLayerForDestination(from);
	info.obj = obj;
	info.locomotorSet = &locomotorSet;
	info.foundDest = false;
	info.destPos = *from;
	iterateCellsAlongLine(*from, *to, info.layer, tightenPathCallback, &info);
	if (info.foundDest) {
		*from = info.destPos;
	}
}

/* Returns the cost, which is in the same units as coord3d distance. */
Int Pathfinder::checkPathCost(Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
		const Coord3D *rawTo)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_COST );
	//CRCDEBUG_LOG(("Pathfinder::checkPathCost()\n"));
	if (m_isMapReady == false) return NULL;
	enum {MAX_COST = 0x7fff0000};	
	if (!obj) return MAX_COST;

	Int cellCount = 0;
#define MAX_CELL_COUNT 500

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;

	PathfindLayerEnum goalLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( goalLayer,  to );
	if (goalCell == nullptr)
		return MAX_COST;


	Bool center;
	Int radius;
	getRadiusAndCenter(obj, radius, center);

	// determine start cell
	ICoord2D startCellNdx; 
	worldToCell(from, &startCellNdx);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getCell( fromLayer, from );
	if (parentCell == nullptr)
		return MAX_COST;
	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!context.allocateInfo(goalCell, pos2d)) {
		return MAX_COST;
	}

	if (parentCell!=goalCell) {
		if (!context.allocateInfo(parentCell, startCellNdx)) {
			context.releaseInfo(goalCell);
			return MAX_COST;
		}
	}

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		context.releaseInfo(parentCell);
		context.releaseInfo(goalCell);
		return MAX_COST;
	}

	context.startWith(parentCell, goalCell);

	// initialize "open" list to contain start cell
	context.initOpen(parentCell);

	// "closed" list is initially empty
	context.dropClosed();

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( !context.openIsEmpty() )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);

		if (parentCell==goalCell) {	 
			Int cost = context.getTotalCost(parentCell);
			context.setTunneling(false);
			cleanOpenAndClosedLists();
			return cost;
		}

		if (cellCount > MAX_CELL_COUNT) {
			continue;
		}
		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = context.getX(parentCell) + delta[i].x;
			newCellCoord.y = context.getY(parentCell) + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == nullptr)
				continue;

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (context.hasInfo(newCell)) {
				if (context.isOpen(newCell) || context.isClosed(newCell))
				{
					// already on one of the lists 
					onList = true;
				}
			}
			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}

			if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
				continue;
			}	

			neighborFlags[i] = true;

			if (!context.allocateInfo(newCell, newCellCoord)) {
				// Out of cells for pathing: no cost known, and the cells go back to the pool.
				context.setTunneling(false);
				if (context.hasInfo(goalCell) && !context.isClosed(goalCell) && !context.isOpen(goalCell)) {
					context.releaseInfo(goalCell);
				}
				cleanOpenAndClosedLists();
				return MAX_COST;
			}								
			cellCount++;

			newCostSoFar = context.costFromParent(newCell, parentCell );
			context.setBlockedByAlly(newCell, false);

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (context.getCostSoFar(newCell) <= newCostSoFar)
					continue;
			}

			// keep track of path we're building - point back to cell we moved here from
			context.setParent(newCell, parentCell) ;

			// store cost of this path
			context.setCostSoFar(newCell, newCostSoFar);
			
			Int costRemaining = 0;
			if (goalCell) {
				costRemaining = context.costToGoal(newCell, goalCell );
			}

			context.setTotalCost(newCell, context.getCostSoFar(newCell) + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	context.getX(newCell), context.getY(newCell), 
			//	context.costFromParent(newCell, parentCell), newCostSoFar, costRemaining, context.getCostSoFar(newCell) + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (context.isClosed(newCell))
				context.removeClosed(newCell);

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (context.isOpen(newCell))
				context.removeOpen(newCell);

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			context.insertOpen(newCell);
		}
	}

	context.setTunneling(false);
	if (context.hasInfo(goalCell) && !context.isClosed(goalCell) && !context.isOpen(goalCell)) {
		context.releaseInfo(goalCell);
	}
	cleanOpenAndClosedLists();
	return MAX_COST;
}

/**
 * Find a short, valid path between the FROM location and a location NEAR the to location.
 * Uses A* algorithm.
 */
Path *Pathfinder::findClosestPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
																	Coord3D *rawTo, Bool blocked, Real pathCostMultiplier, Bool moveAllies)
{
	PathfindContext &context = currentContext();
	const SearchScope searchScope( *this, SEARCH_CLOSEST );
	//CRCDEBUG_LOG(("Pathfinder::findClosestPath()\n"));
#if defined _DEBUG
	Int startTimeMS = Engine::Clock::milliseconds();
#endif
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	if (locomotorSet.getValidSurfaces() == 0) {
		DEBUG_CRASH(("Attempting to path immobile unit (%s, frame %u, findClosestPath).",
			obj ? obj->getTemplate()->getName().str() : "null", TheGameLogic ? TheGameLogic->getFrame() : 0u));
		return nullptr;
	}

	if (m_isMapReady == false) return nullptr;

	context.setTunneling(false);

	if (!obj) return nullptr;

	Bool canPathThroughUnits = false;
	if (obj && obj->getAIUpdateInterface()) {
		canPathThroughUnits = obj->getAIUpdateInterface()->canPathThroughUnits();
	}
	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	if (!centerInCell) {
		adjustTo.x += PATHFIND_CELL_SIZE_F/2;
		adjustTo.y += PATHFIND_CELL_SIZE_F/2;
	}
	DEBUG_ASSERTCRASH(context.listsAreEmpty(), ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;


	Coord3D clipFrom = *from;
	clip(&clipFrom, &adjustTo);

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( destinationLayer,  to );
	if (goalCell == nullptr)
		return nullptr;

	if (goalCell->getZone()==0 && destinationLayer==LAYER_WALL) {
		return nullptr;
	}

	Bool goalOnObstacle = false;
	if (context.getIgnoreObstacleID() != INVALID_ID) {
		// Check for object on structure.
		// srj sez: check for obstacle on AIRFIELD... only want to do this for things
		// that are "parked" on the airfield, but not for things hovering over an obstacle
		// (eg, a chinook over a supply dock).
		Object *goalObj = TheGameLogic->findObjectByID(context.getIgnoreObstacleID());
		if (goalObj) {
			PathfindCell *ignoreCell = getClippedCell(goalObj->getLayer(), goalObj->getPosition());
			if ( (goalCell->getObstacleID()==ignoreCell->getObstacleID()) && (goalCell->getObstacleID() != INVALID_ID) ) {
				Object* newObstacle = TheGameLogic->findObjectByID(goalCell->getObstacleID());
				if (newObstacle != nullptr && newObstacle->isKindOf(KINDOF_FS_AIRFIELD))
				{
					context.setIgnoreObstacleID(goalCell->getObstacleID());
					goalOnObstacle = true;
				}	
				else 
				{
					if (context.getIgnoreObstacleID() == goalCell->getObstacleID()) {
						goalOnObstacle = true;
					}
				}
			}
		}
	}

	// determine start cell
	ICoord2D startCellNdx;
	worldToCell(from, &startCellNdx);
 	PathfindCell *parentCell = getClippedCell( obj->getLayer(), &clipFrom );
	if (parentCell == nullptr)
		return nullptr;

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		context.setTunneling(true); // We can't move from our current location.  So relax the constraints.
	}
	TCheckMovementInfo info;
	info.cell = startCellNdx;
	info.layer = obj->getLayer();
	info.centerInCell = centerInCell;
	info.radius = radius;
	info.considerTransient = blocked;
	info.acceptableSurfaces = locomotorSet.getValidSurfaces();
	if (!checkForMovement(obj, info) || info.enemyFixed) {
		context.setTunneling(true); // We can't move from our current location.  So relax the constraints.
	}

	Bool gotHierarchicalPath = false;
	if (context.isTunneling()) {
		context.setAllPassable(true); // can't optimize.
	}	else {
		context.setAllPassable(false);
		Path *hPat = findClosestHierarchicalPath(isHuman, locomotorSet, from, rawTo, false);
		if (hPat) {
			deleteInstanceOf(hPat);
			gotHierarchicalPath = true;
		}	else {
			context.setAllPassable(true);
		}
	}
	const Bool startedStuck = context.isTunneling();

	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!context.allocateInfo(goalCell, pos2d)) {
		return nullptr;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &pos2d);
		if (!context.allocateInfo(parentCell, pos2d)) {
			return nullptr;
		}
	}
	context.startWith(parentCell, goalCell);

	PathfindCell *closesetCell = nullptr;
	Real closestDistanceSqr = FLT_MAX;
	Real closestDistScreenSqr = FLT_MAX;

	// initialize "open" list to contain start cell
	context.initOpen(parentCell);

	// "closed" list is initially empty
	context.dropClosed();
	Int count = 0;
	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	Bool foundGoal = false;
	while( !context.openIsEmpty() )
	{
		Real dx;
		Real dy;
		Real distSqr;
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = context.getOpenHead();
		context.removeOpen(parentCell);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal
			if (!goalOnObstacle) {
				// See if the goal is a valid destination.  If not, accept closest cell.
				if (closesetCell!=nullptr && !canPathThroughUnits && !checkDestination(obj, context.getX(parentCell), context.getY(parentCell), parentCell->getLayer(), radius, centerInCell)) {
					foundGoal = true;
					// Continue processing the open list to find a possibly closer cell. jba. [8/25/2003]
					continue;
				}
			}

			Bool show = TheGlobalData->m_debugAI;
#ifdef INTENSE_DEBUG
			Int count = 0;
			PathfindCell *cur;
			for (cur = context.getFirstClosed(); cur; cur = context.getNextClosed(cur)) {
				count++;
			}
			if (count>1000) {
				show = true;
				DEBUG_LOG(("FCP - cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
				if( obj->getAIUpdateInterface() )
				{
					DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
				}
#endif
				TheScriptEngine->AppendDebugMessage("Big path FCP", false);
			}
#endif
			if (show)
				debugShowSearch(true);
			context.setTunneling(false);
			// construct and return path
			Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), from, goalCell, centerInCell, blocked);
			context.releaseInfo(parentCell);
			context.releaseInfo(goalCell);
			cleanOpenAndClosedLists();
			return path;
		}	
		// put parent cell onto closed list - its evaluation is finished
		context.insertClosed(parentCell);
		if (!context.isTunneling() && checkDestination(obj, context.getX(parentCell), context.getY(parentCell), parentCell->getLayer(), radius, centerInCell)) {
			if (!startedStuck || validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell )) {
				dx = static_cast<Real>(IABS(context.getX(goalCell)-context.getX(parentCell)));
				dy = static_cast<Real>(IABS(context.getY(goalCell)-context.getY(parentCell)));
				distSqr = dx*dx+dy*dy;		
				if (distSqr<closestDistScreenSqr) {
					closestDistScreenSqr = distSqr;
				}
				distSqr += (context.getCostSoFar(parentCell)*(context.getCostSoFar(parentCell)*COST_TO_DISTANCE_FACTOR_SQR))*pathCostMultiplier;
				if (distSqr < closestDistanceSqr) {
					closesetCell = parentCell;
					closestDistanceSqr = distSqr;
				}
			}
		}

		dx = static_cast<Real>(IABS(context.getX(goalCell)-context.getX(parentCell)));
		dy = static_cast<Real>(IABS(context.getY(goalCell)-context.getY(parentCell)));
		distSqr = dx*dx+dy*dy;
		// If we are 2x farther than the closest location already found, don't continue.
		if (distSqr > closestDistScreenSqr*4) {
			Bool skip = false;
			if (!gotHierarchicalPath) {
				skip = true;
			}
			if (count>2000) {
				skip = true;
			}
			if (closestDistScreenSqr < 10*10*PATHFIND_CELL_SIZE_F) {
				skip = true;
			}
			if (skip) {
				continue;
			}
		}
		// If we haven't already found the goal cell, continue examining. [8/25/2003]
		if (!foundGoal) {
			// Check to see if we can change layers in this cell.
			checkChangeLayers(parentCell);
			count += examineNeighboringCells(parentCell, goalCell, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);
		}
	}

	if (closesetCell) {
		// success - found a path to near the goal

		Bool show = TheGlobalData->m_debugAI;

#ifdef INTENSE_DEBUG
		if (count>5000) {
			show = true;
			DEBUG_LOG(("FCP CC cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
			if( obj->getAIUpdateInterface() )
			{
				DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
			}
#endif

			DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
			DEBUG_LOG(("Pathfind(findClosestPath) chugged from (%f,%f) to (%f,%f), --", from->x, from->y, to->x, to->y));
			DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Engine::Clock::milliseconds()-startTimeMS)/1000.0f));
#ifdef INTENSE_DEBUG
			TheScriptEngine->AppendDebugMessage("Big path FCP CC", false);
#endif
		}
#endif
		if (show)
			debugShowSearch(true);

		context.setTunneling(false);
		rawTo->x = context.getX(closesetCell)*PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F/2.0f;
		rawTo->y = context.getY(closesetCell)*PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F/2.0f;
		// construct and return path
		Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), from, closesetCell, centerInCell, blocked );
		context.releaseInfo(goalCell);
		cleanOpenAndClosedLists();
		return path;
	}

	// failure - goal cannot be reached
#if defined _DEBUG
	Bool valid;
	valid = validMovementPosition( isCrusher, obj->getLayer(), locomotorSet, to ) ;

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("Pathfind(findClosestPath) failed from (%f,%f) to (%f,%f), original valid %d --", from->x, from->y, to->x, to->y, valid));
	DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Engine::Clock::milliseconds()-startTimeMS)/1000.0f));
	if (TheGlobalData->m_debugAI) 
		debugShowSearch(false);
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	context.setTunneling(false);
	context.releaseInfo(goalCell);
	cleanOpenAndClosedLists();
	return nullptr;
}

void Pathfinder::adjustCoordToCell(Int cellX, Int cellY, Bool centerInCell, Coord3D &pos, PathfindLayerEnum layer)
{
	if (centerInCell) {
		pos.x = (static_cast<Real>(cellX) + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.y = (static_cast<Real>(cellY) + 0.5f) * PATHFIND_CELL_SIZE_F;
	} else {
		pos.x = static_cast<Real>((static_cast<Real>(cellX)+0.05) * PATHFIND_CELL_SIZE_F);
		pos.y = static_cast<Real>((static_cast<Real>(cellY)+0.05) * PATHFIND_CELL_SIZE_F);
	}
	pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, layer );
}

/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildActualPath( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, const Coord3D *fromPos, 
																	PathfindCell *goalCell, Bool center, Bool blocked )
{
	PathfindContext &context = currentContext();
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildActualPath: goalCell == NULL") );

	Path *path = newInstance(Path);

	if (goalCell->getPinched() && context.getParent(goalCell) && !context.getParent(goalCell)->getPinched()) {
		goalCell = context.getParent(goalCell);
	}

	prependCells(path, fromPos, goalCell, center);

	// cleanup the path by checking line of sight
	path->optimize(obj, acceptableSurfaces, blocked);

#if defined _DEBUG
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) 
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		PathNode *node;
		for( node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			color.red = color.green = 1;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.25f, 200, color);
		}

		// show optimized path
		for( node = path->getFirstNode(); node; node = node->getNextOptimized() )
		{
			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.8f, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 

/**
 * Work backwards from goal cell to construct final path.
 */
void Pathfinder::prependCells( Path *path, const Coord3D *fromPos, 
																	PathfindCell *goalCell, Bool center )
{
	PathfindContext &context = currentContext();
	// traverse path cells in REVERSE order, creating path in desired order
	// skip the LAST node, as that will be in the same cell as the unit itself - so use the unit's position
	Coord3D pos;
	PathfindCell *cell, *prevCell = nullptr;
	Bool goalCellNull = (context.getParent(goalCell)==nullptr);
	for( cell = goalCell; context.getParent(cell); cell = context.getParent(cell) )
	{
		context.setPassable(context.getX(cell), context.getY(cell), true);
		adjustCoordToCell(context.getX(cell), context.getY(cell), center, pos, cell->getLayer());
		if (prevCell && context.getX(cell)==context.getX(prevCell) && context.getY(cell)==context.getY(prevCell)) {
			// transitioning layers.
			PathfindLayerEnum layer = cell->getLayer();
			if (layer==LAYER_GROUND) {
				layer = prevCell->getLayer();
			}
			DEBUG_ASSERTCRASH(layer!=LAYER_GROUND, ("Should have at 1 non-ground layer. jba"));
			path->getFirstNode()->setLayer(layer);
			continue;
		}
		
		Bool canOptimize = true;
		if (cell->getType() == PathfindCell::CELL_CLIFF) {
			if (prevCell && prevCell->getType() != PathfindCell::CELL_CLIFF) {
				if (path->getFirstNode()) {
					path->getFirstNode()->setCanOptimize(false);
				}
			}
		}	else {
			if (prevCell && prevCell->getType() == PathfindCell::CELL_CLIFF) {
				canOptimize = false;
			}
		}

		path->prependNode( &pos, cell->getLayer() );
		path->getFirstNode()->setCanOptimize(canOptimize);
		if (context.isBlockedByAlly(cell)) {
			path->setBlockedByAlly(true);
		}
		if (prevCell) {
			context.clearParent(prevCell);
		}
		prevCell = cell;
	}
	context.setPassable(context.getX(cell), context.getY(cell), true);
	if (goalCellNull) {
		// Very short path.
		adjustCoordToCell(context.getX(cell), context.getY(cell), center, pos, cell->getLayer());
		path->prependNode( &pos, cell->getLayer() );
	}
	// put actual start position as first node on the path, so it begins right at the unit's feet
	if (fromPos->x != path->getFirstNode()->getPosition()->x || fromPos->y != path->getFirstNode()->getPosition()->y) {
		path->prependNode( fromPos, cell->getLayer() );
	}

}			 

void Pathfinder::setDebugPath(Path *newDebugpath) 
{
	if (TheGlobalData->m_debugAI)
	{
		// copy the path for debugging
		if (debugPath)
			deleteInstanceOf(debugPath);

		debugPath = newInstance(Path);
					
		for( PathNode *copyNode = newDebugpath->getFirstNode(); copyNode; copyNode = copyNode->getNextOptimized() )
			debugPath->appendNode( copyNode->getPosition(), copyNode->getLayer() );
	}

}
