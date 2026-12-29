/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// CrashReport.cpp -- see CrashReport.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "formatinto.h"

#include "Common/CrashReport.h"
#include "Engine/Clock.h"
#include "Engine/CrashHandler.h"
#include "Engine/CpuTopology.h"
#include "Engine/EngineLog.h"
#include "Common/GlobalData.h"
#include "Common/GameLOD.h"
#include "Common/Recorder.h"
#include "Common/StackDump.h"
#include "Lib/SafeString.h"
#if defined(_WIN32)
#include <shellapi.h>
#endif
#include "Common/UserSettings.h"
#include "Common/version.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"

// <imagehlp.h>, not <dbghelp.h>: the precompiled header (PreRTS.h) already includes imagehlp.h,
// and dbghelp.h would define the same types again (C2011/C2365). imagehlp.h includes
// minidumpapiset.h (MiniDumpWriteDump).
#if defined(_WIN32)
#include <imagehlp.h>
#include <psapi.h>
#else
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#endif

#include <atomic>

// A failing step of the report must not take the others down (see WriteCrashReport below).
// Structured exception handling exists only with MSVC; elsewhere (g++ syntax checks) the macros
// are empty.
#if defined(_MSC_VER)
	#define CRASHREPORT_TRY		__try
	#define CRASHREPORT_CATCH	__except( EXCEPTION_EXECUTE_HANDLER ) { }
#else
	#define CRASHREPORT_TRY
	#define CRASHREPORT_CATCH
#endif

// Path separator and the fixed names of the report folder.
#if defined(_WIN32)
	#define CRASH_SEP			"\\"
#else
	#define CRASH_SEP			"/"
#endif
#define CRASH_FOLDER			"Crashes"
#define CRASH_PENDING_FILE		CRASH_FOLDER CRASH_SEP "Pending.txt"

//-------------------------------------------------------------------------------------------------
/** Folder name from the current time: Crashes\YYYY-MM-DD_HHMMSS */
//-------------------------------------------------------------------------------------------------
static void buildCrashFolderName( char *buffer, int bufferSize )
{
	SYSTEMTIME now;
	::GetLocalTime( &now );
	WWFormat::Into(buffer, bufferSize, CRASH_FOLDER CRASH_SEP "{:04d}-{:02d}-{:02d}_{:02d}{:02d}{:02d}", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
	buffer[bufferSize - 1] = 0;
}

#if defined(_WIN32)
//-------------------------------------------------------------------------------------------------
/** Minidump with all threads. MiniDumpWithThreadInfo includes the thread names set with
	* SetThreadDescription, so the debugger shows "Sim", "Job worker 3" instead of a number. */
//-------------------------------------------------------------------------------------------------
static Bool writeMiniDump( const char *path, struct _EXCEPTION_POINTERS *exceptionInfo )
{
	HANDLE file = ::CreateFile( path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
	if( file == INVALID_HANDLE_VALUE )
		return FALSE;

	MINIDUMP_EXCEPTION_INFORMATION info;
	info.ThreadId = ::GetCurrentThreadId();
	info.ExceptionPointers = static_cast<EXCEPTION_POINTERS *>(exceptionInfo);
	info.ClientPointers = FALSE;

	const MINIDUMP_TYPE type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithHandleData);
	const BOOL ok = ::MiniDumpWriteDump( ::GetCurrentProcess(), ::GetCurrentProcessId(), file, type,
		(exceptionInfo != nullptr) ? &info : nullptr, nullptr, nullptr );

	::CloseHandle( file );
	return ok ? TRUE : FALSE;
}
#endif // _WIN32

#if !defined(_WIN32)
//-------------------------------------------------------------------------------------------------
/** Memory of the process in megabytes from /proc/self/status: resident set, its peak, virtual size. */
//-------------------------------------------------------------------------------------------------
static Bool readProcessMemory( unsigned long long *residentMB, unsigned long long *peakMB, unsigned long long *virtualMB )
{
	FILE *status = fopen( "/proc/self/status", "r" );
	if( status == nullptr )
		return FALSE;
	unsigned long long resident = 0, peak = 0, size = 0;
	char line[256];
	while( fgets( line, sizeof(line), status ) != nullptr )
	{
		unsigned long long kilobytes = 0;
		if( sscanf( line, "VmRSS: %llu kB", &kilobytes ) == 1 )
			resident = kilobytes;
		else if( sscanf( line, "VmHWM: %llu kB", &kilobytes ) == 1 )
			peak = kilobytes;
		else if( sscanf( line, "VmSize: %llu kB", &kilobytes ) == 1 )
			size = kilobytes;
	}
	fclose( status );
	*residentMB = resident >> 10;
	*peakMB = peak >> 10;
	*virtualMB = size >> 10;
	return TRUE;
}
#endif // !_WIN32

//-------------------------------------------------------------------------------------------------
/** Info.txt: everything needed to reproduce the crash. No engine calls that could crash again;
	* only reads, each with a NULL check. */
//-------------------------------------------------------------------------------------------------
static void writeInfoFile( const char *path, const char *reason )
{
	FILE *out = fopen( path, "w" );
	if( out == nullptr )
		return;

	SYSTEMTIME now;
	::GetLocalTime( &now );
	fprintf( out, "Crash report\n" );
	fprintf( out, "Time:        %04d-%02d-%02d %02d:%02d:%02d\n",
		now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond );
	fprintf( out, "Reason:      %s\n", (reason != nullptr) ? reason : "unknown" );

	fprintf( out, "Arch:        x64\n" );
#if defined(_DEBUG)
	fprintf( out, "Build:       Debug\n" );
#else
	fprintf( out, "Build:       Release\n" );
#endif
	fprintf( out, "Compiled:    %s %s\n", __DATE__, __TIME__ );

	if( TheVersion != nullptr )
		fprintf( out, "Version:     %s\n", TheVersion->getAsciiVersion().str() );

	{
		char text[256];
		::Engine::CpuTopology::get().describe( text, sizeof(text) );
		fprintf( out, "CPU:         %s\n", text );
	}

	if( TheGlobalData != nullptr )
	{
		if( TheGlobalData->m_graphicsCard.isNotEmpty() )
			fprintf( out, "Graphics:    %s\n", TheGlobalData->m_graphicsCard.str() );
		fprintf( out, "Map:         %s\n", TheGlobalData->m_mapName.str() );
		fprintf( out, "Worker:      %d\n", TheGlobalData->m_workerThreads );
#if defined(_WIN32)
		fprintf( out, "Backend:     %s\n", UserSettings::useVulkanRenderer() ? "Vulkan" : "Direct3D 11" );
#else
		fprintf( out, "Backend:     Vulkan\n" );	// the only device layer outside Windows
#endif
		fprintf( out, "Resolution:  %d x %d (%s)\n", TheGlobalData->m_xResolution, TheGlobalData->m_yResolution,
			TheGlobalData->m_windowed ? "windowed" : "fullscreen" );
		fprintf( out, "Effects:     0x%08x, MSAA %d, texture tier %d\n", static_cast<unsigned>(TheGlobalData->m_renderEffects),
			static_cast<int>(TheGlobalData->m_renderEffectMsaa), static_cast<int>(TheGlobalData->m_textureQuality) );
	}
	if( TheGameLODManager != nullptr )
		fprintf( out, "Detail:      static level %d, dynamic level %d\n",
			static_cast<Int>(TheGameLODManager->getStaticLODLevel()), static_cast<Int>(TheGameLODManager->getDynamicLODLevel()) );
	if( TheGameLogic != nullptr )
	{
		fprintf( out, "Logic frame: %u\n", TheGameLogic->getFrame() );
		fprintf( out, "Game mode:   %d (in game %d, shell %d)\n",
			static_cast<Int>(TheGameLogic->getGameMode()), TheGameLogic->isInGame() ? 1 : 0,
			TheGameLogic->isInShellGame() ? 1 : 0 );
	}
	if( TheRecorder != nullptr )
	{
		fprintf( out, "Recorder:    mode %d\n", static_cast<Int>(TheRecorder->getMode()) );
		// Single player games (campaign, challenge) are not recorded: their scripts use the local player,
		// so a replay would not reproduce the game. The map and logic frame above are then all there is.
		if( TheGameLogic != nullptr && TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER )
			fprintf( out, "Replay:      none (single player games are not recorded)\n" );
	}
	if( TheParticleSystemManager != nullptr )
		fprintf( out, "Particles:   %u\n", static_cast<unsigned>(TheParticleSystemManager->getParticleCount()) );
	if( TheGameLogic != nullptr )
		fprintf( out, "Objects:     %u\n", static_cast<unsigned>(TheGameLogic->getObjectCount()) );
#if defined(_WIN32)
	{
		PROCESS_MEMORY_COUNTERS counters;
		counters.cb = sizeof(counters);
		if( ::GetProcessMemoryInfo( ::GetCurrentProcess(), &counters, sizeof(counters) ) )
			fprintf( out, "Memory:      working set %llu MB, peak %llu MB, committed %llu MB\n",
				static_cast<unsigned long long>(counters.WorkingSetSize >> 20), static_cast<unsigned long long>(counters.PeakWorkingSetSize >> 20),
				static_cast<unsigned long long>(counters.PagefileUsage >> 20) );
	}
#else
	{
		unsigned long long residentMB = 0, peakMB = 0, virtualMB = 0;
		if( readProcessMemory( &residentMB, &peakMB, &virtualMB ) )
			fprintf( out, "Memory:      working set %llu MB, peak %llu MB, committed %llu MB\n", residentMB, peakMB, virtualMB );
	}
#endif

	fclose( out );
}

//-------------------------------------------------------------------------------------------------
/** Saves the running game while the recorder is recording: the replay up to the crash is the only
	* reliable way to reproduce the fault. */
//-------------------------------------------------------------------------------------------------
static void copyCurrentReplay( const char *folder )
{
	if( TheRecorder == nullptr || TheRecorder->getMode() != RecorderModeType::RECORDERMODETYPE_RECORD )
		return;

	AsciiString source = TheRecorder->getReplayDir();
	source.concat( TheRecorder->getLastReplayFileName() );
	source.concat( TheRecorder->getReplayExtention() );

	char target[MAX_PATH];
	WWFormat::Into(target, "{}" CRASH_SEP "Replay.rep", folder);
	target[sizeof(target) - 1] = 0;
#if defined(_WIN32)
	::CopyFile( source.str(), target, FALSE );
#else
	FILE *in = fopen( source.str(), "rb" );
	if( in == nullptr )
		return;
	FILE *out = fopen( target, "wb" );
	if( out != nullptr )
	{
		char block[4096];
		size_t got;
		while( (got = fread( block, 1, sizeof(block), in )) > 0 )
			fwrite( block, 1, got, out );
		fclose( out );
	}
	fclose( in );
#endif
}

//-------------------------------------------------------------------------------------------------
/** Call stack of the faulting thread as text (symbols from the pdb next to the exe), for reports that
	* have no debugger at hand. */
//-------------------------------------------------------------------------------------------------
static FILE *s_stackFile = nullptr;
static void writeStackLine( const char *line )
{
	if( s_stackFile != nullptr )
		fputs( line, s_stackFile );
}

//-------------------------------------------------------------------------------------------------
static std::atomic<DWORD> s_scopeOwner{ 0 };
static int s_scopeDepth = 0;	// only the owner touches it

CrashReportScope::CrashReportScope() : m_entered( FALSE )
{
	const DWORD self = ::GetCurrentThreadId();
	if( s_scopeOwner.load() != self )
	{
		DWORD expected = 0;
		for( int tries = 0; !s_scopeOwner.compare_exchange_strong( expected, self ); ++tries )
		{
			if( tries >= 3000 )
				return;
			expected = 0;
			::Sleep( 10 );
		}
	}
	++s_scopeDepth;
	m_entered = TRUE;
}

CrashReportScope::~CrashReportScope()
{
	if( m_entered && --s_scopeDepth == 0 )
		s_scopeOwner.store( 0 );
}

//-------------------------------------------------------------------------------------------------
// The name has a resolution of one second; a second report in it gets its own folder.
static Bool createCrashFolder( char *folder, int folderSize )
{
	char base[MAX_PATH];
	buildCrashFolderName( base, sizeof(base) );
#if defined(_WIN32)
	::CreateDirectory( CRASH_FOLDER, nullptr );
#else
	mkdir( CRASH_FOLDER, 0755 );
#endif
	for( int number = 1; number < 100; ++number )
	{
		if( number == 1 )
			WWFormat::Into( folder, folderSize, "{}", base );
		else
			WWFormat::Into( folder, folderSize, "{}_{:d}", base, number );
#if defined(_WIN32)
		if( ::CreateDirectory( folder, nullptr ) != FALSE )
			return TRUE;
		if( ::GetLastError() != ERROR_ALREADY_EXISTS )
			return FALSE;
#else
		if( mkdir( folder, 0755 ) == 0 )
			return TRUE;
		if( errno != EEXIST )
			return FALSE;
#endif
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
// Apart from WriteCrashReport: __try is not allowed in a function with objects to unwind.
static Bool writeCrashReportLocked( const char *reason, struct _EXCEPTION_POINTERS *exceptionInfo,
	char *outFolder, int outFolderSize )
{
	char folder[MAX_PATH];
	if( !createCrashFolder( folder, sizeof(folder) ) )
		return FALSE;

	char path[MAX_PATH];

	// Minidump first: only Windows calls, no heap, no engine. It is written even with corrupted
	// memory, and it is the most important part of the report.
#if defined(_WIN32)
	WWFormat::Into(path, "{}\\CrashDump.dmp", folder);
	path[sizeof(path) - 1] = 0;
	writeMiniDump( path, exceptionInfo );
#endif

	// Everything else reads engine state or allocates (the recorder paths are AsciiStrings from the
	// memory pool). In a process that just died from a corrupted heap this can crash again, so each
	// step is guarded on its own: if one fails, the earlier files are still complete on disk.
	CRASHREPORT_TRY
	{
		WWFormat::Into(path, "{}" CRASH_SEP "Info.txt", folder);
		path[sizeof(path) - 1] = 0;
		writeInfoFile( path, reason );
	}
	CRASHREPORT_CATCH

	// Ring buffer of the last log lines; also in the Release build, which has no debug log.
	CRASHREPORT_TRY
	{
		WWFormat::Into(path, "{}" CRASH_SEP "EngineLog.txt", folder);
		path[sizeof(path) - 1] = 0;
		::Engine::Log::writeRingBufferTo( path );
	}
	CRASHREPORT_CATCH

	CRASHREPORT_TRY
	{
		copyCurrentReplay( folder );
	}
	CRASHREPORT_CATCH

#if defined(_WIN32)
	if( exceptionInfo != nullptr && exceptionInfo->ContextRecord != nullptr )
#else
	// No context record: the stack written is the one of the calling thread (the signal handler's frames
	// on top of the faulting ones).
	if( exceptionInfo != nullptr )
#endif
	{
		CRASHREPORT_TRY
		{
			WWFormat::Into(path, "{}" CRASH_SEP "Stack.txt", folder);
			path[sizeof(path) - 1] = 0;
			s_stackFile = fopen( path, "w" );
			if( s_stackFile != nullptr )
			{
#if defined(_WIN32)
				StackDumpFromContext( exceptionInfo->ContextRecord, writeStackLine );
#else
				StackDump( writeStackLine );
#endif
				fclose( s_stackFile );
				s_stackFile = nullptr;
			}
		}
		CRASHREPORT_CATCH
	}

	// The next start tells the player where the report is (CrashReportAnnouncePrevious). A watchdog report
	// (no exception) is no crash: the game keeps running.
	if( exceptionInfo != nullptr )
	{
		CRASHREPORT_TRY
		{
			FILE *marker = fopen( CRASH_PENDING_FILE, "w" );
			if( marker != nullptr )
			{
				fputs( folder, marker );
				fclose( marker );
			}
		}
		CRASHREPORT_CATCH
	}

	if( outFolder != nullptr && outFolderSize > 0 )
	{
		strncpy( outFolder, folder, outFolderSize - 1 );
		outFolder[outFolderSize - 1] = 0;
	}
	return TRUE;
}

Bool WriteCrashReport( const char *reason, struct _EXCEPTION_POINTERS *exceptionInfo,
	char *outFolder, int outFolderSize )
{
	const CrashReportScope scope;
	return scope.entered() && writeCrashReportLocked( reason, exceptionInfo, outFolder, outFolderSize );
}

//-------------------------------------------------------------------------------------------------
void CrashReportAnnouncePrevious( Bool interactive )
{
	FILE *marker = fopen( CRASH_PENDING_FILE, "r" );
	if( marker == nullptr )
		return;
	char folder[MAX_PATH] = "";
	if( fgets( folder, sizeof(folder), marker ) == nullptr )
		folder[0] = 0;
	fclose( marker );

	for( size_t n = strlen( folder ); n > 0 && (folder[n - 1] == '\n' || folder[n - 1] == '\r'); --n )
		folder[n - 1] = 0;
	if( folder[0] == 0 )
	{
		remove( CRASH_PENDING_FILE );
		return;
	}

	char full[MAX_PATH];
#if defined(_WIN32)
	if( ::GetFullPathName( folder, sizeof(full), full, nullptr ) == 0 )
		safe_strcpy( full, folder );
#else
	char resolved[PATH_MAX];
	if( realpath( folder, resolved ) != nullptr )
		safe_strcpy( full, resolved );
	else
		safe_strcpy( full, folder );
#endif

	ENGINE_LOG_WARNING( ::Engine::LOG_CAT_ENGINE, "The previous run ended with a crash; report in %s", full );
	DEBUG_LOG(( "previous run crashed, report in %s\n", full ));

	// Test and tool runs only log it and leave the note for the player's next start.
	if( !interactive )
		return;
	remove( CRASH_PENDING_FILE );

	char text[MAX_PATH + 256];
	WWFormat::Into( text, "The game did not end properly last time.\n\nA crash report was saved in:\n{}\n\n"
		"Please send this folder along with your bug report. Open it now?", full );
	text[sizeof(text) - 1] = 0;
#if defined(_WIN32)
	if( ::MessageBoxA( nullptr, text, "Crash report", MB_YESNO | MB_ICONINFORMATION | MB_TASKMODAL ) == IDYES )
		::ShellExecuteA( nullptr, "open", full, nullptr, nullptr, SW_SHOWNORMAL );
#else
	// No dialog or file manager call yet: the note goes to standard error.
	fprintf( stderr, "%s\n", text );
#endif
}

//-------------------------------------------------------------------------------------------------
void CrashReportLogCounters( void )
{
	static UnsignedInt lastMs = 0;
	const UnsignedInt nowMs = ::Engine::Clock::milliseconds();
	if( nowMs - lastMs < 1000 )
		return;
	lastMs = nowMs;

	unsigned long long workingMB = 0;
#if defined(_WIN32)
	PROCESS_MEMORY_COUNTERS counters;
	counters.cb = sizeof(counters);
	if( ::GetProcessMemoryInfo( ::GetCurrentProcess(), &counters, sizeof(counters) ) )
		workingMB = counters.WorkingSetSize >> 20;
#else
	unsigned long long peakMB = 0, virtualMB = 0;
	readProcessMemory( &workingMB, &peakMB, &virtualMB );
#endif

	ENGINE_LOG_INFO( ::Engine::LOG_CAT_ENGINE, "counters: frame %u, objects %u, particles %u, memory %llu MB",
		TheGameLogic != nullptr ? static_cast<unsigned>(TheGameLogic->getFrame()) : 0u,
		TheGameLogic != nullptr ? static_cast<unsigned>(TheGameLogic->getObjectCount()) : 0u,
		TheParticleSystemManager != nullptr ? static_cast<unsigned>(TheParticleSystemManager->getParticleCount()) : 0u,
		workingMB );
}

#if !defined(_WIN32)
//-------------------------------------------------------------------------------------------------
/** The signal handler prints the stack to standard error first; this callback then writes the report
	* folder. The process is dying, so allocating here is a risk that is taken as on Windows. */
//-------------------------------------------------------------------------------------------------
static void crashSignalReport( int signalNumber, int )
{
	static int marker = 0;	// any non-null value marks a crash for WriteCrashReport
	char reason[64];
	WWFormat::Into( reason, "Signal {:d} ({})", signalNumber, ::Engine::CrashHandler::signalName( signalNumber ) );
	reason[sizeof(reason) - 1] = 0;
	char folder[MAX_PATH] = "";
	if( WriteCrashReport( reason, reinterpret_cast<struct _EXCEPTION_POINTERS *>(&marker), folder, sizeof(folder) ) )
	{
		fputs( "Crash report written to ", stderr );
		fputs( folder, stderr );
		fputs( "\n", stderr );
	}
}

Bool CrashReportInstallSignalHandlers( void )
{
	return ::Engine::CrashHandler::install( 2, crashSignalReport ) ? TRUE : FALSE;
}
#endif // !_WIN32
