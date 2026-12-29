/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// fontraster.cpp -- see fontraster.h.

#include "fontraster.h"

#if !defined(_WIN32)

#include "wwdebug.h"

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

#include <algorithm>
#include <cstring>

struct FontRaster::Face
{
	FT_Face	face = nullptr;
	bool	embolden = false;	///< bold was asked and the file is not bold: GDI thickens by one pixel
};

namespace {

// One library object for the program: FreeType and fontconfig live as long as the process, text is
// built on the main thread only.
FT_Library Library()
{
	static FT_Library library = nullptr;
	if (!library && FT_Init_FreeType(&library) != 0) library = nullptr;
	return library;
}

/// The font file fontconfig chooses for a family (or for a character, family empty).
bool Find_Font(const char* family, bool bold, unsigned long character, std::string& file, int& index, bool& is_bold)
{
	FcPattern* pattern = FcPatternCreate();
	if (!pattern) return false;
	if (family && *family) FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(family));
	FcPatternAddInteger(pattern, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
	FcPatternAddInteger(pattern, FC_SLANT, FC_SLANT_ROMAN);
	FcPatternAddBool(pattern, FC_OUTLINE, FcTrue);
	if (character != 0) {
		FcCharSet* set = FcCharSetCreate();
		if (set) {
			FcCharSetAddChar(set, static_cast<FcChar32>(character));
			FcPatternAddCharSet(pattern, FC_CHARSET, set);
			FcCharSetDestroy(set);
		}
	}
	FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
	FcDefaultSubstitute(pattern);
	FcResult result = FcResultNoMatch;
	FcPattern* match = FcFontMatch(nullptr, pattern, &result);
	FcPatternDestroy(pattern);
	if (!match) return false;
	FcChar8* path = nullptr;
	int face_index = 0, weight = FC_WEIGHT_REGULAR;
	const bool found = FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch && path;
	if (found) {
		file = reinterpret_cast<const char*>(path);
		FcPatternGetInteger(match, FC_INDEX, 0, &face_index);
		FcPatternGetInteger(match, FC_WEIGHT, 0, &weight);
		index = face_index;
		is_bold = weight >= FC_WEIGHT_DEMIBOLD;
	}
	FcPatternDestroy(match);
	return found;
}

/// value (font units) in pixels, rounded as GDI rounds the metrics.
int Scaled(long value, FT_Fixed scale)
{
	return static_cast<int>((FT_MulFix(value, scale) + 32) >> 6);
}

void Stretch(FT_Face face, long stretch)
{
	FT_Matrix matrix = { stretch, 0, 0, 0x10000 };
	FT_Set_Transform(face, &matrix, nullptr);
}

}  // namespace

FontRaster* FontRaster::Create(const char* family, int height, int width, bool bold)
{
	std::string file;
	int index = 0;
	bool file_is_bold = false;
	if (!Library() || height == 0 || !Find_Font(family, bold, 0, file, index, file_is_bold)) return nullptr;
	FT_Face face = nullptr;
	if (FT_New_Face(Library(), file.c_str(), index, &face) != 0) return nullptr;
	const TT_OS2* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));
	const long units = face->units_per_EM ? face->units_per_EM : 2048;
	long ascent = os2 ? os2->usWinAscent : 0, descent = os2 ? os2->usWinDescent : 0;
	if (ascent + descent == 0) {
		ascent = face->ascender;
		descent = -face->descender;
	}

	// Height of the em square in pixels; a positive lfHeight gives the cell, which must not get taller.
	int pixels = height < 0 ? -height : static_cast<int>(units * height / (ascent + descent));
	if (pixels < 1) pixels = 1;
	// A given width stretches the drawn glyphs, as GDI does: by the wanted average character width over the
	// font's own. The size itself stays, so hinting is that of the unstretched font.
	long stretch = 0x10000;
	if (width != 0 && os2 && os2->xAvgCharWidth > 0) {
		const long long wanted = width < 0 ? -width : width;
		stretch = static_cast<long>(wanted * units * 0x10000 / (static_cast<long long>(os2->xAvgCharWidth) * pixels));
		if (stretch < 0x400) stretch = 0x400;
	}
	if (FT_Set_Pixel_Sizes(face, static_cast<FT_UInt>(pixels), static_cast<FT_UInt>(pixels)) != 0) {
		FT_Done_Face(face);
		return nullptr;
	}
	Stretch(face, stretch);

	FontRaster* raster = new FontRaster;
	raster->m_face = new Face;
	raster->m_face->face = face;
	raster->m_face->embolden = bold && !file_is_bold;
	raster->m_file = file;
	raster->m_stretch = stretch;
	raster->m_pixels_y = pixels;
	raster->m_bold = bold;
	raster->m_metrics.ascent = Scaled(ascent, face->size->metrics.y_scale);
	raster->m_metrics.height = raster->m_metrics.ascent + Scaled(descent, face->size->metrics.y_scale);
	raster->m_metrics.overhang = 0;
	WWDEBUG_SAY(("Font: \"%s\" %d%s is drawn from %s\n", family ? family : "", height, bold ? " bold" : "", file.c_str()));
	return raster;
}

FontRaster::~FontRaster()
{
	if (m_face) FT_Done_Face(m_face->face);
	delete m_face;
	for (auto& entry : m_fallbacks) {
		FT_Done_Face(entry.second->face);
		delete entry.second;
	}
}

FontRaster::Face* FontRaster::Fallback(wchar_t ch)
{
	const auto known = m_fallback_of.find(ch);
	if (known != m_fallback_of.end()) return known->second;
	Face* result = m_face;
	std::string file;
	int index = 0;
	bool file_is_bold = false;
	if (Find_Font(nullptr, m_bold, static_cast<unsigned long>(ch), file, index, file_is_bold)) {
		const std::string key = file + "#" + std::to_string(index);
		const auto loaded = m_fallbacks.find(key);
		if (loaded != m_fallbacks.end()) {
			result = loaded->second;
		} else {
			FT_Face face = nullptr;
			if (FT_New_Face(Library(), file.c_str(), index, &face) == 0) {
				if (FT_Set_Pixel_Sizes(face, static_cast<FT_UInt>(m_pixels_y), static_cast<FT_UInt>(m_pixels_y)) == 0) {
					Stretch(face, m_stretch);
					result = new Face;
					result->face = face;
					result->embolden = m_bold && !file_is_bold;
					m_fallbacks[key] = result;
				} else {
					FT_Done_Face(face);
				}
			}
		}
		if (FT_Get_Char_Index(result->face, static_cast<FT_ULong>(ch)) == 0) result = m_face;
	}
	m_fallback_of[ch] = result;
	return result;
}

bool FontRaster::Draw(wchar_t ch, unsigned char* bits, int stride, int width, int height, int x, int* advance)
{
	std::memset(bits, 0, static_cast<size_t>(stride) * static_cast<size_t>(height));
	Face* source = m_face;
	if (FT_Get_Char_Index(source->face, static_cast<FT_ULong>(ch)) == 0) source = Fallback(ch);
	FT_Face face = source->face;
	if (FT_Load_Glyph(face, FT_Get_Char_Index(face, static_cast<FT_ULong>(ch)), FT_LOAD_DEFAULT | FT_LOAD_NO_BITMAP) != 0) return false;
	FT_GlyphSlot glyph = face->glyph;
	// A stretched advance is rounded up: that comes closest to the widths GDI gives.
	int step = static_cast<int>((glyph->advance.x + (m_stretch == 0x10000 ? 32 : 63)) >> 6);
	if (source->embolden && glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
		FT_Outline_EmboldenXY(&glyph->outline, 64, 0);
		++step;
	}
	if (advance) *advance = step;
	if (FT_Render_Glyph(glyph, FT_RENDER_MODE_NORMAL) != 0) return false;
	const FT_Bitmap& image = glyph->bitmap;
	const int left = x + glyph->bitmap_left;
	const int top = m_metrics.ascent - glyph->bitmap_top;
	for (int row = 0; row < static_cast<int>(image.rows); ++row) {
		const int line = top + row;
		if (line < 0 || line >= height) continue;
		const unsigned char* from = image.buffer + static_cast<ptrdiff_t>(row) * image.pitch;
		for (int column = 0; column < static_cast<int>(image.width); ++column) {
			const int at = left + column;
			if (at < 0 || at >= width) continue;
			unsigned char* to = bits + static_cast<ptrdiff_t>(line) * stride + static_cast<ptrdiff_t>(at) * 3;
			to[0] = to[1] = to[2] = std::max(to[0], from[column]);
		}
	}
	return true;
}

bool Font_Raster_Add_File(const char* path)
{
	return path && FcConfigAppFontAddFile(nullptr, reinterpret_cast<const FcChar8*>(path)) == FcTrue;
}

void Font_Raster_Remove_Files()
{
	FcConfigAppFontClear(nullptr);
}

#endif // !_WIN32
