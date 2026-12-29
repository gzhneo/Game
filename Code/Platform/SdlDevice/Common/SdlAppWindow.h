/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlAppWindow.h -- the window of the game, created by the program entry. ApplicationHWnd (declared in
// the engine as for Windows) is its SDL_Window.

#pragma once

#ifndef SDLDEVICE_SDLAPPWINDOW_H
#define SDLDEVICE_SDLAPPWINDOW_H

#include "Lib/GzhTypes.h"
#include "SdlDevice/Common/SdlWindow.h"

extern HWND ApplicationHWnd;

namespace SdlDevice
{
	/// The game window; not created before the program entry does so (tools have none).
	Window &appWindow();
}

#endif	// SDLDEVICE_SDLAPPWINDOW_H
