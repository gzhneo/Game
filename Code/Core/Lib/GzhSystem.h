/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// The Windows system functions of the groups time, threads, floating point control, memory status,
// allocation and debugger output, for the sources that call them by their Windows names.
//
// Under _WIN32 (MSVC and MinGW) this header defines nothing: the calls go to the Windows API exactly as
// written. Everywhere else the same names are provided on top of POSIX, with the values and semantics the
// callers rely on (32 bit millisecond counters that wrap like the Windows ones, recursive critical
// sections, the Windows spelling of the floating point control word).
//
// Functions with no sensible equivalent are documented where they are defined.
#pragma once

#ifndef GZH_SYSTEM_H
#define GZH_SYSTEM_H

#include "Lib/GzhFile.h"
#include "Lib/GzhTypes.h"

#if !defined(_WIN32) && defined(__cplusplus)

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <malloc.h>
#include <pthread.h>
#include <pwd.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#include <string>
#include <vector>

typedef unsigned long long DWORDLONG;

// ---------------------------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------------------------

// Milliseconds since system start on the monotonic clock, as a 32 bit value that wraps after 49.7 days
// like timeGetTime and GetTickCount.
inline DWORD GzhMonotonicMilliseconds32()
{
	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	const uint64_t ms = static_cast<uint64_t>(ts.tv_sec) * 1000u + static_cast<uint64_t>(ts.tv_nsec) / 1000000u;
	return static_cast<DWORD>(ms & 0xFFFFFFFFu);
}

inline DWORD timeGetTime() { return GzhMonotonicMilliseconds32(); }
inline DWORD GetTickCount() { return GzhMonotonicMilliseconds32(); }

// The monotonic clock has nanosecond resolution; there is no timer period to request.
#define TIMERR_NOERROR 0
typedef UINT MMRESULT;
inline MMRESULT timeBeginPeriod(UINT) { return TIMERR_NOERROR; }
inline MMRESULT timeEndPeriod(UINT) { return TIMERR_NOERROR; }

// The counter ticks in nanoseconds of the monotonic clock.
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
	frequency->QuadPart = 1000000000;
	return TRUE;
}

inline BOOL QueryPerformanceCounter(LARGE_INTEGER *counter)
{
	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	counter->QuadPart = static_cast<LONGLONG>(ts.tv_sec) * 1000000000 + static_cast<LONGLONG>(ts.tv_nsec);
	return TRUE;
}

// Sleep(0) gives the rest of the time slice away, as on Windows.
inline void Sleep(DWORD milliseconds)
{
	if (milliseconds == 0)
	{
		sched_yield();
		return;
	}
	timespec request;
	request.tv_sec = static_cast<time_t>(milliseconds / 1000u);
	request.tv_nsec = static_cast<long>(milliseconds % 1000u) * 1000000L;
	timespec remaining;
	while (nanosleep(&request, &remaining) != 0 && errno == EINTR)
		request = remaining;
}

inline BOOL SwitchToThread()
{
	return sched_yield() == 0 ? TRUE : FALSE;
}

// Local wall clock time with millisecond resolution.
inline void GetLocalTime(SYSTEMTIME *out)
{
	timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	const time_t seconds = ts.tv_sec;
	tm local;
	localtime_r(&seconds, &local);
	out->wYear = static_cast<WORD>(local.tm_year + 1900);
	out->wMonth = static_cast<WORD>(local.tm_mon + 1);
	out->wDayOfWeek = static_cast<WORD>(local.tm_wday);
	out->wDay = static_cast<WORD>(local.tm_mday);
	out->wHour = static_cast<WORD>(local.tm_hour);
	out->wMinute = static_cast<WORD>(local.tm_min);
	out->wSecond = static_cast<WORD>(local.tm_sec);
	out->wMilliseconds = static_cast<WORD>(ts.tv_nsec / 1000000);
}

// ---------------------------------------------------------------------------------------------
// Threads and synchronization
// ---------------------------------------------------------------------------------------------

inline DWORD GetCurrentThreadId() { return static_cast<DWORD>(syscall(SYS_gettid)); }
inline DWORD GetCurrentProcessId() { return static_cast<DWORD>(getpid()); }

// Pseudo handles for the calling thread and process, with the values Windows uses.
inline HANDLE GetCurrentThread() { return reinterpret_cast<HANDLE>(~static_cast<uintptr_t>(1)); }
inline HANDLE GetCurrentProcess() { return reinterpret_cast<HANDLE>(~static_cast<uintptr_t>(0)); }

#define THREAD_PRIORITY_IDLE (-15)
#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15

// Linux threads under the default scheduling policy have no priority levels, only a nice value per
// thread. A lower priority maps to a higher nice value (4 per level); a higher one needs privileges the
// process normally does not have and fails.
inline BOOL GzhSetThreadPriorityById(DWORD threadId, int priority)
{
	return setpriority(PRIO_PROCESS, static_cast<id_t>(threadId), -priority * 4) == 0 ? TRUE : FALSE;
}

// Only the pseudo handle of the calling thread is accepted.
inline BOOL SetThreadPriority(HANDLE thread, int priority)
{
	if (thread != GetCurrentThread())
		return FALSE;
	return GzhSetThreadPriorityById(GetCurrentThreadId(), priority);
}

// The mask has one bit per logical processor; only the first 64 are represented, as on Windows.
// The system mask is every configured processor, the process mask the processors the process may run on.
inline BOOL GetProcessAffinityMask(HANDLE, DWORD_PTR *processMask, DWORD_PTR *systemMask)
{
	cpu_set_t set;
	CPU_ZERO(&set);
	if (sched_getaffinity(0, sizeof(set), &set) != 0)
		return FALSE;
	const long configured = sysconf(_SC_NPROCESSORS_CONF);
	DWORD_PTR process = 0;
	DWORD_PTR system = 0;
	for (int cpu = 0; cpu < 64 && cpu < configured; ++cpu)
	{
		system |= static_cast<DWORD_PTR>(1) << cpu;
		if (CPU_ISSET(cpu, &set))
			process |= static_cast<DWORD_PTR>(1) << cpu;
	}
	*processMask = process;
	*systemMask = system;
	return TRUE;
}

// On Linux the affinity belongs to a thread: this sets it for the calling thread, and threads started
// afterwards inherit it. Threads that already run keep their mask.
inline BOOL SetProcessAffinityMask(HANDLE, DWORD_PTR mask)
{
	cpu_set_t set;
	CPU_ZERO(&set);
	for (int cpu = 0; cpu < 64; ++cpu)
		if ((mask >> cpu) & 1u)
			CPU_SET(cpu, &set);
	return sched_setaffinity(0, sizeof(set), &set) == 0 ? TRUE : FALSE;
}

// A critical section is recursive, like the Windows one: the same thread may enter it again.
typedef struct _RTL_CRITICAL_SECTION
{
	pthread_mutex_t mutex;
} CRITICAL_SECTION, *LPCRITICAL_SECTION;

inline void InitializeCriticalSection(CRITICAL_SECTION *section)
{
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&section->mutex, &attributes);
	pthread_mutexattr_destroy(&attributes);
}

inline void DeleteCriticalSection(CRITICAL_SECTION *section) { pthread_mutex_destroy(&section->mutex); }
inline void EnterCriticalSection(CRITICAL_SECTION *section) { pthread_mutex_lock(&section->mutex); }
inline BOOL TryEnterCriticalSection(CRITICAL_SECTION *section) { return pthread_mutex_trylock(&section->mutex) == 0 ? TRUE : FALSE; }
inline void LeaveCriticalSection(CRITICAL_SECTION *section) { pthread_mutex_unlock(&section->mutex); }

// ---------------------------------------------------------------------------------------------
// Memory status
// ---------------------------------------------------------------------------------------------

typedef struct _MEMORYSTATUS
{
	DWORD dwLength;
	DWORD dwMemoryLoad;
	SIZE_T dwTotalPhys;
	SIZE_T dwAvailPhys;
	SIZE_T dwTotalPageFile;
	SIZE_T dwAvailPageFile;
	SIZE_T dwTotalVirtual;
	SIZE_T dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;

typedef struct _MEMORYSTATUSEX
{
	DWORD dwLength;
	DWORD dwMemoryLoad;
	DWORDLONG ullTotalPhys;
	DWORDLONG ullAvailPhys;
	DWORDLONG ullTotalPageFile;
	DWORDLONG ullAvailPageFile;
	DWORDLONG ullTotalVirtual;
	DWORDLONG ullAvailVirtual;
	DWORDLONG ullAvailExtendedVirtual;
} MEMORYSTATUSEX, *LPMEMORYSTATUSEX;

// Physical memory: total and what is available without swapping (MemAvailable, else free plus buffers).
// "Page file" is swap plus physical memory, as the Windows commit limit. Virtual memory is the address
// space limit of the process (unlimited counts as 128 TiB, the user half of a 48 bit address space) minus
// what the process has mapped.
inline void GzhQueryMemory(uint64_t *totalPhys, uint64_t *availPhys, uint64_t *totalCommit, uint64_t *availCommit,
                           uint64_t *totalVirtual, uint64_t *availVirtual)
{
	struct sysinfo info;
	sysinfo(&info);
	const uint64_t unit = info.mem_unit ? info.mem_unit : 1u;
	uint64_t total = static_cast<uint64_t>(info.totalram) * unit;
	uint64_t available = (static_cast<uint64_t>(info.freeram) + static_cast<uint64_t>(info.bufferram)) * unit;
	if (FILE *file = fopen("/proc/meminfo", "r"))
	{
		char line[128];
		while (fgets(line, sizeof(line), file))
		{
			unsigned long long kilobytes = 0;
			if (sscanf(line, "MemAvailable: %llu kB", &kilobytes) == 1)
			{
				available = static_cast<uint64_t>(kilobytes) * 1024u;
				break;
			}
		}
		fclose(file);
	}
	const uint64_t swapTotal = static_cast<uint64_t>(info.totalswap) * unit;
	const uint64_t swapFree = static_cast<uint64_t>(info.freeswap) * unit;
	*totalPhys = total;
	*availPhys = available < total ? available : total;
	*totalCommit = total + swapTotal;
	*availCommit = *availPhys + swapFree;

	uint64_t limit = static_cast<uint64_t>(1) << 47;
	rlimit addressSpace;
	if (getrlimit(RLIMIT_AS, &addressSpace) == 0 && addressSpace.rlim_cur != RLIM_INFINITY)
		limit = static_cast<uint64_t>(addressSpace.rlim_cur);
	uint64_t mappedBytes = 0;
	if (FILE *file = fopen("/proc/self/statm", "r"))
	{
		unsigned long long pages = 0;
		if (fscanf(file, "%llu", &pages) == 1)
			mappedBytes = static_cast<uint64_t>(pages) * static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
		fclose(file);
	}
	*totalVirtual = limit;
	*availVirtual = mappedBytes < limit ? limit - mappedBytes : 0;
}

inline DWORD GzhMemoryLoad(uint64_t totalPhys, uint64_t availPhys)
{
	return totalPhys ? static_cast<DWORD>(100u - availPhys * 100u / totalPhys) : 0u;
}

// A 32 bit caller sees values clamped to what SIZE_T holds; here SIZE_T is 64 bit and nothing is clamped.
inline void GlobalMemoryStatus(MEMORYSTATUS *status)
{
	uint64_t totalPhys, availPhys, totalCommit, availCommit, totalVirtual, availVirtual;
	GzhQueryMemory(&totalPhys, &availPhys, &totalCommit, &availCommit, &totalVirtual, &availVirtual);
	status->dwLength = sizeof(MEMORYSTATUS);
	status->dwMemoryLoad = GzhMemoryLoad(totalPhys, availPhys);
	status->dwTotalPhys = static_cast<SIZE_T>(totalPhys);
	status->dwAvailPhys = static_cast<SIZE_T>(availPhys);
	status->dwTotalPageFile = static_cast<SIZE_T>(totalCommit);
	status->dwAvailPageFile = static_cast<SIZE_T>(availCommit);
	status->dwTotalVirtual = static_cast<SIZE_T>(totalVirtual);
	status->dwAvailVirtual = static_cast<SIZE_T>(availVirtual);
}

inline BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX *status)
{
	uint64_t totalPhys, availPhys, totalCommit, availCommit, totalVirtual, availVirtual;
	GzhQueryMemory(&totalPhys, &availPhys, &totalCommit, &availCommit, &totalVirtual, &availVirtual);
	status->dwLength = sizeof(MEMORYSTATUSEX);
	status->dwMemoryLoad = GzhMemoryLoad(totalPhys, availPhys);
	status->ullTotalPhys = totalPhys;
	status->ullAvailPhys = availPhys;
	status->ullTotalPageFile = totalCommit;
	status->ullAvailPageFile = availCommit;
	status->ullTotalVirtual = totalVirtual;
	status->ullAvailVirtual = availVirtual;
	status->ullAvailExtendedVirtual = 0;
	return TRUE;
}

// ---------------------------------------------------------------------------------------------
// Memory allocation
// ---------------------------------------------------------------------------------------------

// Only fixed memory (no moveable blocks, no locking); the block is as aligned as malloc returns it
// (16 bytes), like the Windows global heap on x64.
typedef void *HGLOBAL;
#define GMEM_FIXED 0x0000
#define GMEM_ZEROINIT 0x0040

inline HGLOBAL GlobalAlloc(UINT flags, SIZE_T bytes)
{
	return (flags & GMEM_ZEROINIT) ? calloc(1, bytes) : malloc(bytes);
}

inline SIZE_T GlobalSize(HGLOBAL memory)
{
	return malloc_usable_size(memory);
}

inline HGLOBAL GlobalFree(HGLOBAL memory)
{
	free(memory);
	return nullptr;
}

// Page granular blocks from anonymous memory, committed on first use. Only a new block of any address
// (lpAddress null) with read and write access is supported. The size is kept in a page in front of the
// block, so that VirtualFree(block, 0, MEM_RELEASE) knows how much to give back.
#define MEM_COMMIT 0x00001000
#define MEM_RESERVE 0x00002000
#define MEM_RELEASE 0x00008000
#define PAGE_READWRITE 0x04

inline LPVOID VirtualAlloc(LPVOID address, SIZE_T bytes, DWORD allocationType, DWORD protect)
{
	if (address != nullptr || protect != PAGE_READWRITE || !(allocationType & (MEM_COMMIT | MEM_RESERVE)))
		return nullptr;
	const SIZE_T page = static_cast<SIZE_T>(sysconf(_SC_PAGESIZE));
	const SIZE_T total = page + ((bytes + page - 1) / page) * page;
	void *mapped = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (mapped == MAP_FAILED)
		return nullptr;
	*static_cast<SIZE_T *>(mapped) = total;
	return static_cast<char *>(mapped) + page;
}

inline BOOL VirtualFree(LPVOID address, SIZE_T bytes, DWORD freeType)
{
	if (address == nullptr || bytes != 0 || freeType != MEM_RELEASE)
		return FALSE;
	const SIZE_T page = static_cast<SIZE_T>(sysconf(_SC_PAGESIZE));
	void *mapped = static_cast<char *>(address) - page;
	return munmap(mapped, *static_cast<SIZE_T *>(mapped)) == 0 ? TRUE : FALSE;
}

// ---------------------------------------------------------------------------------------------
// Dynamic libraries
// ---------------------------------------------------------------------------------------------

// A Windows library name ("something.dll") is not found; a name of a shared object is.
typedef INT_PTR (*FARPROC)(void);

inline HMODULE LoadLibraryA(const char *name) { return dlopen(name, RTLD_NOW); }
#define LoadLibrary LoadLibraryA

inline FARPROC GetProcAddress(HMODULE module, const char *name)
{
	FARPROC function = nullptr;
	// dlsym returns an object pointer; the function pointer has the same representation here.
	void *symbol = dlsym(module, name);
	static_assert(sizeof(function) == sizeof(symbol), "function and object pointers have the same size");
	memcpy(&function, &symbol, sizeof(function));
	return function;
}

inline BOOL FreeLibrary(HMODULE module) { return dlclose(module) == 0 ? TRUE : FALSE; }

// ---------------------------------------------------------------------------------------------
// Debugger and message boxes
// ---------------------------------------------------------------------------------------------

// True while a debugger is attached (TracerPid in the process status). Allocates nothing: the debug log
// comes here while the memory manager is still being set up, from the first allocation of the program.
inline BOOL IsDebuggerPresent()
{
	const int file = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
	if (file < 0)
		return FALSE;
	char text[4096];
	size_t length = 0;
	ssize_t got = 0;
	while (length < sizeof(text) - 1 && (got = read(file, text + length, sizeof(text) - 1 - length)) > 0)
		length += static_cast<size_t>(got);
	close(file);
	text[length] = '\0';
	const char *line = strstr(text, "TracerPid:");
	return line != nullptr && strtol(line + 10, nullptr, 10) != 0 ? TRUE : FALSE;
}

// There is no debugger output channel to write to: the text goes to standard error only while a
// debugger is attached.
inline void OutputDebugStringA(const char *text)
{
	if (IsDebuggerPresent())
		fputs(text, stderr);
}
#define OutputDebugString OutputDebugStringA

// What needs a window system is filled in by the window package (SdlDevice). Without it (tools,
// tests, no display) message boxes get their default answer and the other calls report failure.
struct GzhWindowHooks
{
	/// The ID* of the chosen button, 0 if no dialog can be shown.
	int (*messageBox)(const char *text, const char *caption, UINT type);
	bool (*screenSize)(int &width, int &height);
	bool (*showWindow)(HWND window, bool show);
	/// Opens a file or folder with the desktop's program for it.
	bool (*openPath)(const char *path);
};
inline GzhWindowHooks g_gzhWindowHooks = {};

// A message box is written to standard error and, where a dialog can be shown, asked there; else it is
// answered with the default of its button set (OK, Yes/No: No, Abort/Retry/Ignore: Ignore).
#define MB_OK 0x00000000
#define MB_OKCANCEL 0x00000001
#define MB_ABORTRETRYIGNORE 0x00000002
#define MB_YESNOCANCEL 0x00000003
#define MB_YESNO 0x00000004
#define MB_RETRYCANCEL 0x00000005
#define MB_ICONERROR 0x00000010
#define MB_ICONWARNING 0x00000030
#define MB_ICONINFORMATION 0x00000040
#define MB_DEFBUTTON3 0x00000200
#define MB_APPLMODAL 0x00000000
#define MB_SYSTEMMODAL 0x00001000
#define MB_TASKMODAL 0x00002000
#define MB_SETFOREGROUND 0x00010000
#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7

inline int MessageBoxA(HWND, const char *text, const char *caption, UINT type)
{
	fprintf(stderr, "[%s] %s\n", caption ? caption : "", text ? text : "");
	if (g_gzhWindowHooks.messageBox != nullptr)
	{
		const int answer = g_gzhWindowHooks.messageBox(text, caption, type);
		if (answer != 0)
			return answer;
	}
	switch (type & 0xF)
	{
	case MB_ABORTRETRYIGNORE: return IDIGNORE;
	case MB_YESNOCANCEL:
	case MB_YESNO: return IDNO;
	case MB_RETRYCANCEL: return IDCANCEL;
	default: return IDOK;
	}
}

inline int MessageBoxW(HWND owner, const wchar_t *text, const wchar_t *caption, UINT type)
{
	char narrowText[1024];
	char narrowCaption[256];
	const size_t textLength = text ? wcstombs(narrowText, text, sizeof(narrowText) - 1) : 0;
	const size_t captionLength = caption ? wcstombs(narrowCaption, caption, sizeof(narrowCaption) - 1) : 0;
	narrowText[textLength == static_cast<size_t>(-1) ? 0 : textLength] = '\0';
	narrowCaption[captionLength == static_cast<size_t>(-1) ? 0 : captionLength] = '\0';
	return MessageBoxA(owner, narrowText, narrowCaption, type);
}
#define MessageBox MessageBoxA

// ---------------------------------------------------------------------------------------------
// Window system calls outside the device code
// ---------------------------------------------------------------------------------------------

#define VK_RETURN 0x0D

// Windows' default; there is no system setting to read here.
inline UINT GetDoubleClickTime() { return 500; }

#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
/// Only the screen size; 0 if unknown (no window system).
inline int GetSystemMetrics(int index)
{
	int width = 0;
	int height = 0;
	if (g_gzhWindowHooks.screenSize == nullptr || !g_gzhWindowHooks.screenSize(width, height))
		return 0;
	return index == SM_CXSCREEN ? width : index == SM_CYSCREEN ? height : 0;
}

#define SW_HIDE 0
#define SW_RESTORE 9
inline BOOL ShowWindow(HWND window, int command)
{
	if ((command != SW_HIDE && command != SW_RESTORE) || g_gzhWindowHooks.showWindow == nullptr)
		return FALSE;
	return g_gzhWindowHooks.showWindow(window, command == SW_RESTORE) ? TRUE : FALSE;
}

#define HWND_NOTOPMOST (reinterpret_cast<HWND>(static_cast<intptr_t>(-2)))
#define SWP_NOSIZE 0x0001
#define SWP_NOMOVE 0x0002
/// Only taking a window out of the topmost layer, which the game window never is in.
inline BOOL SetWindowPos(HWND, HWND insertAfter, int, int, int, int, UINT flags)
{
	return insertAfter == HWND_NOTOPMOST && (flags & (SWP_NOSIZE | SWP_NOMOVE)) == (SWP_NOSIZE | SWP_NOMOVE) ? TRUE : FALSE;
}

#define SW_SHOWNORMAL 1
/// Only "open" of a file or folder. Returns more than 32 on success.
inline HINSTANCE ShellExecuteA(HWND, const char *verb, const char *file, const char *, const char *, int)
{
	const bool opened = verb != nullptr && strcmp(verb, "open") == 0 && file != nullptr
		&& g_gzhWindowHooks.openPath != nullptr && g_gzhWindowHooks.openPath(file);
	return reinterpret_cast<HINSTANCE>(static_cast<intptr_t>(opened ? 33 : 2));
}

/// The callers hide the window from any thread. The window belongs to the main thread; from another
/// one the call does nothing and returns FALSE.
inline BOOL ShowWindowAsync(HWND window, int command)
{
	return ShowWindow(window, command);
}

#define _P_NOWAIT 1
/// Other programs of the project (World Builder) do not exist here: always fails.
inline intptr_t _spawnl(int, const char *, const char *, ...)
{
	errno = ENOENT;
	return -1;
}

// ---------------------------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------------------------

typedef void *HLOCAL;

inline HLOCAL LocalFree(HLOCAL memory)
{
	free(memory);
	return nullptr;
}

// The arguments of the process (from /proc/self/cmdline) as one string in the quoting that
// CommandLineToArgvW takes apart again: an argument is put in quotes if it is empty or holds a blank or
// a quote, backslashes before a quote are doubled. Arguments are UTF-8; invalid bytes become U+FFFD.
inline std::wstring GzhBuildCommandLine(const std::vector<std::string> &arguments)
{
	std::wstring line;
	for (size_t i = 0; i < arguments.size(); ++i)
	{
		const std::wstring argument = GzhWideFromUtf8(arguments[i].c_str());
		if (i > 0)
			line.push_back(L' ');
		const bool quote = argument.empty() || argument.find_first_of(L" \t\"") != std::wstring::npos;
		if (quote)
			line.push_back(L'"');
		size_t backslashes = 0;
		for (const wchar_t c : argument)
		{
			if (c == L'\\')
			{
				++backslashes;
				continue;
			}
			if (c == L'"')
				line.append(backslashes * 2 + 1, L'\\');
			else
				line.append(backslashes, L'\\');
			backslashes = 0;
			line.push_back(c);
		}
		line.append(quote ? backslashes * 2 : backslashes, L'\\');
		if (quote)
			line.push_back(L'"');
	}
	return line;
}

inline std::vector<std::string> GzhProcessArguments()
{
	std::vector<std::string> arguments;
	if (FILE *file = fopen("/proc/self/cmdline", "rb"))
	{
		std::string all;
		char buffer[4096];
		size_t count;
		while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
			all.append(buffer, count);
		fclose(file);
		size_t start = 0;
		while (start < all.size())
		{
			const size_t end = all.find('\0', start);
			arguments.push_back(all.substr(start, end == std::string::npos ? std::string::npos : end - start));
			if (end == std::string::npos)
				break;
			start = end + 1;
		}
	}
	return arguments;
}

// The CRT's argument globals, read once.
inline std::vector<std::string> &GzhArguments()
{
	static std::vector<std::string> s_arguments = GzhProcessArguments();
	return s_arguments;
}
inline int GzhArgumentCount()
{
	return static_cast<int>(GzhArguments().size());
}
inline char **GzhArgumentValues()
{
	static std::vector<char *> s_values = []
	{
		std::vector<char *> values;
		for (std::string &argument : GzhArguments())
			values.push_back(argument.data());
		values.push_back(nullptr);
		return values;
	}();
	return s_values.data();
}
#define __argc (GzhArgumentCount())
#define __argv (GzhArgumentValues())

inline const wchar_t *GetCommandLineW()
{
	static const std::wstring line = GzhBuildCommandLine(GzhProcessArguments());
	return line.c_str();
}

// The narrow command line in UTF-8, as the paths of the C library are.
inline const char *GetCommandLineA()
{
	static const std::string line = GzhUtf8FromWide(GetCommandLineW());
	return line.c_str();
}

#define UNLEN 256
// The login name in the code page of the game's narrow text (1252): a character it lacks becomes '?'.
// As on Windows FALSE if the name with its end does not fit; `size` then holds what it needs.
inline int GetUserNameA(char *name, unsigned long *size)
{
	if (name == nullptr || size == nullptr)
		return 0;
	passwd entry{};
	passwd *found = nullptr;
	char storage[4096];
	const char *login = nullptr;
	if (getpwuid_r(getuid(), &entry, storage, sizeof(storage), &found) == 0 && found != nullptr)
		login = found->pw_name;
	if (login == nullptr || *login == 0)
		login = getenv("USER");
	if (login == nullptr || *login == 0)
		return 0;
	std::string narrow;
	for (const wchar_t c : GzhWideFromUtf8(login))
	{
		const unsigned long code = static_cast<unsigned long>(c);
		narrow += code < 0x80 || (code >= 0xA0 && code <= 0xFF) ? static_cast<char>(code) : '?';
	}
	if (*size < narrow.size() + 1)
	{
		*size = static_cast<unsigned long>(narrow.size() + 1);
		return 0;
	}
	memcpy(name, narrow.c_str(), narrow.size() + 1);
	*size = static_cast<unsigned long>(narrow.size() + 1);
	return 1;
}
#define GetUserName GetUserNameA

// The host name, cut to the length of a Windows computer name.
#define MAX_COMPUTERNAME_LENGTH 15
inline int GetComputerNameA(char *name, unsigned long *size)
{
	char host[256] = {};
	if (name == nullptr || size == nullptr || *size == 0 || gethostname(host, sizeof(host) - 1) != 0)
		return 0;
	size_t length = strlen(host);
	if (length > MAX_COMPUTERNAME_LENGTH)
		length = MAX_COMPUTERNAME_LENGTH;
	if (length >= *size)
		length = *size - 1;
	memcpy(name, host, length);
	name[length] = 0;
	*size = static_cast<unsigned long>(length);
	return 1;
}
#define GetComputerName GetComputerNameA

// Splits a command line with the rules of the Microsoft runtime. The first word, the program name, ends
// at the first blank, or at the closing quote if it starts with one, and has no escapes. The result is
// one block (the pointers, then the texts) that LocalFree releases.
inline wchar_t **CommandLineToArgvW(const wchar_t *commandLine, int *count)
{
	std::vector<std::wstring> words;
	const wchar_t *p = commandLine ? commandLine : L"";
	while (*p == L' ' || *p == L'\t')
		++p;
	if (*p)
	{
		std::wstring program;
		if (*p == L'"')
		{
			for (++p; *p && *p != L'"'; ++p)
				program.push_back(*p);
			if (*p == L'"')
				++p;
		}
		else
			for (; *p && *p != L' ' && *p != L'\t'; ++p)
				program.push_back(*p);
		words.push_back(program);
	}
	for (;;)
	{
		while (*p == L' ' || *p == L'\t')
			++p;
		if (!*p)
			break;
		std::wstring word;
		bool quoted = false;
		while (*p && (quoted || (*p != L' ' && *p != L'\t')))
		{
			size_t backslashes = 0;
			while (*p == L'\\')
			{
				++backslashes;
				++p;
			}
			if (*p == L'"')
			{
				word.append(backslashes / 2, L'\\');
				if (backslashes % 2)
					word.push_back(L'"');
				else
					quoted = !quoted;
				++p;
			}
			else
			{
				word.append(backslashes, L'\\');
				if (*p && (quoted || (*p != L' ' && *p != L'\t')))
				{
					word.push_back(*p);
					++p;
				}
			}
		}
		words.push_back(word);
	}
	size_t bytes = (words.size() + 1) * sizeof(wchar_t *);
	for (const std::wstring &word : words)
		bytes += (word.size() + 1) * sizeof(wchar_t);
	wchar_t **argv = static_cast<wchar_t **>(malloc(bytes));
	if (!argv)
		return nullptr;
	wchar_t *text = reinterpret_cast<wchar_t *>(argv + words.size() + 1);
	for (size_t i = 0; i < words.size(); ++i)
	{
		argv[i] = text;
		wmemcpy(text, words[i].c_str(), words[i].size() + 1);
		text += words[i].size() + 1;
	}
	argv[words.size()] = nullptr;
	*count = static_cast<int>(words.size());
	return argv;
}

// ---------------------------------------------------------------------------------------------
// Floating point control
// ---------------------------------------------------------------------------------------------

// The control word in the Windows spelling (float.h): rounding mode, exception masks. A set exception
// mask bit means the exception is masked (no trap). Everything else (precision control, denormal
// control, infinity control) has no effect with SSE arithmetic and is neither stored nor changed; this
// is also what the x64 Windows runtime does.
#define _MCW_EM 0x0008001F
#define _MCW_RC 0x00000300
#define _MCW_PC 0x00030000
#define _MCW_DN 0x03000000
#define _MCW_IC 0x00040000

#define _EM_INEXACT 0x00000001
#define _EM_UNDERFLOW 0x00000002
#define _EM_OVERFLOW 0x00000004
#define _EM_ZERODIVIDE 0x00000008
#define _EM_INVALID 0x00000010
#define _EM_DENORMAL 0x00080000

#define _RC_NEAR 0x00000000
#define _RC_DOWN 0x00000100
#define _RC_UP 0x00000200
#define _RC_CHOP 0x00000300

#define _SW_INEXACT 0x00000001
#define _SW_UNDERFLOW 0x00000002
#define _SW_OVERFLOW 0x00000004
#define _SW_ZERODIVIDE 0x00000008
#define _SW_INVALID 0x00000010
#define _SW_DENORMAL 0x00080000

// The five exceptions the control word names, as <fenv.h> flags; the denormal exception is always masked.
struct GzhFpuException
{
	unsigned windowsBit;
	int fenvFlag;
};

inline const GzhFpuException *GzhFpuExceptions(int *count)
{
	static const GzhFpuException table[] = {
		{ _EM_INEXACT, FE_INEXACT },
		{ _EM_UNDERFLOW, FE_UNDERFLOW },
		{ _EM_OVERFLOW, FE_OVERFLOW },
		{ _EM_ZERODIVIDE, FE_DIVBYZERO },
		{ _EM_INVALID, FE_INVALID },
	};
	*count = static_cast<int>(sizeof(table) / sizeof(table[0]));
	return table;
}

inline unsigned int GzhReadControlWord()
{
	unsigned int word = _MCW_EM; // everything masked unless the trap mask says otherwise
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
	const int trapping = fegetexcept();
	int count = 0;
	const GzhFpuException *table = GzhFpuExceptions(&count);
	for (int i = 0; i < count; ++i)
		if (trapping & table[i].fenvFlag)
			word &= ~table[i].windowsBit;
#endif
	switch (fegetround())
	{
	case FE_DOWNWARD: word |= _RC_DOWN; break;
	case FE_UPWARD: word |= _RC_UP; break;
	case FE_TOWARDZERO: word |= _RC_CHOP; break;
	default: break;
	}
	return word;
}

// Sets the bits selected by mask to the bits of newValue and returns the resulting control word.
inline unsigned int _controlfp(unsigned int newValue, unsigned int mask)
{
	if (mask & _MCW_RC)
	{
		switch (newValue & _MCW_RC)
		{
		case _RC_DOWN: fesetround(FE_DOWNWARD); break;
		case _RC_UP: fesetround(FE_UPWARD); break;
		case _RC_CHOP: fesetround(FE_TOWARDZERO); break;
		default: fesetround(FE_TONEAREST); break;
		}
	}
#if defined(__GLIBC__) && defined(_GNU_SOURCE)
	if (mask & _MCW_EM)
	{
		int count = 0;
		const GzhFpuException *table = GzhFpuExceptions(&count);
		for (int i = 0; i < count; ++i)
		{
			if (!(mask & table[i].windowsBit))
				continue;
			if (newValue & table[i].windowsBit)
				fedisableexcept(table[i].fenvFlag);
			else
				feenableexcept(table[i].fenvFlag);
		}
	}
#endif
	return GzhReadControlWord();
}

inline unsigned int _control87(unsigned int newValue, unsigned int mask) { return _controlfp(newValue, mask); }

inline unsigned int GzhFpuStatusBits()
{
	const int raised = fetestexcept(FE_ALL_EXCEPT);
	unsigned int status = 0;
	int count = 0;
	const GzhFpuException *table = GzhFpuExceptions(&count);
	for (int i = 0; i < count; ++i)
		if (raised & table[i].fenvFlag)
			status |= table[i].windowsBit;
	return status;
}

// The exception flags raised so far, in the _SW_ spelling.
inline unsigned int _statusfp() { return GzhFpuStatusBits(); }

// Returns the exception flags and clears them.
inline unsigned int _clearfp()
{
	const unsigned int status = GzhFpuStatusBits();
	feclearexcept(FE_ALL_EXCEPT);
	return status;
}

// Back to the start state of the process: round to nearest, all exceptions masked, no flags raised.
inline void _fpreset() { fesetenv(FE_DFL_ENV); }

#endif // !_WIN32 && __cplusplus

#endif // GZH_SYSTEM_H
