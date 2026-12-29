/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlEvents.h -- turns SDL events into the input the engine knows: mouse messages, DIK key codes,
// typed characters as code points, the input method's composition, focus and quit. Needs no engine
// header.

#pragma once

#ifndef SDLDEVICE_SDLEVENTS_H
#define SDLDEVICE_SDLEVENTS_H

#include <cstdint>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_scancode.h>

namespace SdlDevice
{

class Window;

enum class MouseKind
{
	None,
	Move,
	LeftDown, LeftUp, LeftDoubleClick,
	MiddleDown, MiddleUp, MiddleDoubleClick,
	RightDown, RightUp, RightDoubleClick,
	Wheel, HorizontalWheel
};

/// Bits of MouseMessage::keys: the buttons and modifier keys held.
enum : unsigned int
{
	MOUSE_KEY_LEFT = 0x01, MOUSE_KEY_RIGHT = 0x02, MOUSE_KEY_SHIFT = 0x04, MOUSE_KEY_CONTROL = 0x08,
	MOUSE_KEY_MIDDLE = 0x10
};

struct MouseMessage
{
	MouseKind kind = MouseKind::None;
	int x = 0;				///< client pixels
	int y = 0;
	int dx = 0;				///< moves: difference to the last move; the only motion in relative mode
	int dy = 0;
	int delta = 0;			///< wheels: 120 per notch, up and right positive
	unsigned int keys = 0;
	std::uint32_t time = 0;	///< milliseconds, clock of inputTime()
};

/// What the events are delivered to.
class InputSink
{
public:
	virtual ~InputSink() = default;
	virtual void mouse(const MouseMessage &message) { (void)message; }
	virtual void key(unsigned char dikCode, bool down) { (void)dikCode; (void)down; }
	virtual void character(std::uint32_t codePoint) { (void)codePoint; }
	/// The input method's preview: UTF-8, cursor and selection length in code points (-1: unknown).
	virtual void textEditing(const char *text, int start, int length) { (void)text; (void)start; (void)length; }
	/// The input method's candidates; count 0 ends the list.
	virtual void textCandidates(const char *const *list, int count, int selected, bool horizontal)
	{
		(void)list;
		(void)count;
		(void)selected;
		(void)horizontal;
	}
	/// A preview or candidate list is open.
	virtual bool composing() const { return false; }
	/// The input method takes the typing keys, and they still arrive here.
	virtual bool holdsKeys() const { return composing(); }
	virtual void focusChanged(bool focused) { (void)focused; }
	virtual void closeRequested() {}
	virtual void keymapChanged() {}
	/// The window was moved, resized or shown on another display.
	virtual void windowChanged() {}
	/// The cursor entered the window or the window was exposed: set the cursor shape again.
	virtual void cursorRefresh() {}
};

/// The engine's key code (DIK value, see KeyDefs.h) of a physical key; 0 if the game has none.
unsigned char dikFromScancode(SDL_Scancode scancode);
/// The physical key of an engine key code; SDL_SCANCODE_UNKNOWN if there is none.
SDL_Scancode scancodeFromDik(unsigned char dikCode);

/// Milliseconds on the clock of the engine's input times (timeGetTime).
std::uint32_t inputTime();

class EventTranslator
{
public:
	/// `window` gives the client size and pixel density; it may have no SDL window.
	explicit EventTranslator(const Window &window) : m_window(window) {}

	void process(const SDL_Event &event, InputSink &sink);
	/// Processes all pending events.
	void pump(InputSink &sink);
	/// Forgets held modifier keys and wheel fractions (focus changes).
	void reset();

private:
	bool position(float x, float y, MouseMessage &message) const;
	std::uint32_t timeOf(Uint64 timestamp) const;
	unsigned int mouseKeys() const;
	void keyEvent(const SDL_KeyboardEvent &event, InputSink &sink);

	const Window &m_window;
	unsigned int m_buttons = 0;
	unsigned int m_modifiers = 0;	///< SDL_Keymod of the last key event
	float m_wheelRemainder[2] = {};
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLEVENTS_H
