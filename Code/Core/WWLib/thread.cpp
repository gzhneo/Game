/*
**	Command & Conquer Generals(tm) / Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**	Modified by GZH Neo, Copyright (C) 2026 GZH Neo
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "thread.h"
#include "wwdebug.h"
#if defined(_WIN32)  // Win32 implementation
#include <process.h>
#include <windows.h>
#if defined(_MSC_VER)
#pragma warning ( push )
#pragma warning ( disable : 4201 )
#endif
#include "systimer.h"
#include "Lib/SafeString.h"
#if defined(_MSC_VER)
#pragma warning ( pop )
#endif


ThreadClass::ThreadClass(const char *thread_name, ExceptionHandlerType exception_handler) : handle(0), running(false), thread_priority(0)
{
	if (thread_name) {
		assert(strlen(thread_name) < sizeof(ThreadName) - 1);
		safe_strcpy(ThreadName, thread_name);
	} else {
		safe_strcpy(ThreadName, "No name");;
	}

	ExceptionHandler = exception_handler;
}

ThreadClass::~ThreadClass()
{
	Stop();
}

void __cdecl ThreadClass::Internal_Thread_Function(void* params)
{
	ThreadClass* tc=reinterpret_cast<ThreadClass*>(params);
	tc->running=true;
	tc->ThreadID = GetCurrentThreadId();

#ifdef _WIN32

	if (tc->ExceptionHandler != nullptr) {
		__try {
			tc->Thread_Function();
		} __except(tc->ExceptionHandler(GetExceptionCode(), GetExceptionInformation())) {};
	} else {
		tc->Thread_Function();
	}

#else //_WIN32
	tc->Thread_Function();
#endif //_WIN32

	tc->handle=0;
	tc->ThreadID = 0;
}

void ThreadClass::Execute()
{
	WWASSERT(!handle);	// Only one thread at a time!
	handle=_beginthread(&Internal_Thread_Function,0,this);
	SetThreadPriority(reinterpret_cast<HANDLE>(handle.load()),THREAD_PRIORITY_NORMAL+thread_priority);
	WWDEBUG_SAY(("ThreadClass::Execute: Started thread %s, thread ID is %llX\n", ThreadName, static_cast<unsigned long long>(handle.load())));
}

void ThreadClass::Set_Priority(int priority)
{
	thread_priority=priority;
	if (handle) SetThreadPriority(reinterpret_cast<HANDLE>(handle.load()),THREAD_PRIORITY_NORMAL+thread_priority);
}

void ThreadClass::Stop(unsigned ms)
{
	running=false;
	unsigned time=TIMEGETTIME();
	while (handle) {
		if ((TIMEGETTIME()-time)>ms) {
			int res=TerminateThread(reinterpret_cast<HANDLE>(handle.load()),0);
			res;	// just to silence compiler warnings
			WWASSERT(res);	// Thread still not killed!
			handle=0;
		}
		Sleep(0);
	}
}

void ThreadClass::Sleep_Ms(unsigned ms)
{
	Sleep(ms);
}

HANDLE test_event = ::CreateEvent (nullptr, FALSE, FALSE, "");

void ThreadClass::Switch_Thread()
{
	//	::SwitchToThread ();
	::WaitForSingleObject (test_event, 1);
	//	Sleep(1);	// Note! Parameter can not be 0 (or the thread switch doesn't occur)
}

// Return calling thread's unique thread id
unsigned ThreadClass::_Get_Current_Thread_ID()
{
	return GetCurrentThreadId();
}

bool ThreadClass::Is_Running()
{
	return !!handle;
}
#else // POSIX implementation

#include <pthread.h>
#include <string.h>
#include "Lib/GzhSystem.h"
#include "systimer.h"
#include "Lib/SafeString.h"

// The handle is a pthread id, or 1 while the thread is being started and its id is not known yet.
static const uintptr_t STARTING_HANDLE = 1;

ThreadClass::ThreadClass(const char *thread_name, ExceptionHandlerType exception_handler) : running(false), handle(0), thread_priority(0)
{
	if (thread_name) {
		assert(strlen(thread_name) < sizeof(ThreadName) - 1);
		safe_strcpy(ThreadName, thread_name);
	} else {
		safe_strcpy(ThreadName, "No name");;
	}

	// Structured exception handlers do not exist outside Windows; the handler is never called.
	ExceptionHandler = exception_handler;
}

ThreadClass::~ThreadClass()
{
	Stop();
}

void __cdecl ThreadClass::Internal_Thread_Function(void* params)
{
	ThreadClass* tc=reinterpret_cast<ThreadClass*>(params);
	const unsigned id = GetCurrentThreadId();
	tc->running.store(true);
	__atomic_store_n(&tc->ThreadID, id, __ATOMIC_SEQ_CST);
	GzhSetThreadPriorityById(id, __atomic_load_n(&tc->thread_priority, __ATOMIC_SEQ_CST));

	tc->Thread_Function();

	__atomic_store_n(&tc->ThreadID, 0u, __ATOMIC_SEQ_CST);
	tc->handle.store(static_cast<uintptr_t>(0));
}

void ThreadClass::Execute()
{
	WWASSERT(!handle.load());	// Only one thread at a time!
	handle.store(STARTING_HANDLE);
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
	pthread_t thread;
	const int res=pthread_create(&thread, &attributes, [](void* params) -> void* {
		Internal_Thread_Function(params);
		return nullptr;
	}, this);
	pthread_attr_destroy(&attributes);
	if (res != 0) {
		handle.store(static_cast<uintptr_t>(0));
		WWASSERT(res == 0);	// Thread not started!
		return;
	}
	// The thread may already be finished (handle 0 again); then the id must not be stored.
	uintptr_t expected=STARTING_HANDLE;
	handle.compare_exchange_strong(expected, static_cast<uintptr_t>(thread));
	WWDEBUG_SAY(("ThreadClass::Execute: Started thread %s, thread ID is %llX\n", ThreadName, static_cast<unsigned long long>(thread)));
}

// The thread applies the priority to itself when it starts; a running thread is changed through its id.
void ThreadClass::Set_Priority(int priority)
{
	__atomic_store_n(&thread_priority, priority, __ATOMIC_SEQ_CST);
	const unsigned id=__atomic_load_n(&ThreadID, __ATOMIC_SEQ_CST);
	if (handle.load() && id) GzhSetThreadPriorityById(id, priority);
}

void ThreadClass::Stop(unsigned ms)
{
	running.store(false);
	unsigned time=static_cast<unsigned>(TIMEGETTIME());
	while (handle.load()) {
		if ((static_cast<unsigned>(TIMEGETTIME())-time)>ms) {
			// There is no safe way to kill a thread; cancellation takes effect at its next cancellation point.
			const uintptr_t id=handle.load();
			int res=0;
			if (id != STARTING_HANDLE) res=pthread_cancel(static_cast<pthread_t>(id));
			(void)res;
			WWASSERT(res == 0);	// Thread still not killed!
			handle.store(static_cast<uintptr_t>(0));
		}
		Sleep(0);
	}
}

void ThreadClass::Sleep_Ms(unsigned ms)
{
	Sleep(ms);
}

// Waits one millisecond, as the Windows version waits for an event that is never signalled.
void ThreadClass::Switch_Thread()
{
	Sleep(1);
}

// Return calling thread's unique thread id
unsigned ThreadClass::_Get_Current_Thread_ID()
{
	return GetCurrentThreadId();
}

bool ThreadClass::Is_Running()
{
	return !!handle.load();
}
#endif // _WIN32