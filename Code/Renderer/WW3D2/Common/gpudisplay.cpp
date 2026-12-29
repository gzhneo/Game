/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// gpudisplay.cpp -- see gpudisplay.h.

#include "gpudisplay.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "renderwindow.h"
#endif
#include <algorithm>
#include <utility>

namespace {

// Refreshed once per enumeration: the engine asks for the count, then for each mode by index.
// A fixed array, not a vector: a heap block alive in a global would show up in the engine's leak
// report at shutdown and be freed after the debug system is gone.
const unsigned MAX_MODES = 512;
std::pair<unsigned, unsigned> Modes[MAX_MODES];
unsigned ModeCount = 0;

}

unsigned Gpu_Display_Refresh_Modes()
{
	ModeCount = 0;
#if defined(_WIN32)
	DEVMODEW dm;
	for (DWORD i = 0;; ++i) {
		::ZeroMemory(&dm, sizeof(dm));
		dm.dmSize = sizeof(dm);
		if (!::EnumDisplaySettingsW(nullptr, i, &dm)) break;
		// The list has every refresh rate and colour depth; the engine needs the sizes at 32 bit.
		if (dm.dmBitsPerPel != 32 || dm.dmPelsWidth == 0 || dm.dmPelsHeight == 0) continue;
		if (ModeCount == MAX_MODES) break;
		Modes[ModeCount++] = std::make_pair(dm.dmPelsWidth, dm.dmPelsHeight);
	}
#else
	if (RenderWindowSystem* system = Render_Window_System()) {
		const unsigned count = system->Display_Mode_Count();
		for (unsigned i = 0; i < count && ModeCount < MAX_MODES; ++i) {
			unsigned width = 0, height = 0;
			if (system->Display_Mode(i, &width, &height) && width != 0 && height != 0)
				Modes[ModeCount++] = std::make_pair(width, height);
		}
	}
#endif
	std::sort(Modes, Modes + ModeCount);
	ModeCount = static_cast<unsigned>(std::unique(Modes, Modes + ModeCount) - Modes);
	return ModeCount;
}

bool Gpu_Display_Mode(unsigned index, unsigned* width, unsigned* height)
{
	if (index >= ModeCount) return false;
	if (width)  *width  = Modes[index].first;
	if (height) *height = Modes[index].second;
	return true;
}

bool Gpu_Display_Desktop_Size(unsigned* width, unsigned* height)
{
#if defined(_WIN32)
	const POINT origin = { 0, 0 };
	MONITORINFO info;
	::ZeroMemory(&info, sizeof(info));
	info.cbSize = sizeof(info);
	if (!::GetMonitorInfoW(::MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info)) return false;
	if (width)  *width  = static_cast<unsigned>(info.rcMonitor.right - info.rcMonitor.left);
	if (height) *height = static_cast<unsigned>(info.rcMonitor.bottom - info.rcMonitor.top);
	return true;
#else
	RenderWindowSystem* system = Render_Window_System();
	unsigned desktop_width = 0, desktop_height = 0;
	if (!system || !system->Desktop_Size(&desktop_width, &desktop_height)) return false;
	if (width)  *width  = desktop_width;
	if (height) *height = desktop_height;
	return true;
#endif
}
