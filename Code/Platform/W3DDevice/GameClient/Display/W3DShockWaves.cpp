/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DShockWaves.cpp -- see W3DShockWaves.h.

#include "W3DDevice/GameClient/W3DShockWaves.h"
#include "Common/GameCommon.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "WW3D2/Common/renderbackend.h"
#include <math.h>

namespace
{
	struct Wave
	{
		Coord3D pos;
		Real reach;					// radius at which it is gone
		UnsignedInt startMs;
		Bool used;
	};

	Wave s_waves[ RENDER_MAX_SHOCK_WAVES ];

	constexpr Real minPulseRadius = 75.0f;	// shots and small explosions stay below
	constexpr Real maxReach = 320.0f;
	constexpr UnsignedInt repeatMs = 300;	// several pulses of one explosion

	UnsignedInt lifeMs( const Wave &wave )
	{
		return 350 + static_cast<UnsignedInt>( wave.reach * 1.5f );
	}
}

void W3DShockWaves_Add( const Coord3D &pos, Real pulseRadius )
{
	if( TheGlobalData->m_renderEffectShockWave <= 0.0f || pulseRadius < minPulseRadius )
		return;
	const UnsignedInt nowMs = GameEngine_RenderTimeMs();
	const Real reach = MIN( pulseRadius * 1.8f, maxReach );
	Wave *slot = &s_waves[ 0 ];
	for( Wave &wave : s_waves )
	{
		const UnsignedInt age = nowMs - wave.startMs;
		if( !wave.used || age >= lifeMs( wave ) )
		{
			wave.used = FALSE;
			slot = &wave;
			continue;
		}
		const Real dx = pos.x - wave.pos.x, dy = pos.y - wave.pos.y;
		if( age < repeatMs && dx * dx + dy * dy < 0.25f * wave.reach * wave.reach )
		{
			wave.reach = MAX( wave.reach, reach );
			return;
		}
		if( slot->used && age > nowMs - slot->startMs )		// all taken: the oldest goes
			slot = &wave;
	}
	slot->pos = pos;
	slot->reach = reach;
	slot->startMs = nowMs;
	slot->used = TRUE;
}

Int W3DShockWaves_Get( UnsignedInt nowMs, RenderShockWave *waves, Int limit )
{
	const Real strength = TheGlobalData->m_renderEffectShockWave;
	Int count = 0;
	for( Wave &wave : s_waves )
	{
		if( !wave.used )
			continue;
		const UnsignedInt age = nowMs - wave.startMs;		// wraps to a large value when the clock went back
		const UnsignedInt life = lifeMs( wave );
		if( age >= life || strength <= 0.0f )
		{
			wave.used = FALSE;
			continue;
		}
		if( count == limit )
			break;
		// Fast at first, then slower; the shift fades out toward the end.
		const Real t = static_cast<Real>( age ) / static_cast<Real>( life );
		const Real left = 1.0f - t;
		RenderShockWave &out = waves[ count++ ];
		out.x = wave.pos.x;  out.y = wave.pos.y;  out.z = wave.pos.z;
		out.radius = wave.reach * ( 1.0f - left * left );
		out.width = 6.0f + 0.12f * wave.reach * ( 0.4f + 0.6f * t );
		out.shift = strength * left * MIN( 1.0f + 0.015f * wave.reach, 5.0f );
		out.gain = strength * left * 0.10f;
	}
	return count;
}

void W3DShockWaves_Reset()
{
	for( Wave &wave : s_waves )
		wave.used = FALSE;
}
