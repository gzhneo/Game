/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/
// LocalFiles.h -- looking at loose files and folders by name, on top of std::filesystem: the queries a
// local file system of the platform layer answers (does it exist, which files match a search pattern,
// when was it written, how big, create the folders of a path).
//
// Paths are narrow engine paths (see UserDataFiles.h): '\' and '/' both separate, an empty folder
// means the working folder. A name is taken as the file system knows it; only findSpellings() looks
// without regard to case.
#pragma once
#ifndef ENGINE_LOCALFILES_H
#define ENGINE_LOCALFILES_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

/// Search pattern rules of the Windows search functions: '*' and '?', ASCII letters without regard to case,
/// and a pattern that ends in '.' (after stripping it, "*." is "*") matches only names without a '.'.
bool matchesSearchPattern(std::string_view name, std::string_view pattern);

struct LocalFileTimes
{
	std::uint64_t size = 0;
	/// Last write time in 100 ns steps since 1601-01-01 UTC (the Windows FILETIME).
	std::uint64_t writeTime = 0;
};

namespace LocalFiles
{
	/// True if a file or folder of that name exists.
	bool exists(std::string_view path);

	/// Names (no folder) of the files in dir, not the folders, that match pattern, in the order the file
	/// system gives. A missing folder gives an empty list.
	std::vector<std::string> listFiles(std::string_view dir, std::string_view pattern);

	/// Names of the folders in dir whose name contains no '.' (the result of the search "*." on Windows),
	/// or of all folders if withDots is true. A missing folder gives an empty list.
	std::vector<std::string> listFolders(std::string_view dir, bool withDots);

	/// Size and write time of a file or folder; false if it does not exist.
	bool info(std::string_view path, LocalFileTimes &result);

	/// Creates the folder and its parents; true if it exists afterwards. An empty path gives false.
	bool createFolders(std::string_view path);

#if !defined(_WIN32)
	/// The paths that name an existing file or folder and differ from path at most in the case of ASCII
	/// letters; an exact match comes first, the rest is sorted. The separators and the length stay those of
	/// path. Empty if there is none. The game data expects a file system without regard to case. Folder
	/// contents are remembered until the folder changes; may be called from any thread.
	std::vector<std::string> findSpellings(std::string_view path);

	/// The name under which to write path: what exists of it keeps its spelling on disk, the rest is taken as
	/// given. A file system without regard to case would write to the same place.
	std::string spellingForWrite(std::string_view path);

	/// Drops the remembered folder contents, so that a leak report at exit does not list them.
	void forgetFolderContents();

	/// The first of findSpellings(), or an empty string.
	std::string findSpelling(std::string_view path);
#endif
}

}	// namespace Engine

#endif	// ENGINE_LOCALFILES_H
