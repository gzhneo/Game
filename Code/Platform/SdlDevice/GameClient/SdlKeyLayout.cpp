/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlKeyLayout.cpp -- the characters on the keycaps of the active keyboard layout (see Keyboard.h).

#include <SDL3/SDL.h>

#include "GameClient/Keyboard.h"
#include "SdlDevice/GameClient/SdlEvents.h"

WideChar PlatformLayoutKeyChar( Int dikCode, Bool shift, Bool altGr )
{
	const SDL_Scancode scancode = dikCode > 0 && dikCode < 256
		? SdlDevice::scancodeFromDik( static_cast<unsigned char>( dikCode ) ) : SDL_SCANCODE_UNKNOWN;
	if( scancode == SDL_SCANCODE_UNKNOWN || !SDL_WasInit( SDL_INIT_VIDEO ) )
		return 0;
	SDL_Keymod modifiers = SDL_KMOD_NONE;
	if( shift )
		modifiers = static_cast<SDL_Keymod>( modifiers | SDL_KMOD_LSHIFT );
	if( altGr )
		modifiers = static_cast<SDL_Keymod>( modifiers | SDL_KMOD_MODE );
	const SDL_Keycode key = SDL_GetKeyFromScancode( scancode, modifiers, false );
	if( key == SDLK_UNKNOWN || ( key & ( SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK ) ) != 0 )
		return 0;
	return static_cast<WideChar>( key );
}

// Windows tells French layouts by their language; here the AZERTY letters do.
Bool PlatformLayoutIsFrench( void )
{
	return PlatformLayoutKeyChar( 0x10, FALSE, FALSE ) == L'a' && PlatformLayoutKeyChar( 0x11, FALSE, FALSE ) == L'z';
}
