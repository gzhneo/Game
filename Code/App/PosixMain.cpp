/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixMain.cpp -- the program entry on Linux; the counterpart of WinMain.cpp.

#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include <strings.h>
#include <unistd.h>

#include "Lib/BaseType.h"
#include "Common/Debug.h"
#include "Common/CrashReport.h"
#include "Common/GameEdition.h"
#include "Common/GameEngine.h"
#include "Common/GameMemory.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/version.h"
#include "BuildVersion.h"
#include "Engine/EngineContext.h"
#include "Engine/EngineLog.h"
#include "Engine/LocalFiles.h"
#include "Engine/ModCatalog.h"
#include "Engine/ThreadRole.h"
#include "Lib/GzhSystem.h"
#include "Lib/SafeString.h"
#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/Common/SdlGameEngine.h"
#include "SdlDevice/Common/SdlProgram.h"
#include "SdlDevice/Common/SdlRenderWindow.h"
#include "SdlDevice/Common/SdlSystem.h"
#include "formatinto.h"
#include "wwdebug.h"
#include "wwtracy.h"

// GLOBALS the engine expects from the program ////////////////////////////////////////////////////

HINSTANCE ApplicationHInstance = nullptr;

const Char *g_strFile = "data\\Generals.str";
const Char *g_csfFile = "data\\%s\\Generals.csf";
const char *gAppPrefix = "";	///< prefix of the debug log file names

namespace
{
	constexpr int DEFAULT_WIDTH = 800;
	constexpr int DEFAULT_HEIGHT = 600;

	SdlDevice::SingleInstance s_instanceLock;

	const char *windowTitle()
	{
		return isGameEditionZeroHour() ? "GZH Neo \xE2\x80\x93 Zero Hour" : "GZH Neo \xE2\x80\x93 Generals";
	}

	bool hasSwitch( int argc, char *argv[], const char *name )
	{
		for( int i = 1; i < argc; ++i )
		{
			if( strcasecmp( argv[i], name ) == 0 )
				return true;
		}
		return false;
	}

	// WWRELEASE_SAY, _WARNING and _ERROR (renderer and save code) reach the logs through this handler.
	void wwDebugToEngineLog( DebugType type, const char *message )
	{
		if( message == nullptr )
			return;
		char line[512];
		safe_strcpy( line, message );
		size_t length = strlen( line );
		while( length > 0 && ( line[length - 1] == '\n' || line[length - 1] == '\r' ) )
			line[--length] = 0;
		const ::Engine::LogLevel level = type == WWDEBUG_TYPE_ERROR ? ::Engine::LOG_ERROR
			: type == WWDEBUG_TYPE_WARNING ? ::Engine::LOG_WARNING : ::Engine::LOG_INFO;
#ifdef DEBUG_LOGGING
		(void)level;
		DEBUG_LOG(( "%s\n", line ));
#else
		ENGINE_LOG( ::Engine::LOG_CAT_CLIENT, level, "%s", line );
#endif
	}

	// The engine would fail deep in its initialisation with a generic message.
	void reportMissingGameData()
	{
		const std::string text = std::string( "The game data of " ) + ( isGameEditionZeroHour() ? "Zero Hour" : "Generals" )
			+ " is missing.\n\nGZH Neo needs the data of your own installation of Generals and Zero Hour (Steam, EA app, "
			"Origin or disc). Copy it next to the program with tools/assets/setup_assets.py.";
		::MessageBoxA( nullptr, text.c_str(), windowTitle(), MB_OK | MB_ICONINFORMATION );
	}

	// The game window: windowed with the start resolution, else covering the desktop. The renderer
	// later sizes it to the resolution.
	bool createGameWindow( int argc, char *argv[] )
	{
		SdlDevice::WindowDesc desc;
		desc.title = windowTitle();
		desc.width = DEFAULT_WIDTH;
		desc.height = DEFAULT_HEIGHT;
		desc.mode = SdlDevice::WindowMode::Fullscreen;
		if( hasSwitch( argc, argv, "-borderless" ) )
			desc.mode = SdlDevice::WindowMode::Borderless;
		else if( hasSwitch( argc, argv, "-win" ) )
			desc.mode = SdlDevice::WindowMode::Windowed;
		desc.vulkan = true;	// the only render backend here
		if( !SdlDevice::appWindow().create( desc ) )
			return false;
		ApplicationHWnd = reinterpret_cast<HWND>( SdlDevice::appWindow().handle() );
		SdlDevice::installRenderWindow();
		return true;
	}

	// A changed mod list: start the game again with the switches of this run (without -mod). The
	// single-instance lock goes first, or the new process would find this one and stop.
	void startAgain()
	{
		s_instanceLock.release();
		int count = 0;
		LPWSTR *args = ::CommandLineToArgvW( ::GetCommandLineW(), &count );
		if( args == nullptr || count < 1 )
			return;
		const std::wstring line = ::Engine::restartCommandLine( std::vector<std::wstring>( args, args + count ) );
		::LocalFree( args );

		LPWSTR *kept = ::CommandLineToArgvW( line.c_str(), &count );
		if( kept == nullptr )
			return;
		std::vector<std::string> narrow;
		for( int i = 0; i < count; ++i )
			narrow.push_back( GzhUtf8FromWide( kept[i] ) );
		::LocalFree( kept );
		std::vector<char *> argv;
		for( std::string &argument : narrow )
			argv.push_back( argument.data() );
		argv.push_back( nullptr );
		execv( "/proc/self/exe", argv.data() );
		DEBUG_LOG(( "Restart failed\n" ));
		fprintf( stderr, "Restart failed\n" );
	}

	// An exception that leaves the main loop, start-up or shutdown: write the crash information and end
	// with an error. No normal return, the statics must not be torn down while the engine is alive.
	void endAfterException( const char *reason )
	{
		ENGINE_LOG( ::Engine::LOG_CAT_CLIENT, ::Engine::LOG_ERROR, "fatal: %s", reason );
		RELEASE_CRASH( reason );	// ends the process; returns only if the global data is gone already
		_exit( 1 );
	}

	int runGame( int argc, char *argv[] )
	{
		// -multiInstance: parallel test runs; no single-instance lock, own log names
		const bool multiInstance = hasSwitch( argc, argv, "-multiInstance" );
		const bool runner = hasSwitch( argc, argv, "-runner" );
		SdlDevice::installWindowHooks();
		SdlDevice::setDialogsAllowed( !SdlDevice::isUnattendedRun( argc, argv ) );

		// the game data lies next to the program
		const std::string folder = SdlDevice::programDirectory();
		if( folder.empty() || chdir( folder.c_str() ) != 0 )
			fprintf( stderr, "Cannot change to the folder of the program\n" );

#if defined(_DEBUG) || defined(TRACY_ENABLE)
		{
			char instancePrefix[32] = "";
			if( multiInstance )
				WWFormat::Into( instancePrefix, "m{:d}_", static_cast<unsigned long>( getpid() ) );
			char engineLogName[64];
			WWFormat::Into( engineLogName, "{}{}{}", instancePrefix, gAppPrefix, isGameEditionZeroHour() ? "EngineLogZH.txt" : "EngineLog.txt" );
			engineLogName[sizeof( engineLogName ) - 1] = 0;
			::Engine::Log::openFile( engineLogName );
		}
		::Engine::Log::setMinLevel( ::Engine::LOG_DEBUG );
#endif

		WWDebug_Install_Message_Handler( wwDebugToEngineLog );

		SdlDevice::initVideo();
		if( !SdlDevice::hasGameData( "." ) )
		{
			reportMissingGameData();
			SdlDevice::shutdownVideo();
			return 1;
		}
		if( !createGameWindow( argc, argv ) )
		{
			fprintf( stderr, "No game window: a display with Vulkan support is needed\n" );
			SdlDevice::shutdownVideo();
			return 1;
		}

		DEBUG_INIT( DEBUG_FLAGS_DEFAULT );
		// The argument list lasts until the process ends; what is built before the memory manager is initialized
		// is not listed as a leak.
		GzhArgumentValues();
		initMemoryManager();

		::Engine::context().version = NEW Version;
		TheVersion->setVersion( VERSION_MAJOR, VERSION_MINOR, VERSION_BUILDNUM, VERSION_LOCALBUILDNUM,
			AsciiString( VERSION_BUILDUSER ), AsciiString( VERSION_BUILDLOC ),
			AsciiString( __TIME__ ), AsciiString( __DATE__ ) );
		TheVersion->setSuffix( AsciiString( VERSION_SUFFIX ) );

		// Parallel runner recordings share a replay file and are kept apart by the test tools.
		if( !runner && !multiInstance && !s_instanceLock.acquire( isGameEditionZeroHour() ? "zerohour" : "generals" ) )
		{
			DEBUG_LOG(( "Generals is already running...Bail!\n" ));
			fprintf( stderr, "%s is already running\n", windowTitle() );
			delete TheVersion;
			::Engine::context().version = nullptr;
			shutdownMemoryManager();
			DEBUG_SHUTDOWN();
			SdlDevice::appWindow().destroy();
			SdlDevice::shutdownVideo();
			return 0;
		}

		DEBUG_LOG(( "CRC message is %d\n", GameMessage::MSG_LOGIC_CRC ));

		GameMain( argc, argv );

		SdlDevice::appWindow().destroy();
		ApplicationHWnd = nullptr;
		SdlDevice::shutdownVideo();

		if( GameEngine_RestartRequested() )
			startAgain();

		delete TheVersion;
		::Engine::context().version = nullptr;

#ifdef MEMORYPOOL_DEBUG
		::Engine::LocalFiles::forgetFolderContents();
		TheMemoryPoolFactory->debugMemoryReport( REPORT_POOLINFO | REPORT_POOL_OVERFLOW | REPORT_SIMPLE_LEAKS, 0, 0 );
#endif
#if defined(_DEBUG)
		TheMemoryPoolFactory->memoryPoolUsageReport( "AAAMemStats" );
#endif

		shutdownMemoryManager();
		DEBUG_SHUTDOWN();
		return TheGameExitCode;	// 0 ok, 2 replay desync, 3 replay/map not found
	}
}

int main( int argc, char *argv[] )
{
	// Narrow text of the C library is UTF-8 whatever the user's locale is; numbers stay "C" for the INI
	// files.
	setlocale( LC_CTYPE, "C.UTF-8" );
	if( !CrashReportInstallSignalHandlers() )
		fprintf( stderr, "No crash reports: signal handlers not installed\n" );
	WWDebug_Set_Thread_Name( "Main" );
	// The logic ticks on the main thread, so it carries both roles.
	::Engine::setThreadRole( ::Engine::THREAD_ROLE_MAIN_AND_SIM );

	try
	{
		return runGame( argc, argv );
	}
	catch( const std::exception &e )
	{
		endAfterException( e.what() );
	}
	catch( ... )
	{
		endAfterException( "Uncaught exception outside of the logic tick" );
	}
	return 1;
}

GameEngine *CreateGameEngine( void )
{
	SdlGameEngine *engine = NEW SdlGameEngine;
	// the focus event may have come before the engine existed
	engine->setIsActive( SdlDevice::appWindow().hasFocus() );
	return engine;
}
