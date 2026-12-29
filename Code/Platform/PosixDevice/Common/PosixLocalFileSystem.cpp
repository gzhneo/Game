/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixLocalFileSystem.cpp -- see PosixLocalFileSystem.h.

#include "PreRTS.h"

#include "PosixDevice/Common/PosixLocalFileSystem.h"
#include "PosixDevice/Common/PosixLocalFile.h"

#include "Common/AsciiString.h"
#include "Common/GameMemory.h"
#include "Engine/LocalFiles.h"
#include "Engine/UserDataFiles.h"

#include <filesystem>
#include <limits.h>
#include <string>
#include <system_error>

PosixLocalFileSystem::PosixLocalFileSystem() : LocalFileSystem()
{
}

PosixLocalFileSystem::~PosixLocalFileSystem()
{
}

void PosixLocalFileSystem::init()
{
}

void PosixLocalFileSystem::reset()
{
}

void PosixLocalFileSystem::update()
{
}

File *PosixLocalFileSystem::openFile(const Char *filename, Int access)
{
	// Audio events without a sound file ask for an empty name.
	if (filename == nullptr || filename[0] == '\0')
		return nullptr;

	// The game data names its files in any case: a file is written where a name of another case already is,
	// otherwise under the name it was asked for.
	std::string name(filename);
	if (access & (File::WRITE | File::CREATE))
		name = ::Engine::LocalFiles::spellingForWrite(name);

	if (access & File::WRITE)
	{
		// A file that is written gets its folders first.
		const std::string &wanted = name;
		const std::string::size_type separator = wanted.find_last_of("\\/");
		if (separator != std::string::npos && separator > 0)
			::Engine::LocalFiles::createFolders(wanted.substr(0, separator));
	}

	if (!(access & (File::WRITE | File::CREATE)))
	{
		name = ::Engine::LocalFiles::findSpelling(name);
		if (name.empty())
			return nullptr;
	}

	PosixLocalFile *file = newInstance(PosixLocalFile);
	if (file->open(name.c_str(), access) == FALSE)
	{
		file->close();
		deleteInstanceOf(file);
		return nullptr;
	}
	file->deleteOnClose();
	return file;
}

Bool PosixLocalFileSystem::doesFileExist(const Char *filename) const
{
	return ::Engine::LocalFiles::findSpelling(filename ? filename : "").empty() ? FALSE : TRUE;
}

// Folder links that point back up would make the search go on without end; a path of the engine is
// limited to MAX_PATH characters on Windows, here the depth is limited.
static const Int MAX_SEARCH_DEPTH = 64;

// directory is an existing folder as the file system spells it, with a separator at the end, or empty.
static void collectFiles(const AsciiString &directory, const AsciiString &searchName, FilenameList &filenameList,
	Bool searchSubdirectories, Int depth)
{
	const std::vector<std::string> files = ::Engine::LocalFiles::listFiles(directory.str(), searchName.str());
	for (const std::string &name : files)
	{
		// the list is a set: a name that is there already is not added twice
		AsciiString newFilename = directory;
		newFilename.concat(name.c_str());
		filenameList.insert(newFilename);
	}

	if (!searchSubdirectories || depth >= MAX_SEARCH_DEPTH)
		return;

	// Folders whose name has a '.' are skipped: the search "*." that finds the folders on Windows
	// matches only names without one.
	const std::vector<std::string> folders = ::Engine::LocalFiles::listFolders(directory.str(), false);
	for (const std::string &name : folders)
	{
		AsciiString sub = directory;
		sub.concat(name.c_str());
		sub.concat('\\');
		collectFiles(sub, searchName, filenameList, searchSubdirectories, depth + 1);
	}
}

// The names in the list have the folder as the file system spells it, so that callers which open one of
// them with their own call find it. Folders that differ only in case count as one, as on Windows.
void PosixLocalFileSystem::getFileListInDirectory(const AsciiString &currentDirectory, const AsciiString &originalDirectory,
	const AsciiString &searchName, FilenameList &filenameList, Bool searchSubdirectories) const
{
	AsciiString directory = originalDirectory;
	directory.concat(currentDirectory);
	if (directory.isEmpty())
	{
		collectFiles(directory, searchName, filenameList, searchSubdirectories, 0);
		return;
	}
	for (const std::string &spelling : ::Engine::LocalFiles::findSpellings(directory.str()))
		collectFiles(AsciiString(spelling.c_str()), searchName, filenameList, searchSubdirectories, 0);
}

Bool PosixLocalFileSystem::getFileInfo(const AsciiString &filename, FileInfo *fileInfo) const
{
	::Engine::LocalFileTimes times;
	if (!::Engine::LocalFiles::info(::Engine::LocalFiles::findSpelling(filename.str()), times))
		return FALSE;
	fileInfo->timestampHigh = static_cast<Int>(static_cast<UnsignedInt>(times.writeTime >> 32));
	fileInfo->timestampLow = static_cast<Int>(static_cast<UnsignedInt>(times.writeTime & 0xFFFFFFFFu));
	fileInfo->sizeHigh = static_cast<Int>(static_cast<UnsignedInt>(times.size >> 32));
	fileInfo->sizeLow = static_cast<Int>(static_cast<UnsignedInt>(times.size & 0xFFFFFFFFu));
	return TRUE;
}

// One level, true only if the folder was made, as CreateDirectory on Windows (which stops at 256
// characters; a path here may be as long as the system takes).
Bool PosixLocalFileSystem::createDirectory(AsciiString directory)
{
	if (directory.getLength() > 0 && directory.getLength() < PATH_MAX)
	{
		std::error_code ec;
		const std::string name = ::Engine::LocalFiles::spellingForWrite(directory.str());
		return std::filesystem::create_directory(::Engine::pathFromNarrow(name), ec) ? TRUE : FALSE;
	}
	return FALSE;
}
