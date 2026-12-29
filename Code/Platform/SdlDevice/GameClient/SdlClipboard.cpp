/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlClipboard.cpp -- the clipboard of Clipboard.h.

#include "PreRTS.h"

#include <string>

#include "GameClient/Clipboard.h"
#include "SdlDevice/Common/SdlSystem.h"

Bool ClipboardGetText( UnicodeString &text )
{
	text.clear();
	std::wstring content;
	if( !SdlDevice::clipboardText( content ) )
		return FALSE;
	// bounded: nothing typed into the game is longer
	constexpr size_t MAX_CHARS = 1024;
	for( size_t i = 0; i < content.size() && i < MAX_CHARS; ++i )
		text.concat( content[i] );
	return !text.isEmpty();
}

Bool ClipboardSetText( const UnicodeString &text )
{
	return SdlDevice::setClipboardText( std::wstring( text.str() ) );
}
