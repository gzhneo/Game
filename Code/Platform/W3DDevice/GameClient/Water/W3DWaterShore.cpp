/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DWaterShore.cpp -- the shore of the loaded map for the water shaders.
//
// Engine::buildShoreField turns the height field and the water areas into a texture with the distance to the waterline,
// the openness of the water, the wind and the water level. It is built once per map and again when a water area or the
// ground changes, then on a worker while the old one stays in use. From it come the surf on the water
// (realwater.ps.hlsl) and the wet ground with the run-up on the beach (shorewash.ps.hlsl). Display only.

#include "W3DDevice/GameClient/W3DWater.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Common/renderbackend.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"	// GameEngine_RenderTimeMs
#include "GameClient/Water.h"
#include "GameLogic/PolygonTrigger.h"
#include "Engine/JobSystem.h"
#include "Engine/ShoreField.h"
#include "W3DWaterInternal.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// PRIVATE DEFINES ////////////////////////////////////////////////////////////////////////////////
#define SHORE_WAVE_PERIOD		3.6		///< seconds between two waves at the shore
#define SHORE_WAVE_SPACING		8.0f	///< world units between two waves at the shore
#define SHORE_WAVE_STRETCH		20.0f	///< distance to the shore at which the spacing has doubled
#define SHORE_RUN_UP_SEA		0.9f	///< height above the water that large waves of the open sea reach (world units)
#define SHORE_RUN_UP_LAKE		0.2f
#define SHORE_WET				0.38f	///< darkening of wet ground
#define SHORE_WASH_FOAM			0.75f

namespace
{

struct ShoreState
{
	Engine::ShoreInput input;				///< of the running or last build
	Engine::ShoreField field;				///< in use
	Engine::ShoreField next;				///< written by the build
	bool building = false;
	bool valid = false;						///< `field` belongs to the map
	UnsignedInt version = 0;				///< of `field`; never starts over, the renderer compares it with its texture
	UnsignedInt signature = 0;				///< of the last build started
	std::vector<UnsignedInt> ground;		///< mean colors of the terrain for reflections, 0xAARRGGBB
	UnsignedInt groundVersion = 0;			///< `version` they belong to
	const void *map = nullptr;
	Engine::AsyncTask task;					///< last member: its destructor waits before the data goes
};

// Behind a pointer: an empty vector still owns memory in a debug build, so a static state would show up in the leak
// report. The version outlives the state, the renderer compares it with its textures.
std::unique_ptr<ShoreState> &shoreStateHolder(void)
{
	static std::unique_ptr<ShoreState> state;
	return state;
}

UnsignedInt s_shoreStateVersion = 0;

ShoreState &shoreState(void)
{
	std::unique_ptr<ShoreState> &state = shoreStateHolder();
	if (!state)
	{
		state = std::make_unique<ShoreState>();
		state->version = s_shoreStateVersion;
	}
	return *state;
}

UnsignedInt mix(UnsignedInt hash, Int value)
{
	return (hash ^ static_cast<UnsignedInt>(value)) * 16777619u;
}

/// Changes with every water area, its points and levels and with the ground.
UnsignedInt shoreSignature(WorldHeightMap *map)
{
	UnsignedInt hash = mix(mix(mix(2166136261u, map->getXExtent()), map->getYExtent()), static_cast<Int>(TheTerrainRenderObject->getHeightFieldVersion()));
	for (const PolygonTrigger *trigger = PolygonTrigger::getFirstPolygonTrigger(); trigger; trigger = trigger->getNext())
	{
		if (!trigger->isWaterArea())
			continue;
		hash = mix(mix(hash, trigger->getNumPoints()), trigger->isRiver());
		for (Int i = 0; i < trigger->getNumPoints(); i++)
		{
			const ICoord3D *point = trigger->getPoint(i);
			hash = mix(mix(mix(hash, point->x), point->y), point->z);
		}
	}
	return hash;
}

void fillInput(WorldHeightMap *map, Engine::ShoreInput &in)
{
	in.width = map->getXExtent();
	in.height = map->getYExtent();
	in.border = map->getBorderSize();
	in.cell = MAP_XY_FACTOR;
	in.heightScale = MAP_HEIGHT_SCALE;
	in.windX = WATER2_WIND_COS;
	in.windY = WATER2_WIND_SIN;
	const UnsignedByte *data = map->getDataPtr();
	in.heights.assign(data, data + static_cast<size_t>(in.width) * static_cast<size_t>(in.height));
	in.areas.clear();
	for (const PolygonTrigger *trigger = PolygonTrigger::getFirstPolygonTrigger(); trigger; trigger = trigger->getNext())
	{
		if (!trigger->isWaterArea() || trigger->getNumPoints() < 3)
			continue;
		Engine::ShoreArea area;
		for (Int i = 0; i < trigger->getNumPoints(); i++)
		{
			const ICoord3D *point = trigger->getPoint(i);
			// Standing water is drawn at the level of its first point, rivers follow theirs.
			const Int level = trigger->isRiver() ? point->z : trigger->getPoint(0)->z;
			area.points.push_back({ static_cast<Real>(point->x), static_cast<Real>(point->y), static_cast<Real>(level) });
		}
		in.areas.push_back(area);
	}
}

/// Brings the field up to date; FALSE without water on the map.
bool updateField(ShoreState &s)
{
	WorldHeightMap *map = TheTerrainRenderObject ? TheTerrainRenderObject->getMap() : nullptr;
	if (!map || !map->getDataPtr())
		return s.valid;
	if (s.building && !s.task.isRunning())
	{
		s.building = false;
		std::swap(s.field, s.next);
		s.version++;
		s.valid = true;
	}
	if (s.building)
		return s.valid;
	const UnsignedInt signature = shoreSignature(map);
	if (s.valid && signature == s.signature && s.map == map)
		return true;
	// Another map must not show the old shore, and a run with a fixed time step must not depend on the workers.
	const bool now = !s.valid || s.map != map || TheGlobalData->m_fixedTimeStep;
	fillInput(map, s.input);
	s.signature = signature;
	s.map = map;
	s.building = true;
	ShoreState *state = &s;
	s.task.start([state]() { Engine::buildShoreField(state->input, state->next); });
	if (now)
	{
		s.task.wait();
		s.building = false;
		std::swap(s.field, s.next);
		s.version++;
		s.valid = true;
	}
	return true;
}

/// The mean colors of the terrain over the playable area: what a reflected ray sees where it meets the ground.
void setGroundColors(ShoreState &s)
{
	WorldHeightMap *map = TheTerrainRenderObject->getMap();
	enum { SIZE = RenderGroundColors::SIZE };
	const Int cells = (std::max)(map->getXExtent(), map->getYExtent()) - 2 * map->getBorderSize();
	if (cells <= 0)
		return;
	RenderGroundColors colors;
	colors.origin_x = colors.origin_y = 0.0f;
	colors.extent = static_cast<Real>(cells) * MAP_XY_FACTOR;
	if (s.groundVersion != s.version)
	{
		s.ground.resize(static_cast<size_t>(SIZE) * SIZE);
		const Real step = colors.extent / static_cast<Real>(SIZE);
		for (Int y = 0; y < SIZE; y++)
		{
			for (Int x = 0; x < SIZE; x++)
			{
				RGBColor color;
				map->getTerrainColorAt((static_cast<Real>(x) + 0.5f) * step, (static_cast<Real>(y) + 0.5f) * step, &color);
				s.ground[static_cast<size_t>(y) * SIZE + x] = 0xFF000000u | static_cast<UnsignedInt>(color.getAsInt());
			}
		}
		s.groundVersion = s.version;
	}
	colors.texels = s.ground.data();
	colors.version = s.version;
	RenderDevice::Set_Ground_Colors(&colors);
}

/// The shroud of the terrain and its mapping (W3DShroud::getWorldMapping), nullptr without one.
WW3DTextureHandle shroudTexture(float (&uv)[4])
{
	W3DShroud *shroud = TheTerrainRenderObject ? TheTerrainRenderObject->getShroud() : nullptr;
	if (!shroud)
	{
		uv[0] = uv[1] = uv[2] = uv[3] = 0.0f;
		return nullptr;
	}
	return shroud->getWorldMapping(uv);
}

/// Waves that have arrived since the start, modulo 64 (the shader numbers them up to there).
Real wavesArrived(void)
{
	return static_cast<Real>(fmod(GameEngine_RenderTimeMs() / 1000.0 / SHORE_WAVE_PERIOD, 64.0));
}

}	// namespace

/** With the water object: what a static holds longer shows up in the leak report. */
void releaseShore()
{
	std::unique_ptr<ShoreState> &state = shoreStateHolder();
	if (!state)
		return;
	state->task.wait();
	s_shoreStateVersion = state->version;
	state.reset();
}

Vector4 WaterRenderObjClass::shoreMapTransform(void)
{
	const Engine::ShoreField &f = shoreState().field;
	if (f.texels.empty())
		return Vector4(0.0f, 0.0f, 0.0f, 0.0f);
	const Real w = f.texel * static_cast<Real>(f.width), h = f.texel * static_cast<Real>(f.height);
	return Vector4(1.0f / w, 1.0f / h, -f.originX / w, -f.originY / h);
}

Vector4 WaterRenderObjClass::shoreWaves(void)
{
	return Vector4(wavesArrived(), SHORE_WAVE_SPACING, SHORE_WAVE_STRETCH, 0.0f);
}

/** The water draw traces its reflections, if the effect is on. */
void WaterRenderObjClass::setRayReflections(Bool river)
{
	if (TheGlobalData->m_renderEffectRtReflections <= 0 || TheGlobalData->m_waterQuality < 2)
		return;
	RenderRayReflections reflections;
	WW3DTextureHandle shroud = shroudTexture(reflections.shroud_uv);
	if (river)
		reflections.shroud = shroud;
	RenderDevice::Set_Ray_Reflections(&reflections);
}

/** Before the opaque part of the scene is closed: hand over the shore of the map and the parameters of the wet beach. */
void WaterRenderObjClass::updateShore(void)
{
	RenderDevice::Set_Shore_Wash(nullptr);
	if (!TheWaterRenderObj || !useShoreFoam())
	{
		RenderDevice::Set_Water_Map(nullptr);
		RenderDevice::Set_Water_Waves(nullptr);
		RenderDevice::Set_Water_Ripples(nullptr);
		return;
	}
	ShoreState &s = shoreState();
	if (!updateField(s) || s.field.texels.empty())
	{
		RenderDevice::Set_Water_Map(nullptr);
		RenderDevice::Set_Water_Waves(nullptr);
		RenderDevice::Set_Water_Ripples(nullptr);
		return;
	}
	RenderWaterMap map;
	map.texels = s.field.texels.data();
	map.width = static_cast<unsigned>(s.field.width);
	map.height = static_cast<unsigned>(s.field.height);
	map.origin_x = s.field.originX;
	map.origin_y = s.field.originY;
	map.texel = s.field.texel;
	map.version = s.version;
	RenderDevice::Set_Water_Map(&map);

	if (TheGlobalData->m_waterQuality < 2)
	{
		RenderDevice::Set_Water_Waves(nullptr);
		RenderDevice::Set_Water_Ripples(nullptr);
		return;
	}
	updateWaves();
	updateRipples(s.map);
	if (TheGlobalData->m_renderEffectRtReflections > 0)
		setGroundColors(s);
	TextureClass *foam = TheWaterRenderObj->m_water2Foam, *wind = TheWaterRenderObj->m_water2Wind;
	if (!foam || !wind || !foam->Is_Initialized() || !wind->Is_Initialized())
		return;
	RenderDevice::Request_Scene_Copies(RENDER_SCENE_COPY_DEPTH);
	RenderShoreWash wash;
	wash.foam = foam->Peek_D3D_Texture();
	wash.wind = wind->Peek_D3D_Texture();
	wash.shroud = shroudTexture(wash.shroud_uv);
	const Vector3 foamColor = water2FoamColor();
	wash.foam_color[0] = foamColor.X;
	wash.foam_color[1] = foamColor.Y;
	wash.foam_color[2] = foamColor.Z;
	wash.waves = wavesArrived();
	wash.spacing = SHORE_WAVE_SPACING;
	wash.stretch = SHORE_WAVE_STRETCH;
	wash.run_up_sea = SHORE_RUN_UP_SEA;
	wash.run_up_lake = SHORE_RUN_UP_LAKE;
	wash.wet = SHORE_WET;
	wash.foam_strength = SHORE_WASH_FOAM;
	RenderDevice::Set_Shore_Wash(&wash);
}
