/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlGameEngineW3D.cpp -- the two factories of SdlGameEngine that need the renderer's headers.

#include "PreRTS.h"

#include "SdlDevice/Common/SdlGameEngine.h"
#include "W3DDevice/GameClient/W3DGameClient.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"

GameClient *SdlGameEngine::createGameClient( void ) { return NEW W3DGameClient; }
ParticleSystemManager *SdlGameEngine::createParticleSystemManager( void ) { return NEW W3DParticleSystemManager; }
