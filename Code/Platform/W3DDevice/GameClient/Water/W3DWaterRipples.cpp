/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DWaterRipples.cpp -- wakes of what moves on the water and rings of what hits it.
//
// Engine::RippleField steps the water around the camera on a worker; a frame takes what the last one ordered. The hulls
// are the units as they are shown, the impacts the light pulses and scorch marks of effects over water. Display only:
// it reads the game logic and never changes it.

#include "W3DDevice/GameClient/W3DWater.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Common/renderbackend.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"	// GameEngine_RenderTimeMs
#include "Common/Geometry.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "Engine/JobSystem.h"
#include "Engine/RippleField.h"
#include "W3DWaterInternal.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// PRIVATE DEFINES ////////////////////////////////////////////////////////////////////////////////
#define RIPPLE_MAX_HULLS		48
#define RIPPLE_MAX_IMPACTS		32
#define RIPPLE_MAX_STEPS		4			///< per frame; a longer frame loses the rest
#define RIPPLE_JUMP				60.0f		///< a longer way between two frames is no movement
#define RIPPLE_LEAD				0.06f		///< seconds the waves are behind the picture
#define RIPPLE_PUSH				0.34f		///< height of the water pushed aside per half width
#define RIPPLE_FOAM				0.72f		///< foam right behind a hull
#define RIPPLE_SLOPE			2.0f		///< strength of the slopes in the shader

namespace
{

struct Track								///< a unit near the camera in the last step
{
	DrawableID id;
	Engine::RipplePose pose;
};

struct RippleState
{
	Engine::RippleField field;				///< owned by the task while it runs
	std::vector<Engine::RippleHull> hulls;
	std::vector<Engine::RippleImpact> impacts;	///< for the task
	std::vector<Engine::RippleImpact> waiting;	///< since the last order
	std::vector<Track> tracks, seen;		///< sorted by id
	std::vector<std::uint16_t> texels;		///< in use
	std::vector<std::uint16_t> next;		///< written by the task
	Real originX = 0.0f, originY = 0.0f;	///< of `texels`
	bool building = false;
	bool visible = false;					///< `texels` holds something
	bool nextVisible = false;
	UnsignedInt time = 0;					///< render clock of the last order
	Real debt = 0.0f;						///< steps not yet done
	const void *map = nullptr;
	UnsignedInt version = 0;				///< of `texels`; never starts over, the renderer compares it with its texture
	Engine::AsyncTask task;					///< last member: its destructor waits before the data goes
};

// Behind a pointer: an empty vector still owns memory in a debug build, so a static state would show up in the leak
// report. The version outlives the state, the renderer compares it with its texture.
std::unique_ptr<RippleState> &rippleStateHolder(void)
{
	static std::unique_ptr<RippleState> state;
	return state;
}

UnsignedInt s_rippleStateVersion = 0;

RippleState &rippleState(void)
{
	std::unique_ptr<RippleState> &state = rippleStateHolder();
	if (!state)
	{
		state = std::make_unique<RippleState>();
		state->version = s_rippleStateVersion;
	}
	return *state;
}

void takeOver(RippleState &s)
{
	s.building = false;
	s.visible = s.nextVisible;
	std::swap(s.texels, s.next);
	s.originX = s.field.originX();
	s.originY = s.field.originY();
	if (++s.version == 0)
		s.version = 1;
}

Int localPlayerIndex(void)
{
	const Player *player = ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
	return player ? player->getPlayerIndex() : -1;
}

/// The units that moved on the water around a point since the last call.
void collectHulls(RippleState &s, const Coord3D &center)
{
	s.hulls.clear();
	s.seen.clear();
	const Real reach = 0.5f * Engine::RippleField::extent();
	const Int player = localPlayerIndex();
	for (Drawable *draw = TheGameClient->firstDrawable(); draw; draw = draw->getNextDrawable())
	{
		const Object *obj = draw->getObject();
		const Coord3D *pos = draw->getPosition();
		if (!obj || fabs(pos->x - center.x) > reach || fabs(pos->y - center.y) > reach || draw->isKindOf(KINDOF_IMMOBILE))
			continue;
		if (draw->isDrawableEffectivelyHidden() || (player >= 0 && obj->getShroudedStatus(player) > OBJECTSHROUD_PARTIAL_CLEAR))
			continue;
		Matrix3D shown;
		draw->getShownTransform(&shown);
		Track track;
		track.id = draw->getID();
		track.pose.x = shown.Get_X_Translation();
		track.pose.y = shown.Get_Y_Translation();
		const Vector3 front = shown.Get_X_Vector();
		const Real flat = static_cast<Real>(sqrt(front.X * front.X + front.Y * front.Y));
		track.pose.dirX = (flat > 1e-3f) ? front.X / flat : 1.0f;
		track.pose.dirY = (flat > 1e-3f) ? front.Y / flat : 0.0f;
		s.seen.push_back(track);

		const auto old = std::lower_bound(s.tracks.begin(), s.tracks.end(), track.id, [](const Track &t, DrawableID id) { return t.id < id; });
		if (old == s.tracks.end() || old->id != track.id || s.hulls.size() >= RIPPLE_MAX_HULLS)
			continue;
		const Real dx = track.pose.x - old->pose.x, dy = track.pose.y - old->pose.y;
		const Real way = static_cast<Real>(sqrt(dx * dx + dy * dy));
		if (way < 0.02f || way > RIPPLE_JUMP)
			continue;
		// Only what the surface cuts: neither aircraft above nor what drives over a bridge.
		Real waterZ = 0.0f;
		const GeometryInfo &shape = obj->getGeometryInfo();
		const Real z = shown.Get_Z_Translation();
		if (!TheTerrainLogic->isUnderwater(track.pose.x, track.pose.y, &waterZ) || z > waterZ + 5.0f || z + shape.getMaxHeightAbovePosition() < waterZ)
			continue;
		Engine::RippleHull hull;
		hull.from = old->pose;
		hull.to = track.pose;
		hull.halfLength = (std::max)(shape.getMajorRadius(), 3.0f);
		hull.halfWidth = (std::max)(shape.getGeomType() == GEOMETRY_BOX ? shape.getMinorRadius() : shape.getMajorRadius(), 2.0f);
		hull.push = (std::min)((std::max)(RIPPLE_PUSH * hull.halfWidth, 0.6f), 3.5f);
		hull.foam = RIPPLE_FOAM;
		s.hulls.push_back(hull);
	}
	std::sort(s.seen.begin(), s.seen.end(), [](const Track &a, const Track &b) { return a.id < b.id; });
	s.tracks.swap(s.seen);
}

}	// namespace

/** With the water object: what a static holds longer shows up in the leak report. */
void releaseRipples()
{
	std::unique_ptr<RippleState> &state = rippleStateHolder();
	if (!state)
		return;
	state->task.wait();
	s_rippleStateVersion = state->version;
	state.reset();
}

/** An effect at a place: a ring, if there is water right below. The parts of one explosion make one ring. */
void WaterRenderObjClass::addRipple(const Coord3D *pos, Real radius)
{
	std::unique_ptr<RippleState> &state = rippleStateHolder();	// only exists while ripples are drawn
	if (!state || !pos || !TheTerrainLogic || state->waiting.size() >= RIPPLE_MAX_IMPACTS)
		return;
	const Real reach = 0.5f * radius;
	Real waterZ = 0.0f;
	if (reach < 1.0f || !TheTerrainLogic->isUnderwater(pos->x, pos->y, &waterZ) || pos->z > waterZ + reach || pos->z < waterZ - reach)
		return;
	const Int player = localPlayerIndex();
	if (player >= 0 && ThePartitionManager && ThePartitionManager->getShroudStatusForPlayer(player, pos) != CellShroudStatus::CELLSHROUD_CLEAR)
		return;
	const Real strength = 1.0f - static_cast<Real>(fabs(pos->z - waterZ)) / reach;
	Engine::RippleImpact impact;
	impact.x = pos->x;
	impact.y = pos->y;
	impact.radius = (std::min)((std::max)(radius * 0.16f, 4.0f), 20.0f);
	impact.height = impact.radius * 0.17f * strength;
	for (Engine::RippleImpact &other : state->waiting)
	{
		const Real dx = other.x - impact.x, dy = other.y - impact.y;
		if (dx * dx + dy * dy < 225.0f)
		{
			if (impact.height > other.height)
				other = impact;
			return;
		}
	}
	state->waiting.push_back(impact);
}

/** Once per scene before the water is drawn, only where the map has water. */
void updateRipples(const void *map)
{
	if (!TheTacticalView || !TheGameClient || !TheTerrainLogic || (TheGlobalData->m_isWorldBuilder))
	{
		RenderDevice::Set_Water_Ripples(nullptr);
		return;
	}
	RippleState &s = rippleState();
	const Bool fixedStep = TheGlobalData->m_fixedTimeStep;
	const UnsignedInt now = GameEngine_RenderTimeMs();
	if (s.building && !s.task.isRunning())
		takeOver(s);
	Coord3D center;
	TheTacticalView->getPosition(&center);
	if (s.map != map || now < s.time)
	{
		if (s.building)
		{
			s.task.wait();
			s.building = false;
		}
		s.map = map;
		s.time = now;
		s.debt = 0.0f;
		s.visible = false;
		s.tracks.clear();
		s.waiting.clear();
		s.field.clear(center.x, center.y);
	}

	if (!s.building && now != s.time)
	{
		s.debt += static_cast<Real>(now - s.time) / (1000.0f * Engine::RIPPLE_STEP);
		s.time = now;
		Int steps = static_cast<Int>(s.debt);
		s.debt -= static_cast<Real>(steps);
		steps = (std::min)(steps, RIPPLE_MAX_STEPS);
		if (steps > 0)
		{
			collectHulls(s, center);
			s.impacts.swap(s.waiting);
			s.waiting.clear();
		}
		else
		{
			s.hulls.clear();
			s.impacts.clear();
		}
		if (!s.field.still() || !s.hulls.empty() || !s.impacts.empty())
		{
			// The pose runs ahead by what the picture of the waves lags behind.
			for (Engine::RippleHull &hull : s.hulls)
			{
				const Real lead = RIPPLE_LEAD / (static_cast<Real>(steps) * Engine::RIPPLE_STEP);
				const Real dx = (hull.to.x - hull.from.x) * lead, dy = (hull.to.y - hull.from.y) * lead;
				hull.from.x += dx;  hull.from.y += dy;
				hull.to.x += dx;  hull.to.y += dy;
			}
			s.building = true;
			RippleState *state = &s;
			const Real fraction = s.debt;
			s.task.start([state, center, steps, fraction]()
			{
				Engine::RippleField &field = state->field;
				field.follow(center.x, center.y);
				for (const Engine::RippleImpact &impact : state->impacts)
					field.hit(impact);
				for (Int i = 0; i < steps; i++)
					field.step(state->hulls, i, steps);
				state->nextVisible = !field.still();
				if (state->nextVisible)
					field.write(fraction, state->next);
			});
			if (fixedStep)
			{
				s.task.wait();
				takeOver(s);
			}
		}
		else
			s.visible = false;
	}

	if (!s.visible)
	{
		RenderDevice::Set_Water_Ripples(nullptr);
		return;
	}
	RenderWaterRipples ripples;
	ripples.texels = s.texels.data();
	ripples.size = Engine::RIPPLE_SIZE;
	ripples.version = s.version;
	RenderDevice::Set_Water_Ripples(&ripples);
}

/** Shader constant: world position to the field and the slope of a full value; 0 without one. */
Vector4 rippleTransform()
{
	if (!RenderDevice::Bind_Water_Ripples(true))
		return Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	const RippleState &s = rippleState();
	const Real scale = 1.0f / Engine::RippleField::extent();
	return Vector4(scale, -s.originX * scale, -s.originY * scale, Engine::RIPPLE_SLOPE_RANGE * RIPPLE_SLOPE);
}
