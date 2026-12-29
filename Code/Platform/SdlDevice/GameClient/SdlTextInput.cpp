/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlTextInput.cpp -- see SdlTextInput.h.

#include "PreRTS.h"

#include "SdlDevice/GameClient/SdlTextInput.h"

#include <SDL3/SDL.h>

#include <algorithm>

#include "Common/NameKeyGenerator.h"
#include "GameClient/Clipboard.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "SdlDevice/Common/SdlAppWindow.h"

extern Int IMECandidateWindowLineSpacing;

namespace
{
	const char CANDIDATE_FILE[] = "IMECandidateWindow.wnd";

	GameWindow *findCandidatePart( const char *name )
	{
		return TheWindowManager->winGetWindowFromId( nullptr, TheNameKeyGenerator->nameToKey( AsciiString( name ) ) );
	}

	bool isWithin( GameWindow *window, GameWindow *ancestor )
	{
		while( window != nullptr && window != ancestor )
			window = window->winGetParent();
		return window != nullptr;
	}
}

IMEManagerInterface *CreateIMEManagerInterface( void )
{
	return NEW SdlTextInput;
}

SdlTextInput::~SdlTextInput()
{
	if( candidateTextArea() != nullptr )
		TheWindowManager->winDestroy( m_candidateWindow );
}

void SdlTextInput::init( void )
{
	// Without a candidate window in the game data the input method has to show its own.
	if( !createCandidateWindow() )
		SDL_SetHint( SDL_HINT_IME_IMPLEMENTED_UI, "composition" );
}

// The window of the Windows IME manager: the same file and names.
bool SdlTextInput::createCandidateWindow( void )
{
	m_candidateWindow = TheWindowManager->winCreateFromScript( AsciiString( CANDIDATE_FILE ) );
	if( m_candidateWindow == nullptr )
		return false;
	m_candidateWindow->winSetStatus( WIN_STATUS_ABOVE );
	m_candidateWindow->winHide( TRUE );
	GameWindow *textArea = findCandidatePart( "IMECandidateWindow.wnd:TextArea" );
	if( textArea == nullptr || !isWithin( textArea, m_candidateWindow ) )
	{
		TheWindowManager->winDestroy( m_candidateWindow );
		m_candidateWindow = nullptr;
		return false;
	}
	// the draw callbacks read the list from here
	m_candidateWindow->winSetUserData( static_cast<IMEManagerInterface *>( this ) );
	textArea->winSetUserData( static_cast<IMEManagerInterface *>( this ) );
	// only one page is known, so there is nothing to scroll to
	for( const char *name : { "IMECandidateWindow.wnd:UpArrow", "IMECandidateWindow.wnd:DownArrow" } )
	{
		if( GameWindow *arrow = findCandidatePart( name ) )
			arrow->winHide( TRUE );
	}
	return true;
}

GameWindow *SdlTextInput::candidateTextArea( void ) const
{
	if( m_candidateWindow == nullptr || TheWindowManager == nullptr )
		return nullptr;
	GameWindow *textArea = findCandidatePart( "IMECandidateWindow.wnd:TextArea" );
	return textArea != nullptr && isWithin( textArea, m_candidateWindow ) ? textArea : nullptr;
}

void SdlTextInput::hideCandidateWindow( void )
{
	if( candidateTextArea() != nullptr && !m_candidateWindow->winIsHidden() )
	{
		TheWindowManager->winUnsetModal( m_candidateWindow );
		m_candidateWindow->winHide( TRUE );
	}
}

// Shows the candidates of the session: at the top right of the screen, as under Windows.
void SdlTextInput::updateCandidates( void )
{
	if( m_candidateRevision == m_session.candidateRevision() )
		return;
	m_candidateRevision = m_session.candidateRevision();
	m_candidates.clear();
	for( const std::wstring &candidate : m_session.candidates() )
		m_candidates.emplace_back( candidate.c_str() );

	if( m_candidates.empty() || TheDisplay == nullptr )
	{
		hideCandidateWindow();
		return;
	}
	GameWindow *textArea = candidateTextArea();
	if( textArea == nullptr )
	{
		if( !createCandidateWindow() )
			return;
		textArea = candidateTextArea();
	}

	const Int screenWidth = static_cast<Int>( TheDisplay->getWidth() );
	const Int screenHeight = static_cast<Int>( TheDisplay->getHeight() );
	Int width = 0;
	Int height = 0;
	Int areaWidth = 0;
	Int areaHeight = 0;
	m_candidateWindow->winGetSize( &width, &height );
	textArea->winGetSize( &areaWidth, &areaHeight );
	if( GameFont *font = textArea->winGetFont() )
	{
		const Int rows = static_cast<Int>( m_candidates.size() ) * ( font->height + IMECandidateWindowLineSpacing );
		const Int frame = height - areaHeight;
		const Int newHeight = std::max( 0, std::min( rows, screenHeight - frame ) );
		textArea->winSetSize( areaWidth, newHeight );
		m_candidateWindow->winSetSize( width, frame + newHeight );
	}

	m_candidateWindow->winSetPosition( std::max( 0, screenWidth - width ), 0 );
	if( m_candidateWindow->winIsHidden() )
	{
		m_candidateWindow->winHide( FALSE );
		m_candidateWindow->winBringToTop();
		TheWindowManager->winSetModal( m_candidateWindow );
	}
}

UnicodeString *SdlTextInput::getCandidate( Int index )
{
	if( index >= 0 && index < getCandidateCount() )
		return &m_candidates[ static_cast<std::size_t>( index ) ];
	return &UnicodeString::TheEmptyString;
}

// A field the window manager has hidden or destroyed loses the focus without being told, so the pointer
// is used only while it has the focus.
bool SdlTextInput::fieldHasFocus( void ) const
{
	return m_window != nullptr && TheWindowManager != nullptr && TheWindowManager->winGetFocus() == m_window;
}

// Tells the input method where the cursor is, following the scrolling of W3DTextEntry.cpp.
void SdlTextInput::placeInputArea( void )
{
	if( !BitTest( m_window->winGetStyle(), GWS_ENTRY_FIELD ) )
		return;
	const EntryData *e = static_cast<const EntryData *>( m_window->winGetUserData() );
	Int x = 0;
	Int y = 0;
	Int width = 0;
	Int height = 0;
	m_window->winGetScreenPosition( &x, &y );
	m_window->winGetSize( &width, &height );

	DisplayString *text = e->secretText ? e->sText : e->text;
	const Int textWidth = text->getWidth();
	const Int previewWidth = e->constructText->getTextLength() > 0 ? e->constructText->getWidth() : 0;
	Int cursor = textWidth + ( e->drawTextFromStart ? 5 : 2 );
	const Int half = width / 2;
	if( !e->drawTextFromStart && half > 0 && textWidth + previewWidth >= width )
		cursor -= ( ( textWidth + previewWidth ) / half - 1 ) * half;
	if( previewWidth > 0 )
		cursor += e->constructText->getWidth( m_session.cursor() );
	cursor = std::max( 0, std::min( cursor, width ) );

	const SDL_Rect field = { x, y, width, height };
	m_session.setArea( SdlDevice::appWindow().handle(), field, cursor, SdlDevice::appWindow().pixelDensity() );
}

void SdlTextInput::sync( void )
{
	const bool wanted = m_disabled == 0 && fieldHasFocus();
	SdlDevice::TextFieldKind kind = SdlDevice::TextFieldKind::Text;
	if( wanted && BitTest( m_window->winGetStyle(), GWS_ENTRY_FIELD ) )
	{
		const EntryData *e = static_cast<const EntryData *>( m_window->winGetUserData() );
		if( e->secretText )
			kind = SdlDevice::TextFieldKind::Password;
		else if( e->numericalOnly )
			kind = SdlDevice::TextFieldKind::Number;
	}
	m_session.setTarget( SdlDevice::appWindow().handle(), wanted ? m_window : nullptr, kind );
	updateCandidates();
	if( wanted )
		placeInputArea();
}

void SdlTextInput::attach( GameWindow *window )
{
	m_window = window;
	sync();
}

void SdlTextInput::detatch( void )
{
	m_window = nullptr;
	sync();
}

void SdlTextInput::enable( void )
{
	if( --m_disabled <= 0 )
		m_disabled = 0;
	sync();
}

void SdlTextInput::disable( void )
{
	m_disabled++;
	sync();
}

void SdlTextInput::editing( const char *text, int start, int length )
{
	m_session.edit( text, start, length );
}

void SdlTextInput::editingCandidates( const char *const *list, int count, int selected, bool horizontal )
{
	m_session.editCandidates( list, count, selected, horizontal );
	updateCandidates();
}

void SdlTextInput::abortComposition( void )
{
	m_session.abort( SdlDevice::appWindow().handle() );
	updateCandidates();
}

// The preview stays: a new one may have arrived before the committed text.
void SdlTextInput::deliver( WideChar character )
{
	m_delivering = true;
	TheWindowManager->winSendInputMsg( m_window, GWM_IME_CHAR, static_cast<WindowMsgData>( character ), 0 );
	m_delivering = false;
}

Bool SdlTextInput::serviceIMEMessage( void *, UnsignedInt message, UnsignedInt64 wParam, Int64 )
{
	if( message != SDL_TEXT_CHARACTER_MESSAGE || !fieldHasFocus() )
		return FALSE;
	const WideChar character = static_cast<WideChar>( wParam );

	if( character == 0x16 )	// Ctrl+V: the first line of the clipboard, as if typed
	{
		UnicodeString pasted;
		if( ClipboardGetText( pasted ) )
		{
			const UnicodeString line = ClipboardFirstLine( pasted );
			for( const WideChar *c = line.str(); *c != 0 && fieldHasFocus(); ++c )
				deliver( *c );
		}
		return TRUE;
	}

	if( character >= 32 || character == L'\r' )
	{
		deliver( character );
		return TRUE;
	}
	return FALSE;
}
