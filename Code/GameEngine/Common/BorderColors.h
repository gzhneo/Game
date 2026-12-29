/*
**	Command & Conquer Generals(tm) / Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**	Modified by GZH Neo, Copyright (C) 2026 GZH Neo
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/


// jkmcd
#pragma once

#include "Lib/GzhCompat.h"

struct BorderColor
{
	const char *m_colorName;	// C++20: const
	GzhLong32 m_borderColor;
};

const BorderColor BORDER_COLORS[] = 
{
	{ "Orange",					static_cast<GzhLong32>(0xFFFF8700), },
	{ "Green",					static_cast<GzhLong32>(0xFF00FF00), },
	{ "Blue",						static_cast<GzhLong32>(0xFF0000FF), },
	{ "Cyan",						static_cast<GzhLong32>(0xFF00FFFF), },
	{ "Magenta",				static_cast<GzhLong32>(0xFFFF00FF), },
	{ "Yellow",					static_cast<GzhLong32>(0xFFFFFF00), },
	{ "Purple",					static_cast<GzhLong32>(0xFF9E00FF), },
	{ "Pink",						static_cast<GzhLong32>(0xFFFF8670), },
};

const GzhLong32 BORDER_COLORS_SIZE = sizeof(BORDER_COLORS) / sizeof (BORDER_COLORS[0]);
