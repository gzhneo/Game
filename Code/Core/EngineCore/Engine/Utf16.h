/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// Utf16.h -- text as UTF-16LE code units, the one text format of files, save games, replays and
// network packets.
//
// The game keeps text as wchar_t. On Windows that is a UTF-16 code unit already, so a text goes into a
// file or packet as it is. Elsewhere wchar_t holds a whole code point; this header converts at the
// edge: a code point above U+FFFF becomes a surrogate pair, a pair read from a file becomes one
// code point. Every length field in a file or packet counts UTF-16 code units, not wchar_t.
//
// A single surrogate (in the text or in the file) passes through unchanged, so a file read and written
// again keeps its bytes. A value above U+10FFFF has no UTF-16 form and is written as U+FFFD.
#pragma once
#ifndef ENGINE_UTF16_H
#define ENGINE_UTF16_H

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace Engine
{

static_assert(std::endian::native == std::endian::little, "the file and packet formats are little endian");

namespace Utf16
{

/// Largest value Unicode defines.
constexpr std::uint32_t MAX_CODE_POINT = 0x10FFFFu;
constexpr std::uint32_t REPLACEMENT = 0xFFFDu;

inline bool isHighSurrogate(std::uint32_t unit) { return unit >= 0xD800u && unit <= 0xDBFFu; }
inline bool isLowSurrogate(std::uint32_t unit) { return unit >= 0xDC00u && unit <= 0xDFFFu; }

/// Number of UTF-16 code units the text takes. Ch is a character type of any width; with a width of
/// 16 bit or less the units are the characters themselves.
template <class Ch>
inline std::size_t unitCount(const Ch *text, std::size_t length)
{
	if constexpr (sizeof(Ch) <= 2) {
		(void)text;
		return length;
	} else {
		std::size_t units = 0;
		for (std::size_t i = 0; i < length; ++i) {
			const std::uint32_t c = static_cast<std::uint32_t>(text[i]);
			units += (c > 0xFFFFu && c <= MAX_CODE_POINT) ? 2u : 1u;
		}
		return units;
	}
}

/// Writes the UTF-16 code units of the text to out, which has room for unitCount() units. Returns the
/// number written.
template <class Ch>
inline std::size_t encode(const Ch *text, std::size_t length, std::uint16_t *out)
{
	std::size_t n = 0;
	for (std::size_t i = 0; i < length; ++i) {
		if constexpr (sizeof(Ch) <= 2) {
			out[n++] = static_cast<std::uint16_t>(text[i]);
		} else {
			std::uint32_t c = static_cast<std::uint32_t>(text[i]);
			if (c > MAX_CODE_POINT) {
				c = REPLACEMENT;
			}
			if (c > 0xFFFFu) {
				c -= 0x10000u;
				out[n++] = static_cast<std::uint16_t>(0xD800u + (c >> 10));
				out[n++] = static_cast<std::uint16_t>(0xDC00u + (c & 0x3FFu));
			} else {
				out[n++] = static_cast<std::uint16_t>(c);
			}
		}
	}
	return n;
}

/// Reads UTF-16 code units from little endian bytes (any alignment) into characters. out has room for
/// `units` characters; the result is never longer. Returns the number of characters written. With a
/// character width of 16 bit or less every unit is one character.
template <class Ch>
inline std::size_t decode(const void *bytes, std::size_t units, Ch *out)
{
	const unsigned char *b = static_cast<const unsigned char *>(bytes);
	auto unitAt = [b](std::size_t i) -> std::uint32_t {
		return static_cast<std::uint32_t>(b[2 * i]) | (static_cast<std::uint32_t>(b[2 * i + 1]) << 8);
	};
	std::size_t n = 0;
	for (std::size_t i = 0; i < units; ++i) {
		const std::uint32_t unit = unitAt(i);
		if constexpr (sizeof(Ch) <= 2) {
			out[n++] = static_cast<Ch>(unit);
		} else {
			if (isHighSurrogate(unit) && i + 1 < units && isLowSurrogate(unitAt(i + 1))) {
				out[n++] = static_cast<Ch>(0x10000u + ((unit - 0xD800u) << 10) + (unitAt(i + 1) - 0xDC00u));
				++i;
			} else {
				out[n++] = static_cast<Ch>(unit);
			}
		}
	}
	return n;
}

/// The UTF-16 form of a wchar_t text. With a 16 bit wchar_t it only points at the original text (no copy,
/// the text must outlive this object); otherwise it owns the converted units.
class WideText
{
public:
	WideText(const wchar_t *text, std::size_t length)
	{
		if constexpr (sizeof(wchar_t) == 2) {
			m_units = reinterpret_cast<const std::uint16_t *>(text);
			m_size = length;
		} else {
			m_owned.resize(unitCount(text, length));
			encode(text, length, m_owned.data());
			m_units = m_owned.data();
			m_size = m_owned.size();
		}
	}
	WideText(const WideText &) = delete;
	WideText &operator=(const WideText &) = delete;

	/// Number of code units (what a length field holds).
	std::size_t size() const { return m_size; }
	const std::uint16_t *units() const { return m_units; }
	/// The units as bytes, as they go into a file or packet.
	const void *bytes() const { return m_units; }
	std::size_t byteSize() const { return m_size * sizeof(std::uint16_t); }

private:
	const std::uint16_t *m_units = nullptr;
	std::size_t m_size = 0;
	std::vector<std::uint16_t> m_owned;
};

/// The text of `units` UTF-16 code units in little endian bytes, as wchar_t.
inline std::wstring wideFromBytes(const void *bytes, std::size_t units)
{
	std::wstring result(units, L'\0');
	result.resize(decode(bytes, units, result.data()));
	return result;
}

/// Writes the text and a terminating zero unit to the file. False if the file did not take all of it.
inline bool writeZeroTerminated(std::FILE *file, const wchar_t *text, std::size_t length)
{
	const WideText utf16(text, length);
	const std::uint16_t zero = 0;
	return (utf16.size() == 0 || std::fwrite(utf16.units(), sizeof(std::uint16_t), utf16.size(), file) == utf16.size())
		&& std::fwrite(&zero, sizeof(zero), 1, file) == 1;
}

/// Reads code units from the file up to the zero unit or the end of the file. At most maxUnits units
/// are kept; the rest is read and dropped.
inline std::wstring readZeroTerminated(std::FILE *file, std::size_t maxUnits)
{
	std::vector<unsigned char> bytes;
	std::size_t units = 0;
	for (;;) {
		unsigned char pair[2];
		if (std::fread(pair, 1, 2, file) != 2) {
			break;
		}
		if (pair[0] == 0 && pair[1] == 0) {
			break;
		}
		if (units < maxUnits) {
			bytes.push_back(pair[0]);
			bytes.push_back(pair[1]);
			++units;
		}
	}
	return wideFromBytes(bytes.data(), units);
}

} // namespace Utf16

} // namespace Engine

#endif
