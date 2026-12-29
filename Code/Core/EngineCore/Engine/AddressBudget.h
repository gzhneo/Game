/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AddressBudget.h -- packet budgets of a public server, per host and per network.
//
// A server on the internet hears many more senders than a game, and forged ones among them. Every
// host (an IPv4 address or an IPv6 /64) and every network (IPv4 /24, IPv6 /48) has a token bucket of
// its own; prefixes are compared exactly, not by a hash. When the table is full, the bucket unused
// longest goes: a flood of forged senders costs table space, but never the budget of somebody else.
//
// No engine header, no sockets: tested by EngineTests.

#pragma once

#ifndef ENGINE_ADDRESSBUDGET_H
#define ENGINE_ADDRESSBUDGET_H

#include "Engine/RateLimiter.h"
#include "Engine/Wire.h"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>

namespace Engine
{

/// A range of addresses; two prefixes are equal only if they are the same range.
struct AddressPrefix
{
	std::uint8_t family = 0;	///< 4 or 6; 0: none
	std::uint8_t bits = 0;
	std::uint64_t value = 0;	///< the leading bits, zeros behind

	auto operator<=>(const AddressPrefix &) const = default;

	/// One host or household: IPv4 /32, IPv6 /64.
	static AddressPrefix host(const WireEndpoint &endpoint);
	/// Its network, which one operator hands out: IPv4 /24, IPv6 /48.
	static AddressPrefix network(const WireEndpoint &endpoint);
};

class AddressBudget
{
public:
	void configure(const RateLimit &perHost, const RateLimit &perNetwork, std::size_t maxBuckets = 65536);

	/// Takes one packet at time nowMs (wrapping millisecond clock). False: drop it.
	bool allow(const WireEndpoint &from, std::uint32_t nowMs);

	std::size_t bucketCount() const { return m_buckets.size(); }

private:
	struct Bucket
	{
		AddressPrefix prefix;
		std::uint32_t last = 0;		///< time of the last refill
		std::uint64_t tokens = 0;	///< in thousandths of a packet
	};

	Bucket &bucket(const AddressPrefix &prefix, const RateLimit &limit, std::uint32_t nowMs);

	RateLimit m_perHost;
	RateLimit m_perNetwork;
	std::size_t m_maxBuckets = 0;
	std::list<Bucket> m_buckets;		///< used last at the front
	std::map<AddressPrefix, std::list<Bucket>::iterator> m_index;
};

} // namespace Engine

#endif // ENGINE_ADDRESSBUDGET_H
