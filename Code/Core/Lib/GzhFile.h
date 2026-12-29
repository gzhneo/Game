/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// The Windows file and path functions the engine calls by their Windows names, for the sources that
// have no Windows headers.
//
// Under _WIN32 (MSVC and MinGW) this header defines nothing: the calls go to the Windows API exactly as
// written. Everywhere else the same names are provided on top of POSIX.
//
// Paths: inside the engine a path is a string that uses '\' as the separator (many literals, and the
// folders this header returns, are written that way). Every function here that takes a path turns each
// '\' into '/' (GzhNativePath) before it calls the operating system; that is the one place where the
// two spellings meet. A Linux file name that contains a '\' cannot be named through these functions.
// The wide variants take UTF-32 strings (wchar_t is 32 bit here) and convert to UTF-8, which is what
// Linux file names are; std::filesystem::path::c_str() is already UTF-8 here, so the W functions also
// accept a narrow string.
//
// Functions with no sensible equivalent are documented where they are defined.
#pragma once

#ifndef GZH_FILE_H
#define GZH_FILE_H

#include "Lib/GzhTypes.h"

#if !defined(_WIN32) && defined(__cplusplus)

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

// ---------------------------------------------------------------------------------------------
// Names and values
// ---------------------------------------------------------------------------------------------

#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1)))
#define INVALID_FILE_ATTRIBUTES (static_cast<DWORD>(0xFFFFFFFF))
#define INVALID_FILE_SIZE (static_cast<DWORD>(0xFFFFFFFF))
#define INVALID_SET_FILE_POINTER (static_cast<DWORD>(0xFFFFFFFF))

#define GENERIC_READ 0x80000000u
#define FILE_WRITE_ATTRIBUTES 0x00000100u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 0x00000001u
#define FILE_SHARE_WRITE 0x00000002u
#define FILE_SHARE_DELETE 0x00000004u
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_ATTRIBUTE_READONLY 0x00000001u
#define FILE_ATTRIBUTE_HIDDEN 0x00000002u
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define MOVEFILE_REPLACE_EXISTING 0x00000001u
#define MOVEFILE_WRITE_THROUGH 0x00000008u

#define ERROR_SUCCESS 0u
#define ERROR_FILE_NOT_FOUND 2u
#define ERROR_PATH_NOT_FOUND 3u
#define ERROR_TOO_MANY_OPEN_FILES 4u
#define ERROR_ACCESS_DENIED 5u
#define ERROR_INVALID_HANDLE 6u
#define ERROR_NOT_ENOUGH_MEMORY 8u
#define ERROR_INVALID_DRIVE 15u
#define ERROR_NOT_SAME_DEVICE 17u
#define ERROR_NO_MORE_FILES 18u
#define ERROR_FILE_EXISTS 80u
#define ERROR_INVALID_PARAMETER 87u
#define ERROR_DISK_FULL 112u
#define ERROR_INSUFFICIENT_BUFFER 122u
#define ERROR_DIR_NOT_EMPTY 145u
#define ERROR_ALREADY_EXISTS 183u
#define ERROR_GEN_FAILURE 31u

// io.h and fcntl.h of the Microsoft runtime. There is no text mode here, so the two mode flags are 0.
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_RDWR O_RDWR
#define _O_APPEND O_APPEND
#define _O_CREAT O_CREAT
#define _O_TRUNC O_TRUNC
#define _O_EXCL O_EXCL
#define _O_TEXT 0
#define _O_BINARY 0

#ifndef _MAX_DIR
#define _MAX_DIR 256
#endif

typedef struct _OVERLAPPED OVERLAPPED;
typedef OVERLAPPED *LPOVERLAPPED;
typedef void *LPSECURITY_ATTRIBUTES;

typedef struct _WIN32_FIND_DATAA
{
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
	DWORD dwReserved0;
	DWORD dwReserved1;
	CHAR cFileName[MAX_PATH];
	CHAR cAlternateFileName[14];
} WIN32_FIND_DATAA;
// An exact match, so that a swap template of a source file does not make the sorting of these ambiguous.
inline void swap(WIN32_FIND_DATAA &a, WIN32_FIND_DATAA &b)
{
	const WIN32_FIND_DATAA held = a;
	a = b;
	b = held;
}

typedef struct _BY_HANDLE_FILE_INFORMATION
{
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD dwVolumeSerialNumber;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
	DWORD nNumberOfLinks;
	DWORD nFileIndexHigh;
	DWORD nFileIndexLow;
} BY_HANDLE_FILE_INFORMATION;

// ---------------------------------------------------------------------------------------------
// Paths and strings
// ---------------------------------------------------------------------------------------------

// UTF-32 (wchar_t here) to UTF-8. Unpaired surrogates and values past U+10FFFF become U+FFFD.
inline std::string GzhUtf8FromWide(const wchar_t *wide)
{
	std::string out;
	if (!wide)
		return out;
	for (; *wide; ++wide)
	{
		uint32_t c = static_cast<uint32_t>(*wide);
		if ((c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF)
			c = 0xFFFD;
		if (c < 0x80)
			out.push_back(static_cast<char>(c));
		else if (c < 0x800)
		{
			out.push_back(static_cast<char>(0xC0 | (c >> 6)));
			out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		}
		else if (c < 0x10000)
		{
			out.push_back(static_cast<char>(0xE0 | (c >> 12)));
			out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		}
		else
		{
			out.push_back(static_cast<char>(0xF0 | (c >> 18)));
			out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		}
	}
	return out;
}

// UTF-8 to UTF-32. Invalid sequences become U+FFFD, one per offending byte.
inline std::wstring GzhWideFromUtf8(const char *text)
{
	std::wstring out;
	if (!text)
		return out;
	const unsigned char *p = reinterpret_cast<const unsigned char *>(text);
	while (*p)
	{
		const unsigned char c = *p;
		size_t length = 0;
		uint32_t code = 0;
		if (c < 0x80)					{ length = 1; code = c; }
		else if (c >= 0xC2 && c <= 0xDF)	{ length = 2; code = c & 0x1Fu; }
		else if (c >= 0xE0 && c <= 0xEF)	{ length = 3; code = c & 0x0Fu; }
		else if (c >= 0xF0 && c <= 0xF4)	{ length = 4; code = c & 0x07u; }
		bool valid = length != 0;
		for (size_t k = 1; valid && k < length; ++k)
		{
			if ((p[k] & 0xC0) != 0x80)	// also stops at the terminating zero
				valid = false;
			else
				code = (code << 6) | (p[k] & 0x3Fu);
		}
		if (valid && ((length == 3 && code < 0x800) || (length == 4 && (code < 0x10000 || code > 0x10FFFF))
			|| (code >= 0xD800 && code <= 0xDFFF)))
			valid = false;
		if (!valid)
		{
			out.push_back(static_cast<wchar_t>(0xFFFD));
			++p;
			continue;
		}
		out.push_back(static_cast<wchar_t>(code));
		p += length;
	}
	return out;
}

// The one place where the engine's '\' separator becomes the '/' of the operating system.
inline std::string GzhNativePath(const char *path)
{
	std::string native(path ? path : "");
	std::replace(native.begin(), native.end(), '\\', '/');
	return native;
}

inline std::string GzhNativePath(const wchar_t *path)
{
	std::string native = GzhUtf8FromWide(path);
	std::replace(native.begin(), native.end(), '\\', '/');
	return native;
}

// The engine's spelling of a path the operating system gave: '/' becomes '\'.
inline std::string GzhEnginePath(const std::string &native)
{
	std::string path(native);
	std::replace(path.begin(), path.end(), '/', '\\');
	return path;
}

// fopen with an engine path. Sources that include this header (through PreRTS.h and the platform
// headers) get this version under the name fopen, std::fopen and ::fopen, so the many places that open
// a log, a cache or a user file with a path the engine built need no change. A file name that really
// contains a '\' cannot be opened that way.
inline FILE *GzhFopen(const char *path, const char *mode)
{
	return ::fopen(GzhNativePath(path).c_str(), mode);
}

inline int fopen_s(FILE **file, const char *path, const char *mode)
{
	*file = GzhFopen(path, mode);
	return *file != nullptr ? 0 : errno;
}

inline FILE *_wfopen(const wchar_t *path, const wchar_t *mode)
{
	return ::fopen(GzhNativePath(path).c_str(), GzhUtf8FromWide(mode).c_str());
}
namespace std
{
using ::GzhFopen;
}
#define fopen GzhFopen

// ---------------------------------------------------------------------------------------------
// Last error
// ---------------------------------------------------------------------------------------------

inline DWORD &GzhLastErrorValue()
{
	static thread_local DWORD value = 0;
	return value;
}

inline DWORD GetLastError() { return GzhLastErrorValue(); }
inline void SetLastError(DWORD value) { GzhLastErrorValue() = value; }

// The Windows error code of an errno value, for the codes the callers compare with.
inline DWORD GzhErrorFromErrno(int error)
{
	switch (error)
	{
		case 0: return ERROR_SUCCESS;
		case ENOENT: return ERROR_FILE_NOT_FOUND;
		case ENOTDIR: return ERROR_PATH_NOT_FOUND;
		case EACCES:
		case EPERM:
		case EROFS:
		case EISDIR: return ERROR_ACCESS_DENIED;
		case EEXIST: return ERROR_ALREADY_EXISTS;
		case ENOTEMPTY: return ERROR_DIR_NOT_EMPTY;
		case EBADF: return ERROR_INVALID_HANDLE;
		case EINVAL: return ERROR_INVALID_PARAMETER;
		case ENOSPC:
		case EDQUOT: return ERROR_DISK_FULL;
		case EMFILE:
		case ENFILE: return ERROR_TOO_MANY_OPEN_FILES;
		case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
		case EXDEV: return ERROR_NOT_SAME_DEVICE;
		case ENAMETOOLONG: return ERROR_PATH_NOT_FOUND;
		default: return ERROR_GEN_FAILURE;
	}
}

inline void GzhSetLastErrorFromErrno() { SetLastError(GzhErrorFromErrno(errno)); }

// ---------------------------------------------------------------------------------------------
// File times
// ---------------------------------------------------------------------------------------------

// FILETIME counts 100 ns steps since 1601-01-01 UTC.
inline FILETIME GzhFileTimeFromTimespec(const timespec &ts)
{
	const uint64_t secondsFrom1601 = static_cast<uint64_t>(ts.tv_sec) + 11644473600ull;
	const uint64_t ticks = secondsFrom1601 * 10000000ull + static_cast<uint64_t>(ts.tv_nsec) / 100u;
	FILETIME ft;
	ft.dwLowDateTime = static_cast<DWORD>(ticks & 0xFFFFFFFFu);
	ft.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
	return ft;
}

inline void GetSystemTimeAsFileTime(FILETIME *out)
{
	timespec now = {};
	::clock_gettime(CLOCK_REALTIME, &now);
	*out = GzhFileTimeFromTimespec(now);
}

inline timespec GzhTimespecFromFileTime(const FILETIME &ft)
{
	const uint64_t ticks = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	timespec ts;
	ts.tv_sec = static_cast<time_t>(ticks / 10000000ull) - static_cast<time_t>(11644473600ll);
	ts.tv_nsec = static_cast<long>((ticks % 10000000ull) * 100u);
	return ts;
}

// The file time is taken as UTC and packed as it is, as FileTimeToDosDateTime does. Dates outside
// 1980 to 2107 fail.
inline BOOL FileTimeToDosDateTime(const FILETIME *fileTime, WORD *dosDate, WORD *dosTime)
{
	const timespec ts = GzhTimespecFromFileTime(*fileTime);
	const time_t seconds = ts.tv_sec;
	tm parts;
	if (!gmtime_r(&seconds, &parts))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	const int year = parts.tm_year + 1900;
	if (year < 1980 || year > 2107)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*dosDate = static_cast<WORD>(((year - 1980) << 9) | ((parts.tm_mon + 1) << 5) | parts.tm_mday);
	*dosTime = static_cast<WORD>((parts.tm_hour << 11) | (parts.tm_min << 5) | (parts.tm_sec / 2));
	return TRUE;
}

inline BOOL DosDateTimeToFileTime(WORD dosDate, WORD dosTime, FILETIME *fileTime)
{
	tm parts = {};
	parts.tm_year = ((dosDate >> 9) & 0x7F) + 1980 - 1900;
	parts.tm_mon = ((dosDate >> 5) & 0x0F) - 1;
	parts.tm_mday = dosDate & 0x1F;
	parts.tm_hour = (dosTime >> 11) & 0x1F;
	parts.tm_min = (dosTime >> 5) & 0x3F;
	parts.tm_sec = (dosTime & 0x1F) * 2;
	if (parts.tm_mon < 0 || parts.tm_mon > 11 || parts.tm_mday < 1 || parts.tm_hour > 23 || parts.tm_min > 59
		|| parts.tm_sec > 59)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	timespec ts;
	ts.tv_sec = timegm(&parts);
	ts.tv_nsec = 0;
	*fileTime = GzhFileTimeFromTimespec(ts);
	return TRUE;
}

// ---------------------------------------------------------------------------------------------
// Handles
// ---------------------------------------------------------------------------------------------

// A file handle is the descriptor plus one, so that no valid handle is null.
inline HANDLE GzhHandleFromFd(int fd) { return reinterpret_cast<HANDLE>(static_cast<intptr_t>(fd) + 1); }
inline int GzhFdFromHandle(HANDLE handle) { return static_cast<int>(reinterpret_cast<intptr_t>(handle) - 1); }
inline bool GzhIsFileHandle(HANDLE handle)
{
	return handle != nullptr && handle != INVALID_HANDLE_VALUE;
}

inline DWORD GzhAttributesFromStat(const struct stat &info)
{
	DWORD attributes = S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
	// Only the owner's write bit counts, like the read-only flag of a Windows file.
	if (!(info.st_mode & S_IWUSR))
		attributes |= FILE_ATTRIBUTE_READONLY;
	return attributes;
}

// Sharing is not enforced: there is no mandatory file locking on Linux, so FILE_SHARE_* and the share
// mode 0 that excludes other writers on Windows have no effect.
inline HANDLE GzhCreateFile(const std::string &native, DWORD access, DWORD creation)
{
	int flags = O_CLOEXEC;
	if ((access & GENERIC_READ) && (access & GENERIC_WRITE))
		flags |= O_RDWR;
	else if (access & GENERIC_WRITE)
		flags |= O_WRONLY;
	else
		flags |= O_RDONLY;
	switch (creation)
	{
		case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
		case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
		case OPEN_EXISTING: break;
		case OPEN_ALWAYS: flags |= O_CREAT; break;
		case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
		default:
			SetLastError(ERROR_INVALID_PARAMETER);
			return INVALID_HANDLE_VALUE;
	}
	// O_TRUNC without write access is undefined on Linux; Windows refuses it too.
	if ((flags & O_TRUNC) && !(access & GENERIC_WRITE))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	const int fd = ::open(native.c_str(), flags, 0666);
	if (fd < 0)
	{
		// Windows reports an existing file for CREATE_NEW as ERROR_FILE_EXISTS.
		if (errno == EEXIST && creation == CREATE_NEW)
			SetLastError(ERROR_FILE_EXISTS);
		else
			GzhSetLastErrorFromErrno();
		return INVALID_HANDLE_VALUE;
	}
	// A directory opens on Linux; CreateFile does not open one without the backup semantics flag.
	struct stat info;
	if (::fstat(fd, &info) == 0 && S_ISDIR(info.st_mode))
	{
		::close(fd);
		SetLastError(ERROR_ACCESS_DENIED);
		return INVALID_HANDLE_VALUE;
	}
	SetLastError(ERROR_SUCCESS);
	return GzhHandleFromFd(fd);
}

inline HANDLE CreateFileA(LPCSTR name, DWORD access, DWORD /*share*/, LPSECURITY_ATTRIBUTES, DWORD creation, DWORD /*flags*/,
	HANDLE /*template*/)
{
	return GzhCreateFile(GzhNativePath(name), access, creation);
}

inline HANDLE CreateFileW(LPCWSTR name, DWORD access, DWORD /*share*/, LPSECURITY_ATTRIBUTES, DWORD creation, DWORD /*flags*/,
	HANDLE /*template*/)
{
	return GzhCreateFile(GzhNativePath(name), access, creation);
}

#define CreateFile CreateFileA

// Mutexes of CreateMutex: recursive, unnamed (the name only tells Windows processes apart). The handle is
// the address of the pthread mutex with the top bit set, which no user space address and no file handle has.
#define WAIT_OBJECT_0 0x00000000u
#define WAIT_TIMEOUT 0x00000102u
#define WAIT_FAILED 0xFFFFFFFFu

constexpr uintptr_t GZH_MUTEX_HANDLE_BIT = uintptr_t{1} << (sizeof(uintptr_t) * 8 - 1);

inline pthread_mutex_t *GzhMutexFromHandle(HANDLE handle)
{
	const uintptr_t value = reinterpret_cast<uintptr_t>(handle);
	if (handle == INVALID_HANDLE_VALUE || (value & GZH_MUTEX_HANDLE_BIT) == 0)
		return nullptr;
	return reinterpret_cast<pthread_mutex_t *>(value & ~GZH_MUTEX_HANDLE_BIT);
}

inline HANDLE CreateMutex(LPSECURITY_ATTRIBUTES, BOOL initialOwner, LPCSTR /*name*/)
{
	pthread_mutex_t *mutex = new pthread_mutex_t;
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(mutex, &attributes);
	pthread_mutexattr_destroy(&attributes);
	if (initialOwner)
		pthread_mutex_lock(mutex);
	return reinterpret_cast<HANDLE>(reinterpret_cast<uintptr_t>(mutex) | GZH_MUTEX_HANDLE_BIT);
}

inline DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
	pthread_mutex_t *mutex = GzhMutexFromHandle(handle);
	if (mutex == nullptr)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return WAIT_FAILED;
	}
	int result;
	if (milliseconds == INFINITE)
	{
		result = pthread_mutex_lock(mutex);
	}
	else
	{
		timespec until;
		clock_gettime(CLOCK_MONOTONIC, &until);
		until.tv_sec += milliseconds / 1000;
		until.tv_nsec += static_cast<long>(milliseconds % 1000) * 1000000;
		if (until.tv_nsec >= 1000000000)
		{
			++until.tv_sec;
			until.tv_nsec -= 1000000000;
		}
		result = pthread_mutex_clocklock(mutex, CLOCK_MONOTONIC, &until);
	}
	return result == 0 ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

inline BOOL ReleaseMutex(HANDLE handle)
{
	pthread_mutex_t *mutex = GzhMutexFromHandle(handle);
	return (mutex != nullptr && pthread_mutex_unlock(mutex) == 0) ? TRUE : FALSE;
}

inline BOOL CloseHandle(HANDLE handle)
{
	if (pthread_mutex_t *mutex = GzhMutexFromHandle(handle))
	{
		pthread_mutex_destroy(mutex);
		delete mutex;
		return TRUE;
	}
	if (!GzhIsFileHandle(handle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (::close(GzhFdFromHandle(handle)) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	return TRUE;
}

// Both counts are written through a DWORD or an unsigned long: callers that pass the address of an
// unsigned long (32 bit on Windows, 64 bit here) get the whole value stored.
template <class Count>
inline BOOL GzhReadFile(HANDLE handle, void *buffer, DWORD size, Count *done)
{
	if (done)
		*done = 0;
	if (!GzhIsFileHandle(handle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	ssize_t count;
	do
		count = ::read(GzhFdFromHandle(handle), buffer, size);
	while (count < 0 && errno == EINTR);
	if (count < 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	if (done)
		*done = static_cast<Count>(count);
	return TRUE;
}

template <class Count>
inline BOOL GzhWriteFile(HANDLE handle, const void *buffer, DWORD size, Count *done)
{
	if (done)
		*done = 0;
	if (!GzhIsFileHandle(handle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	const char *bytes = static_cast<const char *>(buffer);
	DWORD total = 0;
	while (total < size)
	{
		const ssize_t count = ::write(GzhFdFromHandle(handle), bytes + total, size - total);
		if (count < 0)
		{
			if (errno == EINTR)
				continue;
			GzhSetLastErrorFromErrno();
			if (done)
				*done = static_cast<Count>(total);
			return FALSE;
		}
		total += static_cast<DWORD>(count);
	}
	if (done)
		*done = static_cast<Count>(total);
	return TRUE;
}

inline BOOL ReadFile(HANDLE handle, LPVOID buffer, DWORD size, LPDWORD done, LPOVERLAPPED)
{
	return GzhReadFile(handle, buffer, size, done);
}

inline BOOL ReadFile(HANDLE handle, LPVOID buffer, DWORD size, unsigned long *done, LPOVERLAPPED)
{
	return GzhReadFile(handle, buffer, size, done);
}

inline BOOL WriteFile(HANDLE handle, LPCVOID buffer, DWORD size, LPDWORD done, LPOVERLAPPED)
{
	return GzhWriteFile(handle, buffer, size, done);
}

inline BOOL WriteFile(HANDLE handle, LPCVOID buffer, DWORD size, unsigned long *done, LPOVERLAPPED)
{
	return GzhWriteFile(handle, buffer, size, done);
}

// Returns the low 32 bits of the new position and, if highPart is given, takes and stores the high
// 32 bits, like the Windows function.
inline DWORD SetFilePointer(HANDLE handle, LONG distance, LONG *highPart, DWORD method)
{
	if (!GzhIsFileHandle(handle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return INVALID_SET_FILE_POINTER;
	}
	int whence;
	switch (method)
	{
		case FILE_BEGIN: whence = SEEK_SET; break;
		case FILE_CURRENT: whence = SEEK_CUR; break;
		case FILE_END: whence = SEEK_END; break;
		default:
			SetLastError(ERROR_INVALID_PARAMETER);
			return INVALID_SET_FILE_POINTER;
	}
	int64_t offset = static_cast<int64_t>(distance);
	if (highPart)
		offset = static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(*highPart)) << 32) | static_cast<uint32_t>(distance));
	const off_t result = ::lseek(GzhFdFromHandle(handle), static_cast<off_t>(offset), whence);
	if (result < 0)
	{
		GzhSetLastErrorFromErrno();
		return INVALID_SET_FILE_POINTER;
	}
	if (highPart)
		*highPart = static_cast<LONG>(static_cast<uint64_t>(result) >> 32);
	SetLastError(ERROR_SUCCESS);
	return static_cast<DWORD>(static_cast<uint64_t>(result) & 0xFFFFFFFFu);
}

inline DWORD GetFileSize(HANDLE handle, LPDWORD highPart)
{
	struct stat info;
	if (!GzhIsFileHandle(handle) || ::fstat(GzhFdFromHandle(handle), &info) != 0)
	{
		if (GzhIsFileHandle(handle))
			GzhSetLastErrorFromErrno();
		else
			SetLastError(ERROR_INVALID_HANDLE);
		return INVALID_FILE_SIZE;
	}
	const uint64_t size = static_cast<uint64_t>(info.st_size);
	if (highPart)
		*highPart = static_cast<DWORD>(size >> 32);
	SetLastError(ERROR_SUCCESS);
	return static_cast<DWORD>(size & 0xFFFFFFFFu);
}

inline BOOL GetFileSizeEx(HANDLE handle, LARGE_INTEGER *size)
{
	struct stat info;
	if (!GzhIsFileHandle(handle) || ::fstat(GzhFdFromHandle(handle), &info) != 0)
	{
		if (GzhIsFileHandle(handle))
			GzhSetLastErrorFromErrno();
		else
			SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	size->QuadPart = info.st_size;
	SetLastError(ERROR_SUCCESS);
	return TRUE;
}

inline BOOL GetFileInformationByHandle(HANDLE handle, BY_HANDLE_FILE_INFORMATION *out)
{
	struct stat info;
	if (!GzhIsFileHandle(handle) || ::fstat(GzhFdFromHandle(handle), &info) != 0)
	{
		if (GzhIsFileHandle(handle))
			GzhSetLastErrorFromErrno();
		else
			SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	out->dwFileAttributes = GzhAttributesFromStat(info);
	// Linux keeps no creation time in stat; the change time is the closest value.
	out->ftCreationTime = GzhFileTimeFromTimespec(info.st_ctim);
	out->ftLastAccessTime = GzhFileTimeFromTimespec(info.st_atim);
	out->ftLastWriteTime = GzhFileTimeFromTimespec(info.st_mtim);
	out->dwVolumeSerialNumber = static_cast<DWORD>(info.st_dev);
	out->nFileSizeHigh = static_cast<DWORD>(static_cast<uint64_t>(info.st_size) >> 32);
	out->nFileSizeLow = static_cast<DWORD>(static_cast<uint64_t>(info.st_size) & 0xFFFFFFFFu);
	out->nNumberOfLinks = static_cast<DWORD>(info.st_nlink);
	out->nFileIndexHigh = static_cast<DWORD>(static_cast<uint64_t>(info.st_ino) >> 32);
	out->nFileIndexLow = static_cast<DWORD>(static_cast<uint64_t>(info.st_ino) & 0xFFFFFFFFu);
	return TRUE;
}

// The creation time cannot be set on Linux and is ignored; access and write time are set.
inline BOOL SetFileTime(HANDLE handle, const FILETIME * /*creation*/, const FILETIME *lastAccess, const FILETIME *lastWrite)
{
	if (!GzhIsFileHandle(handle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	timespec times[2];
	times[0].tv_sec = 0;
	times[0].tv_nsec = UTIME_OMIT;
	times[1] = times[0];
	if (lastAccess)
		times[0] = GzhTimespecFromFileTime(*lastAccess);
	if (lastWrite)
		times[1] = GzhTimespecFromFileTime(*lastWrite);
	if (::futimens(GzhFdFromHandle(handle), times) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	return TRUE;
}

// ---------------------------------------------------------------------------------------------
// Files and folders by name
// ---------------------------------------------------------------------------------------------

inline BOOL GzhDeleteFile(const std::string &native)
{
	if (::unlink(native.c_str()) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	return TRUE;
}

inline BOOL DeleteFileA(LPCSTR name) { return GzhDeleteFile(GzhNativePath(name)); }
inline BOOL DeleteFileW(LPCWSTR name) { return GzhDeleteFile(GzhNativePath(name)); }
// std::filesystem::path::c_str() is a narrow UTF-8 string on this platform.
inline BOOL DeleteFileW(LPCSTR name) { return GzhDeleteFile(GzhNativePath(name)); }
#define DeleteFile DeleteFileA

inline BOOL GzhCopyFile(const std::string &from, const std::string &to, bool failIfExists)
{
	std::error_code ec;
	const auto options = failIfExists ? std::filesystem::copy_options::none : std::filesystem::copy_options::overwrite_existing;
	if (!std::filesystem::copy_file(from, to, options, ec) || ec)
	{
		if (ec)
			SetLastError(ec == std::errc::file_exists ? ERROR_FILE_EXISTS : GzhErrorFromErrno(ec.value()));
		else
			SetLastError(ERROR_FILE_EXISTS);
		return FALSE;
	}
	return TRUE;
}

inline BOOL CopyFileA(LPCSTR from, LPCSTR to, BOOL failIfExists)
{
	return GzhCopyFile(GzhNativePath(from), GzhNativePath(to), failIfExists != FALSE);
}
inline BOOL CopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists)
{
	return GzhCopyFile(GzhNativePath(from), GzhNativePath(to), failIfExists != FALSE);
}
inline BOOL CopyFileW(LPCSTR from, LPCSTR to, BOOL failIfExists) { return CopyFileA(from, to, failIfExists); }
#define CopyFile CopyFileA

// Without MOVEFILE_REPLACE_EXISTING an existing target makes the move fail, as on Windows;
// MOVEFILE_WRITE_THROUGH syncs the target folder so the new name survives a crash. A move across
// file systems (copy and delete on Windows) fails here with ERROR_NOT_SAME_DEVICE.
inline BOOL GzhMoveFile(const std::string &from, const std::string &to, DWORD flags)
{
	if (!(flags & MOVEFILE_REPLACE_EXISTING))
	{
		if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) != 0)
		{
			if (errno == EEXIST)
				SetLastError(ERROR_ALREADY_EXISTS);
			else
				GzhSetLastErrorFromErrno();
			return FALSE;
		}
	}
	else if (::rename(from.c_str(), to.c_str()) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	if (flags & MOVEFILE_WRITE_THROUGH)
	{
		const size_t slash = to.find_last_of('/');
		const std::string folder = slash == std::string::npos ? std::string(".") : (slash == 0 ? std::string("/") : to.substr(0, slash));
		const int fd = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (fd >= 0)
		{
			::fsync(fd);
			::close(fd);
		}
	}
	return TRUE;
}

inline BOOL MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags) { return GzhMoveFile(GzhNativePath(from), GzhNativePath(to), flags); }
inline BOOL MoveFileExW(LPCWSTR from, LPCWSTR to, DWORD flags) { return GzhMoveFile(GzhNativePath(from), GzhNativePath(to), flags); }
inline BOOL MoveFileA(LPCSTR from, LPCSTR to) { return GzhMoveFile(GzhNativePath(from), GzhNativePath(to), 0); }
inline BOOL MoveFileW(LPCWSTR from, LPCWSTR to) { return GzhMoveFile(GzhNativePath(from), GzhNativePath(to), 0); }
#define MoveFile MoveFileA
#define MoveFileEx MoveFileExA

// The folder gets the permissions 0777 narrowed by the umask. An existing folder or file gives FALSE
// with ERROR_ALREADY_EXISTS.
inline BOOL GzhCreateDirectory(const std::string &native)
{
	if (::mkdir(native.c_str(), 0777) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	return TRUE;
}

inline BOOL CreateDirectoryA(LPCSTR name, LPSECURITY_ATTRIBUTES) { return GzhCreateDirectory(GzhNativePath(name)); }
inline BOOL CreateDirectoryW(LPCWSTR name, LPSECURITY_ATTRIBUTES) { return GzhCreateDirectory(GzhNativePath(name)); }
inline BOOL CreateDirectoryW(LPCSTR name, LPSECURITY_ATTRIBUTES) { return GzhCreateDirectory(GzhNativePath(name)); }
#define CreateDirectory CreateDirectoryA

inline DWORD GzhGetFileAttributes(const std::string &native)
{
	struct stat info;
	if (::stat(native.c_str(), &info) != 0)
	{
		GzhSetLastErrorFromErrno();
		return INVALID_FILE_ATTRIBUTES;
	}
	return GzhAttributesFromStat(info);
}

inline DWORD GetFileAttributesA(LPCSTR name) { return GzhGetFileAttributes(GzhNativePath(name)); }
inline DWORD GetFileAttributesW(LPCWSTR name) { return GzhGetFileAttributes(GzhNativePath(name)); }
inline DWORD GetFileAttributesW(LPCSTR name) { return GzhGetFileAttributes(GzhNativePath(name)); }
#define GetFileAttributes GetFileAttributesA

// _access of the Microsoft runtime: 0 exists, 2 write, 4 read, 6 both; the values are those of
// access(2).
inline int _access(const char *name, int mode) { return ::access(GzhNativePath(name).c_str(), mode); }
inline int _waccess(const wchar_t *name, int mode) { return ::access(GzhNativePath(name).c_str(), mode); }

// io.h file descriptor functions.
inline int _read(int fd, void *buffer, unsigned int size) { return static_cast<int>(::read(fd, buffer, size)); }
inline int _write(int fd, const void *buffer, unsigned int size) { return static_cast<int>(::write(fd, buffer, size)); }
inline long _lseek(int fd, long offset, int origin) { return static_cast<long>(::lseek(fd, offset, origin)); }
inline int _close(int fd) { return ::close(fd); }

// ---------------------------------------------------------------------------------------------
// Searching a folder
// ---------------------------------------------------------------------------------------------

// Windows pattern rules for the name part of a search: '*' and '?', letters in ASCII without regard
// to case, and a trailing '.' in the pattern means "no extension".
inline bool GzhMatchesFindPattern(const std::string &name, std::string pattern)
{
	bool noExtension = false;
	if (pattern.size() > 1 && pattern.back() == '.')
	{
		pattern.pop_back();
		noExtension = true;
	}
	if (noExtension && name.find('.') != std::string::npos && name != "." && name != "..")
		return false;
	size_t n = 0, p = 0, starP = std::string::npos, starN = 0;
	const auto lower = [](char c) { return static_cast<char>((c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c); };
	while (n < name.size())
	{
		if (p < pattern.size() && (pattern[p] == '?' || lower(pattern[p]) == lower(name[n])))
		{
			++p;
			++n;
		}
		else if (p < pattern.size() && pattern[p] == '*')
		{
			starP = p++;
			starN = n;
		}
		else if (starP != std::string::npos)
		{
			p = starP + 1;
			n = ++starN;
		}
		else
			return false;
	}
	while (p < pattern.size() && pattern[p] == '*')
		++p;
	return p == pattern.size();
}

struct GzhFindState
{
	std::vector<WIN32_FIND_DATAA> entries;
	size_t next = 0;
};

inline void GzhFillFindData(const std::string &folder, const std::string &name, WIN32_FIND_DATAA &out)
{
	memset(&out, 0, sizeof(out));
	struct stat info;
	const std::string full = folder.empty() ? name : folder + "/" + name;
	if (::stat(full.c_str(), &info) == 0)
	{
		out.dwFileAttributes = GzhAttributesFromStat(info);
		out.ftCreationTime = GzhFileTimeFromTimespec(info.st_ctim);
		out.ftLastAccessTime = GzhFileTimeFromTimespec(info.st_atim);
		out.ftLastWriteTime = GzhFileTimeFromTimespec(info.st_mtim);
		out.nFileSizeHigh = static_cast<DWORD>(static_cast<uint64_t>(info.st_size) >> 32);
		out.nFileSizeLow = static_cast<DWORD>(static_cast<uint64_t>(info.st_size) & 0xFFFFFFFFu);
	}
	else
		out.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
	strncpy(out.cFileName, name.c_str(), sizeof(out.cFileName) - 1);
}

// The wildcards may only be in the last part of the path. The matches are sorted by name without
// regard to case, as NTFS lists them. "." and ".." are listed when the pattern matches them, as on
// Windows. A name longer than MAX_PATH - 1 bytes is cut.
inline HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *out)
{
	const std::string native = GzhNativePath(pattern);
	const size_t slash = native.find_last_of('/');
	const std::string folder = slash == std::string::npos ? std::string() : (slash == 0 ? std::string("/") : native.substr(0, slash));
	const std::string name = slash == std::string::npos ? native : native.substr(slash + 1);
	if (name.empty() || folder.find_first_of("*?") != std::string::npos)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	GzhFindState *state = new GzhFindState;
	DIR *dir = ::opendir(folder.empty() ? "." : folder.c_str());
	if (!dir)
	{
		GzhSetLastErrorFromErrno();
		delete state;
		return INVALID_HANDLE_VALUE;
	}
	while (const dirent *item = ::readdir(dir))
	{
		const std::string entryName(item->d_name);
		if (!GzhMatchesFindPattern(entryName, name))
			continue;
		WIN32_FIND_DATAA data;
		GzhFillFindData(folder, entryName, data);
		state->entries.push_back(data);
	}
	::closedir(dir);
	if (state->entries.empty())
	{
		delete state;
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	std::sort(state->entries.begin(), state->entries.end(), [](const WIN32_FIND_DATAA &a, const WIN32_FIND_DATAA &b) {
		return strcasecmp(a.cFileName, b.cFileName) < 0 || (strcasecmp(a.cFileName, b.cFileName) == 0 && strcmp(a.cFileName, b.cFileName) < 0);
	});
	*out = state->entries[0];
	state->next = 1;
	SetLastError(ERROR_SUCCESS);
	return reinterpret_cast<HANDLE>(state);
}

inline BOOL FindNextFileA(HANDLE find, WIN32_FIND_DATAA *out)
{
	if (!GzhIsFileHandle(find))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	GzhFindState *state = reinterpret_cast<GzhFindState *>(find);
	if (state->next >= state->entries.size())
	{
		SetLastError(ERROR_NO_MORE_FILES);
		return FALSE;
	}
	*out = state->entries[state->next++];
	return TRUE;
}

inline BOOL FindClose(HANDLE find)
{
	if (!GzhIsFileHandle(find))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	delete reinterpret_cast<GzhFindState *>(find);
	return TRUE;
}

#define WIN32_FIND_DATA WIN32_FIND_DATAA
#define FindFirstFile FindFirstFileA
#define FindNextFile FindNextFileA

// ---------------------------------------------------------------------------------------------
// The program and the working folder
// ---------------------------------------------------------------------------------------------

// The path of the running program in the engine's spelling ('\' separators, so the code that cuts
// the folder off at the last '\' works), truncated to the buffer with ERROR_INSUFFICIENT_BUFFER like
// the Windows function. Only the calling process (module null) is supported; there is no module
// handle that names another file, and the result is 0 with ERROR_INVALID_HANDLE then.
inline DWORD GzhModuleFileName(HMODULE module, char *buffer, DWORD size)
{
	if (module != nullptr || size == 0)
	{
		SetLastError(module != nullptr ? ERROR_INVALID_HANDLE : ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	char link[PATH_MAX];
	const ssize_t length = ::readlink("/proc/self/exe", link, sizeof(link) - 1);
	if (length < 0)
	{
		GzhSetLastErrorFromErrno();
		return 0;
	}
	const std::string path = GzhEnginePath(std::string(link, static_cast<size_t>(length)));
	if (path.size() >= size)
	{
		memcpy(buffer, path.data(), size - 1);
		buffer[size - 1] = 0;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return size;
	}
	memcpy(buffer, path.c_str(), path.size() + 1);
	SetLastError(ERROR_SUCCESS);
	return static_cast<DWORD>(path.size());
}

inline DWORD GetModuleFileNameA(HMODULE module, LPSTR buffer, DWORD size) { return GzhModuleFileName(module, buffer, size); }

inline DWORD GetModuleFileNameW(HMODULE module, LPWSTR buffer, DWORD size)
{
	if (module != nullptr || size == 0)
	{
		SetLastError(module != nullptr ? ERROR_INVALID_HANDLE : ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	char narrow[PATH_MAX];
	if (GzhModuleFileName(nullptr, narrow, sizeof(narrow)) == 0)
		return 0;
	const std::wstring wide = GzhWideFromUtf8(narrow);
	if (wide.size() >= size)
	{
		wmemcpy(buffer, wide.data(), size - 1);
		buffer[size - 1] = 0;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return size;
	}
	wmemcpy(buffer, wide.c_str(), wide.size() + 1);
	SetLastError(ERROR_SUCCESS);
	return static_cast<DWORD>(wide.size());
}
#define GetModuleFileName GetModuleFileNameA

// Windows returns the length without the terminator, or the size needed including it if the buffer is
// too small.
inline DWORD GetCurrentDirectoryA(DWORD size, LPSTR buffer)
{
	char native[PATH_MAX];
	if (!::getcwd(native, sizeof(native)))
	{
		GzhSetLastErrorFromErrno();
		return 0;
	}
	const std::string path = GzhEnginePath(native);
	if (path.size() >= size)
		return static_cast<DWORD>(path.size() + 1);
	memcpy(buffer, path.c_str(), path.size() + 1);
	return static_cast<DWORD>(path.size());
}

inline BOOL SetCurrentDirectoryA(LPCSTR name)
{
	if (::chdir(GzhNativePath(name).c_str()) != 0)
	{
		GzhSetLastErrorFromErrno();
		return FALSE;
	}
	return TRUE;
}
#define GetCurrentDirectory GetCurrentDirectoryA
#define SetCurrentDirectory SetCurrentDirectoryA

// ---------------------------------------------------------------------------------------------
// Well-known folders
// ---------------------------------------------------------------------------------------------

#define CSIDL_PERSONAL 0x0005
#define CSIDL_DESKTOPDIRECTORY 0x0010
#define CSIDL_FLAG_CREATE 0x8000
#define SHGFP_TYPE_CURRENT 0
#define SHGFP_TYPE_DEFAULT 1

// The value of an environment variable if it is set and holds an absolute path, as the XDG rules ask.
inline std::string GzhAbsoluteEnvironmentPath(const char *name)
{
	const char *value = ::getenv(name);
	return (value && value[0] == '/') ? std::string(value) : std::string();
}

inline std::string GzhHomeFolder()
{
	std::string home = GzhAbsoluteEnvironmentPath("HOME");
	while (home.size() > 1 && home.back() == '/')
		home.pop_back();
	return home;
}

// The folder of the game's data: $XDG_DATA_HOME/GZHNeo, else ~/.local/share/GZHNeo. Empty if neither
// can be named (no usable $XDG_DATA_HOME and no $HOME).
inline std::string GzhUserDataBase()
{
	std::string base = GzhAbsoluteEnvironmentPath("XDG_DATA_HOME");
	if (base.empty())
	{
		const std::string home = GzhHomeFolder();
		if (home.empty())
			return std::string();
		base = home + "/.local/share";
	}
	return base + "/GZHNeo";
}

// The desktop folder: $XDG_DESKTOP_DIR, else XDG_DESKTOP_DIR in the user-dirs file of the user, else
// ~/Desktop.
inline std::string GzhDesktopFolder()
{
	std::string desktop = GzhAbsoluteEnvironmentPath("XDG_DESKTOP_DIR");
	const std::string home = GzhHomeFolder();
	if (desktop.empty())
	{
		std::string config = GzhAbsoluteEnvironmentPath("XDG_CONFIG_HOME");
		if (config.empty() && !home.empty())
			config = home + "/.config";
		if (!config.empty())
		{
			if (FILE *file = ::fopen((config + "/user-dirs.dirs").c_str(), "r"))
			{
				char line[1024];
				while (::fgets(line, sizeof(line), file))
				{
					const char *key = "XDG_DESKTOP_DIR=\"";
					if (strncmp(line, key, strlen(key)) != 0)
						continue;
					std::string value(line + strlen(key));
					const size_t quote = value.find('"');
					if (quote == std::string::npos)
						continue;
					value.resize(quote);
					if (value.compare(0, 6, "$HOME/") == 0 && !home.empty())
						desktop = home + value.substr(5);
					else if (!value.empty() && value[0] == '/')
						desktop = value;
				}
				::fclose(file);
			}
		}
	}
	if (desktop.empty() && !home.empty())
		desktop = home + "/Desktop";
	return desktop;
}

// Only the two folders the engine asks for exist here. Documents (CSIDL_PERSONAL)
// is the game's data folder, so that <Documents>\<name> is <data folder>/<name>; there is no per-user
// "My Documents" that the game would put its folder in on Linux. CSIDL_FLAG_CREATE creates the folder
// (and its parents). The result is a native path ('/'): callers hand it to std::filesystem. A path of
// MAX_PATH characters or more fails with E_FAIL, as the buffer of the callers holds MAX_PATH characters.
inline HRESULT SHGetFolderPathW(HWND, int csidl, HANDLE, DWORD, LPWSTR path)
{
	std::string folder;
	switch (csidl & 0xFF)
	{
		case CSIDL_PERSONAL: folder = GzhUserDataBase(); break;
		case CSIDL_DESKTOPDIRECTORY: folder = GzhDesktopFolder(); break;
		default: break;
	}
	if (folder.empty())
		return E_FAIL;
	if (csidl & CSIDL_FLAG_CREATE)
	{
		std::error_code ec;
		std::filesystem::create_directories(folder, ec);
	}
	const std::wstring wide = GzhWideFromUtf8(folder.c_str());
	if (wide.size() >= MAX_PATH)
		return E_FAIL;
	wmemcpy(path, wide.c_str(), wide.size() + 1);
	return S_OK;
}

// A cache folder of the program in the user's data folder, created on demand: the engine's spelling
// ('\\') with a trailing separator. False if there is none or it does not fit.
inline bool GzhUserCacheFolder(const char *name, char *buffer, size_t size)
{
	const std::string base = GzhUserDataBase();
	if (base.empty() || name == nullptr || buffer == nullptr)
		return false;
	const std::string folder = base + "/" + name;
	std::error_code ec;
	std::filesystem::create_directories(folder, ec);
	if (!std::filesystem::is_directory(folder, ec))
		return false;
	const std::string path = GzhEnginePath(folder + "/");
	if (path.size() >= size)
		return false;
	memcpy(buffer, path.c_str(), path.size() + 1);
	return true;
}

// ---------------------------------------------------------------------------------------------
// System error texts
// ---------------------------------------------------------------------------------------------

#define FORMAT_MESSAGE_IGNORE_INSERTS 0x00000200u
#define FORMAT_MESSAGE_FROM_SYSTEM 0x00001000u

inline const char *GzhSystemMessage(DWORD code)
{
	switch (code)
	{
		case ERROR_SUCCESS: return "The operation completed successfully.";
		case ERROR_FILE_NOT_FOUND: return "The system cannot find the file specified.";
		case ERROR_PATH_NOT_FOUND: return "The system cannot find the path specified.";
		case ERROR_TOO_MANY_OPEN_FILES: return "The system cannot open the file.";
		case ERROR_ACCESS_DENIED: return "Access is denied.";
		case ERROR_INVALID_HANDLE: return "The handle is invalid.";
		case ERROR_NOT_ENOUGH_MEMORY: return "Not enough memory resources are available to process this command.";
		case ERROR_NOT_SAME_DEVICE: return "The system cannot move the file to a different disk drive.";
		case ERROR_NO_MORE_FILES: return "There are no more files.";
		case ERROR_FILE_EXISTS: return "The file exists.";
		case ERROR_INVALID_PARAMETER: return "The parameter is incorrect.";
		case ERROR_DISK_FULL: return "There is not enough space on the disk.";
		case ERROR_INSUFFICIENT_BUFFER: return "The data area passed to a system call is too small.";
		case ERROR_DIR_NOT_EMPTY: return "The directory is not empty.";
		case ERROR_ALREADY_EXISTS: return "Cannot create a file when that file already exists.";
		default: return "An error occurred.";
	}
}

// Only FORMAT_MESSAGE_FROM_SYSTEM is supported, and only for the codes this header sets; the text is
// English whatever the language flag says, and ends with a line break like the Windows texts. Returns the
// number of characters written without the terminator, 0 if nothing fits. The size counts characters.
inline DWORD FormatMessageA(DWORD flags, LPCVOID, DWORD code, DWORD, LPSTR buffer, DWORD size, void *)
{
	if (!(flags & FORMAT_MESSAGE_FROM_SYSTEM) || size == 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	const std::string text = std::string(GzhSystemMessage(code)) + "\r\n";
	if (text.size() >= size)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(buffer, text.c_str(), text.size() + 1);
	return static_cast<DWORD>(text.size());
}

inline DWORD FormatMessageW(DWORD flags, LPCVOID source, DWORD code, DWORD language, LPWSTR buffer, DWORD size, void *arguments)
{
	if (size == 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	char narrow[256];
	const DWORD length = FormatMessageA(flags, source, code, language, narrow, sizeof(narrow), arguments);
	if (length == 0)
		return 0;
	const std::wstring wide = GzhWideFromUtf8(narrow);
	if (wide.size() >= size)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	wmemcpy(buffer, wide.c_str(), wide.size() + 1);
	return static_cast<DWORD>(wide.size());
}
#define FormatMessage FormatMessageA

#endif // !_WIN32 && __cplusplus

#endif // GZH_FILE_H
