/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// W3DShockWaves.h --------------------------------------------------------------------------------
//
// Pressure waves of large explosions (shockwave in the effects list): a ring that runs outward over the ground and
// distorts the image. A large light pulse of an effect starts one. Client only: nothing here is read by the game logic.
// ------------------------------------------------------------------------------------------------

#pragma once

#include "Lib/BaseType.h"

struct RenderShockWave;

/// A light pulse of this radius came on; small ones and repeated ones at the same place start no wave.
void W3DShockWaves_Add( const Coord3D &pos, Real pulseRadius );

/// The waves at the render time nowMs, at most limit; returns how many.
Int W3DShockWaves_Get( UnsignedInt nowMs, RenderShockWave *waves, Int limit );

/// Forgets all waves (new game).
void W3DShockWaves_Reset();
