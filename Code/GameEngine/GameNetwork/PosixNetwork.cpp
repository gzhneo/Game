/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// PosixNetwork.cpp -- see PosixNetwork.h.

#if !defined(_WIN32)

#include "GameNetwork/PosixNetwork.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

namespace PosixNetwork
{

namespace
{
	constexpr unsigned ROUTE_UP = 0x0001;		// RTF_UP
	constexpr unsigned ROUTE_GATEWAY = 0x0002;	// RTF_GATEWAY

	constexpr unsigned ADDRESS_TEMPORARY = 0x01;	// IFA_F_TEMPORARY
	constexpr unsigned ADDRESS_OPTIMISTIC = 0x04;
	constexpr unsigned ADDRESS_DADFAILED = 0x08;
	constexpr unsigned ADDRESS_DEPRECATED = 0x20;
	constexpr unsigned ADDRESS_TENTATIVE = 0x40;

	std::string readFile(const char *path)
	{
		std::string text;
		FILE *file = fopen(path, "r");
		if (file == nullptr)
			return text;
		char buffer[4096];
		size_t got = 0;
		while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0 && text.size() < 1024 * 1024)
			text.append(buffer, got);
		fclose(file);
		return text;
	}

	bool parseHex(const std::string &text, unsigned long &value)
	{
		if (text.empty() || text.size() > 8 || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
			return false;
		value = strtoul(text.c_str(), nullptr, 16);
		return true;
	}

	// ARPHRD_TUNNEL, TUNNEL6, SIT and IPGRE: what Windows calls a tunnel adapter
	bool isTunnel(const std::string &interfaceName)
	{
		const std::string path = "/sys/class/net/" + interfaceName + "/type";
		const long type = strtol(readFile(path.c_str()).c_str(), nullptr, 10);
		return type == 768 || type == 769 || type == 776 || type == 778;
	}

	std::string interfaceOf(const std::vector<Adapter> &list, std::uint32_t address)
	{
		for (const Adapter &adapter : list)
		{
			if (adapter.address == address)
				return adapter.interfaceName;
		}
		return std::string();
	}
}

std::vector<Route> parseRouteTable(const std::string &text)
{
	std::vector<Route> routes;
	std::istringstream lines(text);
	std::string line;
	while (std::getline(lines, line))
	{
		std::istringstream fields(line);
		std::string name, destination, gateway, flags, refCount, use, metric, mask;
		if (!(fields >> name >> destination >> gateway >> flags >> refCount >> use >> metric >> mask))
			continue;
		unsigned long d = 0, g = 0, f = 0, m = 0;
		if (!parseHex(destination, d) || !parseHex(gateway, g) || !parseHex(flags, f) || !parseHex(mask, m))
			continue;	// the header line
		Route route;
		route.interfaceName = name;
		// the kernel prints the address in network byte order, read as a number of this machine
		route.destination = ntohl(static_cast<std::uint32_t>(d));
		route.gateway = ntohl(static_cast<std::uint32_t>(g));
		route.mask = ntohl(static_cast<std::uint32_t>(m));
		route.flags = static_cast<unsigned>(f);
		route.metric = static_cast<unsigned>(strtoul(metric.c_str(), nullptr, 10));
		routes.push_back(route);
	}
	return routes;
}

std::vector<IPv6Entry> parseInet6Table(const std::string &text)
{
	std::vector<IPv6Entry> entries;
	std::istringstream lines(text);
	std::string line;
	while (std::getline(lines, line))
	{
		std::istringstream fields(line);
		std::string address, index, prefix, scope, flags, name;
		if (!(fields >> address >> index >> prefix >> scope >> flags >> name))
			continue;
		if (address.size() != 32 || address.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
			continue;
		unsigned long value = 0;
		if (!parseHex(flags, value))
			continue;
		IPv6Entry entry;
		for (std::size_t i = 0; i < 16; ++i)
			entry.address[i] = static_cast<std::uint8_t>(strtoul(address.substr(2 * i, 2).c_str(), nullptr, 16));
		entry.flags = static_cast<unsigned>(value);
		entry.interfaceName = name;
		entries.push_back(entry);
	}
	return entries;
}

Route defaultRoute(const std::vector<Route> &routes, const std::string &preferredInterface)
{
	Route best;
	bool found = false;
	bool bestPreferred = false;
	for (const Route &route : routes)
	{
		if (route.destination != 0 || route.mask != 0 || (route.flags & (ROUTE_UP | ROUTE_GATEWAY)) != (ROUTE_UP | ROUTE_GATEWAY))
			continue;
		const bool preferred = !preferredInterface.empty() && route.interfaceName == preferredInterface;
		if (!found || (preferred && !bestPreferred) || (preferred == bestPreferred && route.metric < best.metric))
		{
			best = route;
			bestPreferred = preferred;
			found = true;
		}
	}
	return best;
}

::Engine::NetAddress chooseIPv6(const std::vector<IPv6Entry> &entries, const std::vector<std::string> &skip)
{
	::Engine::NetAddress best;
	int bestRank = -1;
	for (const IPv6Entry &entry : entries)
	{
		if ((entry.address[0] & 0xE0) != 0x20
			|| (entry.flags & (ADDRESS_TENTATIVE | ADDRESS_DEPRECATED | ADDRESS_DADFAILED | ADDRESS_OPTIMISTIC)) != 0
			|| std::find(skip.begin(), skip.end(), entry.interfaceName) != skip.end())
		{
			continue;
		}
		// temporary addresses have random suffixes and change from day to day
		const int rank = (entry.flags & ADDRESS_TEMPORARY) != 0 ? 0 : 1;
		if (rank > bestRank)
		{
			bestRank = rank;
			best = ::Engine::NetAddress::fromIPv6(entry.address);
		}
	}
	return best;
}

std::vector<Adapter> adapters()
{
	std::vector<Adapter> result;
	ifaddrs *list = nullptr;
	if (getifaddrs(&list) != 0)
		return result;
	for (const ifaddrs *entry = list; entry != nullptr; entry = entry->ifa_next)
	{
		if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET
			|| (entry->ifa_flags & IFF_UP) == 0 || (entry->ifa_flags & IFF_RUNNING) == 0)
		{
			continue;
		}
		Adapter adapter;
		adapter.interfaceName = entry->ifa_name;
		adapter.loopback = (entry->ifa_flags & IFF_LOOPBACK) != 0;
		adapter.address = ntohl(reinterpret_cast<const sockaddr_in *>(entry->ifa_addr)->sin_addr.s_addr);
		if (entry->ifa_netmask != nullptr)
		{
			std::uint32_t mask = ntohl(reinterpret_cast<const sockaddr_in *>(entry->ifa_netmask)->sin_addr.s_addr);
			while ((mask & 0x80000000u) != 0)
			{
				++adapter.prefixLength;
				mask <<= 1;
			}
		}
		result.push_back(adapter);
	}
	freeifaddrs(list);
	return result;
}

std::vector<std::uint32_t> localIPv4Addresses()
{
	std::vector<std::uint32_t> result;
	for (const Adapter &adapter : adapters())
	{
		if (!adapter.loopback && std::find(result.begin(), result.end(), adapter.address) == result.end())
			result.push_back(adapter.address);
	}
	if (result.empty())
		result.push_back(0x7F000001u);
	return result;
}

std::vector<::Engine::LocalNetwork> ipv4Networks()
{
	const std::vector<Adapter> list = adapters();
	const Route internet = defaultRoute(parseRouteTable(readFile("/proc/net/route")), std::string());
	std::vector<::Engine::LocalNetwork> networks;
	std::uint32_t towardsInternet = 0;
	for (const Adapter &adapter : list)
	{
		if (adapter.loopback)
			continue;
		::Engine::LocalNetwork network;
		network.address = adapter.address;
		network.prefixLength = adapter.prefixLength;
		networks.push_back(network);
		if (towardsInternet == 0 && adapter.interfaceName == internet.interfaceName)
			towardsInternet = adapter.address;
	}
	return ::Engine::usableLanNetworks(std::move(networks), towardsInternet);
}

std::uint32_t defaultGateway(std::uint32_t localIP)
{
	const Route route = defaultRoute(parseRouteTable(readFile("/proc/net/route")), interfaceOf(adapters(), localIP));
	return route.gateway != localIP ? route.gateway : 0;
}

::Engine::NetAddress publishedIPv6Address()
{
	const std::vector<IPv6Entry> entries = parseInet6Table(readFile("/proc/net/if_inet6"));
	std::vector<std::string> tunnels;
	for (const IPv6Entry &entry : entries)
	{
		if (isTunnel(entry.interfaceName))
			tunnels.push_back(entry.interfaceName);
	}
	return chooseIPv6(entries, tunnels);
}

} // namespace PosixNetwork

#endif // !_WIN32
