/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Compiler and C runtime spellings the sources use besides standard C++ (MSVC keywords, CRT names).
//
// Under _WIN32 (MSVC and MinGW) this header defines nothing: the compiler and the Windows headers
// provide these names. Everywhere else (GCC and clang for Linux) it maps them to the standard or
// POSIX equivalent. It holds only names that map one to one onto a standard or compiler feature;
// nothing that needs the operating system.
#pragma once

#ifndef GZH_COMPAT_H
#define GZH_COMPAT_H

// A signed integer as wide as the Windows long (32 bit); long itself is 64 bit on LP64 systems.
// Same type as LONG, without needing the Windows headers.
#if defined(_WIN32)
typedef long GzhLong32;
typedef unsigned long GzhULong32;
#else
typedef int GzhLong32;
typedef unsigned int GzhULong32;
#endif

#if !defined(_WIN32)

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>

// ---- C runtime names ----
// Windows has `struct _stat` and the function _stat, POSIX the same pair without the underscore.
#include <sys/stat.h>
#define _stat stat
#define _S_IFMT S_IFMT
#define _S_IFDIR S_IFDIR
#define _S_IFREG S_IFREG
// "May be read" and "may be written" for everybody; the umask of the process narrows them.
#define _S_IREAD (S_IRUSR | S_IRGRP | S_IROTH)
#define _S_IWRITE (S_IWUSR | S_IWGRP | S_IWOTH)

// ---- keywords and calling conventions (x64 has a single convention, so these are empty) ----
#define __int64 long long
#define __forceinline inline __attribute__((always_inline))
#define __cdecl
#define _cdecl
#define __stdcall
#define __fastcall
#define __declspec(x)

// ---- case-insensitive comparison and case conversion ----
inline int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
inline int strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }
inline int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
inline int _strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }

// Wide comparison; like _wcsicmp it follows the current locale.
inline int wcsicmp(const wchar_t *a, const wchar_t *b) { return wcscasecmp(a, b); }
inline int wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n) { return wcsncasecmp(a, b, n); }
inline int _wcsicmp(const wchar_t *a, const wchar_t *b) { return wcscasecmp(a, b); }
inline int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n) { return wcsncasecmp(a, b, n); }

inline int iswascii(wint_t c) { return c < 128; }

inline char *strlwr(char *s)
{
	for (char *p = s; *p != '\0'; ++p)
		if (*p >= 'A' && *p <= 'Z')
			*p = static_cast<char>(*p + ('a' - 'A'));
	return s;
}
inline char *strupr(char *s)
{
	for (char *p = s; *p != '\0'; ++p)
		if (*p >= 'a' && *p <= 'z')
			*p = static_cast<char>(*p - ('a' - 'A'));
	return s;
}
inline char *_strlwr(char *s) { return strlwr(s); }
inline char *_strupr(char *s) { return strupr(s); }
inline char *_strdup(const char *s) { return strdup(s); }

// ---- TCHAR string functions (TCHAR is char) ----
#define _tcscmp strcmp
#define _tcsicmp stricmp
#define _tcslen strlen
#define _tcsclen strlen
#define _tcscpy strcpy

// ---- integer to text ----
// Like the Windows itoa: digits in the given radix (2 to 36), a minus sign only for radix 10.
inline char *_itoa(int value, char *buffer, int radix)
{
	char digits[40];
	int n = 0;
	const bool negative = (radix == 10) && (value < 0);
	unsigned int v = negative ? 0u - static_cast<unsigned int>(value) : static_cast<unsigned int>(value);
	do
	{
		const unsigned int d = v % static_cast<unsigned int>(radix);
		digits[n++] = static_cast<char>(d < 10 ? '0' + d : 'a' + (d - 10));
		v /= static_cast<unsigned int>(radix);
	} while (v != 0);
	char *out = buffer;
	if (negative)
		*out++ = '-';
	while (n > 0)
		*out++ = digits[--n];
	*out = '\0';
	return buffer;
}
inline char *itoa(int value, char *buffer, int radix) { return _itoa(value, buffer, radix); }

// ---- formatted output ----
// MSVC's _vsnprintf returns -1 when the output does not fit, snprintf returns the length it would
// need. Callers test for < 0 and retry or truncate, so the Windows result is reproduced (the buffer is
// still terminated, which MSVC does not guarantee).
inline int _vsnprintf(char *buffer, size_t count, const char *format, va_list args)
{
	const int n = vsnprintf(buffer, count, format, args);
	return (n < 0 || static_cast<size_t>(n) >= count) ? -1 : n;
}
inline int _snprintf(char *buffer, size_t count, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	const int n = _vsnprintf(buffer, count, format, args);
	va_end(args);
	return n;
}

// Same contract for wide output. Caveat: %s in a wide format means a wide string on Windows and a narrow
// one in vswprintf; formats that rely on it need %ls here.
inline int _vsnwprintf(wchar_t *buffer, size_t count, const wchar_t *format, va_list args)
{
	const int n = vswprintf(buffer, count, format, args);
	return (n < 0 || static_cast<size_t>(n) >= count) ? -1 : n;
}

// ---- the bounds checking variants ----
// Only the truncating forms: _snprintf_s cuts the text at the buffer and returns -1 then; strcpy_s leaves an
// empty string and returns ERANGE when the source does not fit (Windows ends the program there).
#define _TRUNCATE (static_cast<size_t>(-1))

inline int _vsnprintf_s(char *buffer, size_t size, size_t count, const char *format, va_list args)
{
	const size_t limit = (count != _TRUNCATE && count < size) ? count + 1 : size;
	const int n = vsnprintf(buffer, limit, format, args);
	return (n < 0 || static_cast<size_t>(n) >= limit) ? -1 : n;
}
inline int _snprintf_s(char *buffer, size_t size, size_t count, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	const int n = _vsnprintf_s(buffer, size, count, format, args);
	va_end(args);
	return n;
}
inline int strcpy_s(char *destination, size_t size, const char *source)
{
	const size_t length = strlen(source);
	if (length >= size)
	{
		if (size > 0)
			destination[0] = '\0';
		return ERANGE;
	}
	memcpy(destination, source, length + 1);
	return 0;
}
inline int strncat_s(char *destination, size_t size, const char *source, size_t count)
{
	const size_t used = strnlen(destination, size);
	if (used >= size)
		return EINVAL;
	const size_t room = size - used - 1;
	const size_t wanted = strnlen(source, count);
	const size_t length = wanted < room ? wanted : room;
	memcpy(destination + used, source, length);
	destination[used + length] = '\0';
	return 0;
}

// ---- kernel32 string functions ----
inline int lstrlen(const char *s) { return s != NULL ? static_cast<int>(strlen(s)) : 0; }
// copies at most size - 1 characters and terminates
inline char *lstrcpyn(char *destination, const char *source, int size)
{
	if (size <= 0)
		return destination;
	const size_t length = strnlen(source, static_cast<size_t>(size) - 1);
	memcpy(destination, source, length);
	destination[length] = '\0';
	return destination;
}

inline char *lstrcpy(char *to, const char *from) { return strcpy(to, from); }
inline int lstrcmp(const char *a, const char *b) { return strcmp(a, b); }
inline int lstrcmpi(const char *a, const char *b) { return strcasecmp(a, b); }

// a * b / c with a 64 bit product, rounded to the nearest (halves away from zero); -1 for c == 0 or overflow.
inline int MulDiv(int a, int b, int c)
{
	if (c == 0)
		return -1;
	long long product = static_cast<long long>(a) * b;
	long long divisor = c;
	if (divisor < 0) { divisor = -divisor; product = -product; }
	const long long result = (product >= 0 ? product + divisor / 2 : product - divisor / 2) / divisor;
	return (result > 2147483647LL || result < -2147483647LL - 1) ? -1 : static_cast<int>(result);
}

// ---- numbers ----
// Rotation of a 32 bit value, as on Windows where unsigned long has 32 bits.
inline unsigned long _lrotl(unsigned long value, int shift)
{
	const unsigned int v = static_cast<unsigned int>(value);
	const unsigned int s = static_cast<unsigned int>(shift) & 31u;
	return static_cast<unsigned long>(s == 0 ? v : ((v << s) | (v >> (32u - s))));
}
#define __min(a, b) (((a) < (b)) ? (a) : (b))
#define __max(a, b) (((a) > (b)) ? (a) : (b))
inline int _isnan(double x) { return isnan(x); }
inline int _finite(double x) { return isfinite(x); }

// Atomically sets bit `bit` of the 32 bit word at `address` and returns its previous value (the
// Windows `long` is 32 bits wide; the callers pass a pointer to a 32 bit object).
inline unsigned char _interlockedbittestandset(long *address, long bit)
{
	const unsigned int mask = 1u << (static_cast<unsigned int>(bit) & 31u);
	return (__atomic_fetch_or(reinterpret_cast<unsigned int *>(address), mask, __ATOMIC_SEQ_CST) & mask) != 0;
}

// ---- debugger ----
#if defined(__has_builtin)
#if __has_builtin(__builtin_debugtrap)
#define __debugbreak() __builtin_debugtrap()
#endif
#endif
#if !defined(__debugbreak)
#define __debugbreak() __asm__ volatile("int3")
#endif
// a function, so that ::DebugBreak() compiles
inline void DebugBreak() { __debugbreak(); }

#endif // !_WIN32

#endif // GZH_COMPAT_H
