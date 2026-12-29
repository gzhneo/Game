/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMouseQueue.h -- the mouse messages between the event loop and the logic tick: double clicks,
// merging of moves, dragging with the cursor held in place, and the translation to MouseIO. Behaves
// like the Windows mouse (Win32Mouse).

#pragma once

#ifndef SDLDEVICE_SDLMOUSEQUEUE_H
#define SDLDEVICE_SDLMOUSEQUEUE_H

#include <functional>

#include "GameClient/Mouse.h"
#include "SdlDevice/GameClient/SdlEvents.h"

namespace SdlDevice
{

class MouseQueue
{
public:
	static constexpr unsigned int CAPACITY = 256;
	/// Windows' default double click time and half of its double click rectangle.
	static constexpr unsigned int DOUBLE_CLICK_TIME_MS = 500;
	static constexpr int DOUBLE_CLICK_SLOP = 2;

	void setDoubleClickTime(unsigned int ms) { m_doubleClickTime = ms; }

	/// Adds a message; dropped if the queue is full.
	void push(MouseMessage message);
	bool pop(MouseMessage &message);

	/// Dragging: the reported position goes on from the anchor, up to half the client size away from
	/// it. With `relative` the moves carry differences (the cursor cannot move), else `warp` sets the
	/// cursor back after every move.
	void startDrag(int anchorX, int anchorY, int halfWidth, int halfHeight, bool relative,
		std::function<void(int, int)> warp);
	void endDrag() { m_dragging = false; }
	bool dragging() const { return m_dragging; }
	int anchorX() const { return m_anchorX; }
	int anchorY() const { return m_anchorY; }
	/// The release of the right button ends a drag; called then.
	void onDragReleased(std::function<void()> callback) { m_dragReleased = std::move(callback); }

	/// The engine's form of a message; `frame` is the client frame.
	static void translate(const MouseMessage &message, UnsignedInt frame, MouseIO &result);

private:
	void detectDoubleClick(MouseMessage &message);
	bool relocate(MouseMessage &message);

	MouseMessage m_messages[CAPACITY];
	unsigned int m_read = 0;
	unsigned int m_count = 0;

	unsigned int m_doubleClickTime = DOUBLE_CLICK_TIME_MS;
	MouseMessage m_lastPress;	///< kind None if the next press cannot be a double click

	bool m_dragging = false;
	bool m_relative = false;
	int m_anchorX = 0;
	int m_anchorY = 0;
	int m_dragX = 0;
	int m_dragY = 0;
	int m_halfWidth = 0;
	int m_halfHeight = 0;
	std::function<void(int, int)> m_warp;
	std::function<void()> m_dragReleased;
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLMOUSEQUEUE_H
