/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlProgram.cpp -- see SdlProgram.h.

#include "SdlDevice/Common/SdlProgram.h"

#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>

namespace SdlDevice
{

namespace
{
	// switches of automated runs, see CommandLine.cpp
	const char *const s_unattendedSwitches[] =
	{
		"-runner", "-multiInstance", "-replay", "-crcLog", "-fixedTimeStep", "-shotAfter", "-shotEvery", "-cameraPath",
		"-testScript", "-testAidsScript", "-quitAfter", "-maxFrames", "-benchmark", "-mission", "-skirmish",
		"-noRealInput", "-ignoreAsserts"
	};

	/// The entry of `folder` with this name in any case; empty if there is none.
	std::string findEntry(const std::string &folder, const char *name)
	{
		std::string found;
		if (DIR *directory = opendir(folder.c_str()))
		{
			while (const dirent *entry = readdir(directory))
			{
				if (strcasecmp(entry->d_name, name) == 0)
				{
					found = folder + "/" + entry->d_name;
					break;
				}
			}
			closedir(directory);
		}
		return found;
	}

	bool holdsFile(const std::string &folder, const char *extension)
	{
		bool found = false;
		if (DIR *directory = opendir(folder.c_str()))
		{
			while (const dirent *entry = readdir(directory))
			{
				const std::string name = entry->d_name;
				const size_t length = extension != nullptr ? std::string(extension).size() : 0;
				if (name != "." && name != ".."
					&& (extension == nullptr || (name.size() > length && strcasecmp(name.c_str() + name.size() - length, extension) == 0)))
				{
					found = true;
					break;
				}
			}
			closedir(directory);
		}
		return found;
	}
}

std::string programDirectory()
{
	char path[4096];
	const ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if (length <= 0)
		return std::string();
	const std::string file(path, static_cast<size_t>(length));
	const size_t slash = file.find_last_of('/');
	return slash == std::string::npos ? std::string() : file.substr(0, slash);
}

bool isUnattendedRun(int argc, const char *const *argv)
{
	const char *suppressed = getenv("GZH_NO_DIALOGS");
	if (suppressed != nullptr && *suppressed != 0)
		return true;
	for (int i = 1; i < argc; ++i)
	{
		for (const char *name : s_unattendedSwitches)
		{
			if (argv[i] != nullptr && strcasecmp(argv[i], name) == 0)
				return true;
		}
	}
	return false;
}

bool hasGameData(const std::string &folder)
{
	if (holdsFile(folder, ".big"))
		return true;
	const std::string data = findEntry(folder, "Data");
	const std::string ini = data.empty() ? std::string() : findEntry(data, "INI");
	return !ini.empty() && holdsFile(ini, nullptr);
}

bool SingleInstance::acquire(const std::string &name)
{
	release();
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	const std::string path = (runtime != nullptr && *runtime != 0 ? std::string(runtime) + "/gzhneo-"
		: "/tmp/gzhneo-" + std::to_string(static_cast<unsigned long>(getuid())) + "-") + name + ".lock";
	m_file = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (m_file < 0)
	{
		fprintf(stderr, "Single-instance lock %s not available\n", path.c_str());
		return true;
	}
	if (flock(m_file, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK)
		return true;
	release();
	return false;
}

void SingleInstance::release()
{
	if (m_file >= 0)
		close(m_file);	// releases the lock
	m_file = -1;
}

}	// namespace SdlDevice
