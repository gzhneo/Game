/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// fontraster.h -----------------------------------------------------------------------------------
//
// The text rasteriser of the platforms without GDI: FreeType draws, fontconfig finds the font. The
// sizes follow the rules of CreateFont and GetTextMetrics, because the layout of the user interface
// depends on them. Not built under Windows.
// ------------------------------------------------------------------------------------------------

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef FONTRASTER_H
#define FONTRASTER_H

#if !defined(_WIN32)

#include <map>
#include <string>

struct FontRasterMetrics
{
	int height;		///< tmHeight: ascent plus descent
	int ascent;		///< tmAscent
	int overhang;	///< tmOverhang: 0 for the outline fonts drawn here
};

class FontRaster
{
public:
	/// height and width as lfHeight and lfWidth of CreateFont (height < 0: size of the em square,
	/// > 0: height of the cell; width 0: the font's own, else the average character width).
	/// nullptr if no font can be opened.
	static FontRaster* Create(const char* family, int height, int width, bool bold);
	~FontRaster();

	const FontRasterMetrics&	Metrics() const		{ return m_metrics; }
	/// The file in use (for the log and the tests).
	const char*					File() const		{ return m_file.c_str(); }

	/// Draws the character into a black image of 24 bits per pixel (white, anti-aliased) with its cell
	/// at (x, 0), as ExtTextOut does with TA_TOP, and gives the character's advance. Characters the
	/// font lacks come from another font of the system that has them.
	bool	Draw(wchar_t ch, unsigned char* bits, int stride, int width, int height, int x, int* advance);

private:
	struct Face;

	FontRaster() = default;
	FontRaster(const FontRaster&) = delete;
	FontRaster& operator=(const FontRaster&) = delete;

	Face*	Fallback(wchar_t ch);

	Face*						m_face = nullptr;
	std::map<std::string, Face*>	m_fallbacks;
	std::map<wchar_t, Face*>	m_fallback_of;
	FontRasterMetrics			m_metrics = {};
	std::string					m_file;
	long						m_stretch = 0x10000;	///< horizontal factor, 16.16
	int							m_pixels_y = 0;
	bool						m_bold = false;
};

/// Makes the fonts of a file known to the search for the rest of the run (AddFontResource).
bool Font_Raster_Add_File(const char* path);
/// Forgets the files added (RemoveFontResource; fontconfig only drops all of them together).
void Font_Raster_Remove_Files();

#endif // !_WIN32

#endif // FONTRASTER_H
