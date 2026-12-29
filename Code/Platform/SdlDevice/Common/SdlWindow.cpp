/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlWindow.cpp -- see SdlWindow.h.

#include "SdlDevice/Common/SdlWindow.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>

#include "SdlDevice/Common/SdlSystem.h"

namespace SdlDevice
{

namespace
{
	int roundToInt(float value)
	{
		return static_cast<int>(std::lround(value));
	}
}

Window::~Window()
{
	destroy();
}

bool Window::create(const WindowDesc &desc)
{
	destroy();
	if (!initVideo())
		return false;

	SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
	int width = desc.width;
	int height = desc.height;
	int x = static_cast<int>(SDL_WINDOWPOS_CENTERED);
	int y = static_cast<int>(SDL_WINDOWPOS_CENTERED);
	if (desc.mode == WindowMode::Borderless)
	{
		flags |= SDL_WINDOW_BORDERLESS;
		SDL_Rect bounds = {};
		if (SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &bounds))
		{
			x = bounds.x;
			y = bounds.y;
			width = bounds.w;
			height = bounds.h;
		}
	}
	else if (desc.mode == WindowMode::Fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN;
	if (desc.vulkan)
		flags |= SDL_WINDOW_VULKAN;
	if (desc.hidden)
		flags |= SDL_WINDOW_HIDDEN;

	const SDL_PropertiesID properties = SDL_CreateProperties();
	SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, desc.title.c_str());
	SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, x);
	SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, y);
	SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
	SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
	SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, static_cast<Sint64>(flags));
	m_window = SDL_CreateWindowWithProperties(properties);
	SDL_DestroyProperties(properties);
	if (m_window == nullptr)
	{
		fprintf(stderr, "SDL window not created: %s\n", SDL_GetError());
		return false;
	}
	m_mode = desc.mode;
	m_vulkan = desc.vulkan;
	setDialogParent(m_window);
	return true;
}

void Window::destroy()
{
	if (m_window == nullptr)
		return;
	setDialogParent(nullptr);
	SDL_DestroyWindow(m_window);
	m_window = nullptr;
}

float Window::pixelDensity() const
{
	const float density = m_window != nullptr ? SDL_GetWindowPixelDensity(m_window) : 0.0f;
	return density > 0.0f ? density : 1.0f;
}

bool Window::clientSize(int &width, int &height) const
{
	return m_window != nullptr && SDL_GetWindowSizeInPixels(m_window, &width, &height) && width > 0 && height > 0;
}

bool Window::setClientSize(int width, int height)
{
	if (m_window == nullptr || m_mode != WindowMode::Windowed)
		return false;
	const float density = pixelDensity();
	return SDL_SetWindowSize(m_window, roundToInt(static_cast<float>(width) / density),
		roundToInt(static_cast<float>(height) / density));
}

bool Window::isMinimized() const
{
	return m_window != nullptr && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0;
}

void Window::restore()
{
	if (m_window != nullptr)
		SDL_RestoreWindow(m_window);
}

bool Window::hasFocus() const
{
	return m_window != nullptr && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

void Window::setGrab(bool grab)
{
	if (m_window != nullptr && grab != isGrabbed())
		SDL_SetWindowMouseGrab(m_window, grab);
}

bool Window::isGrabbed() const
{
	return m_window != nullptr && SDL_GetWindowMouseGrab(m_window);
}

void Window::warpMouse(int x, int y)
{
	if (m_window == nullptr)
		return;
	const float density = pixelDensity();
	SDL_WarpMouseInWindow(m_window, static_cast<float>(x) / density, static_cast<float>(y) / density);
}

bool Window::mousePosition(int &x, int &y) const
{
	if (m_window == nullptr)
		return false;
	float fx = 0.0f;
	float fy = 0.0f;
	SDL_GetMouseState(&fx, &fy);
	const float density = pixelDensity();
	x = roundToInt(fx * density);
	y = roundToInt(fy * density);
	return true;
}

bool Window::setRelativeMouse(bool on)
{
	return m_window != nullptr && SDL_SetWindowRelativeMouseMode(m_window, on);
}

bool Window::canWarpMouse() const
{
	const char *driver = SDL_GetCurrentVideoDriver();
	return driver != nullptr && SDL_strcmp(driver, "wayland") != 0;
}

bool Window::placeOnMonitor(int index, const std::string &name)
{
	if (m_window == nullptr)
		return false;
	const std::vector<Monitor> list = listMonitors();
	const Monitor *target = nullptr;
	if (index >= 1 && index <= static_cast<int>(list.size()))
		target = &list[static_cast<size_t>(index - 1)];
	for (size_t i = 0; target == nullptr && !name.empty() && i < list.size(); ++i)
	{
		if (SDL_strcasecmp(list[i].name.c_str(), name.c_str()) == 0)
			target = &list[i];
	}
	if (target == nullptr)
		return false;
	if (SDL_GetDisplayForWindow(m_window) == target->display)
		return true;
	// A fullscreen or borderless window covers the monitor, a framed one keeps its size.
	if (m_mode != WindowMode::Windowed)
	{
		const int position = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(target->display));
		if (!SDL_SetWindowPosition(m_window, position, position))
			return false;
		if (m_mode == WindowMode::Borderless)
		{
			SDL_SetWindowSize(m_window, target->width, target->height);
			SDL_SetWindowPosition(m_window, target->x, target->y);
		}
		return true;
	}
	int width = 0;
	int height = 0;
	SDL_GetWindowSize(m_window, &width, &height);
	int left = target->workX + (target->workWidth - width) / 2;
	int top = target->workY + (target->workHeight - height) / 2;
	if (left < target->workX)
		left = target->workX;
	if (top < target->workY)
		top = target->workY;
	return SDL_SetWindowPosition(m_window, left, top);
}

bool Window::monitorSize(int &width, int &height) const
{
	if (m_window == nullptr)
		return false;
	SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
	if (display == 0)
		display = SDL_GetPrimaryDisplay();
	SDL_Rect bounds = {};
	if (!SDL_GetDisplayBounds(display, &bounds))
		return false;
	width = bounds.w;
	height = bounds.h;
	return width > 0 && height > 0;
}

std::string Window::monitorName() const
{
	const char *name = m_window != nullptr ? SDL_GetDisplayName(SDL_GetDisplayForWindow(m_window)) : nullptr;
	return name != nullptr ? name : "";
}

unsigned int Window::dpi() const
{
	const float scale = m_window != nullptr ? SDL_GetWindowDisplayScale(m_window) : 0.0f;
	return scale > 0.0f ? static_cast<unsigned int>(std::lround(96.0f * scale)) : 96u;
}

// The SDL_Vulkan_* calls crash on video drivers without Vulkan support (null function pointer), so they
// are made only for a window that was created for Vulkan.
std::vector<const char *> Window::vulkanInstanceExtensions() const
{
	std::vector<const char *> extensions;
	if (m_window == nullptr || !m_vulkan)
		return extensions;
	Uint32 count = 0;
	const char *const *names = SDL_Vulkan_GetInstanceExtensions(&count);
	if (names != nullptr)
		extensions.assign(names, names + count);
	return extensions;
}

SDL_FunctionPointer Window::vulkanProcAddress() const
{
	if (m_window == nullptr || !m_vulkan)
		return nullptr;
	return SDL_Vulkan_GetVkGetInstanceProcAddr();
}

bool Window::createVulkanSurface(VkInstance instance, VkSurfaceKHR &surface) const
{
	if (m_window == nullptr || !m_vulkan)
		return false;
	if (SDL_Vulkan_CreateSurface(m_window, instance, nullptr, &surface))
		return true;
	fprintf(stderr, "Vulkan surface not created: %s\n", SDL_GetError());
	return false;
}

void Window::destroyVulkanSurface(VkInstance instance, VkSurfaceKHR surface) const
{
	if (m_window != nullptr && m_vulkan)
		SDL_Vulkan_DestroySurface(instance, surface, nullptr);
}

}	// namespace SdlDevice
