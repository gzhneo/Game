/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlRenderWindow.h -- what the renderer asks of the window system (WW3D2/Common/renderwindow.h), on SDL.

#pragma once

#ifndef SDLDEVICE_SDLRENDERWINDOW_H
#define SDLDEVICE_SDLRENDERWINDOW_H

namespace SdlDevice
{
	/// Installs the renderer's window system; call once before the renderer is initialised. The window
	/// handles the renderer passes are SDL_Window pointers, the Vulkan calls use appWindow().
	void installRenderWindow();
}

#endif	// SDLDEVICE_SDLRENDERWINDOW_H
