/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// QuotedText.h -- quoted-printable text: every byte except an ASCII letter or digit becomes '_' and two
// hex digits. Used for texts in files and in the game description that must be plain ASCII (map names,
// player names).
//
// Wide text is quoted as the bytes of its UTF-16 code units (low byte first), so the result is the same
// on every platform whatever the width of wchar_t. The output is cut at 1023 characters; decoding takes
// at most 1023 code units or bytes.
#pragma once
#ifndef ENGINE_QUOTEDTEXT_H
#define ENGINE_QUOTEDTEXT_H

#include "Engine/Utf16.h"

#include <cstring>
#include <string>

namespace Engine
{
namespace Quoted
{

constexpr int MAX_OUT = 1023;
constexpr char MAGIC_CHAR = '_';

namespace detail
{
inline char hexDigit(int num)
{
	if (num < 0 || num > 15) {
		return '\0';
	}
	return static_cast<char>(num < 10 ? '0' + num : 'A' + (num - 10));
}

inline int hexValue(char c)
{
	if (c <= '9' && c >= '0') return c - '0';
	if (c <= 'f' && c >= 'a') return c - 'a' + 10;
	if (c <= 'F' && c >= 'A') return c - 'A' + 10;
	return 0;
}

// Appends one byte, encoded unless it is an ASCII letter or digit.
inline void appendEncoded(std::string &dest, unsigned char ch)
{
	if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
		dest.push_back(static_cast<char>(ch));
	} else {
		dest.push_back(MAGIC_CHAR);
		dest.push_back(hexDigit(ch >> 4));
		dest.push_back(hexDigit(ch & 0xf));
	}
}

// Decodes into dest (at most maxBytes bytes); returns the number of bytes written.
inline int decode(unsigned char *dest, int maxBytes, const unsigned char *src)
{
	int n = 0;
	while (*src && n < maxBytes) {
		unsigned char value;
		if (*src == MAGIC_CHAR) {
			if (src[1] == '\0') {
				// string ends with MAGIC_CHAR
				break;
			}
			value = static_cast<unsigned char>(hexValue(static_cast<char>(src[1])));
			src++;
			if (src[1] != '\0') {
				value = static_cast<unsigned char>((value << 4) | hexValue(static_cast<char>(src[1])));
				src++;
			}
		} else {
			value = *src;
		}
		dest[n++] = value;
		src++;
	}
	return n;
}
} // namespace detail

/// Quotes the UTF-16 code units of a wide text; a code unit takes up to six output characters.
inline std::string fromWide(const wchar_t *text, std::size_t length)
{
	const Utf16::WideText utf16(text, length);
	const unsigned char *src = static_cast<const unsigned char *>(utf16.bytes());
	const unsigned char *end = src + utf16.byteSize();
	std::string dest;
	while (src < end && !(src[0] == '\0' && src[1] == '\0') && static_cast<int>(dest.size()) + 6 <= MAX_OUT) {
		detail::appendEncoded(dest, src[0]);
		detail::appendEncoded(dest, src[1]);
		src += 2;
	}
	return dest;
}

/// Quotes a narrow text (NUL terminated).
inline std::string fromNarrow(const char *text)
{
	const unsigned char *src = reinterpret_cast<const unsigned char *>(text);
	std::string dest;
	while (src[0] != '\0' && static_cast<int>(dest.size()) + 3 <= MAX_OUT) {
		detail::appendEncoded(dest, src[0]);
		src++;
	}
	return dest;
}

/// The wide text of a quoted text (NUL terminated): its bytes are UTF-16 code units. An odd byte count
/// leaves a half code unit, completed with a zero byte; the text ends at the first zero unit.
inline std::wstring toWide(const char *quoted)
{
	unsigned char bytes[(MAX_OUT + 1) * 2];
	const int n = detail::decode(bytes, MAX_OUT * 2, reinterpret_cast<const unsigned char *>(quoted));
	std::memset(bytes + n, 0, sizeof(bytes) - static_cast<std::size_t>(n));
	std::wstring text = Utf16::wideFromBytes(bytes, MAX_OUT);
	const std::size_t end = text.find(L'\0');
	if (end != std::wstring::npos) {
		text.resize(end);
	}
	return text;
}

/// The bytes of a quoted text as a narrow text (up to the first zero byte).
inline std::string toNarrow(const char *quoted)
{
	unsigned char bytes[MAX_OUT + 1];
	const int n = detail::decode(bytes, MAX_OUT, reinterpret_cast<const unsigned char *>(quoted));
	bytes[n] = 0;
	return std::string(reinterpret_cast<const char *>(bytes));
}

} // namespace Quoted
} // namespace Engine

#endif
