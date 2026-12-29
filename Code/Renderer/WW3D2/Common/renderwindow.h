/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// renderwindow.h ---------------------------------------------------------------------------------
//
// What the renderer needs from the window system where it cannot ask Win32 itself: the size of the
// window, the monitor, the Vulkan surface and the mouse cursor. The window package of the program
// implements the interface and installs it before the renderer is initialised; the renderer must not
// include the package (it lies above it). Empty under Windows. All sizes are pixels.
// ------------------------------------------------------------------------------------------------

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef RENDERWINDOW_H
#define RENDERWINDOW_H

#if !defined(_WIN32)

#include "Lib/GzhTypes.h"

class RenderWindowSystem
{
public:
	/// Size of the client area of the window.
	virtual bool		Client_Size(HWND window, unsigned* width, unsigned* height) = 0;
	/// Windowed window: makes the client area this size. A window that covers its monitor stays as it is.
	virtual bool		Set_Client_Size(HWND window, unsigned width, unsigned height) = 0;
	/// Makes the window cover its monitor (without changing the display mode).
	virtual bool		Cover_Monitor(HWND window) = 0;
	/// Desktop size of the primary monitor.
	virtual bool		Desktop_Size(unsigned* width, unsigned* height) = 0;
	/// Number of display modes of the primary monitor (any order, sizes may repeat) and their sizes.
	virtual unsigned	Display_Mode_Count() = 0;
	virtual bool		Display_Mode(unsigned index, unsigned* width, unsigned* height) = 0;

	/// The instance extensions a surface of the program's window needs: up to capacity names, count is
	/// the number there are. False without a window that was created for Vulkan.
	virtual bool		Vulkan_Instance_Extensions(const char** names, unsigned capacity, unsigned* count) = 0;
	/// Can this queue family present to windows of this window system? (VkInstance, VkPhysicalDevice)
	virtual bool		Vulkan_Presentation_Support(void* instance, void* physical_device, unsigned queue_family) = 0;
	/// VkSurfaceKHR of the window on the instance (destroyed with vkDestroySurfaceKHR), nullptr if none can be made.
	virtual void*		Vulkan_Create_Surface(HWND window, void* instance) = 0;

	/// Makes a mouse cursor from pixels (32 bit, bytes B G R A, rows from the top); nullptr on failure.
	virtual void*		Create_Cursor(const void* pixels, unsigned width, unsigned height, unsigned pitch,
									  unsigned hot_x, unsigned hot_y) = 0;
	/// Shows the cursor (nullptr: none).
	virtual void		Set_Cursor(void* cursor) = 0;
	virtual void		Destroy_Cursor(void* cursor) = 0;

protected:
	virtual ~RenderWindowSystem() = default;
};

/// The installed window system, nullptr without one. Set by the window package.
inline RenderWindowSystem*& Render_Window_System()
{
	static RenderWindowSystem* system = nullptr;
	return system;
}

#endif // !_WIN32

#endif // RENDERWINDOW_H
