/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DWeaponLights.cpp -- see W3DWeaponLights.h.

#include "W3DDevice/GameClient/W3DWeaponLights.h"
#include "Common/GameCommon.h"
#include "Common/GameEngine.h"

W3DWeaponLightSource *W3DWeaponLightSource::s_first = nullptr;
W3DWeaponLightSource *W3DWeaponLightSource::s_last = nullptr;

W3DWeaponLightSource::W3DWeaponLightSource( Kind kind ) :
	m_kind( kind ),
	m_prev( s_last ),
	m_next( nullptr )
{
	if( s_last )
		s_last->m_next = this;
	else
		s_first = this;
	s_last = this;
}

W3DWeaponLightSource::~W3DWeaponLightSource()
{
	if( m_prev )
		m_prev->m_next = m_next;
	else
		s_first = m_next;
	if( m_next )
		m_next->m_prev = m_prev;
	else
		s_last = m_prev;
}

namespace
{
	struct MuzzleFlash
	{
		Vector3 pos;
		Real size;
		UnsignedInt startMs;
		Bool used;
	};

	// Fixed table; when it is full the oldest flash goes.
	constexpr Int maxMuzzleFlashes = 48;
	MuzzleFlash s_flashes[ maxMuzzleFlashes ];

	// The mesh of the flash is shown for two ticks of the logic; the light includes the image at the end of the second.
	constexpr UnsignedInt flashMs = 2 * MSEC_PER_SECOND / LOGICFRAMES_PER_SECOND;
}

void W3DWeaponLights_AddMuzzleFlash( const Vector3 &pos, Real size )
{
	const UnsignedInt nowMs = GameEngine_RenderTimeMs();
	MuzzleFlash *slot = &s_flashes[ 0 ];
	for( Int i = 0; i < maxMuzzleFlashes; ++i )
	{
		MuzzleFlash &flash = s_flashes[ i ];
		if( !flash.used || nowMs - flash.startMs > flashMs )
		{
			slot = &flash;
			break;
		}
		if( nowMs - flash.startMs > nowMs - slot->startMs )
			slot = &flash;
	}
	slot->pos = pos;
	slot->size = size;
	slot->startMs = nowMs;
	slot->used = TRUE;
}

Int W3DWeaponLights_GetMuzzleFlashes( UnsignedInt nowMs, W3DWeaponLight *lights, Int limit )
{
	Int count = 0;
	for( Int i = 0; i < maxMuzzleFlashes && count < limit; ++i )
	{
		MuzzleFlash &flash = s_flashes[ i ];
		if( !flash.used )
			continue;
		const UnsignedInt age = nowMs - flash.startMs;		// wraps to a large value when the clock went back
		if( age > flashMs )
		{
			flash.used = FALSE;
			continue;
		}
		W3DWeaponLight &light = lights[ count++ ];
		light.start = light.end = flash.pos;
		light.isLine = FALSE;
		light.radius = MIN( MAX( flash.size * 6.0f, 30.0f ), 90.0f );
		light.color.Set( 0.8f, 0.6f, 0.32f );
	}
	return count;
}
