/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMouseQueue.cpp -- see SdlMouseQueue.h.

#include "SdlDevice/GameClient/SdlMouseQueue.h"

#include <algorithm>
#include <cstdlib>

#include "Engine/InputQueue.h"

namespace SdlDevice
{

void MouseQueue::detectDoubleClick(MouseMessage &message)
{
	MouseKind doubleClick = MouseKind::None;
	switch (message.kind)
	{
	case MouseKind::LeftDown: doubleClick = MouseKind::LeftDoubleClick; break;
	case MouseKind::MiddleDown: doubleClick = MouseKind::MiddleDoubleClick; break;
	case MouseKind::RightDown: doubleClick = MouseKind::RightDoubleClick; break;
	default: return;
	}
	if (m_lastPress.kind == message.kind && message.time - m_lastPress.time <= m_doubleClickTime
		&& std::abs(message.x - m_lastPress.x) <= DOUBLE_CLICK_SLOP && std::abs(message.y - m_lastPress.y) <= DOUBLE_CLICK_SLOP)
	{
		message.kind = doubleClick;
		m_lastPress.kind = MouseKind::None;	// a third press is a single one again
		return;
	}
	m_lastPress = message;
}

// FALSE drops the message: the move reported for setting the cursor back.
bool MouseQueue::relocate(MouseMessage &message)
{
	switch (message.kind)
	{
	case MouseKind::Move:
	{
		const int dx = m_relative ? message.dx : message.x - m_anchorX;
		const int dy = m_relative ? message.dy : message.y - m_anchorY;
		if (dx == 0 && dy == 0)
			return false;
		m_dragX = std::clamp(m_dragX + dx, m_anchorX - m_halfWidth, m_anchorX + m_halfWidth);
		m_dragY = std::clamp(m_dragY + dy, m_anchorY - m_halfHeight, m_anchorY + m_halfHeight);
		if (!m_relative && m_warp)
			m_warp(m_anchorX, m_anchorY);
		break;
	}
	case MouseKind::Wheel:
	case MouseKind::HorizontalWheel:
		return true;
	default:
		break;
	}
	message.x = m_dragX;
	message.y = m_dragY;
	if (message.kind == MouseKind::RightUp)
	{
		endDrag();
		if (m_dragReleased)
			m_dragReleased();
	}
	return true;
}

void MouseQueue::startDrag(int anchorX, int anchorY, int halfWidth, int halfHeight, bool relative,
	std::function<void(int, int)> warp)
{
	m_dragging = true;
	m_relative = relative;
	m_anchorX = m_dragX = anchorX;
	m_anchorY = m_dragY = anchorY;
	m_halfWidth = halfWidth;
	m_halfHeight = halfHeight;
	m_warp = std::move(warp);
}

void MouseQueue::push(MouseMessage message)
{
	if (message.kind == MouseKind::None)
		return;
	detectDoubleClick(message);
	if (m_dragging && !relocate(message))
		return;

	// a move after an unread move with the same buttons replaces it
	if (m_count > 0)
	{
		MouseMessage &previous = m_messages[(m_read + m_count - 1) % CAPACITY];
		const unsigned int previousType = previous.kind == MouseKind::Move ? Engine::MOUSE_MOVE_MESSAGE : 0u;
		const unsigned int type = message.kind == MouseKind::Move ? Engine::MOUSE_MOVE_MESSAGE : 0u;
		if (Engine::replacesPreviousMouseEvent(previousType, previous.keys, type, message.keys))
		{
			previous = message;
			return;
		}
	}
	if (m_count >= CAPACITY)
		return;
	m_messages[(m_read + m_count) % CAPACITY] = message;
	++m_count;
}

bool MouseQueue::pop(MouseMessage &message)
{
	if (m_count == 0)
		return false;
	message = m_messages[m_read];
	m_read = (m_read + 1) % CAPACITY;
	--m_count;
	return true;
}

void MouseQueue::translate(const MouseMessage &message, UnsignedInt frame, MouseIO &result)
{
	result.leftState = result.middleState = result.rightState = MBS_Up;
	result.leftFrame = result.middleFrame = result.rightFrame = 0;
	result.wheelPos = 0;
	result.hWheelPos = 0;
	result.pos.x = message.x;
	result.pos.y = message.y;
	result.time = message.time;

	const Int stamp = static_cast<Int>(frame);
	switch (message.kind)
	{
	case MouseKind::LeftDown: result.leftState = MBS_Down; result.leftFrame = stamp; break;
	case MouseKind::LeftUp: result.leftFrame = stamp; break;
	case MouseKind::LeftDoubleClick: result.leftState = MBS_DoubleClick; result.leftFrame = stamp; break;
	case MouseKind::MiddleDown: result.middleState = MBS_Down; result.middleFrame = stamp; break;
	case MouseKind::MiddleUp: result.middleFrame = stamp; break;
	case MouseKind::MiddleDoubleClick: result.middleState = MBS_DoubleClick; result.middleFrame = stamp; break;
	case MouseKind::RightDown: result.rightState = MBS_Down; result.rightFrame = stamp; break;
	case MouseKind::RightUp: result.rightFrame = stamp; break;
	case MouseKind::RightDoubleClick: result.rightState = MBS_DoubleClick; result.rightFrame = stamp; break;
	case MouseKind::Wheel: result.wheelPos = message.delta; break;
	case MouseKind::HorizontalWheel: result.hWheelPos = message.delta; break;
	default: break;
	}
}

}	// namespace SdlDevice
