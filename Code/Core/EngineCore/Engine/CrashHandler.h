/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// CrashHandler.h -- crash output through signal handlers (Linux).
//
// A fatal signal (segmentation fault, illegal instruction, floating point exception, abort, bus error)
// writes the signal, the fault address and the call stack of the faulting thread as text to a file
// descriptor, then the process ends with the default action of the signal (core dump if enabled).
// There is no minidump equivalent. The handler uses only calls that are safe in a signal handler and
// runs on its own stack on the thread that called install(), so it also works after a stack overflow there.
//
// On Windows the program entry installs an exception filter instead; install() does nothing there
// and says so.

#pragma once

#ifndef ENGINE_CRASHHANDLER_H
#define ENGINE_CRASHHANDLER_H

namespace Engine
{
namespace CrashHandler
{

/// Called from the signal handler after the stack was written, before the process ends. Must only use
/// functions that are safe in a signal handler.
using ReportCallback = void (*)(int signalNumber, int fd);

/// Installs the handlers for the fatal signals; the report goes to `fd` (default: standard error).
/// Returns false where the handlers cannot be installed (Windows). Calling it again replaces fd and callback.
bool install(int fd = 2, ReportCallback callback = nullptr);

#if !defined(_WIN32)
/// Writes the call stack of the calling thread to `fd`, one line per frame. Safe in a signal handler.
void writeBacktrace(int fd);

/// "SIGSEGV" etc.; "signal" for any other number.
const char *signalName(int signalNumber);
#endif

} // namespace CrashHandler
} // namespace Engine

#endif // ENGINE_CRASHHANDLER_H
