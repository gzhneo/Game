/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// NetAddressBook.cpp -- see NetAddressBook.h.

#include "Engine/NetAddressBook.h"
#include "Engine/PacketSeal.h"

#include "Monocypher/monocypher.h"

#include <algorithm>
#include <cstring>

namespace Engine
{

namespace
{
	// Anyone on the network can send packets; the tables stay small.
	constexpr std::size_t MAX_REGISTERED = 256;
	constexpr std::size_t MAX_OBSERVED = 256;

	struct HandleKey
	{
		std::uint8_t bytes[32] = {};
		HandleKey() { secureRandom(bytes, sizeof(bytes)); }
	};
}

bool NetAddressBook::sameHost(const NetAddress &a, const NetAddress &b)
{
	if (a.family != b.family)
		return false;
	const std::size_t n = a.family == NetAddress::Family::V4 ? 4 : a.family == NetAddress::Family::V6 ? 16 : 0;
	return n != 0 && std::memcmp(a.bytes, b.bytes, n) == 0;
}

std::uint32_t NetAddressBook::handleOf(const NetAddress &address)
{
	if (address.isV4())
		return address.ipv4();
	if (!address.isV6())
		return 0;
	static const HandleKey key;
	std::uint8_t hash[4];
	crypto_blake2b_keyed(hash, sizeof(hash), key.bytes, sizeof(key.bytes), address.bytes, 16);
	std::uint32_t h = 0;
	for (std::uint8_t b : hash)
		h = (h << 8) | b;
	return HANDLE_FIRST + h % (HANDLE_LAST - HANDLE_FIRST + 1u);
}

std::uint32_t NetAddressBook::budgetKeyOf(const NetAddress &address)
{
	if (!address.isV6())
		return handleOf(address);
	NetAddress network = address;
	std::memset(network.bytes + 8, 0, 8);
	return handleOf(network);
}

std::uint32_t NetAddressBook::registerAddress(const NetAddress &address)
{
	if (!address.isV6())
		return handleOf(address);
	const std::uint32_t handle = handleOf(address);
	for (Registered &r : m_registered)
	{
		if (r.handle == handle)
		{
			if (!sameHost(r.address, address))
				return 0;
			r.lastUse = ++m_clock;
			return handle;
		}
	}
	if (m_registered.size() >= MAX_REGISTERED)
	{
		// Strangers fill the table: the address of a player whose keys opened a packet stays.
		auto oldest = m_registered.end();
		for (auto r = m_registered.begin(); r != m_registered.end(); ++r)
		{
			const bool player = std::any_of(m_observed.begin(), m_observed.end(),
				[&r](const Observed &o) { return o.proven && o.identity == r->handle; });
			if (!player && (oldest == m_registered.end() || r->lastUse < oldest->lastUse))
				oldest = r;
		}
		if (oldest == m_registered.end())
			return 0;
		m_registered.erase(oldest);
	}
	Registered r;
	r.lastUse = ++m_clock;
	r.handle = handle;
	r.address = address;
	r.address.port = 0;
	m_registered.push_back(r);
	return handle;
}

std::uint32_t NetAddressBook::identityOf(const NetAddress &sender)
{
	if (sender.isV4() && sender.ipv4() >= HANDLE_FIRST)
		return 0;
	return registerAddress(sender);
}

std::uint32_t NetAddressBook::identityOf(const NetAddress &sender, std::uint16_t localPort)
{
	for (const Observed &o : m_observed)
	{
		if (o.localPort == localPort && o.from == sender)
			return o.identity;
	}
	return identityOf(sender);
}

void NetAddressBook::observe(std::uint32_t identity, std::uint16_t localPort, const NetAddress &from, bool proven)
{
	for (Observed &o : m_observed)
	{
		if (o.identity == identity && o.localPort == localPort)
		{
			o.from = from;
			o.lastUse = ++m_clock;
			o.proven = o.proven || proven;
			return;
		}
	}
	if (m_observed.size() >= MAX_OBSERVED)
	{
		m_observed.erase(std::min_element(m_observed.begin(), m_observed.end(), [](const Observed &a, const Observed &b) {
			return a.proven != b.proven ? !a.proven : a.lastUse < b.lastUse;
		}));
	}
	Observed o;
	o.lastUse = ++m_clock;
	o.proven = proven;
	o.identity = identity;
	o.localPort = localPort;
	o.from = from;
	m_observed.push_back(o);
}

void NetAddressBook::moveLocalPort(std::uint16_t from, std::uint16_t to)
{
	if (from == to)
		return;
	std::vector<Observed> moved;
	for (const Observed &o : m_observed)
	{
		if (o.localPort == from)
			moved.push_back(o);
	}
	for (Observed &o : moved)
		observe(o.identity, to, o.from, o.proven);
}

bool NetAddressBook::addressOf(std::uint32_t identity, NetAddress &out) const
{
	if (isHandle(identity))
	{
		for (const Registered &r : m_registered)
		{
			if (r.handle == identity)
			{
				out = r.address;
				return true;
			}
		}
		return false;
	}
	out = NetAddress::fromIPv4(identity);
	return true;
}

bool NetAddressBook::route(std::uint32_t identity, std::uint16_t port, std::uint16_t localPort, NetAddress &out) const
{
	for (const Observed &o : m_observed)
	{
		if (o.identity == identity && o.localPort == localPort)
		{
			out = o.from;
			return true;
		}
	}
	if (!addressOf(identity, out))
		return false;
	out.port = port;
	return true;
}

void NetAddressBook::clear()
{
	// swap, so the memory is returned as well (the book is a function-local static that outlives the leak check)
	std::vector<Registered>().swap(m_registered);
	std::vector<Observed>().swap(m_observed);
}

} // namespace Engine
