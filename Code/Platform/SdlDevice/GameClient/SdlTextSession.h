/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlTextSession.h -- SDL's text input for the text field that has the keyboard: when it runs, what the
// input method is composing and which candidates it offers. Needs no engine header.

#pragma once

#ifndef SDLDEVICE_SDLTEXTSESSION_H
#define SDLDEVICE_SDLTEXTSESSION_H

#include <cstddef>
#include <string>
#include <vector>

#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_video.h>

namespace SdlDevice
{

/// What the field takes; told to the input method, which may refuse to compose in a password field.
enum class TextFieldKind { Text, Number, Password };

class TextSession
{
public:
	/// Characters of the preview, as the composition buffer of the Windows IME manager holds.
	static constexpr std::size_t MAX_COMPOSITION = 2048;

	/// The field that takes the characters, nullptr for none. SDL's text input runs only with a field;
	/// another field discards the composition.
	void setTarget(SDL_Window *window, const void *field, TextFieldKind kind);
	/// Discards the composition, in the input method too; the text input goes on for the same field.
	void abort(SDL_Window *window);

	/// SDL_EVENT_TEXT_EDITING: UTF-8 text, cursor and selection length in code points (-1: unknown).
	void edit(const char *utf8, int start, int length);
	/// SDL_EVENT_TEXT_EDITING_CANDIDATES: one page of the list; count 0 ends it.
	void editCandidates(const char *const *list, int count, int selected, bool horizontal);

	/// There is a preview or a candidate list.
	bool composing() const { return !m_composition.empty() || !m_candidates.empty(); }
	/// The game has to drop the typing keys: the input method takes them, but SDL reports them too.
	bool holdsKeys() const;
	const std::wstring &composition() const { return m_composition; }
	/// Position of the cursor in composition().
	int cursor() const { return m_cursor; }

	const std::vector<std::wstring> &candidates() const { return m_candidates; }
	/// Index into candidates(), -1 if none is selected.
	int selected() const { return m_selected; }
	bool horizontal() const { return m_horizontal; }
	/// Counts changes of the candidate list.
	unsigned int candidateRevision() const { return m_revision; }

	/// Where the text is typed, in client pixels: the field and the cursor's offset from its left edge.
	/// The input method puts its own windows there.
	void setArea(SDL_Window *window, const SDL_Rect &pixels, int cursor, float pixelDensity);

private:
	void clear();
	void start(SDL_Window *window);
	void stop(SDL_Window *window);

	const void *m_field = nullptr;
	TextFieldKind m_kind = TextFieldKind::Text;
	std::wstring m_composition;
	int m_cursor = 0;
	std::vector<std::wstring> m_candidates;
	int m_selected = -1;
	bool m_horizontal = false;
	unsigned int m_revision = 0;
	SDL_Rect m_area = {};
	int m_areaCursor = 0;
	bool m_areaSet = false;
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLTEXTSESSION_H
