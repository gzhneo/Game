// Copyright (C) 2026 GZH Neo
// Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour (Electronic Arts).
// Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.

// Which parts of the new AI (AIPart) are switched off: for all players (-aiOff, -aiOn) and for single slots ("-aiOff 2:air").
// Plain rules without engine types.

#pragma once

#include <cstdint>

struct AIPartSwitches
{
	static constexpr int SLOTS = 8;
	static constexpr int ALL_SLOTS = -1;
	static constexpr int BAD_SLOT = -2;

	uint64_t all = 0;								///< bits switched off for every player
	uint64_t slotOff[SLOTS] = {};		///< switched off for this slot only ...
	uint64_t slotOn[SLOTS] = {};		///< ... or on; both win over "all", whatever the order on the command line

	/// Slot of "2:air,skills" (the list then starts at *list), ALL_SLOTS without a prefix, BAD_SLOT for anything else before the colon.
	static int slotOf( const char *text, const char **list )
	{
		*list = text;
		for (const char *c = text; *c; ++c)
		{
			if (*c != ':')
				continue;
			*list = c + 1;
			return (c == text + 1 && *text >= '0' && *text < '0' + SLOTS) ? *text - '0' : BAD_SLOT;
		}
		return ALL_SLOTS;
	}

	/// The later switch wins for the same slot and part.
	void set( int slot, uint64_t bits, bool off )
	{
		if (slot >= 0 && slot < SLOTS)
		{
			slotOff[slot] = off ? slotOff[slot] | bits : slotOff[slot] & ~bits;
			slotOn[slot] = off ? slotOn[slot] & ~bits : slotOn[slot] | bits;
		}
		else if (slot == ALL_SLOTS)
			all = off ? all | bits : all & ~bits;
	}

	/// Bits switched off for the player of that slot.
	uint64_t offFor( int slot ) const
	{
		return slot >= 0 && slot < SLOTS ? (all | slotOff[slot]) & ~slotOn[slot] : all;
	}
};
