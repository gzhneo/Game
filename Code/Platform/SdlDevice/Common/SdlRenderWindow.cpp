/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlRenderWindow.cpp -- see SdlRenderWindow.h.

#include "SdlDevice/Common/SdlRenderWindow.h"

#include "SdlDevice/Common/SdlAppWindow.h"
#include "WW3D2/Common/renderwindow.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cmath>

namespace
{
	SDL_Window *asWindow(HWND window) { return reinterpret_cast<SDL_Window *>(window); }

	// pixels of a display mode (SDL reports points on scaled desktops)
	bool modePixels(const SDL_DisplayMode *mode, unsigned *width, unsigned *height)
	{
		if (mode == nullptr || mode->w <= 0 || mode->h <= 0)
			return false;
		const float density = mode->pixel_density > 0.0f ? mode->pixel_density : 1.0f;
		*width = static_cast<unsigned>(std::lround(static_cast<float>(mode->w) * density));
		*height = static_cast<unsigned>(std::lround(static_cast<float>(mode->h) * density));
		return true;
	}

	class SdlRenderWindow final : public RenderWindowSystem
	{
	public:
		bool Client_Size(HWND window, unsigned *width, unsigned *height) override
		{
			int w = 0;
			int h = 0;
			if (window == nullptr || !SDL_GetWindowSizeInPixels(asWindow(window), &w, &h) || w < 0 || h < 0)
				return false;
			*width = static_cast<unsigned>(w);
			*height = static_cast<unsigned>(h);
			return true;
		}

		bool Set_Client_Size(HWND window, unsigned width, unsigned height) override
		{
			SDL_Window *handle = asWindow(window);
			if (handle == nullptr)
				return false;
			if ((SDL_GetWindowFlags(handle) & SDL_WINDOW_FULLSCREEN) != 0 && !SDL_SetWindowFullscreen(handle, false))
				return false;
			const float density = SDL_GetWindowPixelDensity(handle);
			const float units = density > 0.0f ? density : 1.0f;
			if (!SDL_SetWindowSize(handle, static_cast<int>(std::lround(static_cast<float>(width) / units)),
				static_cast<int>(std::lround(static_cast<float>(height) / units))))
				return false;
			// the size is used at once
			SDL_SyncWindow(handle);
			return true;
		}

		bool Cover_Monitor(HWND window) override
		{
			SDL_Window *handle = asWindow(window);
			if (handle == nullptr)
				return false;
			if (!SDL_SetWindowFullscreenMode(handle, nullptr) || !SDL_SetWindowFullscreen(handle, true))
				return false;
			SDL_SyncWindow(handle);
			return true;
		}

		bool Desktop_Size(unsigned *width, unsigned *height) override
		{
			return modePixels(SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()), width, height);
		}

		unsigned Display_Mode_Count() override
		{
			m_count = 0;
			const SDL_DisplayID display = SDL_GetPrimaryDisplay();
			int count = 0;
			SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(display, &count);
			for (int i = 0; modes != nullptr && i < count && m_count < MAX_MODES; ++i)
			{
				if (modePixels(modes[i], &m_widths[m_count], &m_heights[m_count]))
					++m_count;
			}
			SDL_free(modes);
			// a display without a mode list (virtual and headless ones) has at least its desktop size
			if (m_count == 0 && Desktop_Size(&m_widths[0], &m_heights[0]))
				m_count = 1;
			return m_count;
		}

		bool Display_Mode(unsigned index, unsigned *width, unsigned *height) override
		{
			if (index >= m_count)
				return false;
			*width = m_widths[index];
			*height = m_heights[index];
			return true;
		}

		bool Vulkan_Instance_Extensions(const char **names, unsigned capacity, unsigned *count) override
		{
			const std::vector<const char *> extensions = SdlDevice::appWindow().vulkanInstanceExtensions();
			*count = static_cast<unsigned>(extensions.size());
			for (unsigned i = 0; i < capacity && i < extensions.size(); ++i)
				names[i] = extensions[i];
			return !extensions.empty() && extensions.size() <= capacity;
		}

		bool Vulkan_Presentation_Support(void *instance, void *physicalDevice, unsigned queueFamily) override
		{
			// the SDL call crashes on a video driver without Vulkan support
			if (SdlDevice::appWindow().vulkanInstanceExtensions().empty())
				return false;
			return SDL_Vulkan_GetPresentationSupport(static_cast<VkInstance>(instance),
				static_cast<VkPhysicalDevice>(physicalDevice), queueFamily);
		}

		void *Vulkan_Create_Surface(HWND window, void *instance) override
		{
			SDL_Window *handle = asWindow(window);
			if (handle == nullptr || (SDL_GetWindowFlags(handle) & SDL_WINDOW_VULKAN) == 0)
				return nullptr;
			VkSurfaceKHR surface = nullptr;
			if (!SDL_Vulkan_CreateSurface(handle, static_cast<VkInstance>(instance), nullptr, &surface))
			{
				SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "no Vulkan surface: %s", SDL_GetError());
				return nullptr;
			}
			return surface;
		}

		void *Create_Cursor(const void *pixels, unsigned width, unsigned height, unsigned pitch,
			unsigned hotX, unsigned hotY) override
		{
			// ARGB8888 is B G R A in memory
			SDL_Surface *surface = SDL_CreateSurfaceFrom(static_cast<int>(width), static_cast<int>(height),
				SDL_PIXELFORMAT_ARGB8888, const_cast<void *>(pixels), static_cast<int>(pitch));
			if (surface == nullptr)
				return nullptr;
			SDL_Cursor *cursor = SDL_CreateColorCursor(surface, static_cast<int>(hotX), static_cast<int>(hotY));
			SDL_DestroySurface(surface);
			return cursor;
		}

		void Set_Cursor(void *cursor) override
		{
			if (cursor != nullptr)
			{
				SDL_SetCursor(static_cast<SDL_Cursor *>(cursor));
				SDL_ShowCursor();
			}
			else
			{
				SDL_HideCursor();
			}
		}

		void Destroy_Cursor(void *cursor) override
		{
			SDL_DestroyCursor(static_cast<SDL_Cursor *>(cursor));
		}

	private:
		static const unsigned MAX_MODES = 512;
		unsigned m_widths[MAX_MODES] = {};
		unsigned m_heights[MAX_MODES] = {};
		unsigned m_count = 0;
	};
}

void SdlDevice::installRenderWindow()
{
	// trivially destructible state only: it may be asked until the program ends
	static SdlRenderWindow window;
	Render_Window_System() = &window;
}
