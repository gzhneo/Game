/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlTextInput.h -- typed text for the engine's text fields, with input methods. It takes the place of
// the IME manager: the field shows the preview, the candidate window of the game the candidates of a
// platform that reports them (else the input method shows its own window at the cursor).

#pragma once

#ifndef SDLDEVICE_SDLTEXTINPUT_H
#define SDLDEVICE_SDLTEXTINPUT_H

#include <vector>

#include "GameClient/IMEManager.h"
#include "SdlDevice/GameClient/SdlTextSession.h"

/// serviceIMEMessage: one typed character, wParam is the code point (the value of WM_CHAR).
constexpr UnsignedInt SDL_TEXT_CHARACTER_MESSAGE = 0x0102;

class SdlTextInput : public IMEManagerInterface
{
public:
	virtual ~SdlTextInput() override;

	virtual void init( void ) override;
	virtual void reset( void ) override {}
	virtual void update( void ) override {}

	virtual void attach( GameWindow *window ) override;
	virtual void detatch( void ) override;
	virtual void enable( void ) override;
	virtual void disable( void ) override;
	virtual Bool isEnabled( void ) override { return m_disabled == 0; }
	virtual Bool isAttachedTo( GameWindow *window ) override { return m_window == window; }
	virtual GameWindow *getWindow( void ) override { return m_window; }

	/// FALSE while committed characters are delivered: the field takes no input while composing.
	virtual Bool isComposing( void ) override { return !m_delivering && !m_session.composition().empty(); }
	virtual void getCompositionString( UnicodeString &string ) override { string.set( m_session.composition().c_str() ); }
	virtual Int getCompositionCursorPosition( void ) override { return m_session.cursor(); }
	virtual Int getIndexBase( void ) override { return 1; }
	virtual Int getCandidateCount( void ) override { return static_cast<Int>( m_candidates.size() ); }
	virtual UnicodeString *getCandidate( Int index ) override;
	virtual Int getSelectedCandidateIndex( void ) override { return m_session.selected(); }
	virtual Int getCandidatePageSize( void ) override { return getCandidateCount(); }	// one page is reported
	virtual Int getCandidatePageStart( void ) override { return 0; }

	virtual Bool serviceIMEMessage( void *windowsHandle, UnsignedInt message, UnsignedInt64 wParam, Int64 lParam ) override;
	virtual Int result( void ) override { return 0; }

	void editing( const char *text, int start, int length );
	void editingCandidates( const char *const *list, int count, int selected, bool horizontal );
	bool hasComposition( void ) const { return m_session.composing(); }
	bool holdsKeys( void ) const { return m_session.holdsKeys(); }
	/// Discards the preview, in the input method too.
	void abortComposition( void );
	/// Once per frame: SDL's text input follows the keyboard focus, the input method's windows the cursor.
	void sync( void );

private:
	bool fieldHasFocus( void ) const;
	void deliver( WideChar character );
	void placeInputArea( void );
	void updateCandidates( void );
	bool createCandidateWindow( void );
	/// nullptr once the window manager has destroyed it.
	GameWindow *candidateTextArea( void ) const;
	void hideCandidateWindow( void );

	SdlDevice::TextSession m_session;
	GameWindow *m_window = nullptr;
	GameWindow *m_candidateWindow = nullptr;
	std::vector<UnicodeString> m_candidates;
	unsigned int m_candidateRevision = 0;
	Int m_disabled = 0;
	bool m_delivering = false;
};

#endif	// SDLDEVICE_SDLTEXTINPUT_H
