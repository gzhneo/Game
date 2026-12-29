/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlGameEngine.cpp -- see SdlGameEngine.h.

#include "PreRTS.h"

#include "SdlDevice/Common/SdlGameEngine.h"

#include <SDL3/SDL.h>

#include "Common/GameAudio.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/UserSettings.h"
#include "GameClient/Display.h"
#include "GameClient/IMEManager.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Mouse.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameLobbyCallbacks.h"
#include "GameNetwork/NetworkInterface.h"
#if defined(GZH_NULL_MEDIA)
#include "NullMedia/NullAudioManager.h"
#else
#include "XAudio2Device/XAudio2AudioManager.h"
#endif
#include "PosixDevice/Common/PosixLocalFileSystem.h"
#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/GameClient/SdlKeyboard.h"
#include "SdlDevice/GameClient/SdlMouse.h"
#include "SdlDevice/GameClient/SdlTextInput.h"
#include "W3DDevice/Common/W3DFunctionLexicon.h"
#include "W3DDevice/Common/W3DModuleFactory.h"
#include "W3DDevice/Common/W3DRadar.h"
#include "W3DDevice/Common/W3DThingFactory.h"
#include "W3DDevice/GameLogic/W3DGameLogic.h"
#include "Win32Device/Common/Win32BIGFileSystem.h"

SdlGameEngine::SdlGameEngine() : m_events( SdlDevice::appWindow() )
{
}

GameLogic *SdlGameEngine::createGameLogic( void ) { return NEW W3DGameLogic; }
ModuleFactory *SdlGameEngine::createModuleFactory( void ) { return NEW W3DModuleFactory; }
ThingFactory *SdlGameEngine::createThingFactory( void ) { return NEW W3DThingFactory; }
FunctionLexicon *SdlGameEngine::createFunctionLexicon( void ) { return NEW W3DFunctionLexicon; }
LocalFileSystem *SdlGameEngine::createLocalFileSystem( void ) { return NEW PosixLocalFileSystem; }
ArchiveFileSystem *SdlGameEngine::createArchiveFileSystem( void ) { return NEW Win32BIGFileSystem; }	// no Windows calls
NetworkInterface *SdlGameEngine::createNetwork( void ) { return NetworkInterface::createNetwork(); }
Radar *SdlGameEngine::createRadar( void ) { return NEW W3DRadar; }
WebBrowser *SdlGameEngine::createWebBrowser( void ) { return nullptr; }
#if defined(GZH_NULL_MEDIA)
AudioManager *SdlGameEngine::createAudioManager( void ) { return NEW NullAudioManager; }
#else
AudioManager *SdlGameEngine::createAudioManager( void ) { return NEW XAudio2AudioManager; }
#endif

void SdlGameEngine::update( void )
{
	GameEngine::update();

	SdlDevice::Window &window = SdlDevice::appWindow();
	// Test runs (-fixedTimeStep, -runner) must not stall in the wait loop below when minimized;
	// restore the window instead.
	if( window.isMinimized() && TheGlobalData && ( TheGlobalData->m_fixedTimeStep || TheGlobalData->m_runnerMode ) )
		window.restore();
	if( window.isMinimized() )
	{
		while( window.isMinimized() )
		{
			SDL_Delay( 5 );
			serviceWindowsOS();

			if( TheLobby != nullptr )
			{
				TheLobby->setIsActive( isActive() );
				TheLobby->update();
			}

			// multiplayer games keep running
			if( getQuitting() || TheGameLogic->isInInternetGame() || TheGameLogic->isInLanGame() )
				break;
		}
		const AudioAffect affect = static_cast<AudioAffect>( 0x10 );
		TheAudio->setVolume( TheAudio->getVolume( affect ), affect );
	}

	fixWindowClientSize();
	serviceWindowsOS();
}

// In windowed mode the client area is matched to the display size.
void SdlGameEngine::fixWindowClientSize( void )
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	if( !TheDisplay || !TheGlobalData || !TheGlobalData->m_windowed || window.isMinimized() )
		return;
	const Int width = static_cast<Int>( TheDisplay->getWidth() );
	const Int height = static_cast<Int>( TheDisplay->getHeight() );
	int clientWidth = 0;
	int clientHeight = 0;
	if( width <= 0 || height <= 0 || !window.clientSize( clientWidth, clientHeight ) )
		return;
	if( clientWidth != width || clientHeight != height )
		window.setClientSize( width, height );
}

namespace
{
	SdlTextInput *textInput( void ) { return static_cast<SdlTextInput *>( TheIMEManager ); }
}

void SdlGameEngine::serviceWindowsOS( void )
{
	if( !SDL_WasInit( SDL_INIT_VIDEO ) )
		return;
	m_events.pump( *this );
	// the focus may have moved without the field being told (windows hidden or destroyed)
	if( TheIMEManager )
		textInput()->sync();
}

void SdlGameEngine::updateCursorGrab( bool active )
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	const bool confine = active && window.handle() != nullptr && ( window.mode() != SdlDevice::WindowMode::Windowed
		|| UserSettings::get( "Controls.ConfineCursorInWindow" ).compareNoCase( "yes" ) == 0 );
	window.setGrab( confine );
}

void SdlGameEngine::mouse( const SdlDevice::MouseMessage &message )
{
	if( SdlMouse *device = SdlMouse::current() )
		device->addMessage( message );
}

void SdlGameEngine::key( unsigned char dikCode, bool down )
{
	if( SdlKeyboard *device = SdlKeyboard::current() )
		device->addKey( dikCode, down );
}

void SdlGameEngine::character( std::uint32_t codePoint )
{
	if( TheIMEManager )
		TheIMEManager->serviceIMEMessage( ApplicationHWnd, SDL_TEXT_CHARACTER_MESSAGE, codePoint, 0 );
}

void SdlGameEngine::textEditing( const char *text, int start, int length )
{
	if( TheIMEManager )
		textInput()->editing( text, start, length );
}

void SdlGameEngine::textCandidates( const char *const *list, int count, int selected, bool horizontal )
{
	if( TheIMEManager )
		textInput()->editingCandidates( list, count, selected, horizontal );
}

bool SdlGameEngine::composing() const
{
	return TheIMEManager != nullptr && textInput()->hasComposition();
}

bool SdlGameEngine::holdsKeys() const
{
	return TheIMEManager != nullptr && textInput()->holdsKeys();
}

void SdlGameEngine::focusChanged( bool focused )
{
	// no key counts as pressed any more: the real releases go to other windows
	if( TheKeyboard )
		TheKeyboard->resetKeys();
	SdlMouse *mouseDevice = SdlMouse::current();
	if( mouseDevice )
		mouseDevice->lostFocus( !focused );
	if( SdlKeyboard *keyboard = SdlKeyboard::current() )
		keyboard->releaseAllKeys();
	if( !focused && TheIMEManager )
		textInput()->abortComposition();

	setIsActive( focused );
	if( focused )
	{
		if( mouseDevice )
			mouseDevice->setCursor( mouseDevice->getMouseCursor() );
		if( TheMouse )
			TheMouse->setMouseLimits();
		updateCursorGrab( true );
		if( TheAudio )
			TheAudio->regainFocus();
	}
	else
	{
		updateCursorGrab( false );
		if( TheAudio )
			TheAudio->loseFocus();
	}
}

void SdlGameEngine::closeRequested()
{
	if( !getQuitting() && TheMessageStream )
		TheMessageStream->appendMessage( GameMessage::MSG_META_DEMO_INSTANT_QUIT );
}

void SdlGameEngine::keymapChanged()
{
	if( TheKeyboard )
		TheKeyboard->refreshKeyNames();
}

void SdlGameEngine::windowChanged()
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	updateCursorGrab( isActive() && window.hasFocus() );
	// the monitor of the window, for the next start; not while the start still places the window
	if( TheGlobalData == nullptr || TheDisplay == nullptr )
		return;
	const AsciiString name( window.monitorName().c_str() );
	if( name.isNotEmpty() && name.compareNoCase( UserSettings::get( "Window.Monitor" ) ) != 0 )
		UserSettings::set( "Window.Monitor", name );
}

void SdlGameEngine::cursorRefresh()
{
	if( SdlMouse *device = SdlMouse::current() )
		device->setCursor( device->getMouseCursor() );
}
