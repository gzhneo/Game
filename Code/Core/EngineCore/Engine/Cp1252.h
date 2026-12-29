/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// Cp1252.h -- conversion between narrow text in Windows code page 1252 and wide text.
//
// The slot list of a game (sent to the other players and stored in a replay) holds player names in the
// ANSI code page of the machine. This is the conversion the Windows functions give for code page 1252,
// so the bytes are the same on every platform.
//
// Narrow to wide: every byte is a character; 0x80 to 0x9F map as in the Windows table (the five
// undefined bytes 0x81, 0x8D, 0x8F, 0x90 and 0x9D keep their value, as Windows does).
// Wide to narrow: a character with a code page 1252 form becomes that byte; any other character
// becomes '?'. The "best fit" replacements Windows makes for some other characters (for example a
// letter with a macron to its plain letter) are not reproduced.
#pragma once
#ifndef ENGINE_CP1252_H
#define ENGINE_CP1252_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Engine
{
namespace Cp1252
{

/// The code point of a byte of the range 0x80 to 0x9F.
inline std::uint32_t highRangeCodePoint(unsigned char byte)
{
	static const std::uint16_t table[32] = {
		0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
		0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
	};
	return table[byte - 0x80u];
}

inline std::uint32_t toCodePoint(unsigned char byte)
{
	return (byte >= 0x80u && byte <= 0x9Fu) ? highRangeCodePoint(byte) : byte;
}

/// The byte of a code point, or '?' if the code page has none.
inline char fromCodePoint(std::uint32_t codePoint)
{
	if (codePoint < 0x80u || (codePoint >= 0xA0u && codePoint <= 0xFFu)) {
		return static_cast<char>(codePoint);
	}
	for (unsigned byte = 0x80u; byte <= 0x9Fu; ++byte) {
		if (highRangeCodePoint(static_cast<unsigned char>(byte)) == codePoint) {
			return static_cast<char>(byte);
		}
	}
	return '?';
}

/// Ch is wchar_t or any wider or narrower character type.
template <class Ch>
inline std::basic_string<Ch> toWide(std::string_view text)
{
	std::basic_string<Ch> result;
	result.reserve(text.size());
	for (char c : text) {
		result.push_back(static_cast<Ch>(toCodePoint(static_cast<unsigned char>(c))));
	}
	return result;
}

/// A character of 16 bit or less is a UTF-16 unit: a surrogate (half of a character above U+FFFF) is a
/// character without a code page 1252 form and becomes one '?' for the pair. A wider character is one
/// code point. A negative value has no form either.
template <class Ch>
inline std::string fromWide(const Ch *text, std::size_t length)
{
	std::string result;
	result.reserve(length);
	for (std::size_t i = 0; i < length; ++i) {
		const std::uint32_t c = static_cast<std::uint32_t>(text[i]);
		if constexpr (sizeof(Ch) <= 2) {
			if (c >= 0xD800u && c <= 0xDBFFu && i + 1 < length
				&& static_cast<std::uint32_t>(text[i + 1]) >= 0xDC00u && static_cast<std::uint32_t>(text[i + 1]) <= 0xDFFFu) {
				result.push_back('?');
				++i;
				continue;
			}
		}
		result.push_back(fromCodePoint(c));
	}
	return result;
}

} // namespace Cp1252
} // namespace Engine

#endif
