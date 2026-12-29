/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixNetwork.h -- what the Linux build asks the system about its network: the adapters and their
// addresses, the default route and the global IPv6 address. getifaddrs and /proc/net; the parsers of
// the /proc tables take the text, so that they are tested without the machine's configuration.
// No engine header: tested by NetworkTests.

#pragma once

#include "Engine/LocalNetworks.h"
#include "Engine/NetAddress.h"

#include <cstdint>
#include <string>
#include <vector>

namespace PosixNetwork
{

/// One line of /proc/net/route. Addresses in host byte order.
struct Route
{
	std::string interfaceName;
	std::uint32_t destination = 0;
	std::uint32_t gateway = 0;
	std::uint32_t mask = 0;
	unsigned flags = 0;
	unsigned metric = 0;
};

/// One line of /proc/net/if_inet6.
struct IPv6Entry
{
	std::uint8_t address[16] = {};
	unsigned flags = 0;		///< IFA_F_* (lower eight bits)
	std::string interfaceName;
};

/// An IPv4 address of an adapter that is up and running.
struct Adapter
{
	std::string interfaceName;
	std::uint32_t address = 0;	///< host byte order
	std::uint8_t prefixLength = 0;
	bool loopback = false;
};

std::vector<Route> parseRouteTable(const std::string &text);
std::vector<IPv6Entry> parseInet6Table(const std::string &text);

/// The default route with a gateway, preferring the one on `preferredInterface`, else the one with the
/// lowest metric; an empty interface name if there is none.
Route defaultRoute(const std::vector<Route> &routes, const std::string &preferredInterface);

/// The global unicast address (2000::/3) to give to other players: a preferred, stable one before a
/// temporary one; Family::None if there is none. Interfaces listed in `skip` (tunnels) are left out.
::Engine::NetAddress chooseIPv6(const std::vector<IPv6Entry> &entries, const std::vector<std::string> &skip);

std::vector<Adapter> adapters();

/// What the name lookup of the own host name gives on Windows: the addresses of the adapters that are
/// up, without loopback; only 127.0.0.1 if there is none.
std::vector<std::uint32_t> localIPv4Addresses();

/// The IPv4 networks of the adapters (Engine::usableLanNetworks), the adapter of the default route first.
std::vector<::Engine::LocalNetwork> ipv4Networks();

/// The router the default route of the adapter holding `localIP` leads to (else of any adapter), host
/// byte order; 0 if there is none or it is `localIP` itself.
std::uint32_t defaultGateway(std::uint32_t localIP);

::Engine::NetAddress publishedIPv6Address();

} // namespace PosixNetwork
