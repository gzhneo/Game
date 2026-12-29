/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlGameEngine.h -- the game engine on SDL: creates the device objects and feeds the window's events
// into the engine; the counterpart of Win32GameEngine and of the window procedure.

#pragma once

#ifndef SDLDEVICE_SDLGAMEENGINE_H
#define SDLDEVICE_SDLGAMEENGINE_H

#include "Common/GameEngine.h"
#include "SdlDevice/GameClient/SdlEvents.h"

class SdlGameEngine : public GameEngine, public SdlDevice::InputSink
{
public:
	SdlGameEngine();
	virtual ~SdlGameEngine() override = default;

	virtual void update( void ) override;
	virtual void serviceWindowsOS( void ) override;		///< processes the pending window events

	virtual void mouse( const SdlDevice::MouseMessage &message ) override;
	virtual void key( unsigned char dikCode, bool down ) override;
	virtual void character( std::uint32_t codePoint ) override;
	virtual void textEditing( const char *text, int start, int length ) override;
	virtual void textCandidates( const char *const *list, int count, int selected, bool horizontal ) override;
	virtual bool composing() const override;
	virtual bool holdsKeys() const override;
	virtual void focusChanged( bool focused ) override;
	virtual void closeRequested() override;
	virtual void keymapChanged() override;
	virtual void windowChanged() override;
	virtual void cursorRefresh() override;

protected:
	virtual GameLogic *createGameLogic( void ) override;
	virtual GameClient *createGameClient( void ) override;						// SdlGameEngineW3D.cpp
	virtual ModuleFactory *createModuleFactory( void ) override;
	virtual ThingFactory *createThingFactory( void ) override;
	virtual FunctionLexicon *createFunctionLexicon( void ) override;
	virtual LocalFileSystem *createLocalFileSystem( void ) override;
	virtual ArchiveFileSystem *createArchiveFileSystem( void ) override;
	virtual NetworkInterface *createNetwork( void );
	virtual Radar *createRadar( void ) override;
	virtual WebBrowser *createWebBrowser( void ) override;
	virtual AudioManager *createAudioManager( void ) override;
	virtual ParticleSystemManager *createParticleSystemManager( void ) override;	// SdlGameEngineW3D.cpp

private:
	/// Keeps the cursor inside the window while the game is active: always without a frame, else only
	/// with Controls.ConfineCursorInWindow.
	void updateCursorGrab( bool active );
	void fixWindowClientSize( void );

	SdlDevice::EventTranslator m_events;
};

#endif	// SDLDEVICE_SDLGAMEENGINE_H
