/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlWindow.h -- the game window: windowed, borderless or fullscreen, its monitor, the cursor grab and
// the Vulkan surface. Needs no engine header. All sizes and positions inside the window are pixels.

#pragma once

#ifndef SDLDEVICE_SDLWINDOW_H
#define SDLDEVICE_SDLWINDOW_H

#include <string>
#include <vector>

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_vulkan.h>

struct SDL_Window;

namespace SdlDevice
{

enum class WindowMode
{
	Windowed,	///< frame and title bar, fixed size, centered
	Borderless,	///< no frame, covers the monitor
	Fullscreen	///< desktop fullscreen (no mode switch)
};

struct WindowDesc
{
	std::string title;			///< UTF-8
	int width = 800;
	int height = 600;
	WindowMode mode = WindowMode::Windowed;
	bool vulkan = false;		///< a Vulkan surface can be created for the window
	bool hidden = false;		///< for tests
};

class Window
{
public:
	Window() = default;
	~Window();
	Window(const Window &) = delete;
	Window &operator=(const Window &) = delete;

	/// Initialises video if needed. FALSE without display or if the window cannot be created (also:
	/// a Vulkan window on a video driver without Vulkan support).
	bool create(const WindowDesc &desc);
	void destroy();

	SDL_Window *handle() const { return m_window; }
	WindowMode mode() const { return m_mode; }
	/// Pixels per unit of SDL's window coordinates (1 except on scaled desktops).
	float pixelDensity() const;
	bool clientSize(int &width, int &height) const;
	/// Windowed mode only: makes the client area this size; FALSE else.
	bool setClientSize(int width, int height);
	bool isMinimized() const;
	void restore();
	bool hasFocus() const;

	/// Confines the cursor to the window.
	void setGrab(bool grab);
	bool isGrabbed() const;
	/// Sets the cursor to a client position.
	void warpMouse(int x, int y);
	bool mousePosition(int &x, int &y) const;
	/// Relative mode: the cursor is hidden and held, motion arrives as differences.
	bool setRelativeMouse(bool on);
	/// The cursor can be put somewhere (X11; other window systems refuse it).
	bool canWarpMouse() const;

	/// Moves the window onto a monitor: `index` from 1 (listMonitors order), else the one with this
	/// name. FALSE if neither names a monitor that exists.
	bool placeOnMonitor(int index, const std::string &name);
	bool monitorSize(int &width, int &height) const;
	std::string monitorName() const;
	/// 96 at 100 % display scaling.
	unsigned int dpi() const;

	/// The instance extensions a surface of this window needs; empty without a Vulkan window.
	std::vector<const char *> vulkanInstanceExtensions() const;
	/// vkGetInstanceProcAddr of the loaded Vulkan loader; nullptr without a Vulkan window.
	SDL_FunctionPointer vulkanProcAddress() const;
	bool createVulkanSurface(VkInstance instance, VkSurfaceKHR &surface) const;
	void destroyVulkanSurface(VkInstance instance, VkSurfaceKHR surface) const;

private:
	SDL_Window *m_window = nullptr;
	WindowMode m_mode = WindowMode::Windowed;
	bool m_vulkan = false;
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLWINDOW_H
