/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

#include "App/Common.h"

#include <QFile>

#include <algorithm>
#include <iterator>

namespace MapEditorApp
{

namespace
{

// CP1252 0x80 to 0x9F; the rest of the code page equals Latin-1. The five unassigned bytes stay control
// characters of the same value, so every byte survives the way to the interface and back.
constexpr char16_t CP1252_HIGH[32] = {
	0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
	0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};

} // namespace

std::string ascii(const QString &s)
{
	std::string out;
	out.reserve(static_cast<std::size_t>(s.size()));
	for (qsizetype i = 0; i < s.size(); ++i)
	{
		const char16_t c = s[i].unicode();
		if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
		{
			out += static_cast<char>(c);
			continue;
		}
		const auto *found = std::find(std::begin(CP1252_HIGH), std::end(CP1252_HIGH), c);
		out += found != std::end(CP1252_HIGH) ? static_cast<char>(0x80 + (found - std::begin(CP1252_HIGH))) : '?';
		if (s[i].isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate())
			++i;
	}
	return out;
}

QString latin(const std::string &s)
{
	QString out;
	out.reserve(static_cast<qsizetype>(s.size()));
	for (const char raw : s)
	{
		const auto c = static_cast<unsigned char>(raw);
		out += QChar(c >= 0x80 && c < 0xA0 ? CP1252_HIGH[c - 0x80] : static_cast<char16_t>(c));
	}
	return out;
}

std::filesystem::path toFsPath(const QString &path)
{
	return std::filesystem::path(path.toStdWString());
}

std::string readText(const QString &path)
{
	QFile file(path);
	return !path.isEmpty() && file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
}

} // namespace MapEditorApp
