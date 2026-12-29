/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlSystem.h -- the SDL video subsystem, message boxes, monitors and the clipboard. Needs no engine
// header. All functions belong to the main thread.

#pragma once

#ifndef SDLDEVICE_SDLSYSTEM_H
#define SDLDEVICE_SDLSYSTEM_H

#include <string>
#include <vector>

struct SDL_Window;

namespace SdlDevice
{

/// Starts the video subsystem (once). FALSE without a usable display; the reason is logged.
bool initVideo();
void shutdownVideo();
bool videoReady();
/// A display somebody can look at: video is running on another driver than "dummy" or "offscreen".
bool displayIsVisible();

/// Message boxes open a dialog only after this; else they are written to standard error and get the
/// default answer. The program entry turns it on for runs that somebody watches.
void setDialogsAllowed(bool allowed);
/// A dialog would open now: allowed, visible display, main thread, GZH_NO_DIALOGS not set.
bool canShowDialogs();
/// Fills the window hooks of GzhSystem.h: message boxes (showDialog), screen size, hiding the window,
/// opening folders.
void installWindowHooks();
/// Windows-style message box (MB_* button sets, ID* results). Returns 0 if no dialog can be shown.
int showDialog(SDL_Window *parent, const char *text, const char *caption, unsigned int type);
/// The window message boxes belong to; nullptr for none.
void setDialogParent(SDL_Window *window);

struct Monitor
{
	unsigned int display = 0;		///< SDL_DisplayID
	std::string name;				///< SDL's display name
	int x = 0, y = 0, width = 0, height = 0;
	int workX = 0, workY = 0, workWidth = 0, workHeight = 0;
	bool primary = false;
};
/// The primary monitor first, then the others in the order SDL lists them.
std::vector<Monitor> listMonitors();

/// Clipboard text; false if there is none.
bool clipboardText(std::wstring &text);
bool setClipboardText(const std::wstring &text);

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLSYSTEM_H
