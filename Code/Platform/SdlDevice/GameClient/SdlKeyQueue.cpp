/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlKeyQueue.cpp -- see SdlKeyQueue.h.

#include "SdlDevice/GameClient/SdlKeyQueue.h"

#include <cstdio>

#include "GameClient/KeyDefs.h"

namespace SdlDevice
{

void KeyQueue::push(unsigned char dikCode, bool down)
{
	if (dikCode == KEY_NONE || dikCode == KEY_LOST)
		return;
	if (m_count >= CAPACITY)
	{
		fprintf(stderr, "Key event buffer full, key 0x%02X dropped\n", dikCode);
		return;
	}
	Event &event = m_events[(m_read + m_count) % CAPACITY];
	event.key = dikCode;
	event.down = down;
	event.sequence = m_nextSequence++;
	++m_count;
	m_isDown[dikCode] = down;
}

void KeyQueue::key(unsigned char dikCode, bool down)
{
	if (dikCode == KEY_NONE)
		return;
	if (down)
	{
		if (!m_isDown[dikCode])
			push(dikCode, true);
		return;
	}
	// Some systems report only the release of Print Screen (the press goes to the screenshot tool).
	if (dikCode == KEY_SYSREQ && !m_isDown[dikCode])
		push(dikCode, true);
	if (m_isDown[dikCode])
		push(dikCode, false);
}

void KeyQueue::releaseAll()
{
	for (int code = 1; code < 256; ++code)
	{
		if (m_isDown[code])
			push(static_cast<unsigned char>(code), false);
	}
}

void KeyQueue::pop(KeyboardIO &result)
{
	result.sequence = 0;
	result.key = KEY_NONE;
	if (m_count == 0)
		return;
	const Event &event = m_events[m_read];
	m_read = (m_read + 1) % CAPACITY;
	--m_count;
	result.key = event.key;
	result.sequence = event.sequence;
	// assignment, not a bit set: this starts the key state
	result.state = static_cast<UnsignedByte>(event.down ? KEY_STATE_DOWN : KEY_STATE_UP);
	result.status = KeyboardIO::STATUS_UNUSED;
}

}	// namespace SdlDevice
