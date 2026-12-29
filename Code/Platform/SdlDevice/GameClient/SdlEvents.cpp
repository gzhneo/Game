/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlEvents.cpp -- see SdlEvents.h.

#include "SdlDevice/GameClient/SdlEvents.h"

#include <SDL3/SDL.h>

#include <cmath>

#include "Lib/GzhSystem.h"
#include "SdlDevice/Common/SdlWindow.h"

namespace SdlDevice
{

namespace
{
	// SDL names physical keys by USB usage; the engine uses the DirectInput codes (PC set 1, extended
	// keys with 0x80).
	struct KeyPair
	{
		SDL_Scancode scancode;
		unsigned char dik;
	};

	const KeyPair s_keys[] =
	{
		{ SDL_SCANCODE_ESCAPE, 0x01 }, { SDL_SCANCODE_1, 0x02 }, { SDL_SCANCODE_2, 0x03 }, { SDL_SCANCODE_3, 0x04 },
		{ SDL_SCANCODE_4, 0x05 }, { SDL_SCANCODE_5, 0x06 }, { SDL_SCANCODE_6, 0x07 }, { SDL_SCANCODE_7, 0x08 },
		{ SDL_SCANCODE_8, 0x09 }, { SDL_SCANCODE_9, 0x0A }, { SDL_SCANCODE_0, 0x0B }, { SDL_SCANCODE_MINUS, 0x0C },
		{ SDL_SCANCODE_EQUALS, 0x0D }, { SDL_SCANCODE_BACKSPACE, 0x0E }, { SDL_SCANCODE_TAB, 0x0F },
		{ SDL_SCANCODE_Q, 0x10 }, { SDL_SCANCODE_W, 0x11 }, { SDL_SCANCODE_E, 0x12 }, { SDL_SCANCODE_R, 0x13 },
		{ SDL_SCANCODE_T, 0x14 }, { SDL_SCANCODE_Y, 0x15 }, { SDL_SCANCODE_U, 0x16 }, { SDL_SCANCODE_I, 0x17 },
		{ SDL_SCANCODE_O, 0x18 }, { SDL_SCANCODE_P, 0x19 }, { SDL_SCANCODE_LEFTBRACKET, 0x1A },
		{ SDL_SCANCODE_RIGHTBRACKET, 0x1B }, { SDL_SCANCODE_RETURN, 0x1C }, { SDL_SCANCODE_LCTRL, 0x1D },
		{ SDL_SCANCODE_A, 0x1E }, { SDL_SCANCODE_S, 0x1F }, { SDL_SCANCODE_D, 0x20 }, { SDL_SCANCODE_F, 0x21 },
		{ SDL_SCANCODE_G, 0x22 }, { SDL_SCANCODE_H, 0x23 }, { SDL_SCANCODE_J, 0x24 }, { SDL_SCANCODE_K, 0x25 },
		{ SDL_SCANCODE_L, 0x26 }, { SDL_SCANCODE_SEMICOLON, 0x27 }, { SDL_SCANCODE_APOSTROPHE, 0x28 },
		{ SDL_SCANCODE_GRAVE, 0x29 }, { SDL_SCANCODE_LSHIFT, 0x2A }, { SDL_SCANCODE_BACKSLASH, 0x2B },
		{ SDL_SCANCODE_NONUSHASH, 0x2B },	// the same key on ISO keyboards
		{ SDL_SCANCODE_Z, 0x2C }, { SDL_SCANCODE_X, 0x2D }, { SDL_SCANCODE_C, 0x2E }, { SDL_SCANCODE_V, 0x2F },
		{ SDL_SCANCODE_B, 0x30 }, { SDL_SCANCODE_N, 0x31 }, { SDL_SCANCODE_M, 0x32 }, { SDL_SCANCODE_COMMA, 0x33 },
		{ SDL_SCANCODE_PERIOD, 0x34 }, { SDL_SCANCODE_SLASH, 0x35 }, { SDL_SCANCODE_RSHIFT, 0x36 },
		{ SDL_SCANCODE_KP_MULTIPLY, 0x37 }, { SDL_SCANCODE_LALT, 0x38 }, { SDL_SCANCODE_SPACE, 0x39 },
		{ SDL_SCANCODE_CAPSLOCK, 0x3A }, { SDL_SCANCODE_F1, 0x3B }, { SDL_SCANCODE_F2, 0x3C }, { SDL_SCANCODE_F3, 0x3D },
		{ SDL_SCANCODE_F4, 0x3E }, { SDL_SCANCODE_F5, 0x3F }, { SDL_SCANCODE_F6, 0x40 }, { SDL_SCANCODE_F7, 0x41 },
		{ SDL_SCANCODE_F8, 0x42 }, { SDL_SCANCODE_F9, 0x43 }, { SDL_SCANCODE_F10, 0x44 },
		{ SDL_SCANCODE_NUMLOCKCLEAR, 0x45 }, { SDL_SCANCODE_SCROLLLOCK, 0x46 }, { SDL_SCANCODE_KP_7, 0x47 },
		{ SDL_SCANCODE_KP_8, 0x48 }, { SDL_SCANCODE_KP_9, 0x49 }, { SDL_SCANCODE_KP_MINUS, 0x4A },
		{ SDL_SCANCODE_KP_4, 0x4B }, { SDL_SCANCODE_KP_5, 0x4C }, { SDL_SCANCODE_KP_6, 0x4D },
		{ SDL_SCANCODE_KP_PLUS, 0x4E }, { SDL_SCANCODE_KP_1, 0x4F }, { SDL_SCANCODE_KP_2, 0x50 },
		{ SDL_SCANCODE_KP_3, 0x51 }, { SDL_SCANCODE_KP_0, 0x52 }, { SDL_SCANCODE_KP_PERIOD, 0x53 },
		{ SDL_SCANCODE_NONUSBACKSLASH, 0x56 }, { SDL_SCANCODE_F11, 0x57 }, { SDL_SCANCODE_F12, 0x58 },
		{ SDL_SCANCODE_INTERNATIONAL2, 0x70 }, { SDL_SCANCODE_INTERNATIONAL4, 0x79 },
		{ SDL_SCANCODE_INTERNATIONAL5, 0x7B }, { SDL_SCANCODE_INTERNATIONAL3, 0x7D },
		{ SDL_SCANCODE_KP_ENTER, 0x9C }, { SDL_SCANCODE_RCTRL, 0x9D }, { SDL_SCANCODE_KP_DIVIDE, 0xB5 },
		{ SDL_SCANCODE_PRINTSCREEN, 0xB7 }, { SDL_SCANCODE_RALT, 0xB8 }, { SDL_SCANCODE_PAUSE, 0xC5 },
		{ SDL_SCANCODE_HOME, 0xC7 }, { SDL_SCANCODE_UP, 0xC8 }, { SDL_SCANCODE_PAGEUP, 0xC9 },
		{ SDL_SCANCODE_LEFT, 0xCB }, { SDL_SCANCODE_RIGHT, 0xCD }, { SDL_SCANCODE_END, 0xCF },
		{ SDL_SCANCODE_DOWN, 0xD0 }, { SDL_SCANCODE_PAGEDOWN, 0xD1 }, { SDL_SCANCODE_INSERT, 0xD2 },
		{ SDL_SCANCODE_DELETE, 0xD3 }, { SDL_SCANCODE_LGUI, 0xDB }, { SDL_SCANCODE_RGUI, 0xDC },
		{ SDL_SCANCODE_APPLICATION, 0xDD },
	};

	const int WHEEL_NOTCH = 120;

	bool isModifier(SDL_Scancode scancode)
	{
		return (scancode >= SDL_SCANCODE_LCTRL && scancode <= SDL_SCANCODE_RGUI)
			|| scancode == SDL_SCANCODE_MODE || scancode == SDL_SCANCODE_CAPSLOCK;
	}
}

unsigned char dikFromScancode(SDL_Scancode scancode)
{
	for (const KeyPair &pair : s_keys)
	{
		if (pair.scancode == scancode)
			return pair.dik;
	}
	return 0;
}

SDL_Scancode scancodeFromDik(unsigned char dikCode)
{
	for (const KeyPair &pair : s_keys)
	{
		if (pair.dik == dikCode)
			return pair.scancode;
	}
	return SDL_SCANCODE_UNKNOWN;
}

std::uint32_t inputTime()
{
	return static_cast<std::uint32_t>(timeGetTime());
}

void EventTranslator::reset()
{
	m_buttons = 0;
	m_modifiers = 0;
	m_wheelRemainder[0] = m_wheelRemainder[1] = 0.0f;
}

void EventTranslator::pump(InputSink &sink)
{
	SDL_Event event;
	while (SDL_PollEvent(&event))
		process(event, sink);
}

// Client position in pixels; FALSE outside of the client area.
bool EventTranslator::position(float x, float y, MouseMessage &message) const
{
	const float density = m_window.pixelDensity();
	message.x = static_cast<int>(std::floor(x * density));
	message.y = static_cast<int>(std::floor(y * density));
	int width = 0;
	int height = 0;
	if (!m_window.clientSize(width, height))
		return true;
	return message.x >= 0 && message.y >= 0 && message.x <= width && message.y <= height;
}

// The time the event happened, moved onto the engine's clock.
std::uint32_t EventTranslator::timeOf(Uint64 timestamp) const
{
	const Uint64 now = SDL_GetTicksNS();
	const Uint64 age = timestamp != 0 && timestamp < now ? (now - timestamp) / SDL_NS_PER_MS : 0;
	return inputTime() - static_cast<std::uint32_t>(age);
}

unsigned int EventTranslator::mouseKeys() const
{
	unsigned int keys = m_buttons;
	if ((m_modifiers & SDL_KMOD_SHIFT) != 0)
		keys |= MOUSE_KEY_SHIFT;
	if ((m_modifiers & SDL_KMOD_CTRL) != 0)
		keys |= MOUSE_KEY_CONTROL;
	return keys;
}

void EventTranslator::keyEvent(const SDL_KeyboardEvent &event, InputSink &sink)
{
	m_modifiers = event.mod;
	const bool down = event.down;
	// Some input methods pass on the keys they take (Enter, Esc, arrows, digits, ...): none of them may
	// act in the game. Releases pass, so that no key stays held.
	if (down && sink.holdsKeys() && !isModifier(event.scancode))
		return;
	const unsigned char dik = dikFromScancode(event.scancode);
	// The engine repeats held keys itself.
	if (dik != 0 && !(down && event.repeat))
		sink.key(dik, down);

	// Enter and Ctrl+V are characters on Windows (WM_CHAR, repeating) but no text input in SDL.
	if (!down)
		return;
	const bool control = (event.mod & SDL_KMOD_CTRL) != 0;
	const bool alt = (event.mod & SDL_KMOD_ALT) != 0;
	if ((event.scancode == SDL_SCANCODE_RETURN || event.scancode == SDL_SCANCODE_KP_ENTER) && !control && !alt)
		sink.character('\r');
	else if (event.key == SDLK_V && control && !alt)
		sink.character(0x16);
}

void EventTranslator::process(const SDL_Event &event, InputSink &sink)
{
	switch (event.type)
	{
	case SDL_EVENT_KEY_DOWN:
	case SDL_EVENT_KEY_UP:
		keyEvent(event.key, sink);
		break;

	case SDL_EVENT_TEXT_INPUT:
	{
		const char *text = event.text.text;
		// Shortcuts type nothing: Ctrl or the left Alt held. AltGr is not one of them. Text of an input
		// method is not filtered: it may take the release of the modifier that switched it on.
		if (text != nullptr && static_cast<unsigned char>(text[0]) < 0x80 && text[0] != 0 && text[1] == 0 && !sink.composing()
			&& (m_modifiers & (SDL_KMOD_CTRL | SDL_KMOD_LALT)) != 0 && (m_modifiers & SDL_KMOD_MODE) == 0)
			break;
		while (text != nullptr && *text != 0)
		{
			const Uint32 codePoint = SDL_StepUTF8(&text, nullptr);
			if (codePoint >= 32 && codePoint != 127 && codePoint != SDL_INVALID_UNICODE_CODEPOINT)
				sink.character(codePoint);
		}
		break;
	}

	case SDL_EVENT_TEXT_EDITING:
		sink.textEditing(event.edit.text, event.edit.start, event.edit.length);
		break;

	case SDL_EVENT_TEXT_EDITING_CANDIDATES:
		sink.textCandidates(event.edit_candidates.candidates, event.edit_candidates.num_candidates,
			event.edit_candidates.selected_candidate, event.edit_candidates.horizontal);
		break;

	case SDL_EVENT_MOUSE_MOTION:
	{
		MouseMessage message;
		message.kind = MouseKind::Move;
		message.keys = mouseKeys();
		message.time = timeOf(event.motion.timestamp);
		message.dx = static_cast<int>(std::lround(event.motion.xrel * m_window.pixelDensity()));
		message.dy = static_cast<int>(std::lround(event.motion.yrel * m_window.pixelDensity()));
		if (position(event.motion.x, event.motion.y, message))
			sink.mouse(message);
		break;
	}

	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	case SDL_EVENT_MOUSE_BUTTON_UP:
	{
		const bool down = event.button.down;
		MouseMessage message;
		unsigned int bit = 0;
		switch (event.button.button)
		{
		case SDL_BUTTON_LEFT:
			message.kind = down ? MouseKind::LeftDown : MouseKind::LeftUp;
			bit = MOUSE_KEY_LEFT;
			break;
		case SDL_BUTTON_MIDDLE:
			message.kind = down ? MouseKind::MiddleDown : MouseKind::MiddleUp;
			bit = MOUSE_KEY_MIDDLE;
			break;
		case SDL_BUTTON_RIGHT:
			message.kind = down ? MouseKind::RightDown : MouseKind::RightUp;
			bit = MOUSE_KEY_RIGHT;
			break;
		default:
			return;
		}
		m_buttons = down ? m_buttons | bit : m_buttons & ~bit;
		message.keys = mouseKeys();
		message.time = timeOf(event.button.timestamp);
		// buttons are delivered outside of the window too: a drag may end there
		position(event.button.x, event.button.y, message);
		sink.mouse(message);
		break;
	}

	case SDL_EVENT_MOUSE_WHEEL:
	{
		MouseMessage message;
		message.keys = mouseKeys();
		message.time = timeOf(event.wheel.timestamp);
		if (!position(event.wheel.mouse_x, event.wheel.mouse_y, message))
			break;
		const float amount[2] = { event.wheel.y, event.wheel.x };
		for (int axis = 0; axis < 2; ++axis)
		{
			const float total = m_wheelRemainder[axis] + amount[axis] * WHEEL_NOTCH;
			const int delta = static_cast<int>(total);
			m_wheelRemainder[axis] = total - static_cast<float>(delta);
			if (delta == 0)
				continue;
			message.kind = axis == 0 ? MouseKind::Wheel : MouseKind::HorizontalWheel;
			message.delta = delta;
			sink.mouse(message);
		}
		break;
	}

	case SDL_EVENT_WINDOW_FOCUS_GAINED:
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		// releases that happen elsewhere are not reported
		reset();
		if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED)
			m_modifiers = SDL_GetModState();
		sink.focusChanged(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
		break;

	case SDL_EVENT_QUIT:
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		sink.closeRequested();
		break;

	case SDL_EVENT_KEYMAP_CHANGED:
		sink.keymapChanged();
		break;

	case SDL_EVENT_WINDOW_MOVED:
	case SDL_EVENT_WINDOW_RESIZED:
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
	case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
	case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
		sink.windowChanged();
		break;

	case SDL_EVENT_WINDOW_MOUSE_ENTER:
	case SDL_EVENT_WINDOW_EXPOSED:
		sink.cursorRefresh();
		break;

	default:
		break;
	}
}

}	// namespace SdlDevice
