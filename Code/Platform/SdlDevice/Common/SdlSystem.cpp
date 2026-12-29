/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlSystem.cpp -- see SdlSystem.h.

#include "SdlDevice/Common/SdlSystem.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>

#include "Lib/GzhSystem.h"

namespace SdlDevice
{

namespace
{
	bool s_videoReady = false;
	bool s_dialogsAllowed = false;
	SDL_Window *s_dialogParent = nullptr;

	int messageBoxHandler(const char *text, const char *caption, UINT type)
	{
		return showDialog(s_dialogParent, text, caption, type);
	}

	bool screenSize(int &width, int &height)
	{
		if (!initVideo())
			return false;
		const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
		if (mode == nullptr)
			return false;
		width = static_cast<int>(static_cast<float>(mode->w) * mode->pixel_density);
		height = static_cast<int>(static_cast<float>(mode->h) * mode->pixel_density);
		return width > 0 && height > 0;
	}

	bool showWindow(HWND window, bool show)
	{
		SDL_Window *target = reinterpret_cast<SDL_Window *>(window);
		if (!s_videoReady || target == nullptr || !SDL_IsMainThread())
			return false;
		if (!show)
			return SDL_HideWindow(target);
		const bool shown = SDL_ShowWindow(target);
		SDL_RestoreWindow(target);	// refused where windows cannot be minimized
		return shown;
	}

	bool openPath(const char *path)
	{
		if (path == nullptr || *path == 0)
			return false;
		std::string url = "file://";
		char *absolute = path[0] != '/' ? SDL_GetCurrentDirectory() : nullptr;
		if (absolute != nullptr)
			url += absolute;
		SDL_free(absolute);
		for (const char *c = path; *c != 0; ++c)
		{
			const char character = *c == '\\' ? '/' : *c;
			// the reserved characters of a URL path
			if (character == ' ')
				url += "%20";
			else if (character == '#')
				url += "%23";
			else if (character == '?')
				url += "%3F";
			else if (character == '%')
				url += "%25";
			else
				url += character;
		}
		return SDL_OpenURL(url.c_str());
	}

	struct DialogButton
	{
		int id;
		const char *label;
	};
}

bool initVideo()
{
	if (s_videoReady)
		return true;
	// A lost focus must not minimize a fullscreen game (the Windows window stays as it is).
	SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
	// The first click on an unfocused window reaches the game, as on Windows.
	SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
	// Alt+F4 and the close button report one close request, no quit event in addition.
	SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
	// Drag scrolling in relative mode moves as fast as the desktop pointer.
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "1");
	// The game handles SIGINT/SIGTERM and crashes itself.
	SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
	// The text fields show the input method's preview and candidates themselves (SdlTextInput.cpp).
	SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition,candidates");
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
	{
		fprintf(stderr, "SDL video not available: %s\n", SDL_GetError());
		return false;
	}
	s_videoReady = true;
	return true;
}

void shutdownVideo()
{
	if (!s_videoReady)
		return;
	s_dialogParent = nullptr;
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
	SDL_Quit();
	s_videoReady = false;
}

bool videoReady()
{
	return s_videoReady;
}

bool displayIsVisible()
{
	if (!s_videoReady)
		return false;
	const char *driver = SDL_GetCurrentVideoDriver();
	return driver != nullptr && SDL_strcmp(driver, "dummy") != 0 && SDL_strcmp(driver, "offscreen") != 0;
}

void setDialogsAllowed(bool allowed)
{
	s_dialogsAllowed = allowed;
}

bool canShowDialogs()
{
	const char *suppressed = getenv("GZH_NO_DIALOGS");
	return s_dialogsAllowed && (suppressed == nullptr || *suppressed == 0) && displayIsVisible() && SDL_IsMainThread();
}

void installWindowHooks()
{
	g_gzhWindowHooks.messageBox = messageBoxHandler;
	g_gzhWindowHooks.screenSize = screenSize;
	g_gzhWindowHooks.showWindow = showWindow;
	g_gzhWindowHooks.openPath = openPath;
}

void setDialogParent(SDL_Window *window)
{
	s_dialogParent = window;
}

int showDialog(SDL_Window *parent, const char *text, const char *caption, unsigned int type)
{
	if (!canShowDialogs())
		return 0;

	DialogButton buttons[3];
	int count = 0;
	switch (type & 0xF)
	{
	case MB_OKCANCEL:
		buttons[0] = { IDOK, "OK" };
		buttons[1] = { IDCANCEL, "Cancel" };
		count = 2;
		break;
	case MB_ABORTRETRYIGNORE:
		buttons[0] = { IDABORT, "Abort" };
		buttons[1] = { IDRETRY, "Retry" };
		buttons[2] = { IDIGNORE, "Ignore" };
		count = 3;
		break;
	case MB_YESNOCANCEL:
		buttons[0] = { IDYES, "Yes" };
		buttons[1] = { IDNO, "No" };
		buttons[2] = { IDCANCEL, "Cancel" };
		count = 3;
		break;
	case MB_YESNO:
		buttons[0] = { IDYES, "Yes" };
		buttons[1] = { IDNO, "No" };
		count = 2;
		break;
	case MB_RETRYCANCEL:
		buttons[0] = { IDRETRY, "Retry" };
		buttons[1] = { IDCANCEL, "Cancel" };
		count = 2;
		break;
	default:
		buttons[0] = { IDOK, "OK" };
		count = 1;
		break;
	}

	// Enter takes the default button (MB_DEFBUTTON1..3), Escape the one Windows would take: Cancel,
	// else No, else the only button. Abort/Retry/Ignore cannot be escaped.
	const int defaultIndex = static_cast<int>((type >> 8) & 0xF);
	SDL_MessageBoxButtonData data[3] = {};
	for (int i = 0; i < count; ++i)
	{
		data[i].buttonID = buttons[i].id;
		data[i].text = buttons[i].label;
		if (i == (defaultIndex < count ? defaultIndex : 0))
			data[i].flags |= SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
		if (buttons[i].id == IDCANCEL || (buttons[i].id == IDNO && count == 2) || count == 1)
			data[i].flags |= SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
	}

	SDL_MessageBoxData box = {};
	const unsigned int icon = type & 0xF0;
	box.flags = SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT | (icon == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR
		: icon == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION);
	box.window = parent;
	box.title = caption != nullptr ? caption : "";
	box.message = text != nullptr ? text : "";
	box.numbuttons = count;
	box.buttons = data;

	// the dialog needs a free, visible cursor
	SDL_Window *held = parent != nullptr && SDL_GetWindowMouseGrab(parent) ? parent : nullptr;
	const bool relative = parent != nullptr && SDL_GetWindowRelativeMouseMode(parent);
	const bool hidden = !SDL_CursorVisible();
	if (held != nullptr)
		SDL_SetWindowMouseGrab(held, false);
	if (relative)
		SDL_SetWindowRelativeMouseMode(parent, false);
	if (hidden)
		SDL_ShowCursor();

	int answer = 0;
	const bool shown = SDL_ShowMessageBox(&box, &answer);
	if (!shown)
		fprintf(stderr, "Message box failed: %s\n", SDL_GetError());

	if (hidden)
		SDL_HideCursor();
	if (relative)
		SDL_SetWindowRelativeMouseMode(parent, true);
	if (held != nullptr)
		SDL_SetWindowMouseGrab(held, true);
	if (!shown)
		return 0;
	// a dialog closed without a button reports -1
	return answer > 0 ? answer : 0;
}

std::vector<Monitor> listMonitors()
{
	std::vector<Monitor> list;
	if (!s_videoReady)
		return list;
	int count = 0;
	SDL_DisplayID *displays = SDL_GetDisplays(&count);
	const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
	for (int i = 0; displays != nullptr && i < count; ++i)
	{
		SDL_Rect bounds = {};
		if (!SDL_GetDisplayBounds(displays[i], &bounds))
			continue;
		SDL_Rect work = bounds;
		SDL_GetDisplayUsableBounds(displays[i], &work);
		Monitor monitor;
		monitor.display = displays[i];
		const char *name = SDL_GetDisplayName(displays[i]);
		monitor.name = name != nullptr ? name : "";
		monitor.x = bounds.x;
		monitor.y = bounds.y;
		monitor.width = bounds.w;
		monitor.height = bounds.h;
		monitor.workX = work.x;
		monitor.workY = work.y;
		monitor.workWidth = work.w;
		monitor.workHeight = work.h;
		monitor.primary = displays[i] == primary;
		if (monitor.primary)
			list.insert(list.begin(), monitor);
		else
			list.push_back(monitor);
	}
	SDL_free(displays);
	return list;
}

bool clipboardText(std::wstring &text)
{
	text.clear();
	if (!s_videoReady || !SDL_HasClipboardText())
		return false;
	char *utf8 = SDL_GetClipboardText();
	if (utf8 != nullptr)
		text = GzhWideFromUtf8(utf8);
	SDL_free(utf8);
	return !text.empty();
}

bool setClipboardText(const std::wstring &text)
{
	return s_videoReady && SDL_SetClipboardText(GzhUtf8FromWide(text.c_str()).c_str());
}

}	// namespace SdlDevice
