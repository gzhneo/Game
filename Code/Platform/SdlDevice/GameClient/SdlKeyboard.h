/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlKeyboard.h -- the engine's keyboard fed by SDL events; the counterpart of Win32Keyboard.

#pragma once

#ifndef SDLDEVICE_SDLKEYBOARD_H
#define SDLDEVICE_SDLKEYBOARD_H

#include "GameClient/Keyboard.h"
#include "SdlDevice/GameClient/SdlKeyQueue.h"

class SdlKeyboard : public Keyboard
{
public:
	SdlKeyboard( void );
	virtual ~SdlKeyboard( void ) override;

	/// The keyboard the event loop feeds; nullptr before one exists.
	static SdlKeyboard *current( void );

	virtual void init( void ) override;
	virtual void reset( void ) override;
	virtual void update( void ) override;
	virtual Bool getCapsState( void ) override;

	void addKey( unsigned char dikCode, Bool down );
	/// Releases every key still held (focus changes).
	void releaseAllKeys( void ) { m_queue.releaseAll(); }

protected:
	virtual void getKey( KeyboardIO *key ) override;

	SdlDevice::KeyQueue m_queue;
};

#endif	// SDLDEVICE_SDLKEYBOARD_H
