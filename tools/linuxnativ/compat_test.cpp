/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Self-test of Code/Core/Lib/GzhCompat.h and GzhTypes.h on a native Linux compiler: the CRT spellings
// give the results the Windows functions give, and the Windows types have the Windows widths.
//   g++ -std=c++20 -I Code/Core tools/linuxnativ/compat_test.cpp -o compat_test && ./compat_test
#include "Lib/GzhTypes.h"
#include "Lib/GzhCompat.h"

#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) \
	do \
	{ \
		if (!(cond)) \
		{ \
			printf("FAILED line %d: %s\n", __LINE__, #cond); \
			++failures; \
		} \
	} while (0)

static int formatInto(char *buffer, size_t count, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	const int n = _vsnprintf(buffer, count, format, args);
	va_end(args);
	return n;
}

int main()
{
	// Windows value types
	CHECK(sizeof(DWORD) == 4 && sizeof(LONG) == 4 && sizeof(HRESULT) == 4 && sizeof(BOOL) == 4);
	CHECK(sizeof(SYSTEMTIME) == 16 && sizeof(RECT) == 16 && sizeof(POINT) == 8);
	CHECK(SUCCEEDED(S_OK) && FAILED(E_FAIL) && SUCCEEDED(S_FALSE));
	CHECK(FALSE == 0 && TRUE == 1);

	// case-insensitive comparison
	CHECK(stricmp("AbC", "aBc") == 0 && _stricmp("abc", "abd") < 0 && strnicmp("ABCx", "abcY", 3) == 0);
	CHECK(_wcsicmp(L"AbC", L"aBc") == 0 && _wcsnicmp(L"ABCx", L"abcY", 3) == 0);
	char text[16];
	strcpy(text, "MiXeD 1");
	CHECK(strcmp(strlwr(text), "mixed 1") == 0 && strcmp(strupr(text), "MIXED 1") == 0);
	CHECK(iswascii(L'a') && !iswascii(L'\x00e4'));

	// itoa
	char number[40];
	CHECK(strcmp(itoa(0, number, 10), "0") == 0);
	CHECK(strcmp(itoa(-123, number, 10), "-123") == 0);
	CHECK(strcmp(itoa(255, number, 16), "ff") == 0);
	CHECK(strcmp(itoa(INT_MIN, number, 10), "-2147483648") == 0);
	CHECK(strcmp(itoa(-1, number, 16), "ffffffff") == 0);
	CHECK(strcmp(_itoa(5, number, 2), "101") == 0);

	// _vsnprintf: the length, or -1 when the output does not fit
	char small[8];
	CHECK(formatInto(small, sizeof(small), "%d", 12345) == 5 && strcmp(small, "12345") == 0);
	CHECK(formatInto(small, sizeof(small), "%s", "far too long") == -1 && small[sizeof(small) - 1] == '\0');
	CHECK(_snprintf(small, sizeof(small), "%d", 7) == 1);

	// 32 bit rotation and atomics
	CHECK(_lrotl(0x80000001ul, 1) == 3ul);
	CHECK(_lrotl(0x12345678ul, 0) == 0x12345678ul);
	CHECK(_lrotl(0x12345678ul, 8) == 0x34567812ul);
	unsigned int flag = 0;
	CHECK(_interlockedbittestandset(reinterpret_cast<long *>(&flag), 0) == 0);
	CHECK(_interlockedbittestandset(reinterpret_cast<long *>(&flag), 0) == 1);
	CHECK(flag == 1u);
	LONG counter = 0;
	CHECK(InterlockedIncrement(&counter) == 1 && InterlockedIncrement(&counter) == 2 && InterlockedDecrement(&counter) == 1);

	// min and max names of the keywords
	CHECK(__min(3, 4) == 3 && __max(3, 4) == 4);
	__int64 wide = 1;
	CHECK(sizeof(wide) == 8);

	if (failures == 0)
		printf("compat self-test: all passed\n");
	return failures == 0 ? 0 : 1;
}
