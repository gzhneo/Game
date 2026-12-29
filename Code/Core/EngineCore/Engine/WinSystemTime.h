/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// WinSystemTime.h -- the 16 bytes of the Windows SYSTEMTIME structure as a file format: eight
// little endian 16-bit fields (year, month, day of week, day, hour, minute, second, milliseconds).
// A replay header carries one.
#pragma once
#ifndef ENGINE_WINSYSTEMTIME_H
#define ENGINE_WINSYSTEMTIME_H

#include <cstddef>
#include <cstdint>

namespace Engine
{

struct WinSystemTime
{
	std::uint16_t year = 0;
	std::uint16_t month = 0;
	std::uint16_t dayOfWeek = 0;
	std::uint16_t day = 0;
	std::uint16_t hour = 0;
	std::uint16_t minute = 0;
	std::uint16_t second = 0;
	std::uint16_t milliseconds = 0;
};

constexpr std::size_t WIN_SYSTEMTIME_SIZE = 16;

inline void packWinSystemTime(const WinSystemTime &time, unsigned char (&out)[WIN_SYSTEMTIME_SIZE])
{
	const std::uint16_t fields[8] = { time.year, time.month, time.dayOfWeek, time.day, time.hour, time.minute, time.second, time.milliseconds };
	for (std::size_t i = 0; i < 8; ++i) {
		out[2 * i] = static_cast<unsigned char>(fields[i] & 0xFFu);
		out[2 * i + 1] = static_cast<unsigned char>(fields[i] >> 8);
	}
}

inline WinSystemTime unpackWinSystemTime(const unsigned char (&in)[WIN_SYSTEMTIME_SIZE])
{
	std::uint16_t fields[8];
	for (std::size_t i = 0; i < 8; ++i) {
		fields[i] = static_cast<std::uint16_t>(in[2 * i] | (in[2 * i + 1] << 8));
	}
	WinSystemTime time;
	time.year = fields[0];
	time.month = fields[1];
	time.dayOfWeek = fields[2];
	time.day = fields[3];
	time.hour = fields[4];
	time.minute = fields[5];
	time.second = fields[6];
	time.milliseconds = fields[7];
	return time;
}

} // namespace Engine

#endif
