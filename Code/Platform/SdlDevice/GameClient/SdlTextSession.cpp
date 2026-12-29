/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlTextSession.cpp -- see SdlTextSession.h.

#include "SdlDevice/GameClient/SdlTextSession.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace SdlDevice
{

namespace
{
	static_assert(sizeof(wchar_t) == 4, "one wchar_t holds a code point");

	// Without control characters; at most `limit` code points.
	std::wstring decode(const char *utf8, std::size_t limit)
	{
		std::wstring text;
		while (utf8 != nullptr && *utf8 != 0 && text.size() < limit)
		{
			const Uint32 codePoint = SDL_StepUTF8(&utf8, nullptr);
			if (codePoint >= 32 && codePoint != 127)
				text.push_back(static_cast<wchar_t>(codePoint));
		}
		return text;
	}
}

void TextSession::clear()
{
	m_composition.clear();
	m_cursor = 0;
	if (!m_candidates.empty())
		++m_revision;
	m_candidates.clear();
	m_selected = -1;
	m_horizontal = false;
}

void TextSession::start(SDL_Window *window)
{
	const SDL_PropertiesID properties = SDL_CreateProperties();
	const SDL_TextInputType type = m_kind == TextFieldKind::Password ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN
		: m_kind == TextFieldKind::Number ? SDL_TEXTINPUT_TYPE_NUMBER : SDL_TEXTINPUT_TYPE_TEXT;
	SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_TYPE_NUMBER, type);
	SDL_SetNumberProperty(properties, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);
	SDL_SetBooleanProperty(properties, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
	SDL_SetBooleanProperty(properties, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
	SDL_StartTextInputWithProperties(window, properties);
	SDL_DestroyProperties(properties);
}

void TextSession::stop(SDL_Window *window)
{
	if (SDL_TextInputActive(window))
	{
		SDL_ClearComposition(window);
		SDL_StopTextInput(window);
		// what the input method sent for the discarded composition and nobody has read yet
		SDL_FlushEvent(SDL_EVENT_TEXT_EDITING);
		SDL_FlushEvent(SDL_EVENT_TEXT_EDITING_CANDIDATES);
	}
	clear();
}

void TextSession::setTarget(SDL_Window *window, const void *field, TextFieldKind kind)
{
	const bool changed = field != m_field || (field != nullptr && kind != m_kind);
	m_field = field;
	m_kind = kind;
	if (changed)
	{
		m_areaSet = false;
		if (window != nullptr)
			stop(window);
		else
			clear();
	}
	if (window != nullptr && m_field != nullptr && !SDL_TextInputActive(window))
		start(window);
	else if (window != nullptr && m_field == nullptr && SDL_TextInputActive(window))
		stop(window);
}

void TextSession::abort(SDL_Window *window)
{
	if (window == nullptr)
	{
		clear();
		return;
	}
	m_areaSet = false;
	stop(window);
	if (m_field != nullptr)
		start(window);
}

void TextSession::edit(const char *utf8, int start, int length)
{
	(void)length;	// the selected part is not drawn differently
	if (m_field == nullptr)
		return;
	m_composition = decode(utf8, MAX_COMPOSITION);
	const int size = static_cast<int>(m_composition.size());
	m_cursor = start < 0 ? size : std::min(start, size);
}

bool TextSession::holdsKeys() const
{
	// X11 filters what the input method takes: a key that arrives was declined, as when the preview is
	// left over from an input method that did not withdraw it.
	const char *driver = SDL_GetCurrentVideoDriver();
	return composing() && (driver == nullptr || std::strcmp(driver, "x11") != 0);
}

void TextSession::editCandidates(const char *const *list, int count, int selected, bool horizontal)
{
	if (m_field == nullptr)
		return;
	std::vector<std::wstring> candidates;
	for (int i = 0; list != nullptr && i < count && list[i] != nullptr; ++i)
		candidates.push_back(decode(list[i], MAX_COMPOSITION));
	const int size = static_cast<int>(candidates.size());
	const int index = selected >= 0 && selected < size ? selected : -1;
	if (candidates == m_candidates && index == m_selected && horizontal == m_horizontal)
		return;
	m_candidates.swap(candidates);
	m_selected = index;
	m_horizontal = size != 0 && horizontal;
	++m_revision;
}

void TextSession::setArea(SDL_Window *window, const SDL_Rect &pixels, int cursor, float pixelDensity)
{
	if (window == nullptr || m_field == nullptr)
		return;
	const float density = pixelDensity > 0.0f ? pixelDensity : 1.0f;
	const auto scaled = [density](int value) { return static_cast<int>(std::lround(static_cast<float>(value) / density)); };
	const SDL_Rect area = { scaled(pixels.x), scaled(pixels.y), scaled(pixels.w), scaled(pixels.h) };
	const int offset = scaled(cursor);
	if (m_areaSet && SDL_RectsEqual(&area, &m_area) && offset == m_areaCursor)
		return;
	m_area = area;
	m_areaCursor = offset;
	m_areaSet = true;
	SDL_SetTextInputArea(window, &area, offset);
}

}	// namespace SdlDevice
