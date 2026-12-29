/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

#include "Engine/CrashHandler.h"

#if !defined(_WIN32)

#include <execinfo.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>

namespace Engine
{
namespace CrashHandler
{

namespace
{

constexpr int kMaxFrames = 64;
constexpr std::size_t kAlternateStackSize = 64 * 1024;

const int kFatalSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };

// The signal stack is static: the handler must not allocate.
alignas(16) char s_alternateStack[kAlternateStackSize];

volatile int s_reportFd = 2;
ReportCallback volatile s_callback = nullptr;
volatile sig_atomic_t s_inHandler = 0;

void writeText(int fd, const char *text)
{
	std::size_t length = 0;
	while (text[length] != '\0')
		++length;
	while (length > 0)
	{
		const ssize_t written = ::write(fd, text, length);
		if (written <= 0)
			return;
		text += written;
		length -= static_cast<std::size_t>(written);
	}
}

void writeHex(int fd, std::uintptr_t value)
{
	char digits[2 + 16 + 1];
	char *end = digits + sizeof(digits) - 1;
	*end = '\0';
	char *p = end;
	do
	{
		*--p = "0123456789abcdef"[value & 0xF];
		value >>= 4;
	} while (value != 0);
	*--p = 'x';
	*--p = '0';
	writeText(fd, p);
}

void writeNumber(int fd, int value)
{
	char digits[16];
	char *end = digits + sizeof(digits) - 1;
	*end = '\0';
	char *p = end;
	unsigned v = value < 0 ? static_cast<unsigned>(-value) : static_cast<unsigned>(value);
	do
	{
		*--p = static_cast<char>('0' + v % 10);
		v /= 10;
	} while (v != 0);
	if (value < 0)
		*--p = '-';
	writeText(fd, p);
}

void handleFatalSignal(int signalNumber, siginfo_t *info, void *)
{
	// A second fault inside the handler: give up at once with the default action.
	if (s_inHandler)
	{
		::signal(signalNumber, SIG_DFL);
		::raise(signalNumber);
		return;
	}
	s_inHandler = 1;

	const int fd = s_reportFd;
	writeText(fd, "\nFatal signal ");
	writeNumber(fd, signalNumber);
	writeText(fd, " (");
	writeText(fd, signalName(signalNumber));
	writeText(fd, ")");
	if (info != nullptr && (signalNumber == SIGSEGV || signalNumber == SIGBUS || signalNumber == SIGILL || signalNumber == SIGFPE))
	{
		writeText(fd, " at address ");
		writeHex(fd, reinterpret_cast<std::uintptr_t>(info->si_addr));
	}
	writeText(fd, "\nCall stack of the faulting thread:\n");
	writeBacktrace(fd);

	ReportCallback callback = s_callback;
	if (callback != nullptr)
		callback(signalNumber, fd);

	// The handler was installed with SA_RESETHAND | SA_NODEFER: raising the signal again ends the
	// process with the default action (core dump if the system allows it).
	::raise(signalNumber);
}

} // namespace

const char *signalName(int signalNumber)
{
	switch (signalNumber)
	{
	case SIGSEGV: return "SIGSEGV";
	case SIGBUS: return "SIGBUS";
	case SIGILL: return "SIGILL";
	case SIGFPE: return "SIGFPE";
	case SIGABRT: return "SIGABRT";
	default: return "signal";
	}
}

void writeBacktrace(int fd)
{
	void *frames[kMaxFrames];
	const int count = ::backtrace(frames, kMaxFrames);
	::backtrace_symbols_fd(frames, count, fd);
}

bool install(int fd, ReportCallback callback)
{
	s_reportFd = fd;
	s_callback = callback;
	s_inHandler = 0;

	// The first call of backtrace loads the unwinder, which allocates; do it now, not in the handler.
	void *warmUp[2];
	::backtrace(warmUp, 2);

	stack_t alternate;
	memset(&alternate, 0, sizeof(alternate));
	alternate.ss_sp = s_alternateStack;
	alternate.ss_size = kAlternateStackSize;
	if (::sigaltstack(&alternate, nullptr) != 0)
		return false;

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_sigaction = handleFatalSignal;
	action.sa_flags = static_cast<int>(SA_SIGINFO | SA_ONSTACK | SA_RESETHAND | SA_NODEFER);
	sigemptyset(&action.sa_mask);
	for (int signalNumber : kFatalSignals)
		if (::sigaction(signalNumber, &action, nullptr) != 0)
			return false;
	return true;
}

} // namespace CrashHandler
} // namespace Engine

#else // _WIN32

namespace Engine
{
namespace CrashHandler
{

// The Windows program entry installs an unhandled exception filter; there is no signal handler to set.
bool install(int, ReportCallback)
{
	return false;
}

} // namespace CrashHandler
} // namespace Engine

#endif // _WIN32
