/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMouse.cpp -- see SdlMouse.h.

#include "PreRTS.h"

#include "SdlDevice/GameClient/SdlMouse.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "Common/ArchiveFileSystem.h"
#include "Common/file.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "Common/UserSettings.h"
#include "GameClient/GameClient.h"
#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/GameClient/SdlCursorFile.h"
#include "Win32Device/GameClient/RealInputFilter.h"
#include "formatinto.h"

namespace
{
	SdlMouse *s_current = nullptr;
	void (*s_windowToRender)( int &x, int &y ) = nullptr;

	// Cursor size: Controls.CursorScale in percent, 0 by the display scaling (the .ani files are
	// 32 pixels; up to 150 % they stay at that size, above they grow with it). 0: unscaled.
	int cursorPixels( void )
	{
		Int percent = atoi( UserSettings::get( "Controls.CursorScale" ).str() );
		if( percent <= 0 )
		{
			const unsigned int dpi = SdlDevice::appWindow().dpi();
			percent = dpi <= 144 ? 100 : static_cast<Int>( dpi * 100 / 96 );
		}
		return percent == 100 ? 0 : 32 * percent / 100;
	}

	std::vector<char> readAll( File *file )
	{
		std::vector<char> data;
		if( file == nullptr )
			return data;
		const Int size = file->size();
		if( size > 0 && size < 16 * 1024 * 1024 )
		{
			data.resize( static_cast<size_t>( size ) );
			if( file->read( data.data(), size ) != size )
				data.clear();
		}
		file->close();
		return data;
	}
}

SdlMouse *SdlMouse::current( void )
{
	return s_current;
}

void SdlMouse::setWindowToRender( void (*hook)( int &x, int &y ) )
{
	s_windowToRender = hook;
}

SdlMouse::SdlMouse( void )
{
	for( Int i = 0; i < NUM_MOUSE_CURSORS; i++ )
		for( Int j = 0; j < MAX_2D_CURSOR_DIRECTIONS; j++ )
			m_cursors[ i ][ j ] = nullptr;
	m_directionFrame = 0;
	m_lostFocus = FALSE;
	m_dragWasVisible = TRUE;
	m_dragRelative = FALSE;
	m_queue.onDragReleased( [this] { endDrag(); } );
	s_current = this;
}

SdlMouse::~SdlMouse( void )
{
	for( Int i = 0; i < NUM_MOUSE_CURSORS; i++ )
		for( Int j = 0; j < MAX_2D_CURSOR_DIRECTIONS; j++ )
			if( m_cursors[ i ][ j ] != nullptr )
				SDL_DestroyCursor( m_cursors[ i ][ j ] );
	if( s_current == this )
		s_current = nullptr;
}

void SdlMouse::init( void )
{
	Mouse::init();
	// moves report the cursor position, not differences
	m_inputMovesAbsolute = TRUE;
}

void SdlMouse::reset( void )
{
	Mouse::reset();
}

void SdlMouse::update( void )
{
	Mouse::update();
}

void SdlMouse::addMessage( const SdlDevice::MouseMessage &message )
{
	// Image comparison runs ignore the real mouse (see Engine/InputQueue.h).
	if( TheGlobalData && !::Engine::acceptsRealMouse( realInputFilter() ) )
		return;
	m_queue.push( message );
}

UnsignedByte SdlMouse::getMouseEvent( MouseIO *result, Bool /*flush*/ )
{
	SdlDevice::MouseMessage message;
	if( !m_queue.pop( message ) )
		return MOUSE_NONE;

	// without a client (GUI editor) frame 1, so that the event registers
	SdlDevice::MouseQueue::translate( message, TheGameClient ? TheGameClient->getFrame() : 1, *result );
	if( s_windowToRender != nullptr )
	{
		int x = result->pos.x;
		int y = result->pos.y;
		s_windowToRender( x, y );
		result->pos.x = x;
		result->pos.y = y;
	}
	return MOUSE_OK;
}

// Dragging with the right button: the cursor is hidden and put back where the drag began after every
// move (or held in relative mode where the window system does not let it be moved); the events report
// a position that goes on from there.
void SdlMouse::setDragScroll( Bool on )
{
	if( on == m_dragScroll )
		return;
	if( !on )
	{
		endDrag();
		return;
	}
	SdlDevice::Window &window = SdlDevice::appWindow();
	if( m_lostFocus || window.handle() == nullptr || UserSettings::get( "Controls.HideCursorWhileDragging" ).compareNoCase( "no" ) == 0 )
		return;
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
	if( !window.mousePosition( x, y ) || !window.clientSize( width, height ) )
		return;
	m_dragRelative = !window.canWarpMouse();
	if( m_dragRelative && !window.setRelativeMouse( true ) )
		return;
	m_dragWasVisible = m_visible;
	m_queue.startDrag( x, y, width / 2, height / 2, m_dragRelative != FALSE,
		[&window]( int anchorX, int anchorY ) { window.warpMouse( anchorX, anchorY ); } );
	Mouse::setDragScroll( TRUE );
	setVisibility( FALSE );
}

void SdlMouse::endDrag( void )
{
	if( !m_dragScroll )
		return;
	Mouse::setDragScroll( FALSE );
	m_queue.endDrag();
	SdlDevice::Window &window = SdlDevice::appWindow();
	if( m_dragRelative )
		window.setRelativeMouse( false );
	window.warpMouse( m_queue.anchorX(), m_queue.anchorY() );
	setVisibility( m_dragWasVisible );
}

void SdlMouse::setVisibility( Bool visible )
{
	Mouse::setVisibility( visible );
	SdlMouse::setCursor( getMouseCursor() );
}

SDL_Cursor *SdlMouse::loadCursor( const char *resourcePath, int pixels )
{
	std::vector<char> data;
	// A mod's cursor comes first, also from its archives.
	AsciiString modDiskPath;
	if( TheArchiveFileSystem != nullptr && TheArchiveFileSystem->isModFile( AsciiString( resourcePath ), &modDiskPath ) )
	{
		data = readAll( modDiskPath.isNotEmpty()
			? TheLocalFileSystem->openFile( modDiskPath.str(), File::READ | File::BINARY )
			: TheArchiveFileSystem->openModFile( resourcePath ) );
		std::vector<SdlDevice::CursorFrame> frames;
		SDL_Cursor *cursor = SdlDevice::parseCursorFile( data.data(), data.size(), pixels > 0 ? pixels : 32, frames )
			? SdlDevice::createCursor( frames, pixels ) : nullptr;
		char line[512];
		WWFormat::Into( line, "MOD cursor {} {}", resourcePath, cursor != nullptr ? "loaded" : "not loadable" );
		line[sizeof( line ) - 1] = 0;
		GameEngine_RunnerLog( line );
		if( cursor != nullptr )
			return cursor;
	}

	data = readAll( TheLocalFileSystem->openFile( resourcePath, File::READ | File::BINARY ) );
	std::vector<SdlDevice::CursorFrame> frames;
	if( !SdlDevice::parseCursorFile( data.data(), data.size(), pixels > 0 ? pixels : 32, frames ) )
		return nullptr;
	return SdlDevice::createCursor( frames, pixels );
}

void SdlMouse::initCursorResources( void )
{
	// without video (no window) there is no cursor to set
	if( !SDL_WasInit( SDL_INIT_VIDEO ) )
		return;
	const int pixels = cursorPixels();
	for( Int cursor = FIRST_CURSOR; cursor < NUM_MOUSE_CURSORS; cursor++ )
	{
		for( Int direction = 0; direction < m_cursorInfo[cursor].numDirections; direction++ )
		{
			if( m_cursors[cursor][direction] != nullptr || m_cursorInfo[cursor].textureName.isEmpty() )
				continue;
			char resourcePath[256];
			if( m_cursorInfo[cursor].numDirections > 1 )
				WWFormat::Into( resourcePath, "data\\cursors\\{}{:d}.ANI", m_cursorInfo[cursor].textureName.str(), direction );
			else
				WWFormat::Into( resourcePath, "data\\cursors\\{}.ANI", m_cursorInfo[cursor].textureName.str() );
			m_cursors[cursor][direction] = loadCursor( resourcePath, pixels );
			DEBUG_ASSERTCRASH( m_cursors[cursor][direction], ( "MissingCursor %s\n", resourcePath ) );
		}
	}
}

void SdlMouse::setCursor( MouseCursor cursor )
{
	Mouse::setCursor( cursor );
	if( m_lostFocus )
		return;	// leave the cursor alone without focus

	SDL_Cursor *image = ( cursor == NONE || !m_visible || m_dragScroll ) ? nullptr : m_cursors[cursor][m_directionFrame];
	if( SDL_WasInit( SDL_INIT_VIDEO ) )
	{
		if( image != nullptr )
		{
			SDL_SetCursor( image );
			SDL_ShowCursor();
		}
		else
			SDL_HideCursor();
	}
	m_currentCursor = cursor;
}
