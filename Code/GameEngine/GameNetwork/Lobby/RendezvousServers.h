/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RendezvousServers.h -- the rendezvous servers the lobby asks, from where the player keeps them.
//
// Order: -rendezvous on the command line, <user data>\Rendezvous.txt, the list shipped with the
// game (ProjectData\Network\Rendezvous.txt), <user data>\RendezvousFound.txt (servers other servers
// named). -netNoRendezvous leaves the list empty. Host names are resolved once and kept, on a thread
// of their own: a name whose DNS server does not answer blocks for many seconds.

#pragma once

#ifndef GAMENETWORK_LOBBY_RENDEZVOUSSERVERS_H
#define GAMENETWORK_LOBBY_RENDEZVOUSSERVERS_H

#include "Engine/NetAddress.h"
#include "Engine/RendezvousServerList.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Lobby
{

class RendezvousServers
{
public:
	/// Reads the lists (unless fixed by setFixed).
	void load( void );
	/// Tests: exactly these servers; no file is read or written.
	void setFixed( const std::vector<std::string> &servers );

	RendezvousServers() = default;
	~RendezvousServers();
	RendezvousServers( const RendezvousServers & ) = delete;
	RendezvousServers &operator=( const RendezvousServers & ) = delete;

	const std::vector<std::string> &list( void ) const { return m_list.servers(); }
	Bool empty( void ) const { return m_list.empty(); }

	enum class Change { Done, Invalid, Unchanged, NotOwn };
	/// The player's own list (<user data>\Rendezvous.txt): a server added or taken out, then all
	/// lists read again. Only servers of the own list can be taken out (NotOwn for the others).
	Change addOwn( const std::string &server );
	Change removeOwn( const std::string &server );

	/// Address of an entry (port 8090 if it names none). Pending: ask again later. A name that did
	/// not resolve is only looked up again after a while.
	enum class Resolved { Yes, No, Pending };
	Resolved resolve( const std::string &text, ::Engine::NetAddress &out, Bool withIPv6 );
	/// An address one of the entries resolved to.
	Bool isKnown( const ::Engine::NetAddress &from ) const;

	/// Servers a server named: new ones are asked from now on and kept for later sessions.
	void addFound( const std::vector<std::string> &named );

private:
	::Engine::RendezvousServerList m_list;
	Bool m_fixed = FALSE;
	std::vector< std::pair<std::string, ::Engine::NetAddress> > m_resolved;

	struct Lookup;		///< shared with the thread, which may outlive this object
	struct Name
	{
		std::string text;
		std::shared_ptr<Lookup> lookup;		///< under way; otherwise the name failed
		UnsignedInt retry = 0;				///< not before
		UnsignedInt wait = 0;
	};
	std::vector<Name> m_names;
	Resolved keep( const std::string &text, ::Engine::NetAddress address, UnsignedShort port, ::Engine::NetAddress &out );
};

} // namespace Lobby

#endif // GAMENETWORK_LOBBY_RENDEZVOUSSERVERS_H
