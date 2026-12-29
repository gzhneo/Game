/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// AddressBudget.cpp -- see AddressBudget.h.

#include "Engine/AddressBudget.h"

namespace Engine
{

namespace
{
	constexpr std::uint64_t ONE_PACKET = 1000;		// tokens are counted in thousandths

	AddressPrefix prefixOf(const WireEndpoint &endpoint, int bytesV4, int bytesV6)
	{
		AddressPrefix p;
		if (!endpoint.isSet())
			return p;
		const int bytes = endpoint.family == 4 ? bytesV4 : bytesV6;
		p.family = endpoint.family;
		p.bits = static_cast<std::uint8_t>(bytes * 8);
		for (int i = 0; i < 8; ++i)
			p.value = (p.value << 8) | (i < bytes ? endpoint.address[i] : 0u);
		return p;
	}
}

AddressPrefix AddressPrefix::host(const WireEndpoint &endpoint)
{
	return prefixOf(endpoint, 4, 8);
}

AddressPrefix AddressPrefix::network(const WireEndpoint &endpoint)
{
	return prefixOf(endpoint, 3, 6);
}

void AddressBudget::configure(const RateLimit &perHost, const RateLimit &perNetwork, std::size_t maxBuckets)
{
	m_perHost = perHost;
	m_perNetwork = perNetwork;
	m_maxBuckets = maxBuckets < 2 ? 2 : maxBuckets;	// a host and its network
	m_buckets.clear();
	m_index.clear();
}

AddressBudget::Bucket &AddressBudget::bucket(const AddressPrefix &prefix, const RateLimit &limit, std::uint32_t nowMs)
{
	const std::uint64_t capacity = static_cast<std::uint64_t>(limit.burst) * ONE_PACKET;
	const auto known = m_index.find(prefix);
	if (known == m_index.end())
	{
		if (m_buckets.size() >= m_maxBuckets)
		{
			m_index.erase(m_buckets.back().prefix);
			m_buckets.pop_back();
		}
		m_buckets.push_front(Bucket{ prefix, nowMs, capacity });
		m_index.emplace(prefix, m_buckets.begin());
		return m_buckets.front();
	}
	m_buckets.splice(m_buckets.begin(), m_buckets, known->second);
	Bucket &b = m_buckets.front();
	const std::uint32_t elapsed = nowMs - b.last;
	if (static_cast<std::int32_t>(elapsed) > 0)	// not if the clock went backwards
		b.tokens += static_cast<std::uint64_t>(limit.rate) * elapsed;
	if (b.tokens > capacity)
		b.tokens = capacity;
	b.last = nowMs;
	return b;
}

bool AddressBudget::allow(const WireEndpoint &from, std::uint32_t nowMs)
{
	if (m_perHost.rate == 0)
		return true;
	Bucket &host = bucket(AddressPrefix::host(from), m_perHost, nowMs);
	if (host.tokens < ONE_PACKET)
		return false;	// one host over its budget does not use up its network's
	Bucket &network = bucket(AddressPrefix::network(from), m_perNetwork, nowMs);
	if (network.tokens < ONE_PACKET)
		return false;
	host.tokens -= ONE_PACKET;
	network.tokens -= ONE_PACKET;
	return true;
}

} // namespace Engine
