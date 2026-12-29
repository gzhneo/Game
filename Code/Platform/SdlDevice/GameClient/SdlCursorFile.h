/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlCursorFile.h -- reads Windows cursor files (.cur, animated .ani) and makes SDL cursors of them.
// Needs no engine header. The input is untrusted (mods): every size and offset is checked.

#pragma once

#ifndef SDLDEVICE_SDLCURSORFILE_H
#define SDLDEVICE_SDLCURSORFILE_H

#include <cstddef>
#include <cstdint>
#include <vector>

struct SDL_Cursor;

namespace SdlDevice
{

struct CursorFrame
{
	int width = 0;
	int height = 0;
	int hotX = 0;
	int hotY = 0;
	std::uint32_t durationMs = 0;	///< 0: a still cursor
	std::vector<std::uint8_t> rgba;	///< width * height * 4 bytes, top row first
};

/// The frames in playing order; of several images in a file the one closest to `wantedSize` pixels
/// (32 is the system size). FALSE if the data is not a cursor file this reader knows.
bool parseCursorFile(const void *data, std::size_t size, int wantedSize, std::vector<CursorFrame> &frames);

/// `pixels` > 0 scales the cursor to that size. nullptr on failure; destroy with SDL_DestroyCursor.
SDL_Cursor *createCursor(const std::vector<CursorFrame> &frames, int pixels);

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLCURSORFILE_H
