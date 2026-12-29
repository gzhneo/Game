/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameNetwork/Lobby/RendezvousServers.h"

#include "Common/GlobalData.h"
#include "Engine/InviteCode.h"
#include "GameNetwork/Lobby/LobbyTiming.h"
#include "GameNetwork/networkutil.h"
#include "Engine/UserDataFiles.h"

#if defined(_WIN32)
#include <ws2tcpip.h>
#else
#include "Lib/GzhSocket.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <system_error>
#include <thread>

namespace Lobby
{

namespace
{
	constexpr char PROJECT_LIST[] = "ProjectData\\Network\\Rendezvous.txt";

	std::string readFile( const AsciiString &path )
	{
		std::string text;
		FILE *fp = ::Engine::openNarrowFile(path.str(), "rb");
		if (fp == nullptr)
			return text;
		char buffer[4096];
		size_t n = 0;
		while ((n = fread(buffer, 1, sizeof(buffer), fp)) > 0 && text.size() < 64 * 1024)
			text.append(buffer, n);
		fclose(fp);
		return text;
	}

	AsciiString userFile( const char *name )
	{
		AsciiString path;
		path.format("%s%s", TheGlobalData->getPath_UserData().str(), name);
		return path;
	}

	long daysSince1970( void )
	{
		return static_cast<long>(time(nullptr) / (24 * 60 * 60));
	}
}

void RendezvousServers::load( void )
{
	if (m_fixed)
		return;
	m_list.clear();
	m_resolved.clear();
	m_names.clear();
	if (TheGlobalData == nullptr || TheGlobalData->m_netNoRendezvous)
		return;
	AsciiString commandLine = TheGlobalData->m_netRendezvous;
	AsciiString entry;
	while (commandLine.nextToken(&entry, ";"))
	{
		entry.trim();
		m_list.add(entry.str());
	}
	m_list.addLines(readFile(userFile("Rendezvous.txt")));
	m_list.addLines(readFile(AsciiString(PROJECT_LIST)));
	m_list.addLines(::Engine::RendezvousServerList::currentFound(readFile(userFile("RendezvousFound.txt")), daysSince1970()));
}

namespace
{
	Bool writeFile( const AsciiString &path, const std::string &text )
	{
		FILE *fp = ::Engine::openNarrowFile(path.str(), "wb");
		if (fp == nullptr)
			return FALSE;
		const Bool ok = fwrite(text.data(), 1, text.size(), fp) == text.size();
		fclose(fp);
		return ok;
	}
}

RendezvousServers::Change RendezvousServers::addOwn( const std::string &server )
{
	if (!::Engine::RendezvousServerList::isServerText(server))
		return Change::Invalid;
	if (m_list.contains(server))
		return Change::Unchanged;
	if (m_fixed || TheGlobalData == nullptr)
	{
		m_list.add(server);
		return Change::Done;
	}
	const AsciiString path = userFile("Rendezvous.txt");
	if (!writeFile(path, ::Engine::RendezvousServerList::withServer(readFile(path), server)))
		return Change::Unchanged;
	load();
	return Change::Done;
}

RendezvousServers::Change RendezvousServers::removeOwn( const std::string &server )
{
	if (!m_list.contains(server))
		return Change::Unchanged;
	if (m_fixed || TheGlobalData == nullptr)
	{
		m_list.remove(server);
		return Change::Done;
	}
	const AsciiString path = userFile("Rendezvous.txt");
	const std::string before = readFile(path);
	const std::string after = ::Engine::RendezvousServerList::withoutServer(before, server);
	if (after == before)
		return Change::NotOwn;
	if (!writeFile(path, after))
		return Change::Unchanged;
	load();
	return Change::Done;
}

void RendezvousServers::setFixed( const std::vector<std::string> &servers )
{
	m_fixed = TRUE;
	m_list.clear();
	m_resolved.clear();
	m_names.clear();
	for (const std::string &text : servers)
		m_list.add(text);
}

struct RendezvousServers::Lookup
{
	enum class State : int { Running, Done, Abandoned };
	std::string host;
	std::atomic<State> state{ State::Running };
	::Engine::NetAddress v4;		///< read after done
	::Engine::NetAddress v6;

	void run( void )
	{
		addrinfo hints;
		memset(&hints, 0, sizeof(hints));
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_DGRAM;
		addrinfo *result = nullptr;
		if (getaddrinfo(host.c_str(), nullptr, &hints, &result) == 0)
		{
			for (const addrinfo *r = result; r != nullptr; r = r->ai_next)
			{
				if (r->ai_addr == nullptr)
					continue;
				if (r->ai_family == AF_INET && !v4.isV4() && r->ai_addrlen >= sizeof(sockaddr_in))
				{
					const unsigned long ip = ntohl(reinterpret_cast<const sockaddr_in *>(r->ai_addr)->sin_addr.s_addr);
					if (ip != 0)
						v4 = ::Engine::NetAddress::fromIPv4(static_cast<UnsignedInt>(ip));
				}
				else if (r->ai_family == AF_INET6 && !v6.isV6() && r->ai_addrlen >= sizeof(sockaddr_in6))
				{
					v6 = ::Engine::NetAddress::fromIPv6(reinterpret_cast<const std::uint8_t *>(
						&reinterpret_cast<const sockaddr_in6 *>(r->ai_addr)->sin6_addr));
				}
			}
			if (result != nullptr)
				freeaddrinfo(result);
		}
		State expected = State::Running;
		if (!state.compare_exchange_strong(expected, State::Done, std::memory_order_acq_rel))
		{
			// The game is ending, its memory manager may be gone: end with the process and free nothing.
			for (;;)
				std::this_thread::sleep_for(std::chrono::hours(1));
		}
	}
};

RendezvousServers::~RendezvousServers()
{
	for (const Name &name : m_names)
	{
		Lookup::State expected = Lookup::State::Running;
		if (name.lookup)
			name.lookup->state.compare_exchange_strong(expected, Lookup::State::Abandoned, std::memory_order_acq_rel);
	}
}

RendezvousServers::Resolved RendezvousServers::keep( const std::string &text, ::Engine::NetAddress address, UnsignedShort port,
	::Engine::NetAddress &out )
{
	address.port = port != 0 ? port : ::Engine::RENDEZVOUS_DEFAULT_PORT;
	if (m_resolved.size() >= Limit::RESOLVED_SERVERS)
		m_resolved.erase(m_resolved.begin());
	m_resolved.emplace_back(text, address);
	out = address;
	return Resolved::Yes;
}

RendezvousServers::Resolved RendezvousServers::resolve( const std::string &text, ::Engine::NetAddress &out, Bool withIPv6 )
{
	for (const auto &[known, address] : m_resolved)
	{
		if (known == text)
		{
			out = address;
			return Resolved::Yes;
		}
	}
	const ::Engine::NetTarget target = ::Engine::parseNetTarget(text);
	if (target.kind == ::Engine::NetTarget::Kind::Address)
	{
		if (!target.address.isV4() && !(target.address.isV6() && withIPv6))
			return Resolved::No;
		return keep(text, target.address, target.port, out);
	}
	if (target.kind != ::Engine::NetTarget::Kind::HostName)
		return Resolved::No;

	const UnsignedInt now = timeGetTime();
	auto name = std::find_if(m_names.begin(), m_names.end(), [&text]( const Name &n ) { return n.text == text; });
	if (name != m_names.end() && name->lookup)
	{
		if (name->lookup->state.load(std::memory_order_acquire) != Lookup::State::Done)
			return Resolved::Pending;
		const ::Engine::NetAddress address = name->lookup->v4.isV4() || !withIPv6 ? name->lookup->v4 : name->lookup->v6;
		if (address.isV4() || address.isV6())
		{
			m_names.erase(name);
			return keep(text, address, target.port, out);
		}
		name->lookup.reset();
		name->wait = name->wait == 0 ? Timing::NAME_RETRY : std::min(2 * name->wait, Timing::NAME_RETRY_MAX);
		name->retry = now + name->wait;
		return Resolved::No;
	}
	if (name != m_names.end() && !due(now, name->retry))
		return Resolved::No;
	if (name == m_names.end())
	{
		if (m_names.size() >= Limit::RESOLVED_SERVERS)
		{
			const auto failed = std::find_if(m_names.begin(), m_names.end(), []( const Name &n ) { return !n.lookup; });
			if (failed == m_names.end())
				return Resolved::No;
			m_names.erase(failed);
		}
		Name added;
		added.text = text;
		name = m_names.insert(m_names.end(), added);
	}
	try
	{
		name->lookup = std::make_shared<Lookup>();
		name->lookup->host = target.hostName;
		std::thread([lookup = name->lookup] { lookup->run(); }).detach();
	}
	catch (const std::system_error &)
	{
		name->lookup.reset();
		name->retry = now + Timing::NAME_RETRY;
		return Resolved::No;
	}
	return Resolved::Pending;
}

Bool RendezvousServers::isKnown( const ::Engine::NetAddress &from ) const
{
	for (const auto &[text, address] : m_resolved)
		if (address == from)
			return TRUE;
	return FALSE;
}

void RendezvousServers::addFound( const std::vector<std::string> &named )
{
	const std::vector<std::string> added = m_list.addFound(named);
	if (named.empty() || m_fixed || TheGlobalData == nullptr)
		return;
	const AsciiString path = userFile("RendezvousFound.txt");
	const std::string old = readFile(path);
	const std::string text = ::Engine::RendezvousServerList::foundFile(old, added, named, daysSince1970());
	if (text != old && (!old.empty() || !added.empty()))
		writeFile(path, text);
}

} // namespace Lobby
