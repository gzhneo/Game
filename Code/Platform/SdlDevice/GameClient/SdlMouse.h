/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMouse.h -- the engine's mouse on an SDL window; the counterpart of Win32Mouse.

#pragma once

#ifndef SDLDEVICE_SDLMOUSE_H
#define SDLDEVICE_SDLMOUSE_H

#include "GameClient/Mouse.h"
#include "SdlDevice/GameClient/SdlMouseQueue.h"

struct SDL_Cursor;

class SdlMouse : public Mouse
{
public:
	SdlMouse( void );
	virtual ~SdlMouse( void ) override;

	/// The mouse the event loop feeds; nullptr before one exists.
	static SdlMouse *current( void );
	/// Window client pixels to display pixels (a fullscreen image is scaled into the window); none
	/// until the renderer sets one.
	static void setWindowToRender( void (*hook)( int &x, int &y ) );

	virtual void init( void ) override;		///< init mouse, extend this functionality, do not replace
	virtual void reset( void ) override;
	virtual void update( void ) override;
	virtual void initCursorResources( void ) override;

	virtual void setCursor( MouseCursor cursor ) override;
	virtual void capture( void ) override {}				///< SDL captures while a button is held
	virtual void releaseCapture( void ) override {}

	virtual void setVisibility( Bool visible ) override;
	virtual void setDragScroll( Bool on ) override;

	void addMessage( const SdlDevice::MouseMessage &message );
	void lostFocus( Bool state ) { m_lostFocus = state; if( state ) setDragScroll( FALSE ); }

protected:
	virtual UnsignedByte getMouseEvent( MouseIO *result, Bool flush ) override;

	void endDrag( void );
	SDL_Cursor *loadCursor( const char *resourcePath, int pixels );

	SdlDevice::MouseQueue m_queue;
	SDL_Cursor *m_cursors[ NUM_MOUSE_CURSORS ][ MAX_2D_CURSOR_DIRECTIONS ];
	Int m_directionFrame;		///< current frame of directional cursors (0 points up)
	Bool m_lostFocus;			///< no cursor changes without focus
	Bool m_dragWasVisible;
	Bool m_dragRelative;
};

#endif	// SDLDEVICE_SDLMOUSE_H
