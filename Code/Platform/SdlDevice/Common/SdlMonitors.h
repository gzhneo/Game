/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlMonitors.h -- the monitor functions of Win32Device/Common/Win32Monitors.h for the SDL window. The
// window argument of Win32 has one window here: appWindow().

#pragma once

#ifndef SDLDEVICE_SDLMONITORS_H
#define SDLDEVICE_SDLMONITORS_H

#include "Lib/GzhTypes.h"
#include "Common/AsciiString.h"

/// Moves the window onto a monitor: `index` from 1 (the primary one first), else the one with this name.
/// False if neither names a monitor that exists. coverMonitor is decided by the window's mode.
Bool PlaceWindowOnMonitor( HWND window, Int index, const AsciiString &deviceName, Bool coverMonitor );

/// Size in pixels of the monitor the window is on.
Bool WindowMonitorSize( HWND window, Int &width, Int &height );

/// Name of the monitor the window is on; empty if unknown.
AsciiString WindowMonitorName( HWND window );

/// DPI of the window's monitor (96 at 100 % scaling).
UnsignedInt WindowDpi( HWND window );

#endif	// SDLDEVICE_SDLMONITORS_H
