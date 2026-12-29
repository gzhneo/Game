/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlKeyboard.cpp -- see SdlKeyboard.h.

#include "PreRTS.h"

#include "SdlDevice/GameClient/SdlKeyboard.h"

#include <SDL3/SDL.h>

#include "GameClient/KeyDefs.h"
#include "Win32Device/GameClient/RealInputFilter.h"

namespace
{
	SdlKeyboard *s_current = nullptr;
}

SdlKeyboard *SdlKeyboard::current( void )
{
	return s_current;
}

SdlKeyboard::SdlKeyboard( void )
{
	if( getCapsState() )
		m_modifiers |= KEY_STATE_CAPSLOCK;
	else
		m_modifiers &= ~KEY_STATE_CAPSLOCK;
	s_current = this;
}

SdlKeyboard::~SdlKeyboard( void )
{
	if( s_current == this )
		s_current = nullptr;
}

void SdlKeyboard::init( void )
{
	Keyboard::init();
	DEBUG_LOG(( "OK - Keyboard initialized (SDL key events).\n" ));
}

void SdlKeyboard::reset( void )
{
	Keyboard::reset();
}

void SdlKeyboard::update( void )
{
	Keyboard::update();
}

Bool SdlKeyboard::getCapsState( void )
{
	return ( SDL_GetModState() & SDL_KMOD_CAPS ) != 0;
}

void SdlKeyboard::addKey( unsigned char dikCode, Bool down )
{
	if( !::Engine::acceptsRealKeyboard( realInputFilter() ) )
		return;
	m_queue.key( dikCode, down != FALSE );
}

void SdlKeyboard::getKey( KeyboardIO *key )
{
	DEBUG_ASSERTCRASH( key, ( "SdlKeyboard::getKey without a target" ) );
	m_queue.pop( *key );
}
