/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DWaterWaves.cpp -- the waves of open water for realwater.ps.hlsl.
//
// Engine::WaveField computes them for the time of the render clock on a worker; a frame takes what the last one ordered,
// so the waves run one frame behind and never hold it up. Display only.

#include "W3DDevice/GameClient/W3DWater.h"
#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Common/renderbackend.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"	// GameEngine_RenderTimeMs
#include "Engine/JobSystem.h"
#include "Engine/WaveField.h"
#include "W3DWaterInternal.h"

#include <cmath>
#include <memory>
#include "LogicMath/LogicMath.h"

// PRIVATE DEFINES ////////////////////////////////////////////////////////////////////////////////
#define WAVE_LIGHT_ANGLE		0.7854f		///< radians between the light on the flanks and the wind
#define WAVE_LIGHT_LEVEL		0.70f		///< least horizontal part of that light (length 1)

namespace
{

struct WaveState
{
	std::unique_ptr<Engine::WaveField> field;
	std::vector<std::uint16_t> texels;		///< in use
	std::vector<std::uint16_t> next;		///< written by the task
	bool building = false;
	bool drawn = false;						///< water was drawn since the last update
	UnsignedInt time = 0;					///< of the last order
	UnsignedInt version = 0;				///< of `texels`; never starts over, the renderer compares it with its textures
	Engine::AsyncTask task;					///< last member: its destructor waits before the data goes
};

// Behind a pointer: an empty vector still owns memory in a debug build, so a static state would show up in the leak
// report. The version outlives the state, the renderer compares it with its textures.
std::unique_ptr<WaveState> &waveStateHolder(void)
{
	static std::unique_ptr<WaveState> state;
	return state;
}

UnsignedInt s_waveStateVersion = 0;

WaveState &waveState(void)
{
	std::unique_ptr<WaveState> &state = waveStateHolder();
	if (!state)
	{
		state = std::make_unique<WaveState>();
		state->version = s_waveStateVersion;
	}
	return *state;
}

void takeOver(WaveState &s)
{
	s.building = false;
	std::swap(s.texels, s.next);
	if (++s.version == 0)
		s.version = 1;
}

}	// namespace

/** With the water object: what a static holds longer shows up in the leak report. */
void releaseWaves()
{
	std::unique_ptr<WaveState> &state = waveStateHolder();
	if (!state)
		return;
	state->task.wait();
	s_waveStateVersion = state->version;
	state.reset();
}

/** Once per scene before the water is drawn, only where the map has water. */
void updateWaves()
{
	WaveState &s = waveState();
	const Bool fixedStep = TheGlobalData->m_fixedTimeStep;
	if (!s.field)
		s.field = std::make_unique<Engine::WaveField>(WATER2_WIND_COS, WATER2_WIND_SIN);
	if (s.building && !s.task.isRunning())
		takeOver(s);

	// Nothing to do while no water is in the picture or the clock stands still. A run with a fixed time step must not
	// depend on the workers or on what was drawn before.
	const UnsignedInt now = GameEngine_RenderTimeMs();
	const bool first = s.texels.empty();
	if (!s.building && (first || (now != s.time && (s.drawn || fixedStep))))
	{
		s.building = true;
		s.time = now;
		s.drawn = false;
		WaveState *state = &s;
		s.task.start([state, now]() { state->field->compute(now / 1000.0, state->next); });
		if (first || fixedStep)
		{
			s.task.wait();
			takeOver(s);
		}
	}

	RenderWaterWaves waves;
	waves.texels = s.texels.data();
	waves.size = Engine::WAVE_SIZE;
	waves.levels = Engine::WAVE_LEVELS;
	waves.version = s.version;
	RenderDevice::Set_Water_Waves(&waves);
}

void waterWavesDrawn()
{
	waveState().drawn = true;
}

/** Shader constant of a band: the tile's x axis over the tile's size and the slope of its waves. */
Vector4 waveBand(Int band, Real slope)
{
	const Engine::WaveBand &shape = Engine::WAVE_BAND[band];
	return Vector4(static_cast<Real>(LogicMath::cosf(shape.angle)) / shape.tile, static_cast<Real>(LogicMath::sinf(shape.angle)) / shape.tile, slope, 0.0f);
}

/** The flanks of the waves only show where the light comes along the wind; with the sun across it the sea would look
flat. Their light therefore comes from the sun, turned to at most WAVE_LIGHT_ANGLE off the wind and not from too high. */
Vector3 waveFlankLight(const Vector3 &sun)
{
	const Real flat = static_cast<Real>(sqrt(sun.X * sun.X + sun.Y * sun.Y));
	Real along = sun.X * WATER2_WIND_COS + sun.Y * WATER2_WIND_SIN, across = sun.Y * WATER2_WIND_COS - sun.X * WATER2_WIND_SIN;
	Real angle = (flat > 1e-4f) ? static_cast<Real>(LogicMath::atan2f(fabs(across), fabs(along))) : 0.0f;
	if (angle > WAVE_LIGHT_ANGLE)
		angle = WAVE_LIGHT_ANGLE;
	along = static_cast<Real>(LogicMath::cosf(angle)) * (along < 0.0f ? -1.0f : 1.0f);
	across = static_cast<Real>(LogicMath::sinf(angle)) * (across < 0.0f ? -1.0f : 1.0f);
	const Real level = (flat < WAVE_LIGHT_LEVEL) ? WAVE_LIGHT_LEVEL : flat;
	return Vector3((along * WATER2_WIND_COS - across * WATER2_WIND_SIN) * level, (along * WATER2_WIND_SIN + across * WATER2_WIND_COS) * level,
		static_cast<Real>(sqrt(1.0f - level * level)));
}
