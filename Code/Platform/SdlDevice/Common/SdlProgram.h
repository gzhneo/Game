/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlProgram.h -- what the program entry needs from the system: the folder of the program, the
// single-instance lock, whether somebody watches the run and whether game data is there. Needs no
// engine header.

#pragma once

#ifndef SDLDEVICE_SDLPROGRAM_H
#define SDLDEVICE_SDLPROGRAM_H

#include <string>

namespace SdlDevice
{

/// Folder of the running program (UTF-8, no trailing slash); empty if unknown.
std::string programDirectory();

/// A run that nobody may be asked anything: a test, benchmark or replay switch is given, or
/// GZH_NO_DIALOGS is set.
bool isUnattendedRun(int argc, const char *const *argv);

/// True if `folder` holds a .big archive or loose files in Data/INI (names in any case).
bool hasGameData(const std::string &folder);

/// One instance per name and user: an exclusive lock on a file in the runtime directory. The lock ends
/// with the process.
class SingleInstance
{
public:
	SingleInstance() = default;
	~SingleInstance() { release(); }
	SingleInstance(const SingleInstance &) = delete;
	SingleInstance &operator=(const SingleInstance &) = delete;

	/// FALSE if another process holds the lock. If the lock file cannot be created the program may
	/// start (TRUE).
	bool acquire(const std::string &name);
	void release();

private:
	int m_file = -1;
};

}	// namespace SdlDevice

#endif	// SDLDEVICE_SDLPROGRAM_H
