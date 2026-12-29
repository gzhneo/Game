/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// LocalFiles.cpp -- see LocalFiles.h.

#include "Engine/LocalFiles.h"

#include "Engine/UserDataFiles.h"

#include <chrono>
#include <filesystem>
#include <system_error>

#if !defined(_WIN32)
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#endif

namespace Engine
{

bool matchesSearchPattern(std::string_view name, std::string_view pattern)
{
	if (pattern.size() > 1 && pattern.back() == '.')
	{
		pattern.remove_suffix(1);
		if (name.find('.') != std::string_view::npos && name != "." && name != "..")
			return false;
	}
	return matchesWildcard(name, pattern);
}

namespace LocalFiles
{

// The folder to look into: an empty name is the working folder.
static std::filesystem::path folderPath(std::string_view dir)
{
	return dir.empty() ? std::filesystem::path(".") : pathFromNarrow(dir);
}

bool exists(std::string_view path)
{
	if (path.empty())
		return false;
	std::error_code ec;
	return std::filesystem::exists(pathFromNarrow(path), ec);
}

static std::vector<std::string> listEntries(std::string_view dir, bool folders, const std::string_view *pattern, bool withDots)
{
	std::vector<std::string> names;
	std::error_code ec;
	std::filesystem::directory_iterator it(folderPath(dir), std::filesystem::directory_options::skip_permission_denied, ec);
	if (ec)
		return names;
	const std::filesystem::directory_iterator end;
	for (; it != end; it.increment(ec))
	{
		if (ec)
			break;
		std::error_code entryError;
		// A link to a folder counts as a folder, as the status of what it points to.
		if (it->is_directory(entryError) != folders)
			continue;
		const std::string name = narrowFromPath(it->path().filename());
		if (pattern ? !matchesSearchPattern(name, *pattern) : (!withDots && name.find('.') != std::string::npos))
			continue;
		names.push_back(name);
	}
	return names;
}

std::vector<std::string> listFiles(std::string_view dir, std::string_view pattern)
{
	return listEntries(dir, false, &pattern, true);
}

std::vector<std::string> listFolders(std::string_view dir, bool withDots)
{
	return listEntries(dir, true, nullptr, withDots);
}

bool info(std::string_view path, LocalFileTimes &result)
{
	if (path.empty())
		return false;
	const std::filesystem::path real = pathFromNarrow(path);
	std::error_code ec;
	const std::filesystem::file_time_type written = std::filesystem::last_write_time(real, ec);
	if (ec)
		return false;
	result.size = std::filesystem::is_directory(real, ec) ? 0 : static_cast<std::uint64_t>(std::filesystem::file_size(real, ec));
	if (ec)
		return false;
	// Seconds from 1601 to 1970, in 100 ns steps.
	constexpr std::int64_t epochDifference = 116444736000000000LL;
	const auto sinceUnix = std::chrono::time_point_cast<std::chrono::nanoseconds>(
		std::chrono::clock_cast<std::chrono::system_clock>(written)).time_since_epoch();
	const std::int64_t ticks = static_cast<std::int64_t>(sinceUnix.count() / 100) + epochDifference;
	result.writeTime = ticks > 0 ? static_cast<std::uint64_t>(ticks) : 0;
	return true;
}

bool createFolders(std::string_view path)
{
	if (path.empty())
		return false;
	const std::filesystem::path real = pathFromNarrow(path);
	std::error_code ec;
	std::filesystem::create_directories(real, ec);
	return std::filesystem::is_directory(real, ec);
}

#if !defined(_WIN32)

static std::string toLowerAscii(std::string_view text)
{
	std::string lower(text);
	for (char &c : lower)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c + ('a' - 'A'));
	return lower;
}

// The names in one folder, by their lower case form.
struct FolderNames
{
	struct stat state = {};
	std::unordered_map<std::string, std::vector<std::string>> names;
};

static bool sameFolderState(const struct stat &a, const struct stat &b)
{
	return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mtim.tv_sec == b.st_mtim.tv_sec
		&& a.st_mtim.tv_nsec == b.st_mtim.tv_nsec;
}

// A change right after the folder was read can carry the same time stamp, because the stamps are only as
// fine as the kernel tick. A folder that changed this recently is read again the next time.
static bool changedJustNow(const struct stat &state)
{
	timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	const std::int64_t age = (static_cast<std::int64_t>(now.tv_sec) - state.st_mtim.tv_sec) * 1000
		+ (now.tv_nsec - state.st_mtim.tv_nsec) / 1000000;
	return age < 1000;
}

static std::mutex s_folderCacheMutex;
static std::map<std::string, std::shared_ptr<const FolderNames>> s_folderCache;

void forgetFolderContents()
{
	const std::lock_guard<std::mutex> lock(s_folderCacheMutex);
	s_folderCache.clear();
}

static std::shared_ptr<const FolderNames> folderNames(const std::string &folder)
{
	constexpr std::size_t maxFolders = 512;

	struct stat state;
	if (::stat(folder.c_str(), &state) != 0 || !S_ISDIR(state.st_mode))
		return nullptr;
	{
		const std::lock_guard<std::mutex> lock(s_folderCacheMutex);
		const auto known = s_folderCache.find(folder);
		if (known != s_folderCache.end() && sameFolderState(known->second->state, state))
			return known->second;
	}

	auto fresh = std::make_shared<FolderNames>();
	fresh->state = state;
	DIR *dir = ::opendir(folder.c_str());
	if (dir == nullptr)
		return nullptr;
	while (const dirent *item = ::readdir(dir))
		fresh->names[toLowerAscii(item->d_name)].push_back(item->d_name);
	::closedir(dir);
	for (auto &entry : fresh->names)
		std::sort(entry.second.begin(), entry.second.end());

	if (!changedJustNow(state))
	{
		const std::lock_guard<std::mutex> lock(s_folderCacheMutex);
		if (s_folderCache.size() >= maxFolders)
			s_folderCache.clear();
		s_folderCache[folder] = fresh;
	}
	return fresh;
}

// path holds the spelling found so far up to position; the parts behind it are still the caller's.
static void collectSpellings(std::string &path, std::size_t position, std::vector<std::string> &found)
{
	const auto isSeparator = [](char c) { return c == '\\' || c == '/'; };
	while (position < path.size() && isSeparator(path[position]))
		++position;
	std::size_t end = position;
	while (end < path.size() && !isSeparator(path[end]))
		++end;
	if (end == position)
	{
		// also turns down a separator behind the name of a file
		if (exists(path))
			found.push_back(path);
		return;
	}

	const std::string wanted = path.substr(position, end - position);
	if (exists(std::string_view(path).substr(0, end)))
		collectSpellings(path, end, found);

	const std::string folder = position == 0 ? std::string(".") : pathFromNarrow(std::string_view(path).substr(0, position)).string();
	const std::shared_ptr<const FolderNames> listing = folderNames(folder);
	if (listing == nullptr)
		return;
	const auto matches = listing->names.find(toLowerAscii(wanted));
	if (matches == listing->names.end())
		return;
	for (const std::string &name : matches->second)
	{
		if (name == wanted)
			continue;
		path.replace(position, name.size(), name);
		collectSpellings(path, end, found);
	}
	path.replace(position, wanted.size(), wanted);
}

std::vector<std::string> findSpellings(std::string_view path)
{
	std::vector<std::string> found;
	std::string work(path);
	if (!work.empty())
		collectSpellings(work, 0, found);
	return found;
}

std::string findSpelling(std::string_view path)
{
	// the usual case needs no search
	if (exists(path))
		return std::string(path);
	const std::vector<std::string> found = findSpellings(path);
	return found.empty() ? std::string() : found.front();
}

std::string spellingForWrite(std::string_view path)
{
	const std::string found = findSpelling(path);
	if (!found.empty())
		return found;
	const std::size_t separator = path.find_last_of("\\/");
	if (separator == std::string_view::npos || separator == 0)
		return std::string(path);
	return spellingForWrite(path.substr(0, separator)) + std::string(path.substr(separator));
}

#endif	// !_WIN32

}	// namespace LocalFiles

}	// namespace Engine
