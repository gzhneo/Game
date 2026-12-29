/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// EngineRenderWindowXcb.cpp -- the renderer's window system for the editors on Linux: the caller's window
// is an X11 window of its own process (under Wayland one of XWayland), passed as the window id in the HWND.
// The engine draws into it through a Vulkan surface on a connection of its own. Size, events and cursor of
// the window stay with the caller's toolkit, which owns it.

// Linux only; empty for build scripts that take every source of the folder.
#if !defined(_WIN32)

#include "Engine/EngineInternal.h"

#include "Lib/GzhTypes.h"
#include "WW3D2/Common/renderwindow.h"

#include <xcb/xcb.h>

#define VK_USE_PLATFORM_XCB_KHR
#include <vulkan/vulkan.h>

#include <dlfcn.h>

#include <cstdint>
#include <cstdlib>

namespace
{

class XcbRenderWindow final : public RenderWindowSystem
{
public:
	bool Client_Size(HWND window, unsigned *width, unsigned *height) override
	{
		xcb_connection_t *connection = connect();
		if (connection == nullptr || window == nullptr)
			return false;
		xcb_get_geometry_reply_t *geometry =
			xcb_get_geometry_reply(connection, xcb_get_geometry(connection, windowId(window)), nullptr);
		if (geometry == nullptr)
			return false;
		*width = geometry->width;
		*height = geometry->height;
		std::free(geometry);
		return true;
	}

	// The toolkit sizes the window; the renderer asks for the size it already has.
	bool Set_Client_Size(HWND, unsigned, unsigned) override { return true; }
	bool Cover_Monitor(HWND) override { return false; }

	bool Desktop_Size(unsigned *width, unsigned *height) override
	{
		const xcb_screen_t *screen = firstScreen();
		if (screen == nullptr)
			return false;
		*width = screen->width_in_pixels;
		*height = screen->height_in_pixels;
		return true;
	}

	unsigned Display_Mode_Count() override { return firstScreen() != nullptr ? 1u : 0u; }
	bool Display_Mode(unsigned index, unsigned *width, unsigned *height) override
	{
		return index == 0 && Desktop_Size(width, height);
	}

	bool Vulkan_Instance_Extensions(const char **names, unsigned capacity, unsigned *count) override
	{
		*count = 2;
		if (connect() == nullptr || capacity < 2)
			return false;
		names[0] = VK_KHR_SURFACE_EXTENSION_NAME;
		names[1] = VK_KHR_XCB_SURFACE_EXTENSION_NAME;
		return true;
	}

	bool Vulkan_Presentation_Support(void *instance, void *physicalDevice, unsigned queueFamily) override
	{
		const xcb_screen_t *screen = firstScreen();
		const auto query = reinterpret_cast<PFN_vkGetPhysicalDeviceXcbPresentationSupportKHR>(
			instanceFunction(instance, "vkGetPhysicalDeviceXcbPresentationSupportKHR"));
		return screen != nullptr && query != nullptr
			&& query(static_cast<VkPhysicalDevice>(physicalDevice), queueFamily, m_connection, screen->root_visual) != VK_FALSE;
	}

	void *Vulkan_Create_Surface(HWND window, void *instance) override
	{
		const auto create = reinterpret_cast<PFN_vkCreateXcbSurfaceKHR>(instanceFunction(instance, "vkCreateXcbSurfaceKHR"));
		if (connect() == nullptr || window == nullptr || create == nullptr)
			return nullptr;
		VkXcbSurfaceCreateInfoKHR info = {};
		info.sType = VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR;
		info.connection = m_connection;
		info.window = windowId(window);
		VkSurfaceKHR surface = VK_NULL_HANDLE;
		if (create(static_cast<VkInstance>(instance), &info, nullptr, &surface) != VK_SUCCESS)
			return nullptr;
		return surface;
	}

	// The game's cursor is not shown over the editor's window.
	void *Create_Cursor(const void *, unsigned, unsigned, unsigned, unsigned, unsigned) override { return nullptr; }
	void Set_Cursor(void *) override {}
	void Destroy_Cursor(void *) override {}

private:
	static xcb_window_t windowId(HWND window) { return static_cast<xcb_window_t>(reinterpret_cast<std::uintptr_t>(window)); }

	// Kept open until the program ends: the surfaces refer to it.
	xcb_connection_t *connect()
	{
		if (m_connection == nullptr)
		{
			m_connection = xcb_connect(nullptr, nullptr);
			if (xcb_connection_has_error(m_connection) != 0)
			{
				xcb_disconnect(m_connection);
				m_connection = nullptr;
			}
		}
		return m_connection;
	}

	const xcb_screen_t *firstScreen()
	{
		return connect() != nullptr ? xcb_setup_roots_iterator(xcb_get_setup(m_connection)).data : nullptr;
	}

	static PFN_vkVoidFunction instanceFunction(void *instance, const char *name)
	{
		// The renderer has the loader open already; this only finds its entry point again.
		static void *const loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
		if (loader == nullptr)
			return nullptr;
		const auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader, "vkGetInstanceProcAddr"));
		return get != nullptr ? get(static_cast<VkInstance>(instance), name) : nullptr;
	}

	xcb_connection_t *m_connection = nullptr;
};

} // namespace

void MapEditorEngine::installRenderWindow()
{
	// trivially destructible state only: the renderer may ask until the program ends
	static XcbRenderWindow window;
	Render_Window_System() = &window;
}

#endif
