/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlKeyQueue.h -- the key events between the event loop and the logic tick. Behaves like the Windows
// keyboard (Win32Keyboard): held keys are reported once, releases of keys not held are dropped.

#pragma once

#ifndef SDLDEVICE_SDLKEYQUEUE_H
#define SDLDEVICE_SDLKEYQUEUE_H

#include "GameClient/Keyboard.h"

namespace SdlDevice
{

class KeyQueue
{
public:
	static constexpr int CAPACITY = 256;

	/// A key press or release; `dikCode` 0 is ignored.
	void key(unsigned char dikCode, bool down);
	/// Releases every key still held (the real release goes to another window).
	void releaseAll();
	/// The next event, KEY_NONE if there is none.
	void pop(KeyboardIO &result);

private:
	void push(unsigned char dikCode, bool down);

	struct Event
	{
		unsigned char key;
		bool down;
		UnsignedInt sequence;
	};
	Event m_events[CAPACITY] = {};
	int m_read = 0;
	int m_count = 0;
	UnsignedInt m_nextSequence = 1;
	bool m_isDown[256] = {};
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLKEYQUEUE_H
