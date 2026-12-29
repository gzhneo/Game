/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlWindowCalls.cpp -- see PosixWindowCalls.h.

#include "GameClient/PosixWindowCalls.h"

#include <SDL3/SDL.h>

#include <map>
#include <mutex>

#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/GameClient/SdlEvents.h"

namespace
{
	constexpr UINT SCAN_SHIFT = 0x2A;

	struct Timer
	{
		SDL_TimerID id = 0;
		WAITORTIMERCALLBACK callback = nullptr;
		void *parameter = nullptr;
	};

	// The timer thread finds its timer by number, never by pointer: deleting a timer that is just firing must not
	// free what the thread reads. The lock is held during the callback, so deleting also waits for a running one.
	std::recursive_mutex timerLock;
	std::map<uintptr_t, Timer> timers;
	uintptr_t lastTimer = 0;

	Uint32 SDLCALL fireTimer(void *userData, SDL_TimerID, Uint32)
	{
		std::lock_guard<std::recursive_mutex> lock(timerLock);
		const auto found = timers.find(reinterpret_cast<uintptr_t>(userData));
		if (found != timers.end())
		{
			const Timer timer = found->second;
			timer.callback(timer.parameter, TRUE);
		}
		return 0;	// once
	}

	int lowWord(LPARAM value) { return static_cast<short>(value & 0xFFFF); }
	int highWord(LPARAM value) { return static_cast<short>((value >> 16) & 0xFFFF); }

	bool pushMouse(SDL_Window *window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		const float density = SdlDevice::appWindow().pixelDensity();
		const float x = static_cast<float>(lowWord(lParam)) / density;
		const float y = static_cast<float>(highWord(lParam)) / density;
		SDL_Event event = {};
		if (message == WM_MOUSEMOVE)
		{
			event.type = SDL_EVENT_MOUSE_MOTION;
			event.motion.windowID = SDL_GetWindowID(window);
			event.motion.x = x;
			event.motion.y = y;
		}
		else if (message == WM_MOUSEWHEEL)
		{
			event.type = SDL_EVENT_MOUSE_WHEEL;
			event.wheel.windowID = SDL_GetWindowID(window);
			event.wheel.y = static_cast<float>(highWord(static_cast<LPARAM>(wParam))) / 120.0f;
			event.wheel.mouse_x = x;
			event.wheel.mouse_y = y;
		}
		else
		{
			const bool down = message == WM_RBUTTONDOWN;
			event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
			event.button.windowID = SDL_GetWindowID(window);
			event.button.button = SDL_BUTTON_RIGHT;
			event.button.down = down;
			event.button.x = x;
			event.button.y = y;
		}
		return SDL_PushEvent(&event);
	}

	bool pushKey(SDL_Window *window, bool down, LPARAM lParam)
	{
		// scan code and extended bit as in the lParam of WM_KEYDOWN
		const unsigned int scanCode = static_cast<unsigned int>((lParam >> 16) & 0xFF);
		const bool extended = (lParam & (1 << 24)) != 0;
		const SDL_Scancode key = SdlDevice::scancodeFromDik(static_cast<unsigned char>(extended ? scanCode | 0x80 : scanCode));
		if (key == SDL_SCANCODE_UNKNOWN)
			return false;
		SDL_Event event = {};
		event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
		event.key.windowID = SDL_GetWindowID(window);
		event.key.scancode = key;
		event.key.key = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false);
		event.key.down = down;
		return SDL_PushEvent(&event);
	}
}

BOOL PostMessage(HWND, UINT message, WPARAM wParam, LPARAM lParam)
{
	SDL_Window *window = SdlDevice::appWindow().handle();
	if (window == nullptr)
		return FALSE;
	switch (message)
	{
	case WM_CLOSE:
	{
		SDL_Event event = {};
		event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
		event.window.windowID = SDL_GetWindowID(window);
		return SDL_PushEvent(&event) ? TRUE : FALSE;
	}
	case WM_MOUSEMOVE:
	case WM_MOUSEWHEEL:
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
		return pushMouse(window, message, wParam, lParam) ? TRUE : FALSE;
	case WM_KEYDOWN:
	case WM_KEYUP:
		return pushKey(window, message == WM_KEYDOWN, lParam) ? TRUE : FALSE;
	default:
		return FALSE;
	}
}

UINT MapVirtualKey(UINT virtualKey, UINT)
{
	switch (virtualKey)
	{
	case VK_SHIFT: return SCAN_SHIFT;
	case VK_UP: return 0x48;
	case VK_LEFT: return 0x4B;
	case VK_RIGHT: return 0x4D;
	case VK_DOWN: return 0x50;
	default: return 0;
	}
}

BOOL GetClientRect(HWND, RECT *rect)
{
	int width = 0;
	int height = 0;
	if (rect == nullptr || !SdlDevice::appWindow().clientSize(width, height))
		return FALSE;
	rect->left = 0;
	rect->top = 0;
	rect->right = width;
	rect->bottom = height;
	return TRUE;
}

BOOL IsIconic(HWND)
{
	return SdlDevice::appWindow().isMinimized() ? TRUE : FALSE;
}

HWND GetForegroundWindow()
{
	return SdlDevice::appWindow().hasFocus() ? ApplicationHWnd : nullptr;
}

BOOL GetCursorPos(POINT *point)
{
	int x = 0;
	int y = 0;
	if (point == nullptr || !SdlDevice::appWindow().mousePosition(x, y))
		return FALSE;
	point->x = x;
	point->y = y;
	return TRUE;
}

BOOL SetCursorPos(int x, int y)
{
	SdlDevice::appWindow().warpMouse(x, y);
	return TRUE;
}

// "screen" coordinates are client coordinates here (see PosixWindowCalls.h)
BOOL ClientToScreen(HWND, POINT *point) { return point != nullptr ? TRUE : FALSE; }
BOOL ScreenToClient(HWND, POINT *point) { return point != nullptr ? TRUE : FALSE; }

BOOL CreateTimerQueueTimer(HANDLE *timer, HANDLE, WAITORTIMERCALLBACK callback, void *parameter, DWORD dueTime, DWORD, ULONG)
{
	if (timer == nullptr || callback == nullptr || !SDL_InitSubSystem(SDL_INIT_EVENTS))
		return FALSE;
	std::lock_guard<std::recursive_mutex> lock(timerLock);
	const uintptr_t number = ++lastTimer;
	const SDL_TimerID id = SDL_AddTimer(dueTime, fireTimer, reinterpret_cast<void *>(number));
	if (id == 0)
		return FALSE;
	timers[number] = Timer{ id, callback, parameter };	// before fireTimer can take the lock
	*timer = reinterpret_cast<HANDLE>(number);
	return TRUE;
}

BOOL DeleteTimerQueueTimer(HANDLE, HANDLE timer, HANDLE)
{
	SDL_TimerID id = 0;
	{
		std::lock_guard<std::recursive_mutex> lock(timerLock);
		const auto found = timers.find(reinterpret_cast<uintptr_t>(timer));
		if (found == timers.end())
			return FALSE;
		id = found->second.id;
		timers.erase(found);
	}
	SDL_RemoveTimer(id);	// fails for a timer that already fired
	return TRUE;
}
