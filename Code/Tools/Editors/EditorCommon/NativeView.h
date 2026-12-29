/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// NativeView.h -- what the editors need from Linux so that the engine can draw into a widget: the engine
// takes X11 window ids, and Wayland has no windows one connection could hand to another.

#pragma once

#if !defined(_WIN32)

#include <QByteArray>
#include <QGuiApplication>
#include <QString>

namespace EditorCommon
{

// Before the QApplication: with an X server there (XWayland under Wayland), the editor runs on it, also
// where the desktop asks Qt programs for Wayland. -platform on the command line still wins.
inline void preferX11()
{
	const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
	if (!qEnvironmentVariableIsEmpty("DISPLAY") && (platform.isEmpty() || platform.startsWith("wayland")))
		qputenv("QT_QPA_PLATFORM", "xcb");
}

// Are the windows of this program X11 windows the engine can draw into?
inline bool embedsNativeViews()
{
	return QGuiApplication::platformName() == QLatin1String("xcb");
}

} // namespace EditorCommon

#endif // !_WIN32
