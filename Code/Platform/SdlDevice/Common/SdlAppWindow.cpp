/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlAppWindow.cpp -- see SdlAppWindow.h.

#include "SdlDevice/Common/SdlAppWindow.h"

HWND ApplicationHWnd = nullptr;

namespace SdlDevice
{
	Window &appWindow()
	{
		static Window s_window;
		return s_window;
	}
}
