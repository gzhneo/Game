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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "formatinto.h"

#include "Common/Recorder.h"
#include "Common/ArchiveFileSystem.h"
#include "GameLogic/DesyncReport.h"
#include "Common/FileSystem.h"
#include "Common/PlayerList.h"
#include "Common/Player.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Shell.h"
#include "GameClient/GameText.h"

#include "GameNetwork/GameLobbyCallbacks.h"
#include "GameNetwork/GameMessageParser.h"
// #include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/networkutil.h"
#include "GameLogic/GameLogic.h"
#include "Common/RandomValue.h"
#include "Common/CRCDebug.h"
#include "Engine/ModCatalog.h"
#include "Engine/ReplayCrcQueue.h"
#include "Engine/UserDataFiles.h"
#include "Engine/Utf16.h"
#include "Engine/WinSystemTime.h"
#include "Common/version.h"
#include "Lib/SafeString.h"

#include <string>

Int REPLAY_CRC_INTERVAL = 100;

const char *replayExtention = ".rep";
const char *lastReplayFileName = "00000000";	// a name the user is unlikely to ever type, but won't cause panic & confusion

// The replay is a file format: these are the sizes and offsets of the Windows build.
static_assert(sizeof(time_t) == 8, "the replay header holds 64 bit times");
static_assert(sizeof(Bool) == 1 && sizeof(Int) == 4 && sizeof(UnsignedInt) == 4, "replay field widths");
static_assert(sizeof(GameMessage::Type) == 4, "the command type is written as 4 bytes");
static_assert(sizeof(SYSTEMTIME) == Engine::WIN_SYSTEMTIME_SIZE, "the replay header holds a 16 byte SYSTEMTIME");
static_assert(offsetof(SYSTEMTIME, wYear) == 0 && offsetof(SYSTEMTIME, wMonth) == 2 && offsetof(SYSTEMTIME, wDayOfWeek) == 4
	&& offsetof(SYSTEMTIME, wDay) == 6 && offsetof(SYSTEMTIME, wHour) == 8 && offsetof(SYSTEMTIME, wMinute) == 10
	&& offsetof(SYSTEMTIME, wSecond) == 12 && offsetof(SYSTEMTIME, wMilliseconds) == 14, "SYSTEMTIME field offsets");
static_assert(sizeof(Coord3D) == 12 && sizeof(ICoord2D) == 8 && sizeof(IRegion2D) == 16, "replay argument sizes");

// The 16 bytes of a SYSTEMTIME in the replay header.
static void writeSystemTime(FILE *file, const SYSTEMTIME &time)
{
	Engine::WinSystemTime packedTime;
	packedTime.year = time.wYear;
	packedTime.month = time.wMonth;
	packedTime.dayOfWeek = time.wDayOfWeek;
	packedTime.day = time.wDay;
	packedTime.hour = time.wHour;
	packedTime.minute = time.wMinute;
	packedTime.second = time.wSecond;
	packedTime.milliseconds = time.wMilliseconds;
	unsigned char bytes[Engine::WIN_SYSTEMTIME_SIZE];
	Engine::packWinSystemTime(packedTime, bytes);
	fwrite(bytes, 1, sizeof(bytes), file);
}

static void readSystemTime(FILE *file, SYSTEMTIME &time)
{
	unsigned char bytes[Engine::WIN_SYSTEMTIME_SIZE];
	if (fread(bytes, 1, sizeof(bytes), file) != sizeof(bytes))
	{
		memset(&time, 0, sizeof(time));
		return;
	}
	const Engine::WinSystemTime packedTime = Engine::unpackWinSystemTime(bytes);
	time.wYear = packedTime.year;
	time.wMonth = packedTime.month;
	time.wDayOfWeek = packedTime.dayOfWeek;
	time.wDay = packedTime.day;
	time.wHour = packedTime.hour;
	time.wMinute = packedTime.minute;
	time.wSecond = packedTime.second;
	time.wMilliseconds = packedTime.milliseconds;
}

static time_t startTime;
static const UnsignedInt startTimeOffset = 6;
static const UnsignedInt endTimeOffset = startTimeOffset + sizeof(time_t);
static const UnsignedInt framesOffset = endTimeOffset + sizeof(time_t);
static const UnsignedInt desyncOffset = framesOffset + sizeof(UnsignedInt);
static const UnsignedInt quitEarlyOffset = desyncOffset + sizeof(Bool);
static const UnsignedInt disconOffset = quitEarlyOffset + sizeof(Bool);

void RecorderClass::logGameStart(AsciiString options)
{
	if (!m_file)
		return;

	time(&startTime);
	UnsignedInt fileSize = ftell(m_file);
	// move to appropriate offset
	if (!fseek(m_file, startTimeOffset, SEEK_SET))
	{
		// save off start time
		fwrite(&startTime, sizeof(time_t), 1, m_file);
	}
	// move back to end of stream
#ifdef DEBUG_CRASHING
	Int res =
#endif
		fseek(m_file, fileSize, SEEK_SET);
	DEBUG_ASSERTCRASH(res == 0, ("Could not seek to end of file!"));

#if defined(_DEBUG)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		//if (TheLobby)
		{
			unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
			char computerName[MAX_COMPUTERNAME_LENGTH + 1];
			if (!GetComputerName(computerName, &bufSize))
			{
				safe_strcpy(computerName, "unknown");
			}
			AsciiString statsFile = TheGlobalData->m_baseStatsDir;
			TheFileSystem->createDirectory(statsFile);
			statsFile.concat(computerName);
			statsFile.concat(".txt");
			FILE *logFP = ::Engine::openNarrowFile(statsFile.str(), "a+");
			if (!logFP)
			{
				// try again locally
				TheWritableGlobalData->m_baseStatsDir = TheGlobalData->getPath_UserData();
				statsFile = TheGlobalData->m_baseStatsDir;
				statsFile.concat(computerName);
				statsFile.concat(".txt");
				logFP = ::Engine::openNarrowFile(statsFile.str(), "a+");
			}
			if (logFP)
			{
				struct tm *t2 = localtime(&startTime);
				fprintf(logFP, "\nGame start at %s\tOptions are %s\n", asctime(t2), options.str());
				fclose(logFP);
			}
		}
	}
#endif
}

void RecorderClass::logPlayerDisconnect(UnicodeString player, Int slot)
{
	if (!m_file)
		return;

	DEBUG_ASSERTCRASH((slot >= 0) && (slot < MAX_SLOTS), ("Attempting to disconnect an invalid slot number"));
	if ((slot < 0) || (slot >= (MAX_SLOTS)))
	{
		return;
	}
	UnsignedInt fileSize = ftell(m_file);
	// move to appropriate offset
	if (!fseek(m_file, disconOffset + slot*sizeof(Bool), SEEK_SET))
	{
		// save off discon status
		Bool b = TRUE;
		fwrite(&b, sizeof(Bool), 1, m_file);
	}
	// move back to end of stream
#ifdef DEBUG_CRASHING
	Int res =
#endif
		fseek(m_file, fileSize, SEEK_SET);
	DEBUG_ASSERTCRASH(res == 0, ("Could not seek to end of file!"));

#if defined(_DEBUG)
	if (TheGlobalData->m_saveStats)
	{
		unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
		char computerName[MAX_COMPUTERNAME_LENGTH + 1];
		if (!GetComputerName(computerName, &bufSize))
		{
			safe_strcpy(computerName, "unknown");
		}
		AsciiString statsFile = TheGlobalData->m_baseStatsDir;
		statsFile.concat(computerName);
		statsFile.concat(".txt");
		FILE *logFP = ::Engine::openNarrowFile(statsFile.str(), "a+");
		if (logFP)
		{
			time_t t;
			time(&t);
			struct tm *t2 = localtime(&t);
			fprintf(logFP, "\tPlayer %ls dropped at %s", player.str(), asctime(t2));
			fclose(logFP);
		}
	}
#endif
}

void RecorderClass::logCRCMismatch( void )
{
	if (!m_file)
		return;

	UnsignedInt fileSize = ftell(m_file);
	// move to appropriate offset
	if (!fseek(m_file, desyncOffset, SEEK_SET))
	{
		// save off desync status
		Bool b = TRUE;
		fwrite(&b, sizeof(Bool), 1, m_file);
	}
	// move back to end of stream
#ifdef DEBUG_CRASHING
	Int res =
#endif
		fseek(m_file, fileSize, SEEK_SET);
	DEBUG_ASSERTCRASH(res == 0, ("Could not seek to end of file!"));

#if defined(_DEBUG)
	if (TheGlobalData->m_saveStats)
	{
		m_wasDesync = TRUE;
		unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
		char computerName[MAX_COMPUTERNAME_LENGTH + 1];
		if (!GetComputerName(computerName, &bufSize))
		{
			safe_strcpy(computerName, "unknown");
		}
		AsciiString statsFile = TheGlobalData->m_baseStatsDir;
		statsFile.concat(computerName);
		statsFile.concat(".txt");
		FILE *logFP = ::Engine::openNarrowFile(statsFile.str(), "a+");
		if (logFP)
		{
			time_t t;
			time(&t);
			struct tm *t2 = localtime(&t);
			fprintf(logFP, "\tCRC mismatch at %s", asctime(t2));
			fclose(logFP);
		}
	}
#endif
}

void RecorderClass::logGameEnd( void )
{
	if (!m_file)
		return;

	time_t t;
	time(&t);
	UnsignedInt duration = TheGameLogic->getFrame();
	UnsignedInt fileSize = ftell(m_file);
	// move to appropriate offset
	if (!fseek(m_file, endTimeOffset, SEEK_SET))
	{
		// save off end time
		fwrite(&t, sizeof(time_t), 1, m_file);
	}
	// move to appropriate offset
	if (!fseek(m_file, framesOffset, SEEK_SET))
	{
		// save off duration
		fwrite(&duration, sizeof(UnsignedInt), 1, m_file);
	}
	// move back to end of stream
#ifdef DEBUG_CRASHING
	Int res =
#endif
		fseek(m_file, fileSize, SEEK_SET);
	DEBUG_ASSERTCRASH(res == 0, ("Could not seek to end of file!"));

#if defined(_DEBUG)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		//if (TheLobby)
		{
			unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
			char computerName[MAX_COMPUTERNAME_LENGTH + 1];
			if (!GetComputerName(computerName, &bufSize))
			{
				safe_strcpy(computerName, "unknown");
			}
			AsciiString statsFile = TheGlobalData->m_baseStatsDir;
			statsFile.concat(computerName);
			statsFile.concat(".txt");
			FILE *logFP = ::Engine::openNarrowFile(statsFile.str(), "a+");
			if (logFP)
			{
				struct tm *t2 = localtime(&t);
				duration = static_cast<UnsignedInt>(t - startTime);
				Int minutes = duration/60;
				Int seconds = duration%60;
				fprintf(logFP, "Game end at   %s(%d:%2.2d elapsed time)\n", asctime(t2), minutes, seconds);
				fclose(logFP);
			}
		}
	}
#endif
}

#ifdef DEBUG_LOGGING
	#if defined(_DEBUG)
		#define DEBUG_FILE_NAME				"DebugLogFileD.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrevD.txt"
	#else
		#define DEBUG_FILE_NAME				"DebugLogFile.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrev.txt"
	#endif
#endif

void RecorderClass::cleanUpReplayFile( void )
{
#if defined(_DEBUG)
	if (TheGlobalData->m_saveStats)
	{
		AsciiString fname;
		fname.format("%s%s", TheGlobalData->m_baseStatsDir.str(), m_fileName.str());
		DEBUG_LOG(("Saving replay to %s\n", fname.str()));
		AsciiString oldFname;
		oldFname.format("%s%s", getReplayDir().str(), m_fileName.str());
		::Engine::UserDataFiles::copyFile(::Engine::pathFromNarrow(oldFname.str()), ::Engine::pathFromNarrow(fname.str()), false);
#ifdef DEBUG_FILE_NAME
		AsciiString debugFname = fname;
		debugFname.removeLastChar();
		debugFname.removeLastChar();
		debugFname.removeLastChar();
		debugFname.concat("txt");
		UnsignedInt fileSize = 0;
		FILE *fp = ::Engine::openNarrowFile(DEBUG_FILE_NAME, "rb");
		if (fp)
		{
			fseek(fp, 0, SEEK_END);
			fileSize = ftell(fp);
			fclose(fp);
			fp = nullptr;
			DEBUG_LOG(("Log file size was %d\n", fileSize));
		}

		const int MAX_DEBUG_SIZE = 65536;
		if (fileSize <= MAX_DEBUG_SIZE || TheGlobalData->m_saveAllStats)
		{
			DEBUG_LOG(("Using CopyFile to copy %s\n", DEBUG_FILE_NAME));
			::Engine::UserDataFiles::copyFile(::Engine::pathFromNarrow(DEBUG_FILE_NAME), ::Engine::pathFromNarrow(debugFname.str()), false);
		}
		else
		{
			DEBUG_LOG(("manual copy of %s\n", DEBUG_FILE_NAME));
			FILE *ifp = ::Engine::openNarrowFile(DEBUG_FILE_NAME, "rb");
			FILE *ofp = ::Engine::openNarrowFile(debugFname.str(), "wb");
			if (ifp && ofp)
			{
				fseek(ifp, fileSize-MAX_DEBUG_SIZE, SEEK_SET);
				char buf[4096];
				Int len;
				while ( (len=static_cast<Int>(fread(buf, 1, 4096, ifp))) > 0 )
				{
					fwrite(buf, 1, len, ofp);
				}
				fclose(ofp);
				fclose(ifp);
				ifp = nullptr;
				ofp = nullptr;
			}
			else
			{
				if (ifp) fclose(ifp);
				if (ofp) fclose(ofp);
				ifp = nullptr;
				ofp = nullptr;
			}
		}
#endif // DEBUG_FILE_NAME
	}
#endif
}

/**
 * The recorder object.
 */

/**
 * Constructor
 */
RecorderClass::RecorderClass() 
{
	m_playbackFinished = FALSE;
	m_originalGameMode = GAME_NONE;
	m_mode = RecorderModeType::RECORDERMODETYPE_RECORD;
	m_file = nullptr;
	m_fileName.clear();
	m_currentFilePosition = 0;
	//Added By Sadullah Nader
	//Initializtion(s) inserted
	m_doingAnalysis = FALSE;
	m_nextFrame = 0;
	m_wasDesync = FALSE;
	m_crcInfo = nullptr;	// created on playback, freed in the destructor
	m_live = FALSE;
	m_liveEnded = FALSE;
	m_liveFrameDue = FALSE;
	m_liveFrames = 0;
	//

	init(); // just for the heck of it.
}

/**
 * Destructor
 */
// RecorderClass::~RecorderClass is defined after CRCInfo (below): deleting the still incomplete type
// here would not call its destructor (C4150).

/**
 * Initialization
 * The recorder will record by default since every game will be recorded.
 * Obviously a game that is being played back will not be recorded.
 * Since the playback is done through a special interface, that interface
 * will set the recorder mode to RECORDERMODETYPE_PLAYBACK.
 */
void RecorderClass::init() {
	m_originalGameMode = GAME_NONE;
	m_mode = RecorderModeType::RECORDERMODETYPE_NONE;
	m_file = nullptr;
	m_fileName.clear();
	m_currentFilePosition = 0;
	m_gameInfo.clearSlotList();
	m_gameInfo.reset();
	if (TheGlobalData->m_pendingFile.isEmpty())
		m_gameInfo.setMap(TheGlobalData->m_mapName);
	else
		m_gameInfo.setMap(TheGlobalData->m_pendingFile);
	m_gameInfo.setSeed(GetGameLogicRandomSeed());
	m_wasDesync = FALSE;
	m_doingAnalysis = FALSE;
	m_live = FALSE;
	m_liveEnded = FALSE;
	m_liveFrameDue = FALSE;
	m_liveFrames = 0;
}

/**
 * Reset the recorder to the "initialized state."
 */
void RecorderClass::reset() {
	if (m_file != nullptr) {
		fclose(m_file);
		m_file = nullptr;
	}
	m_fileName.clear();

	init();
}

/**
 * update
 * Do the update for this frame.
 */
void RecorderClass::update() {
	if (m_mode == RecorderModeType::RECORDERMODETYPE_RECORD || m_mode == RecorderModeType::RECORDERMODETYPE_NONE) {
		updateRecord();
	} else if (m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK) {
		updatePlayback();
	}
}

/**
 * Do the update for the next frame of this playback.
 */
void RecorderClass::updatePlayback() {
	cullBadCommands();	// Remove any bad commands that have been inserted by the local user that shouldn't be
											// executed during playback.

	if (m_liveFrameDue)
	{
		// live: the frame number of the next command may have arrived since
		m_liveFrameDue = FALSE;
		readNextFrame();
		if (m_liveFrameDue)
			return;
	}
	if (m_nextFrame == -1) {
		// This is reached if there are no more commands to be executed.
		return;
	}
	UnsignedInt curFrame = TheGameLogic->getFrame();
	if (m_doingAnalysis)
		curFrame = m_nextFrame;

	// While there are commands to be queued up for this frame, do it.
	while (m_nextFrame == curFrame && !m_liveFrameDue) {
		appendNextCommand();	// append the next command to TheCommandQueue
		readNextFrame();	// Read the next command's frame number for playback.
	}
}

Bool RecorderClass::playbackLive(AsciiString filename)
{
	// clearing a game resets the recorder; do it before the live state is set
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();
	m_live = TRUE;
	m_liveEnded = FALSE;
	m_liveFrameDue = FALSE;
	m_liveFrames = 0;
	if (!playbackFile(filename))
	{
		m_live = FALSE;
		return FALSE;
	}
	return TRUE;
}

void RecorderClass::setLiveLimit(UnsignedInt frames, Bool ended)
{
	if (!m_live)
		return;
	if (frames > m_liveFrames)
		m_liveFrames = frames;
	if (ended)
		m_liveEnded = TRUE;
}

Bool RecorderClass::isLiveWaiting() const
{
	return m_live && !m_liveEnded && m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK && TheGameLogic->isInGame()
		&& !TheGameLogic->isInShellGame() && TheGameLogic->getFrame() >= m_liveFrames;
}

Bool RecorderClass::isLiveCatchingUp() const
{
	// two seconds behind at 30 frames per second
	const UnsignedInt CATCH_UP_FRAMES = 60;
	return m_live && m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK && TheGameLogic->isInGame()
		&& !TheGameLogic->isInShellGame() && TheGameLogic->getFrame() + CATCH_UP_FRAMES < m_liveFrames;
}

AsciiString RecorderClass::getRecordingPath()
{
	if (m_mode != RecorderModeType::RECORDERMODETYPE_RECORD || m_file == nullptr || m_fileName.isEmpty())
		return AsciiString::TheEmptyString;
	AsciiString path = getReplayDir();
	path.concat(m_fileName);
	return path;
}

/**
 * Stop the currently running playback. This is probably due either to the user exiting out of the playback or
 * reaching the end of the playback file.
 */
void RecorderClass::stopPlayback() {
	m_live = FALSE;
	m_liveFrameDue = FALSE;
	if (m_file != nullptr) {
		fclose(m_file);
		m_file = nullptr;
	}
	m_fileName.clear();
	// Don't clear the game data if the replay is over - let things continue
//#ifdef DEBUG_CRC
	if (!m_doingAnalysis)
	{
		// In runner mode do not clean up by message: MSG_CLEAR_GAME_DATA would be handled in the middle of
		// the next logic tick, and the rest of that tick would run on the cleared game and leak
		// partition/iterator blocks. Instead the recorder notes the end of file and GameEngine::execute
		// cleans up after the tick, as with -maxFrames.
		if (TheGlobalData->m_runnerMode)
			m_playbackFinished = TRUE;
		else
			TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
	}
//#endif
}

/**
 * Update function for recording a game. Basically all the pertinant logic commands for this frame are written out
 * to a file.
 */
void RecorderClass::updateRecord() 
{
	Bool needFlush = FALSE;
	static Int lastFrame = -1;
	GameMessage *msg = TheCommandList->getFirstMessage();
	while (msg != nullptr) {
		if (msg->getType() == GameMessage::MSG_NEW_GAME &&
			 msg->getArgument(0)->integer != GAME_SHELL && 
			 msg->getArgument(0)->integer != GAME_SINGLE_PLAYER && // Due to the massive amount of scripts that use <local player> in GC and single player, replays have been cut for them.
			 msg->getArgument(0)->integer != GAME_NONE) 
		{
			m_originalGameMode = msg->getArgument(0)->integer;
			DEBUG_LOG(("RecorderClass::updateRecord() - original game is mode %d\n", m_originalGameMode));
			lastFrame = 0;
			GameDifficulty diff = DIFFICULTY_NORMAL;
			if (msg->getArgumentCount() >= 2)
				diff = static_cast<GameDifficulty>(msg->getArgument(1)->integer);
			Int rankPoints = 0;
			if (msg->getArgumentCount() >= 3)
				rankPoints = msg->getArgument(2)->integer;
			Int maxFPS = 0;
			if (msg->getArgumentCount() >= 4)
				maxFPS = msg->getArgument(3)->integer;

			startRecording(diff, m_originalGameMode, rankPoints, maxFPS);
		} else if (msg->getType() == GameMessage::MSG_CLEAR_GAME_DATA) {
			if (m_file != nullptr) {
				lastFrame = -1;
				writeToFile(msg);
				stopRecording();
			}
			m_fileName.clear();
		} else {
			if (m_file != nullptr) {
				if ((msg->getType() > GameMessage::MSG_BEGIN_NETWORK_MESSAGES) &&
						(msg->getType() < GameMessage::MSG_END_NETWORK_MESSAGES)) {
					// Only write the important messages to the file.
					writeToFile(msg);
					needFlush = TRUE;
				}
			}
		}
		msg = msg->next();
	}

	if (needFlush) {
		fflush(m_file);
	}
}

/**
 * Start a new file for recording. This will always overwrite the "LastReplay.rep" file with the new one.
 * So don't call this unless you really mean it.
 */
void RecorderClass::startRecording(GameDifficulty diff, Int originalGameMode, Int rankPoints, Int maxFPS) {
	DEBUG_ASSERTCRASH(m_file == nullptr, ("Starting to record game while game is in progress."));

	reset();

	m_mode = RecorderModeType::RECORDERMODETYPE_RECORD;

	AsciiString filepath = getReplayDir();

	// We have to make sure the replay dir exists. 
	TheFileSystem->createDirectory(filepath);

	m_fileName = getLastReplayFileName();
	m_fileName.concat(getReplayExtention());
	filepath.concat(m_fileName);
	m_file = ::Engine::openNarrowFile(filepath.str(), "wb");
	if (m_file == nullptr) {
		DEBUG_ASSERTCRASH(m_file != nullptr, ("Failed to create replay file"));
		return;
	}
	fprintf(m_file, "GENREP");

	//
	// save space for stats to be filled in.
	//
	// **** if this changes, change the LAN code above ****
	//
	time_t t = 0;
	fwrite(&t, sizeof(time_t), 1, m_file);	// reserve space for start time
	fwrite(&t, sizeof(time_t), 1, m_file);	// reserve space for end time

	UnsignedInt frames = 0;
	fwrite(&frames, sizeof(UnsignedInt), 1, m_file);	// reserve space for duration in frames

	Bool b = FALSE;
	fwrite(&b, sizeof(Bool), 1, m_file);	// reserve space for flag (true if we desync)
	fwrite(&b, sizeof(Bool), 1, m_file);	// reserve space for flag (true if we quit early)
	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		fwrite(&b, sizeof(Bool), 1, m_file);	// reserve space for flag (true if player i disconnects)
	}

	// Print out the name of the replay.
	UnicodeString replayName;
	replayName = TheGameText->fetch("GUI:LastReplay");
	Engine::Utf16::writeZeroTerminated(m_file, replayName.str(), static_cast<size_t>(replayName.getLength()));

	// Date and Time
	SYSTEMTIME systemTime;
	GetLocalTime( &systemTime );
	writeSystemTime(m_file, systemTime);

	// write out version info
	UnicodeString versionString = TheVersion->getUnicodeVersion();
	UnicodeString versionTimeString = TheVersion->getUnicodeBuildTime();
	UnsignedInt versionNumber = TheVersion->getVersionNumber();
	Engine::Utf16::writeZeroTerminated(m_file, versionString.str(), static_cast<size_t>(versionString.getLength()));
	Engine::Utf16::writeZeroTerminated(m_file, versionTimeString.str(), static_cast<size_t>(versionTimeString.getLength()));
	fwrite(&versionNumber, sizeof(UnsignedInt), 1, m_file);
	fwrite(&(TheGlobalData->m_exeCRC), sizeof(UnsignedInt), 1, m_file);
	fwrite(&(TheGlobalData->m_iniCRC), sizeof(UnsignedInt), 1, m_file);

	// Number of players
	/*
	Int numPlayers = ThePlayerList->getPlayerCount();
	fwrite(&numPlayers, sizeof(numPlayers), 1, m_file);
	*/

	// Write the slot list.
	AsciiString theSlotList;
	Int localIndex = -1;
	if (TheNetwork)
	{
		if (TheLobby)
		{
			GameInfo *game = TheLobby->GetMyGame();
			DEBUG_ASSERTCRASH(game, ("Starting a LAN game with no LANGameInfo object!"));
			theSlotList = GameInfoToAsciiString(game);

			for (Int i=0; i<MAX_SLOTS; ++i)
			{
				if (game->getLocalIP() == game->getSlot(i)->getIP())
				{
					localIndex = i;
					break;
				}
			}
		}
		else
		{
			// Online (GameSpy) games are not supported.
		}
	}
	else
	{
    if(TheSkirmishGameInfo)
    {
			// The seed the logic really starts with: "restart" begins with another one than the menu chose.
			TheSkirmishGameInfo->setSeed(GetGameLogicRandomSeed());
			TheSkirmishGameInfo->setCRCInterval(REPLAY_CRC_INTERVAL);
      theSlotList = GameInfoToAsciiString(TheSkirmishGameInfo);
      DEBUG_LOG(("GameInfo String: %s\n",theSlotList.str()));
			localIndex = 0;
    }
    else
    {
		  // single player.  format the generic (empty) slotlist
			m_gameInfo.setSeed(GetGameLogicRandomSeed());
			m_gameInfo.setCRCInterval(REPLAY_CRC_INTERVAL);
		  theSlotList = GameInfoToAsciiString(&m_gameInfo);
    }
	}
	logGameStart(theSlotList);
	DEBUG_LOG(("RecorderClass::startRecording - theSlotList = %s\n", theSlotList.str()));

	// write slot list (starting spots, color, alliances, etc
	fwrite(theSlotList.str(), theSlotList.getLength() + 1, 1, m_file);
	fprintf(m_file, "%d", localIndex);
	fputc(0, m_file);

	/*
	/// @todo fix this to use starting spots and player alliances when those are put in the game.
	for (Int i = 0; i < numPlayers; ++i) {
		Player *player = ThePlayerList->getNthPlayer(i);
		if (player == NULL) {
			continue;
		}
		UnicodeString name = player->getPlayerDisplayName();
		fwprintf(m_file, L"%s", name.str());
		fputwc(0, m_file);
		UnicodeString faction = player->getFaction()->getFactionDisplayName();
		fwprintf(m_file, L"%s", faction.str());
		fputwc(0, m_file);
		Int color = player->getColor()->getAsInt();
		fwrite(&color, sizeof(color), 1, m_file);
		Int team = 0;
		Int startingSpot = 0;
		fwrite(&startingSpot, sizeof(Int), 1, m_file);
		fwrite(&team, sizeof(Int), 1, m_file);
	}
	*/

	// Write the game difficulty.
	fwrite(&diff, sizeof(Int), 1, m_file);

	// Write original game mode
	fwrite(&originalGameMode, sizeof(originalGameMode), 1, m_file);

	// Write rank points to add at game start
	fwrite(&rankPoints, sizeof(rankPoints), 1, m_file);

	// Write maxFPS chosen
	fwrite(&maxFPS, sizeof(maxFPS), 1, m_file);

	DEBUG_LOG(("RecorderClass::startRecording() - diff=%d, mode=%d, FPS=%d\n", diff, originalGameMode, maxFPS));

	/*
	// Write the map name.
	fprintf(m_file, "%s", (TheGlobalData->m_mapName).str());
	fputc(0, m_file);
	*/

	/// @todo Need to write game options when there are some to be written.
}

/**
 * This will stop the current recording session and close the file. This should always be called at the end of
 * every game.
 */
void RecorderClass::stopRecording() {
	logGameEnd();
	if (TheNetwork)
	{
		//if (TheLobby)
		{
			if (m_wasDesync)
				cleanUpReplayFile();
			m_wasDesync = FALSE;
		}
	}
	if (m_file != nullptr) {
		fclose(m_file);
		m_file = nullptr;
	}
	// The desync report keeps the replay; the next game would overwrite it.
	const AsciiString desyncReport = GetDesyncReportBase();
	if (desyncReport.isNotEmpty() && m_fileName.isNotEmpty())
	{
		AsciiString source;
		source.format("%s%s", getReplayDir().str(), m_fileName.str());
		AsciiString target;
		target.format("%s.rep", desyncReport.str());
		::Engine::UserDataFiles::copyFile(::Engine::pathFromNarrow(source.str()), ::Engine::pathFromNarrow(target.str()), true);
	}
	ClearDesyncReport();
	m_fileName.clear();
}

/**
 * Write this game message to the record file. This also writes the game message's execution frame.
 */
void RecorderClass::writeToFile(GameMessage * msg) {
	// Write the frame number for this command.
	UnsignedInt frame = TheGameLogic->getFrame();
	fwrite(&frame, sizeof(frame), 1, m_file);

	// Write the command type
	GameMessage::Type type = msg->getType();
	fwrite(&type, sizeof(type), 1, m_file);

	// Write the player index
	Int playerIndex = msg->getPlayerIndex();
	fwrite(&playerIndex, sizeof(playerIndex), 1, m_file);

#ifdef DEBUG_LOGGING
	AsciiString commandName = msg->getCommandAsAsciiString();
	if (type < GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type > GameMessage::MSG_END_NETWORK_MESSAGES)
	{
		commandName.concat(" (Non-Network message!)");
	}
	else if (type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)
	{
		AsciiString tmp;
		tmp.format(" (CRC 0x%8.8X)", msg->getArgument(0)->integer);
		commandName.concat(tmp);
	}

	//DEBUG_LOG(("RecorderClass::writeToFile - Adding %s command from player %d to TheCommandList on frame %d\n",
		//commandName.str(), msg->getPlayerIndex(), TheGameLogic->getFrame()));
#endif // DEBUG_LOGGING

	GameMessageParser *parser = newInstance(GameMessageParser)(msg);
	UnsignedByte numTypes = static_cast<UnsignedByte>(parser->getNumTypes());
	fwrite(&numTypes, sizeof(numTypes), 1, m_file);

	GameMessageParserArgumentType *argType = parser->getFirstArgumentType();
	while (argType != nullptr) {
		UnsignedByte type3 = static_cast<UnsignedByte>(argType->getType());
		fwrite(&type3, sizeof(type3), 1, m_file);

		UnsignedByte argTypeCount = static_cast<UnsignedByte>(argType->getArgCount());
		fwrite(&argTypeCount, sizeof(argTypeCount), 1, m_file);

		argType = argType->getNext();
	}

//	UnsignedByte lasttype = (UnsignedByte)ARGUMENTDATATYPE_UNKNOWN;
	Int numArgs = msg->getArgumentCount();
	for (Int i = 0; i < numArgs; ++i) {
//		UnsignedByte type = (UnsignedByte)(msg->getArgumentDataType(i));
//		if (lasttype != type) {
//			fwrite(&type, sizeof(type), 1, m_file);
//			lasttype = type;
//		}
		writeArgument(msg->getArgumentDataType(i), *(msg->getArgument(i)));
	}

	deleteInstanceOf(parser);
	parser = nullptr;

	fflush(m_file); ///< @todo should this be in the final release?
}

void RecorderClass::writeArgument(GameMessageArgumentDataType type, const GameMessageArgumentType arg) {
	if (type == ARGUMENTDATATYPE_INTEGER) {
		fwrite(&(arg.integer), sizeof(arg.integer), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_REAL) {
		fwrite(&(arg.real), sizeof(arg.real), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_BOOLEAN) {
		fwrite(&(arg.boolean), sizeof(arg.boolean), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_OBJECTID) {
		fwrite(&(arg.objectID), sizeof(arg.objectID), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_DRAWABLEID) {
		fwrite(&(arg.drawableID), sizeof(arg.drawableID), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_TEAMID) {
		fwrite(&(arg.teamID), sizeof(arg.teamID), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_LOCATION) {
		fwrite(&(arg.location), sizeof(arg.location), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_PIXEL) {
		fwrite(&(arg.pixel), sizeof(arg.pixel), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_PIXELREGION) {
		fwrite(&(arg.pixelRegion), sizeof(arg.pixelRegion), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_TIMESTAMP) {
		fwrite(&(arg.timestamp), sizeof(arg.timestamp), 1, m_file);
	} else if (type == ARGUMENTDATATYPE_WIDECHAR) {
		// one UTF-16 code unit
		const UnsignedShort unit = static_cast<UnsignedShort>(arg.wChar);
		fwrite(&unit, sizeof(unit), 1, m_file);
	}
}

Bool RecorderClass::readHeaderFields(FILE *file, ReplayHeader &header)
{
	char genrep[7];
	if (fread(&genrep, sizeof(char), 6, file) != 6) {
		return FALSE;
	}
	genrep[6] = 0;
	if (strncmp(genrep, "GENREP", 6)) {
		return FALSE;
	}

	// read in some stats
	fread(&header.startTime, sizeof(time_t), 1, file);
	fread(&header.endTime, sizeof(time_t), 1, file);

	fread(&header.frameDuration, sizeof(UnsignedInt), 1, file);

	fread(&header.desyncGame, sizeof(Bool), 1, file);
	fread(&header.quitEarly, sizeof(Bool), 1, file);
	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		fread(&(header.playerDiscons[i]), sizeof(Bool), 1, file);
	}

	// Read the Replay Name.  We don't actually do anything with it.  Oh well.
	header.replayName = readUnicodeString(file);

	// Read the date and time.  We don't really do anything with this either. Oh well.
	readSystemTime(file, header.timeVal);

	// Read in the Version info
	header.versionString = readUnicodeString(file);
	header.versionTimeString = readUnicodeString(file);
	fread(&header.versionNumber, sizeof(UnsignedInt), 1, file);
	fread(&header.exeCRC, sizeof(UnsignedInt), 1, file);
	fread(&header.iniCRC, sizeof(UnsignedInt), 1, file);

	header.gameOptions = readAsciiString(file);
	AsciiString playerIndex = readAsciiString(file);
	header.localPlayerIndex = atoi(playerIndex.str());
	return !feof(file) && !ferror(file);
}

Bool RecorderClass::readHeaderFrom(FILE *file, ReplayHeader &header)
{
	if (file == nullptr || !readHeaderFields(file, header)) {
		return FALSE;
	}
	// difficulty, original game mode, rank points and frame rate (playbackFile)
	Int rest[4];
	return fread(rest, sizeof(Int), 4, file) == 4;
}

/**
 * Read in a replay header, for (1) populating a replay listbox or (2) starting playback.  In
 * case (2), set FILE *m_file.
 */
Bool RecorderClass::readReplayHeader(ReplayHeader& header)
{
	AsciiString filepath;
	// Open absolute paths (-replay D:\...\x.rep) directly; anything else is relative to the replay folder.
	Bool absolute = header.filename.getLength() > 1 && (header.filename.str()[1] == ':' || header.filename.startsWith("\\\\"));
#ifndef _WIN32
	absolute = absolute || header.filename.startsWith("/");
#endif
	if (absolute)
		filepath = header.filename;
	else
	{
		filepath = getReplayDir();
		filepath.concat(header.filename.str());
	}
	m_file = ::Engine::openNarrowFile(filepath.str(), "rb");
	if (header.forPlayback)
	{
		AsciiString line;
		line.format("REPLAY open %s: %s", filepath.str(), m_file ? "ok" : "FAILED");
		GameEngine_RunnerLog(line.str());
	}
	if (m_file == nullptr)
	{
		DEBUG_LOG(("Can't open %s (%s)\n", filepath.str(), header.filename.str()));
		return FALSE;
	}

	if (!readHeaderFields(m_file, header)) {
		DEBUG_LOG(("RecorderClass::readReplayHeader - replay file did not have GENREP at the start.\n"));
		fclose(m_file);
		m_file = nullptr;
		return FALSE;
	}

	m_gameInfo.reset();
	m_gameInfo.enterGame();
	DEBUG_LOG(("RecorderClass::readReplayHeader - GameInfo = %s\n", header.gameOptions.str()));
	if (!ParseAsciiStringToGameInfo(&m_gameInfo, header.gameOptions))
	{
		DEBUG_LOG(("RecorderClass::readReplayHeader - replay file did not have a valid GameInfo string.\n"));
		fclose(m_file);
		m_file = nullptr;
		return FALSE;
	}
	m_gameInfo.startGame(0);

	if (header.localPlayerIndex < -1 || header.localPlayerIndex >= MAX_SLOTS)
	{
		DEBUG_LOG(("RecorderClass::readReplayHeader - invalid local slot number.\n"));
		m_gameInfo.endGame();
		m_gameInfo.reset();
		fclose(m_file);
		m_file = nullptr;
		return FALSE;
	}
	if (header.localPlayerIndex >= 0)
	{
		Int localIP = m_gameInfo.getSlot(header.localPlayerIndex)->getIP();
		m_gameInfo.setLocalIP(localIP);
	}

	if (!header.forPlayback)
	{
		m_gameInfo.endGame();
		m_gameInfo.reset();
		fclose(m_file);
		m_file = nullptr;
	}
	return TRUE;
}

#if defined _DEBUG
Bool RecorderClass::analyzeReplay( AsciiString filename )
{
	m_doingAnalysis = TRUE;
	return playbackFile(filename);
}

Bool RecorderClass::isAnalysisInProgress( void )
{
	return m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK && m_nextFrame != -1;
}
#endif

AsciiString RecorderClass::getCurrentReplayFilename( void )
{
	if (m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK)
	{
		return m_currentReplayFilename;
	}
	return AsciiString::TheEmptyString;
}

class CRCInfo
{
public:
	CRCInfo();
	void addCRC(UnsignedInt val, UnsignedInt frame) { m_queue.addComputed(val, frame); }
	/// FALSE on a mismatch; expected is then the recomputed CRC.
	Bool checkRecorded(UnsignedInt val, UnsignedInt &expected) { return m_queue.checkRecorded(val, expected) ? TRUE : FALSE; }

	void setLocalPlayer(UnsignedInt index) { m_localPlayer = index; }
	UnsignedInt getLocalPlayer(void) { return m_localPlayer; }

	void setSawCRCMismatch(void) { m_sawCRCMismatch = TRUE; }
	Bool sawCRCMismatch(void) { return m_sawCRCMismatch; }

protected:

	Bool m_sawCRCMismatch;
	// The recomputed CRCs with their frame; it also finds the pregame CRCs a network game never recorded.
	Engine::ReplayCrcQueue m_queue;
	UnsignedInt m_localPlayer;
};

CRCInfo::CRCInfo()
{
	m_localPlayer = ~0u;
	m_sawCRCMismatch = FALSE;
}

/**
 * Destructor. Defined after CRCInfo so that delete calls its destructor.
 */
RecorderClass::~RecorderClass() {
	// m_crcInfo is created on playback.
	m_crcInfo.reset();
	m_crcInfo = nullptr;
}

void RecorderClass::handleCRCMessage(UnsignedInt newCRC, Int playerIndex, Bool fromPlayback)
{
	if (fromPlayback)
	{
		//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Adding CRC of %X from %d to m_crcInfo\n", newCRC, playerIndex));
		m_crcInfo->addCRC(newCRC, TheGameLogic->getFrame());
		return;
	}

	Int localPlayerIndex = m_crcInfo->getLocalPlayer();
	Bool samePlayer = FALSE;
	AsciiString playerName;
	playerName.format("player%d", localPlayerIndex);
	const Player *p = ThePlayerList->getNthPlayer(playerIndex);
	if (!p || (p->getPlayerNameKey() == NAMEKEY(playerName)))
		samePlayer = TRUE;
	// With a computer player in the recorder's slot the recorder has no player of its own and records as the observer.
	else if (p->getPlayerNameKey() == NAMEKEY("ReplayObserver"))
	{
		const Player *slotPlayer = ThePlayerList->findPlayerWithNameKey(NAMEKEY(playerName));
		samePlayer = slotPlayer == nullptr || slotPlayer->getPlayerType() != PLAYER_HUMAN;
	}
	if (samePlayer || (localPlayerIndex < 0))
	{
		UnsignedInt playbackCRC = 0;
		const Bool same = m_crcInfo->checkRecorded(newCRC, playbackCRC);
		//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Comparing CRCs of %8.8X/%8.8X from %d\n", newCRC, playbackCRC, playerIndex));
		if (TheGameLogic->getFrame() > 0 && !same && !m_crcInfo->sawCRCMismatch())
		{
			m_crcInfo->setSawCRCMismatch();

			//Kris: Patch 1.01 November 10, 2003 (integrated changes from Matt Campbell)
			// Since we don't seem to have any *visible* desyncs when replaying games, but get this warning
			// virtually every replay, the assumption is our CRC checking is faulty.  Since we're at the
			// tail end of patch season, let's just disable the message, and hope the users believe the
			// problem is fixed. -MDC 3/20/2003
			//TheInGameUI->message("GUI:CRCMismatch");
			// Runner runs report the desync through the exit code and the runner log.
			{
				char line[96];
				WWFormat::Into(line, "DESYNC frame {:d} replay {:08X} now {:08X}", TheGameLogic->getFrame(), playbackCRC, newCRC);
				GameEngine_RunnerLog(line);
				TheGameExitCode = GAME_EXIT_DESYNC;

				// Write a state report once, at the first desync, so the difference can be narrowed down
				// to subsystem and object instead of comparing the whole game by hand.
				static Bool s_wroteDesyncReport = FALSE;
				if (!s_wroteDesyncReport)
				{
					s_wroteDesyncReport = TRUE;
					char reportPath[64];
					WWFormat::Into(reportPath, "DesyncReport-{:d}.txt", TheGameLogic->getFrame());
					TheGameLogic->writeDesyncReport(reportPath);
					GameEngine_RunnerLog(reportPath);
				}
			}
			DEBUG_CRASH(("Replay has gone out of sync!  All bets are off!\nOld:%8.8X New:%8.8X\nFrame:%d",
				playbackCRC, newCRC, TheGameLogic->getFrame()));
		}
		return;
	}

	//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Skipping CRC of %8.8X from %d (our index is %d)\n", newCRC, playerIndex, localPlayerIndex));
}

/**
 * Return true if this version of the file is the same as our version of the game
 */
Bool RecorderClass::testVersionPlayback(AsciiString filename)
{

	ReplayHeader header;
	header.forPlayback = FALSE;	// only looked at: the file must not stay open
	header.filename = filename;
	Bool success = readReplayHeader( header );
	if (!success)
	{
		return FALSE;
	}
	// The program checksum covers the logic version; another build with the same logic plays the replay alike.
	Bool exeDifferent = header.exeCRC != TheGlobalData->m_exeCRC;
	Bool iniDifferent = header.iniCRC != TheGlobalData->m_iniCRC;

	if(exeDifferent || iniDifferent)
	{
		return TRUE;
	}
	return FALSE;

}

// The value of the MD key in a game options string (empty without one).
static AsciiString modTagOfOptions(const AsciiString &options)
{
	const char *text = options.str();
	for (const char *key = text; key != nullptr && *key != 0; )
	{
		if (strncmp(key, "MD=", 3) == 0)
		{
			const char *end = strchr(key, ';');
			const std::string tag = end != nullptr ? std::string(key + 3, end) : std::string(key + 3);
			return AsciiString(tag.c_str());
		}
		key = strchr(key, ';');
		if (key != nullptr)
			++key;
	}
	return AsciiString::TheEmptyString;
}

Bool RecorderClass::replayModTag(AsciiString filename, AsciiString &tag)
{
	ReplayHeader header;
	header.forPlayback = FALSE;
	header.filename = filename;
	if (!readReplayHeader(header))
		return FALSE;
	tag = modTagOfOptions(header.gameOptions);
	return TRUE;
}

/**
 * Start playback of the file. Return true or false depending on if the file is
 * a valid replay file or not.
 */
Bool RecorderClass::playbackFile(AsciiString filename) 
{
	if (!m_doingAnalysis)
	{
		if (TheGameLogic->isInGame())
		{
			TheGameLogic->clearGameData();
		}
	}

	m_mode = RecorderModeType::RECORDERMODETYPE_PLAYBACK;
	m_playbackFinished = FALSE;

	ReplayHeader header;
	header.forPlayback = TRUE;
	header.filename = filename;
	Bool success = readReplayHeader( header );
	if (!success)
	{
		return FALSE;
	}
	{
		const AsciiString replayMods = modTagOfOptions(header.gameOptions);
		const AsciiString &loadedMods = TheArchiveFileSystem ? TheArchiveFileSystem->getModTag() : AsciiString::TheEmptyString;
		if (!::Engine::sameModTags(replayMods.str(), loadedMods.str()))
		{
			char line[512];
			WWFormat::Into(line, "REPLAY mods {} loaded {}", replayMods.isEmpty() ? "-" : replayMods.str(),
				loadedMods.isEmpty() ? "-" : loadedMods.str());
			line[sizeof(line) - 1] = 0;
			GameEngine_RunnerLog(line);
			DEBUG_LOG(("%s\n", line));
		}
	}
#ifdef DEBUG_LOGGING

	Bool versionStringDiff = header.versionString != TheVersion->getUnicodeVersion();
	Bool versionTimeStringDiff = header.versionTimeString != TheVersion->getUnicodeBuildTime();
	Bool versionNumberDiff = header.versionNumber != TheVersion->getVersionNumber();
	Bool exeCRCDiff = header.exeCRC != TheGlobalData->m_exeCRC;
	Bool exeDifferent = exeCRCDiff;	// version and build time are listed with it, but alone they do not matter
	Bool iniDifferent = header.iniCRC != TheGlobalData->m_iniCRC;

	AsciiString debugString;
	AsciiString tempStr;
	if (exeDifferent)
	{
		debugString = "EXE is different:\n";
		if (versionStringDiff)
		{
			tempStr.format("   Version [%ls] vs [%ls]\n", TheVersion->getUnicodeVersion().str(), header.versionString.str());
			debugString.concat(tempStr);
		}
		if (versionTimeStringDiff)
		{
			tempStr.format("   Build Time [%ls] vs [%ls]\n", TheVersion->getUnicodeBuildTime().str(), header.versionTimeString.str());
			debugString.concat(tempStr);
		}
		if (versionNumberDiff)
		{
			tempStr.format("   Version Number %8.8X vs %8.8X\n", TheVersion->getVersionNumber(), header.versionNumber);
			debugString.concat(tempStr);
		}
		if (exeCRCDiff)
		{
			tempStr.format("   CRC %8.8X vs %8.8X\n", TheGlobalData->m_exeCRC, header.exeCRC);
			debugString.concat(tempStr);
		}
	}
	if (iniDifferent)
	{
		debugString.concat("INIs are different:\n");
		tempStr.format("   CRC %8.8X vs %8.8X\n", TheGlobalData->m_iniCRC, header.iniCRC);
		debugString.concat(tempStr);
	}
	DEBUG_ASSERTCRASH(!exeDifferent && !iniDifferent, ("%s", debugString.str()));
#endif

	TheWritableGlobalData->m_pendingFile = m_gameInfo.getMap();

#ifdef DEBUG_LOGGING
	if (header.localPlayerIndex >= 0)
	{
		DEBUG_LOG(("Local player is %ls (slot %d, IP %8.8X)\n",
			m_gameInfo.getSlot(header.localPlayerIndex)->getName().str(), header.localPlayerIndex, m_gameInfo.getSlot(header.localPlayerIndex)->getIP()));
	}
#endif

	m_crcInfo.reset();	// free the one from a previous playback
	m_crcInfo = std::make_unique<CRCInfo>();
	m_crcInfo->setLocalPlayer(header.localPlayerIndex);
	REPLAY_CRC_INTERVAL = m_gameInfo.getCRCInterval();
	DEBUG_LOG(("Player index is %d, replay CRC interval is %d\n", m_crcInfo->getLocalPlayer(), REPLAY_CRC_INTERVAL));

	Int difficulty = 0;
	fread(&difficulty, sizeof(difficulty), 1, m_file);

	fread(&m_originalGameMode, sizeof(m_originalGameMode), 1, m_file);

	Int rankPoints = 0;
	fread(&rankPoints, sizeof(rankPoints), 1, m_file);
	
	Int maxFPS = 0;
	fread(&maxFPS, sizeof(maxFPS), 1, m_file);

	DEBUG_LOG(("RecorderClass::playbackFile() - original game was mode %d\n", m_originalGameMode));

	readNextFrame();

	// send a message to the logic for a new game
	if (!m_doingAnalysis)
	{
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_REPLAY);
		msg->appendIntegerArgument(difficulty);
		msg->appendIntegerArgument(rankPoints);
		if( maxFPS != 0 )
			msg->appendIntegerArgument(maxFPS);
		//InitGameLogicRandom( m_gameInfo.getSeed());
		InitRandom( m_gameInfo.getSeed() );
	}

	m_currentReplayFilename = filename;
	return TRUE;
}

/**
 * Read a unicode string from the current file position. The string is assumed to be 0-terminated.
 */
UnicodeString RecorderClass::readUnicodeString(FILE *file) {
	// 0-terminated UTF-16 in the file; longer strings are cut to 1023 code units
	const std::wstring text = Engine::Utf16::readZeroTerminated(file, 1023);
	UnicodeString retval(text.c_str());
	return retval;
}

/**
 * Read an ascii string from the current file position. The string is assumed to be 0-terminated.
 */
AsciiString RecorderClass::readAsciiString(FILE *file) {
	// 0-terminated in the file; longer strings are cut to the buffer
	char str[1024];
	Int index = 0;
	for (;;) {
		Int c = fgetc(file);
		if (c == EOF || c == 0)
			break;
		if (index < 1023)
			str[index++] = static_cast<char>(c);
	}
	str[index] = '\0';

	AsciiString retval(str);
	return retval;
}

/**
 * Read the frame number for the next command in the playback file. If the end of the file is reached, the playback
 * is stopped and the next frame is said to be -1.
 */
void RecorderClass::readNextFrame() {
	const long position = m_live ? ftell(m_file) : 0;
	Int retcode = static_cast<Int>(fread(&m_nextFrame, sizeof(m_nextFrame), 1, m_file));
	if (retcode != 1 && m_live && !m_liveEnded && position >= 0) {
		// live: the next command has not arrived yet; read again from here later
		clearerr(m_file);
		fseek(m_file, position, SEEK_SET);
		m_nextFrame = static_cast<UnsignedInt>(-1);
		m_liveFrameDue = TRUE;
		return;
	}
	if (retcode != 1) {
		DEBUG_LOG(("RecorderClass::readNextFrame - fread failed on frame %d\n", TheGameLogic->getFrame()));
		m_nextFrame = static_cast<UnsignedInt>(-1);
		stopPlayback();
	}
}

/**
 * This reads the next command from the replay file and appends it to TheCommandList.
 */
void RecorderClass::appendNextCommand() {
	// don't debug log this if we're debugging sync errors, as it will cause diff problems between a game and it's replay...
	Bool logCommand = TRUE;
#ifdef DEBUG_CRC
	if (!m_doingAnalysis)
		logCommand = FALSE;
#endif
	Bool ok = TRUE;
	GameMessage *msg = readCommandFrom(m_file, ok, logCommand && m_doingAnalysis);
	if (!ok) {
		DEBUG_LOG(("RecorderClass::appendNextCommand - fread failed on frame %d\n", m_nextFrame));
	}
	if (msg == nullptr) {
		return;
	}
#ifdef DEBUG_LOGGING
	if (logCommand)
	{
		DEBUG_LOG(("RecorderClass::appendNextCommand - Adding %s command from player %d to TheCommandList on frame %d\n",
			msg->getCommandAsAsciiString().str(), (msg->getType() == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)?0:msg->getPlayerIndex(), m_nextFrame));
	}
#endif
	if (m_doingAnalysis)
		deleteInstanceOf(msg);
	else
		TheCommandList->appendMessage(msg);
}

GameMessage *RecorderClass::readCommandFrom(FILE *file, Bool &ok, Bool logIt) {
	ok = FALSE;
	GameMessage::Type type;
	if (fread(&type, sizeof(type), 1, file) != 1) {
		return nullptr;
	}

	// The recorder writes commands of the network range and the MSG_CLEAR_GAME_DATA that ends the
	// file; any other type (MSG_NEW_GAME, ...) from a replay is read and dropped.
	const Bool isCommand = type > GameMessage::MSG_BEGIN_NETWORK_MESSAGES && type < GameMessage::MSG_END_NETWORK_MESSAGES;
	GameMessage *msg = newInstance(GameMessage)(type);

	Int playerIndex = -1;
	Bool complete = fread(&playerIndex, sizeof(playerIndex), 1, file) == 1;
	msg->friend_setPlayerIndex(playerIndex);

	UnsignedByte numTypes = 0;
	Int totalArgs = 0;
	complete = complete && fread(&numTypes, sizeof(numTypes), 1, file) == 1;

	GameMessageParser *parser = newInstance(GameMessageParser)();
	for (UnsignedByte i = 0; i < numTypes && complete; ++i) {
		UnsignedByte type2 = static_cast<UnsignedByte>(ARGUMENTDATATYPE_UNKNOWN);
		UnsignedByte numArgs = 0;
		complete = fread(&type2, sizeof(type2), 1, file) == 1 && fread(&numArgs, sizeof(numArgs), 1, file) == 1;
		parser->addArgType(static_cast<GameMessageArgumentDataType>(type2), numArgs);
		totalArgs += numArgs;
	}

	GameMessageParserArgumentType *parserArgType = parser->getFirstArgumentType();
	GameMessageArgumentDataType lasttype = ARGUMENTDATATYPE_UNKNOWN;
	Int argsLeftForType = 0;
	if (parserArgType != nullptr) {
		lasttype = parserArgType->getType();
		argsLeftForType = parserArgType->getArgCount();
	}
	for (Int j = 0; j < totalArgs && complete; ++j) {
		complete = readArgument(file, lasttype, msg, logIt);

		--argsLeftForType;
		if (argsLeftForType == 0) {
			DEBUG_ASSERTCRASH(parserArgType != nullptr, ("parserArgType was NULL when it shouldn't have been."));
			if (parserArgType == nullptr) {
				break;	// the message and the parser are freed below
			}

			parserArgType = parserArgType->getNext();
			// parserArgType is allowed to be NULL here, this is the case if there are no more arguments.
			if (parserArgType != nullptr) {
				argsLeftForType = parserArgType->getArgCount();
				lasttype = parserArgType->getType();
			}
		}
	}

	deleteInstanceOf(parser);
	parser = nullptr;

	ok = complete;
	if (!isCommand)
	{
		deleteInstanceOf(msg);
		msg = nullptr;
	}
	return msg;
}

Bool RecorderClass::readArgument(FILE *file, GameMessageArgumentDataType type, GameMessage *msg, Bool logIt) {
	Bool ok = TRUE;
	if (type == ARGUMENTDATATYPE_INTEGER) {
		Int theint = 0;
		ok = fread(&theint, sizeof(theint), 1, file) == 1;
		msg->appendIntegerArgument(theint);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Integer argument: %d (%8.8X)\n", theint, theint));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_REAL) {
		Real thereal = 0;
		ok = fread(&thereal, sizeof(thereal), 1, file) == 1;
		msg->appendRealArgument(thereal);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Real argument: %g (%8.8X)\n", thereal, *(int *)&thereal));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_BOOLEAN) {
		UnsignedByte value = 0;	// a Bool holding anything but 0 and 1 is undefined
		ok = fread(&value, sizeof(value), 1, file) == 1;
		const Bool thebool = value != 0;
		msg->appendBooleanArgument(thebool);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Bool argument: %d\n", thebool));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_OBJECTID) {
		ObjectID theid = INVALID_ID;
		ok = fread(&theid, sizeof(theid), 1, file) == 1;
		msg->appendObjectIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Object ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_DRAWABLEID) {
		DrawableID theid = INVALID_DRAWABLE_ID;
		ok = fread(&theid, sizeof(theid), 1, file) == 1;
		msg->appendDrawableIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Drawable ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_TEAMID) {
		UnsignedInt theid = 0;
		ok = fread(&theid, sizeof(theid), 1, file) == 1;
		msg->appendTeamIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Team ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_LOCATION) {
		Coord3D loc = {};
		ok = fread(&loc, sizeof(loc), 1, file) == 1;
		msg->appendLocationArgument(loc);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Coord3D argument: %g %g %g (%8.8X %8.8X %8.8X)\n", loc.x, loc.y, loc.z,
				*(int *)&loc.x, *(int *)&loc.y, *(int *)&loc.z));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_PIXEL) {
		ICoord2D pixel = {};
		ok = fread(&pixel, sizeof(pixel), 1, file) == 1;
		msg->appendPixelArgument(pixel);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Pixel argument: %d,%d\n", pixel.x, pixel.y));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_PIXELREGION) {
		IRegion2D reg = {};
		ok = fread(&reg, sizeof(reg), 1, file) == 1;
		msg->appendPixelRegionArgument(reg);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Pixel Region argument: %d,%d -> %d,%d\n", reg.lo.x, reg.lo.y, reg.hi.x, reg.hi.y));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_TIMESTAMP) {  // Not to be confused with Terrance Stamp... Kneel before Zod!!!
		UnsignedInt stamp = 0;
		ok = fread(&stamp, sizeof(stamp), 1, file) == 1;
		msg->appendTimestampArgument(stamp);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("Timestamp argument: %d\n", stamp));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_WIDECHAR) {
		UnsignedShort unit = 0;
		ok = fread(&unit, sizeof(unit), 1, file) == 1;
		const WideChar theid = static_cast<WideChar>(unit);
		msg->appendWideCharArgument(theid);
#ifdef DEBUG_LOGGING
		if (logIt)
		{
			DEBUG_LOG(("WideChar argument: %d (%lc)\n", theid, static_cast<wint_t>(theid)));
		}
#endif
	}
	return ok;
}

/**
 * This needs to be called for every frame during playback. Basically it prevents the user from inserting.
 */
void RecorderClass::cullBadCommands() {
	if (m_doingAnalysis)
		return;

	GameMessage *msg = TheCommandList->getFirstMessage();
	GameMessage *next = nullptr;

	while (msg != nullptr) {
		next = msg->next();
		if ((msg->getType() > GameMessage::MSG_BEGIN_NETWORK_MESSAGES) &&
				(msg->getType() < GameMessage::MSG_END_NETWORK_MESSAGES) &&
				(msg->getType() != GameMessage::MSG_LOGIC_CRC)) {

			deleteInstanceOf(msg);
		}

		msg = next;
	}
}

/**
 * returns the directory that holds the replay files.
 */
AsciiString RecorderClass::getReplayDir() 
{
	const char* replayDir = "Replays\\";

	AsciiString tmp = TheGlobalData->getPath_UserData();
	tmp.concat(replayDir);
	return tmp;
}

/**
 * returns the file extention for the replay files.
 */
AsciiString RecorderClass::getReplayExtention() {
	return AsciiString(replayExtention);
}

/**
 * returns the file name used for the replay file that is recorded to.
 */
AsciiString RecorderClass::getLastReplayFileName() 
{
#if defined(_DEBUG)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		GameInfo *game = nullptr;
		if (TheLobby)
			game = TheLobby->GetMyGame();
		// Online (GameSpy) games are not supported:
		//   else if (TheGameSpyInfo) game = TheGameSpyGame;
		if (game)
		{
			AsciiString players;
			AsciiString full;
			AsciiString fullPlusNum;
			AsciiString mapName = game->getMap();
			const char *fname = mapName.reverseFind('\\');
			if (fname)
				mapName = fname+1;
			for (Int i=0; i<MAX_SLOTS; ++i)
			{
				GameSlot *slot = game->getSlot(i);
				if (slot && slot->isHuman())
				{
					AsciiString player;
					player.format("%ls_", slot->getName().str());
					players.concat(player);
				}
			}
			full.format("%s%s_%d_%d", players.str(), mapName.str(), game->getSeed(), game->getLocalSlotNum());
			AsciiString testString;
			testString.format("%s%s%s", getReplayDir().str(), full.str(), replayExtention);

			FILE *fp;
			fp = ::Engine::openNarrowFile(testString.str(), "rb");
			if (fp)
			{
				fclose(fp);
			}
			else
			{
				return full;
			}
			Int test = 1;
			while (test < 20)
			{
				fullPlusNum.format("%s_%d", full.str(), test);
				testString.format("%s%s%s", getReplayDir().str(), fullPlusNum.str(), replayExtention);
				fp = ::Engine::openNarrowFile(testString.str(), "rb");
				if (fp)
				{
					fclose(fp);
					++test;
				}
				else
				{
					return fullPlusNum;
				}
			}
			return fullPlusNum;
		}
	}
#endif
	// With -recordReplay (runner, tools) use one file per process. Games running in parallel would
	// otherwise overwrite the shared "last replay", and the copy at the end (GameEngine::execute) would
	// have no header and could not be played back.
	if (TheGlobalData && TheGlobalData->m_recordReplayFile.isNotEmpty())
	{
		AsciiString own;
		own.format("%s_%lu", lastReplayFileName, static_cast<unsigned long>(::GetCurrentProcessId()));
		return own;
	}
	// Local instances of one LAN game (-netLocal) record at the same time, one file each.
	if (TheGlobalData && TheGlobalData->m_netLocalInstance > 0)
	{
		AsciiString own;
		own.format("%s_local%d", lastReplayFileName, TheGlobalData->m_netLocalInstance);
		return own;
	}
	return AsciiString(lastReplayFileName);
}

/**
 * return the current operating mode of TheRecorder.
 */
RecorderModeType RecorderClass::getMode() {
	return m_mode;
}

///< Show or Hide the Replay controls
void RecorderClass::initControls()
{
	NameKeyType parentReplayControlID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayControl.wnd:ParentReplayControl") );
	GameWindow *parentReplayControl = TheWindowManager->winGetWindowFromId( nullptr, parentReplayControlID );

	Bool show = (getMode() != RecorderModeType::RECORDERMODETYPE_PLAYBACK);
	if (parentReplayControl)
	{
		parentReplayControl->winHide(show);	// show the replay control window.
	}
}

///< is this a multiplayer game (record OR playback)?
Bool RecorderClass::isMultiplayer( void )
{

	if (m_mode == RecorderModeType::RECORDERMODETYPE_PLAYBACK)
	{
		GameSlot *slot;
		for (int i=0; i<MAX_SLOTS; ++i)
		{
			slot = m_gameInfo.getSlot(i);
			if (slot && slot->isOccupied())	///< slots default to closed for non-networked games
				return true;
		}
	}
	if (TheGameLogic->getGameMode()==GAME_SINGLE_PLAYER) {
		return false; // single player isn't multiplayer.
	}
	if (TheGameLogic->getGameMode()==GAME_SHELL) {
		return false; // shell isn't multiplayer.
	}
	if (TheNetwork || TheSkirmishGameInfo)
		return true;

	return false;
}

/**
 * Create a new recorder object.
 */
RecorderClass * createRecorder() {
	return NEW RecorderClass;
}
