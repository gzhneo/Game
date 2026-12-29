/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Stands in for the engine header of the same name, so that UdpSocket and PortMapper are tested
// without the engine: the types, the Windows-named system functions and a silent debug log.
#pragma once

#include "Lib/BaseType.h"
#include "Lib/GzhSystem.h"

#define DEBUG_LOG(message) ((void)0)
