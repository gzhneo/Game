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

#include "mutex.h"
#include "wwdebug.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include "Lib/GzhSystem.h"
#endif

#if defined(_WIN32)  // Win32 implementation


// ----------------------------------------------------------------------------

MutexClass::MutexClass(const char* name) : handle(nullptr), locked(false)
{
	handle=CreateMutex(nullptr,false,name);
	WWASSERT(handle);
}

MutexClass::~MutexClass()
{
	WWASSERT(!locked); // Can't delete locked mutex!
	CloseHandle(handle);
}

bool MutexClass::Lock(int time)
{
	int res = WaitForSingleObject(handle,time==WAIT_INFINITE ? INFINITE : time);
	if (res!=WAIT_OBJECT_0) return false;
	locked++;
	return true;
}

void MutexClass::Unlock()
{
	WWASSERT(locked);
	locked--;
	int res=ReleaseMutex(handle);
	res;	// silence compiler warnings
	WWASSERT(res);
}

#else // POSIX implementation

// A recursive mutex local to the process. Windows named mutexes are shared between processes; the
// single instance check that needs them belongs to the program entry, not to this class.
MutexClass::MutexClass(const char* name) : handle(nullptr), locked(false)
{
	WWASSERT(!name);	// named (cross-process) mutexes are not supported
	(void)name;
	pthread_mutex_t* mutex=new pthread_mutex_t;
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes,PTHREAD_MUTEX_RECURSIVE);
	const int res=pthread_mutex_init(mutex,&attributes);
	pthread_mutexattr_destroy(&attributes);
	WWASSERT(res==0);
	(void)res;
	handle=mutex;
}

MutexClass::~MutexClass()
{
	WWASSERT(!locked); // Can't delete locked mutex!
	pthread_mutex_t* mutex=static_cast<pthread_mutex_t*>(handle);
	pthread_mutex_destroy(mutex);
	delete mutex;
}

bool MutexClass::Lock(int time)
{
	pthread_mutex_t* mutex=static_cast<pthread_mutex_t*>(handle);
	int res;
	if (time==WAIT_INFINITE) {
		res=pthread_mutex_lock(mutex);
	} else if (time==0) {
		res=pthread_mutex_trylock(mutex);
	} else {
		timespec limit;
		clock_gettime(CLOCK_REALTIME,&limit);
		limit.tv_sec+=time/1000;
		limit.tv_nsec+=(time%1000)*1000000L;
		if (limit.tv_nsec>=1000000000L) {
			limit.tv_sec++;
			limit.tv_nsec-=1000000000L;
		}
		res=pthread_mutex_timedlock(mutex,&limit);
	}
	if (res!=0) return false;
	locked++;
	return true;
}

void MutexClass::Unlock()
{
	WWASSERT(locked);
	locked--;
	const int res=pthread_mutex_unlock(static_cast<pthread_mutex_t*>(handle));
	(void)res;
	WWASSERT(res==0);
}

#endif // _WIN32

// ----------------------------------------------------------------------------

MutexClass::LockClass::LockClass(MutexClass& mutex_,int time) : mutex(mutex_)
{
	failed=!mutex.Lock(time);
}

MutexClass::LockClass::~LockClass()
{
	if (!failed) mutex.Unlock();
}







// ----------------------------------------------------------------------------

CriticalSectionClass::CriticalSectionClass() : handle(nullptr), locked(false)
{
	handle=W3DNEWARRAY char[sizeof(CRITICAL_SECTION)];
	InitializeCriticalSection(static_cast<CRITICAL_SECTION*>(handle));
}

CriticalSectionClass::~CriticalSectionClass()
{
	WWASSERT(!locked); // Can't delete locked mutex!
	DeleteCriticalSection(static_cast<CRITICAL_SECTION*>(handle));
	delete[] static_cast<char*>(handle);
}

void CriticalSectionClass::Lock()
{
	EnterCriticalSection(static_cast<CRITICAL_SECTION*>(handle));
	locked++;
}

void CriticalSectionClass::Unlock()
{
	WWASSERT(locked);
	locked--;
	LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(handle));
}

// ----------------------------------------------------------------------------

CriticalSectionClass::LockClass::LockClass(CriticalSectionClass& critical_section) : CriticalSection(critical_section)
{
	CriticalSection.Lock();
}

CriticalSectionClass::LockClass::~LockClass()
{
	CriticalSection.Unlock();
}
