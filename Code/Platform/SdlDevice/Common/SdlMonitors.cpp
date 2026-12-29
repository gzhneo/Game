/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMonitors.cpp -- see SdlMonitors.h.

#include "PreRTS.h"

#include "SdlDevice/Common/SdlMonitors.h"

#include "SdlDevice/Common/SdlAppWindow.h"

#include <cmath>

Bool PlaceWindowOnMonitor( HWND /*window*/, Int index, const AsciiString &deviceName, Bool /*coverMonitor*/ )
{
	return SdlDevice::appWindow().placeOnMonitor( index, deviceName.str() ) ? TRUE : FALSE;
}

Bool WindowMonitorSize( HWND /*window*/, Int &width, Int &height )
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	int w = 0;
	int h = 0;
	if( !window.monitorSize( w, h ) )
		return FALSE;
	// monitorSize counts in window coordinates, the renderer in pixels
	const float density = window.pixelDensity();
	width = static_cast<Int>( std::lround( static_cast<float>( w ) * density ) );
	height = static_cast<Int>( std::lround( static_cast<float>( h ) * density ) );
	return TRUE;
}

AsciiString WindowMonitorName( HWND /*window*/ )
{
	return AsciiString( SdlDevice::appWindow().monitorName().c_str() );
}

UnsignedInt WindowDpi( HWND /*window*/ )
{
	return SdlDevice::appWindow().dpi();
}
