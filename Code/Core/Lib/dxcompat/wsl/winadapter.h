/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// DirectXTex.h includes <wsl/winadapter.h> when it is not built for Windows. The header of that name
// in DirectX-Headers declares its own BOOL and HWND, which differ from the engine's (Lib/GzhTypes.h).
// This directory stands before the library's in the include path, so the engine gets these names
// from its own header. Only what DirectXTex.h uses is added here; the library itself is built with
// the headers of DirectX-Headers, whose HRESULT, DWORD and BYTE have the same widths.

#pragma once

#include "Lib/GzhTypes.h"

#define DEFINE_ENUM_FLAG_OPERATORS(ENUMTYPE) \
	extern "C++" { \
	inline constexpr ENUMTYPE operator|(ENUMTYPE a, ENUMTYPE b) noexcept { return static_cast<ENUMTYPE>(static_cast<int>(a) | static_cast<int>(b)); } \
	inline ENUMTYPE &operator|=(ENUMTYPE &a, ENUMTYPE b) noexcept { return a = a | b; } \
	inline constexpr ENUMTYPE operator&(ENUMTYPE a, ENUMTYPE b) noexcept { return static_cast<ENUMTYPE>(static_cast<int>(a) & static_cast<int>(b)); } \
	inline ENUMTYPE &operator&=(ENUMTYPE &a, ENUMTYPE b) noexcept { return a = a & b; } \
	inline constexpr ENUMTYPE operator~(ENUMTYPE a) noexcept { return static_cast<ENUMTYPE>(~static_cast<int>(a)); } \
	inline constexpr ENUMTYPE operator^(ENUMTYPE a, ENUMTYPE b) noexcept { return static_cast<ENUMTYPE>(static_cast<int>(a) ^ static_cast<int>(b)); } \
	inline ENUMTYPE &operator^=(ENUMTYPE &a, ENUMTYPE b) noexcept { return a = a ^ b; } \
	}
