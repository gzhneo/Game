/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// WWLibTests.cpp -- tests for the WWLib thread, mutex, timer and file classes and for Lib/GzhSystem.h
// and Lib/GzhFile.h (the Windows system and file function names on Linux). No framework, like
// Code/Tests/EngineTests.

#include "CRC.H"
#include "Lib/GzhFile.h"
#include "Lib/GzhSystem.h"
#include "RAWFILE.H"
#include "mutex.h"
#include "realcrc.h"
#include "strtok_r.h"
#include "systimer.h"
#include "thread.h"
#include "wwdebug.h"
#include "WWMath/wwmath.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <xmmintrin.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <thread>
#include <vector>

static int s_checks = 0;
static int s_failures = 0;

// In a Debug build WWASSERT and the log macros call the engine's Debug.cpp, which is not part of this
// program. An assertion that fires inside the tested classes counts as a failure.
#if defined(DEBUG_LOGGING)
unsigned int DebugLevelMask = 0;
const char *TheDebugLevels[DEBUG_LEVEL_MAX] = { "NET" };
void DebugLog(const char *, ...) {}
#endif
#if defined(DEBUG_CRASHING)
thread_local char *TheCurrentIgnoreCrashPtr = nullptr;
void DebugCrash(const char *format, ...)
{
	std::printf("FAIL assertion: ");
	va_list arguments;
	va_start(arguments, format);
	std::vprintf(format, arguments);
	va_end(arguments);
	std::printf("\n");
	++s_failures;
	if (TheCurrentIgnoreCrashPtr != nullptr)
		*TheCurrentIgnoreCrashPtr = 1;
}
#endif

// The Debug configuration allocates through the engine's memory pool overloads (W3DNEW, W3DNEWARRAY).
#if defined(_DEBUG)
void *operator new(size_t size, const char *, int) { return ::operator new(size); }
void operator delete(void *memory, const char *, int) { ::operator delete(memory); }
void *operator new[](size_t size, const char *, int) { return ::operator new[](size); }
void operator delete[](void *memory, const char *, int) { ::operator delete[](memory); }
#endif

#define CHECK(condition) \
	do { \
		++s_checks; \
		if (!(condition)) { \
			++s_failures; \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
		} \
	} while (0)

// ---------------------------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------------------------

static void testTime()
{
	const DWORD a = timeGetTime();
	Sleep(40);
	const DWORD b = timeGetTime();
	const DWORD elapsed = b - a;	// modular, like every user of the counter
	CHECK(elapsed >= 35 && elapsed < 1000);

	// Both counters read the same clock: milliseconds since system start, 32 bit.
	const DWORD tick = GetTickCount();
	const DWORD after = timeGetTime();
	CHECK(after - tick < 100);

	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	const DWORD expected = static_cast<DWORD>((static_cast<unsigned long long>(ts.tv_sec) * 1000u + static_cast<unsigned long long>(ts.tv_nsec) / 1000000u) & 0xFFFFFFFFu);
	const DWORD now = timeGetTime();
	CHECK(now - expected < 100);

	CHECK(timeBeginPeriod(1) == TIMERR_NOERROR);
	CHECK(timeEndPeriod(1) == TIMERR_NOERROR);

	LARGE_INTEGER frequency;
	CHECK(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0);
	LARGE_INTEGER c0, c1;
	CHECK(QueryPerformanceCounter(&c0));
	Sleep(30);
	CHECK(QueryPerformanceCounter(&c1));
	const double seconds = static_cast<double>(c1.QuadPart - c0.QuadPart) / static_cast<double>(frequency.QuadPart);
	CHECK(seconds >= 0.025 && seconds < 1.0);

	// Sleep(0) only gives the time slice away.
	Sleep(0);
	CHECK(SwitchToThread() == TRUE || SwitchToThread() == FALSE);

	SYSTEMTIME local;
	GetLocalTime(&local);
	CHECK(local.wYear >= 2024 && local.wYear < 3000);
	CHECK(local.wMonth >= 1 && local.wMonth <= 12 && local.wDay >= 1 && local.wDay <= 31);
	CHECK(local.wHour < 24 && local.wMinute < 60 && local.wSecond < 62 && local.wMilliseconds < 1000 && local.wDayOfWeek < 7);
}

static void testSysTimeClass()
{
	// TIMEGETTIME counts from the first call.
	const unsigned long first = TIMEGETTIME();
	CHECK(first < 1000);
	Sleep(30);
	const unsigned long second = TIMEGETTIME();
	CHECK(second > first && second - first >= 25 && second - first < 1000);
	CHECK(!SystemTime.Is_Getting_Late());
	SystemTime.Reset();
	CHECK(TIMEGETTIME() < 1000);
}

// ---------------------------------------------------------------------------------------------
// Checksums and hashes with 32 bit arithmetic (a Windows unsigned long and long)
// ---------------------------------------------------------------------------------------------

static void testCrc()
{
	static_assert(sizeof(GzhULong32) == 4 && sizeof(GzhLong32) == 4, "the checksums are 32 bit");
	// CRC::String and the CRC_ functions are the standard CRC-32 (the values zlib gives)
	CHECK(CRC::String("") == 0u);
	CHECK(CRC::String("123456789") == 0xCBF43926u);
	CHECK(CRC::String("ChinaVehicleSupplyTruck") == 0x19569FD1u);
	CHECK(CRC::String("\xE4") == 0x7565C9ECu);						// a character above 127 (signed char) counts as its byte
	CHECK(CRC_String("123456789") == 0xCBF43926u);
	CHECK(CRC_String("\xE4") == 0x7565C9ECu);
	const unsigned char digits[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
	CHECK(CRC_Memory(digits, 9) == 0xCBF43926u);
	CHECK(CRC_Memory(digits + 4, 5, CRC_Memory(digits, 4)) == 0xCBF43926u);		// continued with the first part as the start
	CHECK(CRC_Stringi("abc") == 0xA3830348u && CRC_Stringi("ABC") == 0xA3830348u && CRC_Stringi("aBc") == 0xA3830348u);
	{
		unsigned char copy[9];
		memcpy(copy, digits, 9);
		CHECK(CRC::Memory(copy, 9) == 0xCBF43926u);
	}
	// no bits above the 32nd ever
	CHECK((static_cast<unsigned long long>(CRC_String("ChinaVehicleSupplyTruck")) >> 32) == 0
		&& (static_cast<unsigned long long>(CRC_Stringi("x", 0xFFFFFFFFu)) >> 32) == 0);

	// CRCEngine adds up 32 bit words: crc = rotl(crc, 1) + word
	CRCEngine whole;
	whole("12345678", 8);
	CHECK(static_cast<std::uint32_t>(whole()) == 0xA09D9A97u);
	CRCEngine partial;
	partial("123456", 6);
	CHECK(static_cast<std::uint32_t>(partial()) == 0x68669A97u);
	CRCEngine pieces;
	pieces("1234", 4);
	pieces("5678", 4);
	CHECK(static_cast<std::uint32_t>(pieces()) == 0xA09D9A97u);
	CRCEngine seeded(-1);
	seeded("abcd", 4);
	CHECK(static_cast<std::uint32_t>(seeded()) == 0x64636260u);
	CHECK(static_cast<std::uint32_t>(GzhLong32(seeded)) == 0x64636260u);
}

static void testFloatBits()
{
	// the exponent of a float and of a double is read from 32 bit words
	CHECK(WWMath::Is_Valid_Float(1.0f) && WWMath::Is_Valid_Float(-0.0f) && WWMath::Is_Valid_Float(3.4e38f));
	CHECK(!WWMath::Is_Valid_Float(std::numeric_limits<float>::infinity()));
	CHECK(!WWMath::Is_Valid_Float(std::numeric_limits<float>::quiet_NaN()));
	CHECK(WWMath::Is_Valid_Double(1.0) && WWMath::Is_Valid_Double(-1.0e300) && WWMath::Is_Valid_Double(0.0));
	CHECK(!WWMath::Is_Valid_Double(std::numeric_limits<double>::infinity()));
	CHECK(!WWMath::Is_Valid_Double(std::numeric_limits<double>::quiet_NaN()));
}

// ---------------------------------------------------------------------------------------------
// Critical sections and mutexes
// ---------------------------------------------------------------------------------------------

static void testCriticalSectionClass()
{
	CriticalSectionClass section;
	// Recursive: the same thread enters again.
	{
		CriticalSectionClass::LockClass outer(section);
		CriticalSectionClass::LockClass inner(section);
	}

	// Mutual exclusion: unsynchronized increments would lose counts (and TSan would report them).
	long counter = 0;
	const int threads = 4;
	const int rounds = 50000;
	std::vector<std::thread> workers;
	for (int t = 0; t < threads; ++t)
		workers.emplace_back([&] {
			for (int i = 0; i < rounds; ++i)
			{
				CriticalSectionClass::LockClass lock(section);
				CriticalSectionClass::LockClass again(section);
				++counter;
			}
		});
	for (std::thread &worker : workers)
		worker.join();
	CHECK(counter == static_cast<long>(threads) * rounds);
}

static void testFastCriticalSection()
{
	// Not tested with several threads: the unlock is a plain store, which ThreadSanitizer reports.
	FastCriticalSectionClass section;
	long counter = 0;
	for (int i = 0; i < 1000; ++i)
	{
		FastCriticalSectionClass::LockClass lock(section);
		++counter;
	}
	CHECK(counter == 1000);
}

static void testRawCriticalSection()
{
	CRITICAL_SECTION section;
	InitializeCriticalSection(&section);
	EnterCriticalSection(&section);
	CHECK(TryEnterCriticalSection(&section));	// recursive
	LeaveCriticalSection(&section);
	std::atomic<int> otherResult{-1};
	std::thread other([&] {
		const BOOL got = TryEnterCriticalSection(&section);
		otherResult = got ? 1 : 0;
		if (got)
			LeaveCriticalSection(&section);
	});
	other.join();
	CHECK(otherResult == 0);	// held by this thread
	LeaveCriticalSection(&section);
	std::thread again([&] {
		const BOOL got = TryEnterCriticalSection(&section);
		otherResult = got ? 1 : 0;
		if (got)
			LeaveCriticalSection(&section);
	});
	again.join();
	CHECK(otherResult == 1);
	DeleteCriticalSection(&section);
}

static void testMutexClass()
{
	MutexClass mutex;
	{
		MutexClass::LockClass lock(mutex);
		CHECK(!lock.Failed());
		MutexClass::LockClass again(mutex);	// recursive, like a Windows mutex
		CHECK(!again.Failed());
	}

	// Held by another thread: a timed lock fails, an unlimited one waits.
	std::atomic<bool> held{false};
	std::atomic<bool> release{false};
	std::thread holder([&] {
		MutexClass::LockClass lock(mutex);
		held = true;
		while (!release)
			Sleep(1);
	});
	while (!held)
		Sleep(1);
	{
		const DWORD start = timeGetTime();
		MutexClass::LockClass timed(mutex, 50);
		CHECK(timed.Failed());
		CHECK(timeGetTime() - start >= 40);
		MutexClass::LockClass immediate(mutex, 0);
		CHECK(immediate.Failed());
	}
	release = true;
	holder.join();
	{
		MutexClass::LockClass lock(mutex, 50);
		CHECK(!lock.Failed());
	}
}

// ---------------------------------------------------------------------------------------------
// Threads
// ---------------------------------------------------------------------------------------------

class CountingThread : public ThreadClass
{
public:
	CountingThread() : ThreadClass("Counting thread") {}
	std::atomic<int> loops{0};
	std::atomic<unsigned> seenId{0};
	std::atomic<bool> exitedCleanly{false};
	std::atomic<bool> keepGoing{true};

protected:
	// Loops on its own flag: the base class flag is a plain volatile that ThreadSanitizer reports.
	void Thread_Function() override
	{
		seenId = _Get_Current_Thread_ID();
		while (keepGoing)
		{
			++loops;
			Sleep_Ms(1);
		}
		exitedCleanly = true;
	}
};

static void testThreadClass()
{
	CountingThread thread;
	CHECK(!thread.Is_Running());
	CHECK(std::string(thread.Get_Name()) == "Counting thread");

	thread.Execute();
	CHECK(thread.Is_Running());
	while (thread.loops < 5)
		Sleep(1);
	CHECK(thread.seenId != 0);
	CHECK(thread.seenId != ThreadClass::_Get_Current_Thread_ID());

	// The priority of a running thread is changed through its id (a lower priority is always permitted).
	thread.Set_Priority(-1);
	Sleep(10);
	errno = 0;
	const int nice = getpriority(PRIO_PROCESS, static_cast<id_t>(thread.seenId.load()));
	CHECK(errno == 0 && nice >= 4);

	thread.keepGoing = false;
	thread.Stop();
	CHECK(!thread.Is_Running());
	CHECK(thread.exitedCleanly);

	// The same object runs again.
	const int before = thread.loops;
	thread.exitedCleanly = false;
	thread.keepGoing = true;
	thread.Execute();
	while (thread.loops < before + 3)
		Sleep(1);
	thread.keepGoing = false;
	thread.Stop();
	CHECK(!thread.Is_Running());
	CHECK(thread.exitedCleanly);

	// A thread that exits by itself clears its state.
	class ShortThread : public ThreadClass
	{
	public:
		std::atomic<bool> ran{false};
	protected:
		void Thread_Function() override { ran = true; }
	};
	ShortThread shortThread;
	shortThread.Execute();
	while (shortThread.Is_Running())
		ThreadClass::Switch_Thread();
	CHECK(shortThread.ran);

	const DWORD start = timeGetTime();
	ThreadClass::Sleep_Ms(20);
	CHECK(timeGetTime() - start >= 15);
	CHECK(ThreadClass::_Get_Current_Thread_ID() == GetCurrentThreadId());
}

static void testProcessAndThreadFunctions()
{
	CHECK(GetCurrentProcessId() == static_cast<DWORD>(getpid()));
	std::atomic<DWORD> other{0};
	std::thread t([&] { other = GetCurrentThreadId(); });
	t.join();
	CHECK(other != 0 && other != GetCurrentThreadId());

	DWORD_PTR processMask = 0, systemMask = 0;
	CHECK(GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask));
	CHECK(processMask != 0 && (processMask & ~systemMask) == 0);

	// Restricting a thread to its first allowed processor and back.
	const DWORD_PTR first = processMask & (~processMask + 1);
	std::atomic<bool> restricted{false};
	std::atomic<bool> restored{false};
	std::thread pinned([&] {
		restricted = SetProcessAffinityMask(GetCurrentProcess(), first) != FALSE;
		DWORD_PTR now = 0, system = 0;
		GetProcessAffinityMask(GetCurrentProcess(), &now, &system);
		restricted = restricted && now == first;
		restored = SetProcessAffinityMask(GetCurrentProcess(), processMask) != FALSE;
	});
	pinned.join();
	CHECK(restricted);
	CHECK(restored);

	CHECK(SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL) == TRUE);
	CHECK(SetThreadPriority(reinterpret_cast<HANDLE>(0x1234), THREAD_PRIORITY_NORMAL) == FALSE);
}

// ---------------------------------------------------------------------------------------------
// Floating point control
// ---------------------------------------------------------------------------------------------

// The conversion the game logic uses for fast float to integer (SSE, follows the rounding mode).
static int roundBySse(float value)
{
	// A volatile read keeps the compiler from reusing a result computed under another rounding mode.
	volatile float input = value;
	return _mm_cvtss_si32(_mm_set_ss(input));
}

static void testFpu()
{
	// The sequence of setFPMode in the game logic: reset, then the rounding mode "nearest".
	_fpreset();
	unsigned int newVal = _statusfp();
	newVal = (newVal & ~static_cast<unsigned int>(_MCW_RC)) | (_RC_NEAR & _MCW_RC);
	const unsigned int word = _controlfp(newVal, _MCW_RC);
	CHECK((word & _MCW_RC) == _RC_NEAR);
	CHECK((word & _MCW_EM) == _MCW_EM);	// all exceptions masked
	CHECK(roundBySse(2.5f) == 2 && roundBySse(3.5f) == 4 && roundBySse(2.7f) == 3 && roundBySse(-2.7f) == -3);
	CHECK(fegetround() == FE_TONEAREST);

	CHECK((_controlfp(_RC_CHOP, _MCW_RC) & _MCW_RC) == _RC_CHOP);
	CHECK(roundBySse(2.7f) == 2 && roundBySse(-2.7f) == -2);
	CHECK((_controlfp(_RC_DOWN, _MCW_RC) & _MCW_RC) == _RC_DOWN);
	CHECK(roundBySse(2.7f) == 2 && roundBySse(-2.1f) == -3);
	CHECK((_controlfp(_RC_UP, _MCW_RC) & _MCW_RC) == _RC_UP);
	CHECK(roundBySse(2.1f) == 3 && roundBySse(-2.7f) == -2);
	_controlfp(_RC_NEAR, _MCW_RC);
	CHECK(roundBySse(2.7f) == 3);

	// The state is per thread: a thread that changes its rounding mode does not change this one's.
	std::atomic<unsigned> childWord{0};
	std::thread child([&] { childWord = _controlfp(_RC_CHOP, _MCW_RC); });
	child.join();
	CHECK((childWord & _MCW_RC) == _RC_CHOP);
	CHECK((_controlfp(0, 0) & _MCW_RC) == _RC_NEAR);

	// Masked exceptions: flags are raised, nothing traps; _clearfp reports and clears them.
	_clearfp();
	volatile float zero = 0.0f;
	volatile float result = 1.0f / zero;
	CHECK(isinf(result));
	CHECK((_statusfp() & _SW_ZERODIVIDE) != 0);
	CHECK((_clearfp() & _SW_ZERODIVIDE) != 0);
	CHECK(_statusfp() == 0);

	// Unmask and mask an exception through the control word (no exception is provoked while unmasked).
	CHECK((_controlfp(0, _EM_INVALID) & _EM_INVALID) == 0);
	CHECK((_controlfp(_EM_INVALID, _EM_INVALID) & _EM_INVALID) == _EM_INVALID);
	_fpreset();
	CHECK((_controlfp(0, 0) & _MCW_EM) == _MCW_EM && (_controlfp(0, 0) & _MCW_RC) == _RC_NEAR);
}

// ---------------------------------------------------------------------------------------------
// Memory and libraries
// ---------------------------------------------------------------------------------------------

static void testMemory()
{
	MEMORYSTATUS status;
	GlobalMemoryStatus(&status);
	CHECK(status.dwLength == sizeof(MEMORYSTATUS));
	CHECK(status.dwTotalPhys > 0 && status.dwAvailPhys > 0 && status.dwAvailPhys <= status.dwTotalPhys);
	CHECK(status.dwMemoryLoad <= 100);
	CHECK(status.dwTotalPageFile >= status.dwTotalPhys);
	CHECK(status.dwTotalVirtual > 0 && status.dwAvailVirtual <= status.dwTotalVirtual);

	MEMORYSTATUSEX statusEx;
	statusEx.dwLength = sizeof(statusEx);
	CHECK(GlobalMemoryStatusEx(&statusEx));
	CHECK(statusEx.ullTotalPhys == status.dwTotalPhys);
	CHECK(statusEx.ullAvailPhys > 0 && statusEx.ullAvailPhys <= statusEx.ullTotalPhys);

	// A large allocation takes available memory away from the address space.
	const SIZE_T size = 64u << 20;
	char *block = static_cast<char *>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	CHECK(block != nullptr);
	if (block != nullptr)
	{
		block[0] = 1;
		block[size - 1] = 2;
		CHECK(block[0] == 1 && block[size - 1] == 2);
		CHECK(VirtualFree(block, 0, MEM_RELEASE));
	}
	CHECK(VirtualAlloc(reinterpret_cast<LPVOID>(0x10000), 4096, MEM_COMMIT, PAGE_READWRITE) == nullptr);

	char *global = static_cast<char *>(GlobalAlloc(GMEM_FIXED, 100));
	CHECK(global != nullptr && reinterpret_cast<uintptr_t>(global) % 16 == 0);
	CHECK(GlobalSize(global) >= 100);
	GlobalFree(global);
	unsigned char *zeroed = static_cast<unsigned char *>(GlobalAlloc(GMEM_ZEROINIT, 64));
	bool allZero = zeroed != nullptr;
	for (int i = 0; allZero && i < 64; ++i)
		allZero = zeroed[i] == 0;
	CHECK(allZero);
	GlobalFree(zeroed);
}

static void testLibraries()
{
	HMODULE math = LoadLibraryA("libm.so.6");
	CHECK(math != nullptr);
	if (math != nullptr)
	{
		FARPROC function = GetProcAddress(math, "cos");
		CHECK(function != nullptr);
		CHECK(GetProcAddress(math, "NoSuchFunction") == nullptr);
		CHECK(FreeLibrary(math));
	}
	// A Windows library name does not exist here; the callers treat a null handle as "not available".
	CHECK(LoadLibraryA("DebugWindow.dll") == nullptr);
}

static void testDebuggerAndDialogs()
{
	CHECK(IsDebuggerPresent() == TRUE || IsDebuggerPresent() == FALSE);
	OutputDebugStringA("");
	CHECK(MessageBoxA(nullptr, "text", "caption", MB_OK) == IDOK);
	CHECK(MessageBoxA(nullptr, "text", "caption", MB_YESNO | MB_ICONINFORMATION) == IDNO);
	CHECK(MessageBoxA(nullptr, "text", "caption", MB_ABORTRETRYIGNORE | MB_TASKMODAL | MB_ICONWARNING) == IDIGNORE);
	CHECK(MessageBoxW(nullptr, L"text", L"caption", MB_OK) == IDOK);
}

// ---------------------------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------------------------

// A fresh folder under the temporary folder, removed with everything in it at the end.
class TempFolder
{
public:
	TempFolder()
	{
		std::string pattern = (std::filesystem::temp_directory_path() / "wwlibtests-XXXXXX").string();
		const char *made = mkdtemp(pattern.data());
		m_path = made ? made : "";
	}
	~TempFolder()
	{
		std::error_code ec;
		if (!m_path.empty())
			std::filesystem::remove_all(m_path, ec);
	}
	// A path inside, as the engine writes it: with '\' between the parts.
	std::string engine(const char *relative) const { return GzhEnginePath(m_path) + "\\" + relative; }
	const std::string &native() const { return m_path; }
	std::string nativeFile(const char *relative) const { return m_path + "/" + relative; }

private:
	std::string m_path;
};

static std::string readAll(const std::string &nativePath)
{
	std::string text;
	if (FILE *file = fopen(nativePath.c_str(), "rb"))
	{
		char buffer[256];
		size_t count;
		while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
			text.append(buffer, count);
		fclose(file);
	}
	return text;
}

static void testGzhFile()
{
	TempFolder folder;
	CHECK(!folder.native().empty());

	// Names and paths.
	CHECK(GzhNativePath("Data\\INI\\Object\\a.ini") == "Data/INI/Object/a.ini");
	CHECK(GzhNativePath("Data/INI\\a.ini") == "Data/INI/a.ini");
	CHECK(GzhNativePath(L"Data\\\xE4\\a.ini") == "Data/\xC3\xA4/a.ini");
	CHECK(GzhEnginePath("/home/user/game") == "\\home\\user\\game");
	CHECK(GzhUtf8FromWide(L"a\xE4\x20AC\x1F600") == "a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80");
	CHECK(GzhWideFromUtf8("a\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80") == std::wstring(L"a\xE4\x20AC\x1F600"));
	CHECK(GzhWideFromUtf8("a\xFFz") == std::wstring(L"a\xFFFDz"));	// invalid byte
	CHECK(GzhUtf8FromWide(L"\xD800") == "\xEF\xBF\xBD");	// lone surrogate

	// Folders, created by name with a backslash path.
	const std::string sub = folder.engine("sub");
	CHECK(GetFileAttributesA(sub.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
	CHECK(CreateDirectoryA(sub.c_str(), nullptr) == TRUE);
	CHECK(CreateDirectoryA(sub.c_str(), nullptr) == FALSE);
	CHECK(GetLastError() == ERROR_ALREADY_EXISTS);
	CHECK((GetFileAttributesA(sub.c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0);
	CHECK(CreateDirectoryA(folder.engine("no\\such\\parent").c_str(), nullptr) == FALSE);
	CHECK(GetLastError() == ERROR_PATH_NOT_FOUND || GetLastError() == ERROR_FILE_NOT_FOUND);

	// Create, write, read, seek, size.
	const std::string file = folder.engine("sub\\data.bin");
	HANDLE missing = CreateFileA(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(missing == INVALID_HANDLE_VALUE);
	CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
	HANDLE out = CreateFileA(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(out != INVALID_HANDLE_VALUE && out != nullptr);
	DWORD written = 0;
	CHECK(WriteFile(out, "0123456789", 10, &written, nullptr) == TRUE);
	CHECK(written == 10);
	unsigned long writtenLong = 0;
	CHECK(WriteFile(out, "abc", 3, &writtenLong, nullptr) == TRUE);
	CHECK(writtenLong == 3);
	CHECK(GetFileSize(out, nullptr) == 13);
	CHECK(CloseHandle(out) == TRUE);
	CHECK(CloseHandle(out) == FALSE);	// closed twice
	CHECK(readAll(folder.nativeFile("sub/data.bin")) == "0123456789abc");
	CHECK(CreateFileA(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr) == INVALID_HANDLE_VALUE);
	CHECK(GetLastError() == ERROR_FILE_EXISTS);
	CHECK(CreateFileA(sub.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) == INVALID_HANDLE_VALUE);
	CHECK(GetLastError() == ERROR_ACCESS_DENIED);

	HANDLE in = CreateFileA(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(in != INVALID_HANDLE_VALUE);
	char buffer[32] = {};
	DWORD got = 0;
	CHECK(ReadFile(in, buffer, 4, &got, nullptr) == TRUE && got == 4 && memcmp(buffer, "0123", 4) == 0);
	CHECK(SetFilePointer(in, 8, nullptr, FILE_BEGIN) == 8);
	CHECK(SetFilePointer(in, 1, nullptr, FILE_CURRENT) == 9);
	CHECK(SetFilePointer(in, -3, nullptr, FILE_END) == 10);
	unsigned long gotLong = 0;
	CHECK(ReadFile(in, buffer, 32, &gotLong, nullptr) == TRUE && gotLong == 3 && memcmp(buffer, "abc", 3) == 0);
	CHECK(ReadFile(in, buffer, 32, &got, nullptr) == TRUE && got == 0);	// end of file is not an error
	CHECK(SetFilePointer(in, -1, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER);
	LONG high = 0;
	CHECK(SetFilePointer(in, 5, &high, FILE_BEGIN) == 5 && high == 0);
	DWORD sizeHigh = 99;
	CHECK(GetFileSize(in, &sizeHigh) == 13 && sizeHigh == 0);
	BY_HANDLE_FILE_INFORMATION info = {};
	CHECK(GetFileInformationByHandle(in, &info) == TRUE);
	CHECK(info.nFileSizeLow == 13 && info.nFileSizeHigh == 0 && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0);
	CHECK(WriteFile(in, "x", 1, &written, nullptr) == FALSE);	// opened for reading only
	CHECK(CloseHandle(in) == TRUE);

	// Times: DOS date and time round trip, set on a file and read back.
	FILETIME ft = {};
	CHECK(DosDateTimeToFileTime(static_cast<WORD>(((2024 - 1980) << 9) | (7 << 5) | 15), static_cast<WORD>((13 << 11) | (45 << 5) | 15), &ft));
	WORD dosDate = 0, dosTime = 0;
	CHECK(FileTimeToDosDateTime(&ft, &dosDate, &dosTime));
	CHECK(dosDate == static_cast<WORD>(((2024 - 1980) << 9) | (7 << 5) | 15));
	CHECK(dosTime == static_cast<WORD>((13 << 11) | (45 << 5) | 15));	// the low field counts two second steps
	CHECK(!DosDateTimeToFileTime(0, 0, &ft));	// month 0
	HANDLE touch = CreateFileA(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(touch != INVALID_HANDLE_VALUE);
	CHECK(DosDateTimeToFileTime(static_cast<WORD>(((2020 - 1980) << 9) | (3 << 5) | 2), static_cast<WORD>((10 << 11) | (20 << 5) | 5), &ft));
	CHECK(SetFileTime(touch, nullptr, &ft, &ft) == TRUE);
	CHECK(GetFileInformationByHandle(touch, &info) == TRUE);
	CHECK(info.ftLastWriteTime.dwLowDateTime == ft.dwLowDateTime && info.ftLastWriteTime.dwHighDateTime == ft.dwHighDateTime);
	CHECK(CloseHandle(touch) == TRUE);

	// Copy, move, delete.
	const std::string copy = folder.engine("sub\\copy.bin");
	CHECK(CopyFileA(file.c_str(), copy.c_str(), TRUE) == TRUE);
	CHECK(CopyFileA(file.c_str(), copy.c_str(), TRUE) == FALSE);
	CHECK(GetLastError() == ERROR_FILE_EXISTS);
	CHECK(CopyFileA(file.c_str(), copy.c_str(), FALSE) == TRUE);
	CHECK(CopyFileA(folder.engine("sub\\nothing").c_str(), copy.c_str(), FALSE) == FALSE);
	CHECK(readAll(folder.nativeFile("sub/copy.bin")) == "0123456789abc");
	const std::string moved = folder.engine("moved.bin");
	CHECK(MoveFileExA(copy.c_str(), moved.c_str(), 0) == TRUE);
	CHECK(GetFileAttributesA(copy.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(CopyFileA(file.c_str(), copy.c_str(), FALSE) == TRUE);
	CHECK(MoveFileExA(copy.c_str(), moved.c_str(), 0) == FALSE);	// the target exists
	CHECK(MoveFileExA(copy.c_str(), moved.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == TRUE);
	CHECK(DeleteFileA(moved.c_str()) == TRUE);
	CHECK(DeleteFileA(moved.c_str()) == FALSE);
	CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
	CHECK(DeleteFileA(sub.c_str()) == FALSE);	// a folder is not a file
	CHECK(DeleteFile(folder.engine("sub\\nothing").c_str()) == FALSE);

	// Wide names are UTF-32 here and become UTF-8 file names; a narrow name works as std::filesystem gives it.
	const std::wstring wideName = GzhWideFromUtf8(folder.nativeFile("\xC3\xA4.txt").c_str());
	HANDLE wide = CreateFileW(wideName.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	CHECK(wide != INVALID_HANDLE_VALUE);
	CHECK(CloseHandle(wide) == TRUE);
	CHECK(GetFileAttributesW(wideName.c_str()) != INVALID_FILE_ATTRIBUTES);
	CHECK(GetFileAttributesW(folder.nativeFile("\xC3\xA4.txt").c_str()) != INVALID_FILE_ATTRIBUTES);
	CHECK(CopyFileW(wideName.c_str(), GzhWideFromUtf8(folder.nativeFile("\xC3\xA4-2.txt").c_str()).c_str(), FALSE) == TRUE);
	CHECK(DeleteFileW(folder.nativeFile("\xC3\xA4-2.txt").c_str()) == TRUE);
	CHECK(DeleteFileW(wideName.c_str()) == TRUE);
	CHECK(GetFileAttributesW(wideName.c_str()) == INVALID_FILE_ATTRIBUTES);

	// _access and the io.h functions.
	CHECK(_access(file.c_str(), 0) == 0);
	CHECK(_access(file.c_str(), 6) == 0);
	CHECK(_access(folder.engine("sub\\nothing").c_str(), 0) != 0);
	const int fd = ::open(GzhNativePath(file.c_str()).c_str(), _O_RDWR | _O_BINARY);
	CHECK(fd >= 0);
	CHECK(_lseek(fd, 10, SEEK_SET) == 10);
	CHECK(_read(fd, buffer, 3) == 3 && memcmp(buffer, "abc", 3) == 0);
	CHECK(_lseek(fd, 0, SEEK_END) == 13);
	CHECK(_write(fd, "!", 1) == 1);
	CHECK(_close(fd) == 0);
	CHECK(readAll(folder.nativeFile("sub/data.bin")) == "0123456789abc!");

	// Searching: sorted by name without regard to case, the Windows pattern rules, "." and "..".
	for (const char *name : { "b.big", "A.BIG", "c.ini", "noext" })
	{
		HANDLE h = CreateFileA(folder.engine((std::string("sub\\") + name).c_str()).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		CHECK(h != INVALID_HANDLE_VALUE);
		CloseHandle(h);
	}
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA(folder.engine("sub\\*.big").c_str(), &found);
	CHECK(search != INVALID_HANDLE_VALUE);
	std::vector<std::string> names;
	if (search != INVALID_HANDLE_VALUE)
	{
		do
			names.push_back(found.cFileName);
		while (FindNextFileA(search, &found));
		CHECK(GetLastError() == ERROR_NO_MORE_FILES);
		CHECK(FindClose(search) == TRUE);
	}
	CHECK(names.size() == 2 && names[0] == "A.BIG" && names[1] == "b.big");
	search = FindFirstFileA(folder.engine("sub\\*").c_str(), &found);
	names.clear();
	if (search != INVALID_HANDLE_VALUE)
	{
		do
			names.push_back(found.cFileName);
		while (FindNextFileA(search, &found));
		FindClose(search);
	}
	CHECK(names.size() == 7);	// ".", "..", A.BIG, b.big, c.ini, data.bin, noext
	CHECK(names.size() > 1 && names[0] == "." && names[1] == "..");
	search = FindFirstFileA(folder.engine("sub\\*.").c_str(), &found);	// no extension
	names.clear();
	if (search != INVALID_HANDLE_VALUE)
	{
		do
			names.push_back(found.cFileName);
		while (FindNextFileA(search, &found));
		FindClose(search);
	}
	CHECK(names.size() == 3 && names[2] == "noext");	// ".", "..", "noext"
	search = FindFirstFileA(folder.engine("sub\\data.bin").c_str(), &found);	// a plain name
	CHECK(search != INVALID_HANDLE_VALUE);
	if (search != INVALID_HANDLE_VALUE)
	{
		CHECK(strcmp(found.cFileName, "data.bin") == 0 && found.nFileSizeLow == 14);
		CHECK(FindNextFileA(search, &found) == FALSE);
		FindClose(search);
	}
	CHECK(FindFirstFileA(folder.engine("sub\\*.xyz").c_str(), &found) == INVALID_HANDLE_VALUE);
	CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
	CHECK(FindFirstFileA(folder.engine("nofolder\\*.big").c_str(), &found) == INVALID_HANDLE_VALUE);
	CHECK(GzhMatchesFindPattern("Readme.TXT", "*.txt") && GzhMatchesFindPattern("a.b.c", "*.c") && !GzhMatchesFindPattern("abc", "*.c"));
	CHECK(GzhMatchesFindPattern("abc", "a?c") && !GzhMatchesFindPattern("abbc", "a?c") && GzhMatchesFindPattern("abc", "*"));

	// The program and the working folder, in the engine's spelling.
	char module[MAX_PATH];
	const DWORD length = GetModuleFileNameA(nullptr, module, sizeof(module));
	CHECK(length > 0 && length < sizeof(module));
	CHECK(strchr(module, '/') == nullptr && module[0] == '\\');
	CHECK(strstr(module, std::filesystem::path(std::filesystem::read_symlink("/proc/self/exe")).filename().string().c_str()) != nullptr);
	CHECK(_access(module, 0) == 0);	// the translation finds the program again
	char tiny[8];
	CHECK(GetModuleFileNameA(nullptr, tiny, sizeof(tiny)) == sizeof(tiny) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && tiny[7] == 0);
	char cwd[PATH_MAX];
	const DWORD cwdLength = GetCurrentDirectoryA(sizeof(cwd), cwd);
	CHECK(cwdLength > 0 && strchr(cwd, '/') == nullptr);
	CHECK(GetCurrentDirectoryA(2, cwd) > 2);	// too small: the needed size
	CHECK(SetCurrentDirectoryA(folder.engine("sub").c_str()) == TRUE);
	CHECK(_access("data.bin", 0) == 0);
	CHECK(SetCurrentDirectoryA(folder.engine("nofolder").c_str()) == FALSE);
	CHECK(SetCurrentDirectoryA("\\") == TRUE);
}

static void testRawFileClass()
{
	TempFolder folder;
	const std::string name = folder.engine("raw.bin");
	RawFileClass file(name.c_str());
	CHECK(!file.Is_Open());
	CHECK(!file.Is_Available());
	CHECK(!file.Open(FileClass::READ));	// missing file: false, no abort
	CHECK(file.Read(nullptr, 0) == 0);

	CHECK(file.Create());
	CHECK(file.Is_Available());
	CHECK(file.Size() == 0);
	CHECK(file.Open(FileClass::WRITE));
	CHECK(file.Is_Open());
	CHECK(file.Write("hello world", 11) == 11);
	CHECK(file.Seek(0, SEEK_CUR) == 11);
	file.Close();
	CHECK(!file.Is_Open());
	CHECK(readAll(folder.nativeFile("raw.bin")) == "hello world");

	RawFileClass reader;
	CHECK(reader.Open(name.c_str(), FileClass::READ));
	CHECK(reader.Size() == 11);
	char buffer[32] = {};
	CHECK(reader.Read(buffer, 5) == 5 && memcmp(buffer, "hello", 5) == 0);
	CHECK(reader.Seek(6, SEEK_SET) == 6);
	CHECK(reader.Read(buffer, 32) == 5 && memcmp(buffer, "world", 5) == 0);
	CHECK(reader.Read(buffer, 32) == 0);	// at the end
	CHECK(reader.Seek(-5, SEEK_END) == 6);
	CHECK(reader.Seek(0, SEEK_SET) == 0);
	CHECK(std::string(reader.File_Name()) == name);

	// A part of a file as if it were the whole file.
	reader.Bias(6, 5);
	CHECK(reader.Size() == 5);
	CHECK(reader.Seek(0, SEEK_SET) == 0);
	CHECK(reader.Read(buffer, 32) == 5 && memcmp(buffer, "world", 5) == 0);
	CHECK(reader.Seek(100, SEEK_SET) == 5);	// limited to the end of the part
	reader.Bias(0);
	CHECK(reader.Size() == 11);
	reader.Close();

	// Not open: Read and Write open and close the file themselves.
	RawFileClass byName(name.c_str());
	CHECK(byName.Read(buffer, 5) == 5 && memcmp(buffer, "hello", 5) == 0);
	CHECK(!byName.Is_Open());

	// Read and write on the same handle, without destroying the file.
	RawFileClass both(name.c_str());
	CHECK(both.Open(FileClass::READ | FileClass::WRITE));
	CHECK(both.Size() == 11);
	CHECK(both.Seek(6, SEEK_SET) == 6);
	CHECK(both.Write("WORLD", 5) == 5);
	both.Close();
	CHECK(readAll(folder.nativeFile("raw.bin")) == "hello WORLD");

	// A bad access code is refused.
	RawFileClass wrong(name.c_str());
	CHECK(!wrong.Open(99));

	// Date and time: set and read back (DOS format, two second steps).
	RawFileClass stamped(name.c_str());
	CHECK(stamped.Open(FileClass::READ | FileClass::WRITE));
	const unsigned long stamp = (static_cast<unsigned long>(((2022 - 1980) << 9) | (11 << 5) | 5) << 16) | static_cast<unsigned long>((8 << 11) | (30 << 5) | 10);
	CHECK(stamped.Set_Date_Time(stamp));
	CHECK(stamped.Get_Date_Time() == stamp);
	stamped.Close();
	CHECK(stamped.Get_Date_Time() == stamp);	// not open: opened and closed again
	CHECK(!stamped.Set_Date_Time(stamp));	// needs an open file

	// An open handle taken from outside.
	HANDLE handle = CreateFileA(name.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	RawFileClass attached;
	attached.Attach(handle);
	CHECK(attached.Is_Open());
	CHECK(attached.Read(buffer, 5) == 5 && memcmp(buffer, "hello", 5) == 0);
	attached.Detach();
	CHECK(!attached.Is_Open());
	CHECK(CloseHandle(handle) == TRUE);

	CHECK(file.Delete());
	CHECK(!file.Is_Available());
	CHECK(!file.Delete());	// already gone
	CHECK(GetFileAttributesA(name.c_str()) == INVALID_FILE_ATTRIBUTES);
}

static void testStrtokR()
{
	char text[] = ";;a=1;;b=2;c";
	char *save = nullptr;
	char *token = strtok_r(text, ";", &save);
	CHECK(token && strcmp(token, "a=1") == 0);
	token = strtok_r(nullptr, ";", &save);
	CHECK(token && strcmp(token, "b=2") == 0);
	token = strtok_r(nullptr, ";", &save);
	CHECK(token && strcmp(token, "c") == 0);
	CHECK(strtok_r(nullptr, ";", &save) == nullptr);

	// A second scan inside the first one, with its own state.
	char pair[] = "key=value;next";
	char *outer = nullptr, *inner = nullptr;
	char *first = strtok_r(pair, ";", &outer);
	CHECK(first && strcmp(first, "key=value") == 0);
	char *key = strtok_r(first, "=", &inner);
	char *value = strtok_r(nullptr, "\n", &inner);
	CHECK(key && strcmp(key, "key") == 0 && value && strcmp(value, "value") == 0);
	char *second = strtok_r(nullptr, ";", &outer);
	CHECK(second && strcmp(second, "next") == 0);

	char empty[] = "";
	CHECK(strtok_r(empty, ";", &save) == nullptr);
	char onlyDelimiters[] = ";;;";
	CHECK(strtok_r(onlyDelimiters, ";", &save) == nullptr);
}

// Sets or removes an environment variable for the test and restores it at the end.
class EnvironmentValue
{
public:
	EnvironmentValue(const char *name, const char *value) : m_name(name)
	{
		const char *old = getenv(name);
		m_had = old != nullptr;
		if (old)
			m_old = old;
		if (value)
			setenv(name, value, 1);
		else
			unsetenv(name);
	}
	~EnvironmentValue()
	{
		if (m_had)
			setenv(m_name.c_str(), m_old.c_str(), 1);
		else
			unsetenv(m_name.c_str());
	}

private:
	std::string m_name;
	std::string m_old;
	bool m_had = false;
};

static std::string folderPath(int csidl)
{
	wchar_t path[MAX_PATH] = {};
	if (FAILED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, path)))
		return "<failed>";
	return GzhUtf8FromWide(path);
}

static void testGzhFolders()
{
	TempFolder folder;
	{
		EnvironmentValue home("HOME", folder.native().c_str());
		EnvironmentValue data("XDG_DATA_HOME", nullptr);
		EnvironmentValue desktop("XDG_DESKTOP_DIR", nullptr);
		EnvironmentValue config("XDG_CONFIG_HOME", nullptr);

		// the data folder: ~/.local/share/GZHNeo, created on request
		CHECK(folderPath(CSIDL_PERSONAL) == folder.native() + "/.local/share/GZHNeo");
		CHECK(!std::filesystem::exists(folder.nativeFile(".local/share/GZHNeo")));
		CHECK(folderPath(CSIDL_PERSONAL | CSIDL_FLAG_CREATE) == folder.native() + "/.local/share/GZHNeo");
		CHECK(std::filesystem::is_directory(folder.nativeFile(".local/share/GZHNeo")));

		// $XDG_DATA_HOME wins when it is an absolute path; a relative one is ignored
		{
			EnvironmentValue relative("XDG_DATA_HOME", "relative/data");
			CHECK(folderPath(CSIDL_PERSONAL) == folder.native() + "/.local/share/GZHNeo");
		}
		{
			EnvironmentValue absolute("XDG_DATA_HOME", folder.nativeFile("xdg").c_str());
			CHECK(folderPath(CSIDL_PERSONAL) == folder.native() + "/xdg/GZHNeo");
			CHECK(folderPath(CSIDL_PERSONAL | CSIDL_FLAG_CREATE) == folder.native() + "/xdg/GZHNeo");
			CHECK(std::filesystem::is_directory(folder.nativeFile("xdg/GZHNeo")));
		}

		// the desktop: ~/Desktop, then the user-dirs file, then $XDG_DESKTOP_DIR
		CHECK(folderPath(CSIDL_DESKTOPDIRECTORY) == folder.native() + "/Desktop");
		std::filesystem::create_directories(folder.nativeFile(".config"));
		if (FILE *file = fopen(folder.nativeFile(".config/user-dirs.dirs").c_str(), "w"))
		{
			fputs("# comment\nXDG_DOCUMENTS_DIR=\"$HOME/Docs\"\nXDG_DESKTOP_DIR=\"$HOME/DeskFolder\"\n", file);
			fclose(file);
		}
		CHECK(folderPath(CSIDL_DESKTOPDIRECTORY) == folder.native() + "/DeskFolder");
		{
			EnvironmentValue override("XDG_DESKTOP_DIR", "/somewhere/else");
			CHECK(folderPath(CSIDL_DESKTOPDIRECTORY) == "/somewhere/else");
		}
		CHECK(folderPath(0x7F) == "<failed>");	// not a folder the engine asks for
	}
	{
		// no home and no XDG variable: nothing to name
		EnvironmentValue home("HOME", nullptr);
		EnvironmentValue data("XDG_DATA_HOME", nullptr);
		CHECK(folderPath(CSIDL_PERSONAL) == "<failed>");
	}

	// system error texts
	wchar_t wide[256] = {};
	CHECK(FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, ERROR_ACCESS_DENIED, 0, wide, 256, nullptr) == 19);
	CHECK(std::wstring(wide) == L"Access is denied.\r\n");
	char narrow[256] = {};
	CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, ERROR_FILE_NOT_FOUND, 0, narrow, sizeof(narrow), nullptr) > 0);
	CHECK(strncmp(narrow, "The system cannot find the file specified.", 10) == 0);
	CHECK(FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, nullptr, ERROR_FILE_NOT_FOUND, 0, narrow, 5, nullptr) == 0);	// does not fit
	CHECK(FormatMessageA(0, nullptr, ERROR_FILE_NOT_FOUND, 0, narrow, sizeof(narrow), nullptr) == 0);	// only system texts
}

static void testCommandLine()
{
	int count = 0;
	wchar_t **argv = CommandLineToArgvW(L"\"C:\\Program Files\\game.exe\" -userData \"D:\\my folder\\x\" a\\\"b \"c\\\\\" d  e\t", &count);
	CHECK(argv != nullptr && count == 7);
	if (argv && count == 7)
	{
		CHECK(std::wstring(argv[0]) == L"C:\\Program Files\\game.exe");
		CHECK(std::wstring(argv[1]) == L"-userData");
		CHECK(std::wstring(argv[2]) == L"D:\\my folder\\x");
		CHECK(std::wstring(argv[3]) == L"a\"b");
		CHECK(std::wstring(argv[4]) == L"c\\");
		CHECK(std::wstring(argv[5]) == L"d");
		CHECK(std::wstring(argv[6]) == L"e");
		CHECK(argv[7] == nullptr);
	}
	LocalFree(argv);

	argv = CommandLineToArgvW(L"", &count);
	CHECK(argv != nullptr && count == 0);
	LocalFree(argv);
	argv = CommandLineToArgvW(L"   game", &count);
	CHECK(argv != nullptr && count == 1 && std::wstring(argv[0]) == L"game");
	LocalFree(argv);

	// Arguments put into a line come back as they were.
	const std::vector<std::string> arguments = { "/usr/bin/game", "-userData", "/home/u/my data", "", "quote\"d", "back\\", "tab\there", "\xC3\xA4-ok" };
	const std::wstring line = GzhBuildCommandLine(arguments);
	argv = CommandLineToArgvW(line.c_str(), &count);
	CHECK(argv != nullptr && count == static_cast<int>(arguments.size()));
	if (argv && count == static_cast<int>(arguments.size()))
		for (int i = 0; i < count; ++i)
			CHECK(GzhUtf8FromWide(argv[i]) == arguments[static_cast<size_t>(i)]);
	LocalFree(argv);

	// the real command line of this process
	const std::vector<std::string> own = GzhProcessArguments();
	CHECK(!own.empty() && own[0] == std::filesystem::path(own[0]).string() && std::filesystem::path(own[0]).filename() == std::filesystem::read_symlink("/proc/self/exe").filename());
	argv = CommandLineToArgvW(GetCommandLineW(), &count);
	CHECK(argv != nullptr && count == static_cast<int>(own.size()));
	if (argv && count > 0)
		CHECK(GzhUtf8FromWide(argv[0]) == own[0]);
	LocalFree(argv);
}

int main()
{
	testTime();
	testSysTimeClass();
	testCrc();
	testFloatBits();
	testCriticalSectionClass();
	testFastCriticalSection();
	testRawCriticalSection();
	testMutexClass();
	testThreadClass();
	testProcessAndThreadFunctions();
	testFpu();
	testMemory();
	testLibraries();
	testDebuggerAndDialogs();
	testGzhFile();
	testRawFileClass();
	testStrtokR();
	testGzhFolders();
	testCommandLine();

	std::printf("\n%d checks, %d failures\n", s_checks, s_failures);
	return s_failures == 0 ? 0 : 1;
}
