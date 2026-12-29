/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlOSDisplay.cpp -- OSDisplayWarningBox (see OSDisplay.h).

#include "PreRTS.h"

#include "Common/OSDisplay.h"
#include "GameClient/GameText.h"

OSDisplayButtonType OSDisplayWarningBox( AsciiString p, AsciiString m, UnsignedInt buttonFlags, UnsignedInt otherFlags )
{
	if( !TheGameText )
		return OSDBT_ERROR;

	const UnicodeString prompt = TheGameText->fetch( p );
	const UnicodeString message = TheGameText->fetch( m );

	UINT type = BitTest( buttonFlags, OSDBT_CANCEL ) ? MB_OKCANCEL : MB_OK;
	if( BitTest( otherFlags, OSDOF_EXCLAMATIONICON ) )
		type |= MB_ICONWARNING;
	else if( BitTest( otherFlags, OSDOF_INFORMATIONICON ) )
		type |= MB_ICONINFORMATION;

	// without a dialog the default answer of the button set (see MessageBoxA)
	return ::MessageBoxW( nullptr, message.str(), prompt.str(), type ) == IDOK ? OSDBT_OK : OSDBT_CANCEL;
}
