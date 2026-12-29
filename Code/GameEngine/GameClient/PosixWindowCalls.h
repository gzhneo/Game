/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixWindowCalls.h -- the window calls the test script's real input commands make, under their
// Windows names; the window package implements them on the event queue. "Screen" coordinates are
// those of the client area.

#pragma once

#ifndef GAMECLIENT_POSIXWINDOWCALLS_H
#define GAMECLIENT_POSIXWINDOWCALLS_H

#include "Lib/GzhSystem.h"

#define VOID void
typedef unsigned char BOOLEAN;
#define CALLBACK

#define WM_CLOSE 0x0010
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_MOUSEMOVE 0x0200
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_MOUSEWHEEL 0x020A
#define MK_RBUTTON 0x0002

#define VK_SHIFT 0x10
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28

#define MAKELPARAM(low, high) (static_cast<LPARAM>(static_cast<uint32_t>(static_cast<uint16_t>(low)) | static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16))
#define MAKEWPARAM(low, high) (static_cast<WPARAM>(static_cast<uint32_t>(static_cast<uint16_t>(low)) | static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16))

/// Queues the message as a window event; the messages above only. Safe from any thread.
BOOL PostMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
/// The scan code of one of the virtual keys above.
UINT MapVirtualKey(UINT virtualKey, UINT mapType);

BOOL GetClientRect(HWND window, RECT *rect);
/// True while the window is minimized.
BOOL IsIconic(HWND window);
HWND GetForegroundWindow();
BOOL GetCursorPos(POINT *point);
BOOL SetCursorPos(int x, int y);
BOOL ClientToScreen(HWND window, POINT *point);
BOOL ScreenToClient(HWND window, POINT *point);

/// One-shot timers only.
typedef void (*WAITORTIMERCALLBACK)(void *parameter, BOOLEAN timerFired);
#define WT_EXECUTEONLYONCE 0x00000008
BOOL CreateTimerQueueTimer(HANDLE *timer, HANDLE queue, WAITORTIMERCALLBACK callback, void *parameter,
	DWORD dueTime, DWORD period, ULONG flags);
BOOL DeleteTimerQueueTimer(HANDLE queue, HANDLE timer, HANDLE completionEvent);

#endif	// GAMECLIENT_POSIXWINDOWCALLS_H
