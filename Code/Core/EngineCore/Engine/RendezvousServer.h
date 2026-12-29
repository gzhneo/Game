/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// RendezvousServer.h -- what a rendezvous server does with each datagram.
//
// No sockets and no clock of its own: the program around it (Code/Tools/Treffpunkt) hands in each
// received datagram with its sender and the time and sends what comes out. Rooms and relay sessions
// live in memory only and expire. See Rendezvous.h for the messages.
//
// What the server keeps is limited per host and per network, so nobody fills the tables alone. The
// limits only mean something if the sender's address is real: rooms are "verified" once their host
// has answered a challenge. Clients that cannot do that still get rooms and relays, but only from a
// quarter of the tables, which is all a flood with forged addresses can use up.
//
// No engine header: tested by EngineTests.

#pragma once

#ifndef ENGINE_RENDEZVOUSSERVER_H
#define ENGINE_RENDEZVOUSSERVER_H

#include "Engine/AddressBudget.h"
#include "Engine/Rendezvous.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Engine
{

class RendezvousServer
{
public:
	struct Config
	{
		std::size_t maxRooms = 4096;
		int roomsPerAddress = 4;					///< IPv6: per /64
		int roomsPerNetwork = 32;					///< IPv4 /24, IPv6 /48
		std::uint32_t roomTtlMs = 60000;			///< without a refresh
		bool relay = true;
		bool relayUnproven = true;					///< also for hosts whose members cannot answer a CHALLENGE
		std::size_t maxRelays = 512;
		int relaysPerAddress = 4;
		int relaysPerNetwork = 16;
		std::uint32_t relayTtlMs = 120000;			///< without traffic or refresh
		std::uint32_t relayBytesPerSecond = 128 * 1024;		///< per relay session
		std::uint64_t relayTotalBytesPerSecond = 16ull * 1024 * 1024;
		std::uint32_t knocksPerRoomPerSecond = 4;
		std::uint32_t knocksPerJoinerPerSecond = 2;	///< of those, so one address cannot use them up
		RateLimit perSender{ 60, 120 };				///< control messages per address
		RateLimit perNetwork{ 240, 480 };			///< control messages per network
		std::vector<std::string> peers;				///< other servers, "host[:port]"
	};

	struct Datagram
	{
		WireEndpoint to;
		std::vector<std::uint8_t> data;
	};

	struct Stats
	{
		std::uint64_t received = 0;
		std::uint64_t answered = 0;
		std::uint64_t malformed = 0;		///< neither a valid message nor a relay frame
		std::uint64_t limited = 0;			///< over a sender's budget or too small for its answer
		std::uint64_t relayed = 0;
		std::uint64_t relayedBytes = 0;
		std::uint64_t relayDropped = 0;
	};

	RendezvousServer() { configure(Config()); }

	void configure(const Config &config);
	const Config &config() const { return m_config; }

	/// One datagram from `from` at nowMs (wrapping millisecond clock); answers go to `out`.
	void handle(const WireEndpoint &from, const std::uint8_t *data, std::size_t size, std::uint32_t nowMs,
		std::vector<Datagram> &out);

	/// Drops expired rooms and relay sessions; call about once a second.
	void expire(std::uint32_t nowMs);

	std::size_t roomCount() const { return m_rooms.size(); }
	std::size_t relayCount() const { return m_relays.size(); }
	const Stats &stats() const { return m_stats; }

private:
	struct Room
	{
		std::uint8_t owner[16] = {};
		WireEndpoint hostLobby;
		WireEndpoint hostGame;
		WireEndpoint reportedLobby[TREFF_MAX_ENDPOINTS];
		WireEndpoint reportedGame[TREFF_MAX_ENDPOINTS];
		bool isPublic = false;
		TreffGame game;
		std::uint32_t lastRefresh = 0;
		AddressPrefix host;
		AddressPrefix network;
		bool verified = false;			///< the host receives at this address
		std::uint32_t knockWindow = 0;
		std::uint32_t knocks = 0;
		struct Knocker
		{
			AddressPrefix joiner;
			std::uint32_t knocks = 0;
		};
		std::vector<Knocker> knockers;	///< of this second
		bool joinersProve = false;		///< TREFF_JOINERS_PROVE
		bool membersProve = false;		///< TREFF_MEMBERS_PROVE
	};

	struct Binding
	{
		std::uint32_t identity = 0;
		std::uint8_t tokenHash[16] = {};
		WireEndpoint lobby;
		WireEndpoint game;
	};

	struct Relay
	{
		std::string room;
		std::uint8_t owner[16] = {};	///< of the room; its name may be somebody else's by now
		AddressPrefix host;
		AddressPrefix network;
		bool verified = false;			///< the host receives at its address, and membersProve
		bool membersProve = false;		///< binds only who receives at the address
		std::vector<Binding> members;
		std::uint32_t lastUse = 0;
		std::uint32_t window = 0;
		std::uint64_t windowBytes = 0;
	};

	void send(std::vector<Datagram> &out, const WireEndpoint &to, const TreffMessage &message, std::size_t sizeLimit);
	void refuse(std::vector<Datagram> &out, const WireEndpoint &to, std::uint32_t tag, TreffRefusal reason,
		const std::string &room);
	void handleMessage(const WireEndpoint &from, const TreffMessage &m, std::size_t size, std::uint32_t nowMs,
		std::vector<Datagram> &out);
	void handleRelayFrame(const WireEndpoint &from, const std::uint8_t *data, std::size_t size, std::uint32_t nowMs,
		std::vector<Datagram> &out);
	void handleRegister(const WireEndpoint &from, const TreffMessage &m, std::uint32_t nowMs, std::vector<Datagram> &out);
	void bindRelay(const WireEndpoint &from, const TreffMessage &m, std::size_t size, std::uint32_t nowMs, std::vector<Datagram> &out);
	void openRelay(const WireEndpoint &from, const TreffMessage &m, std::uint32_t nowMs, std::vector<Datagram> &out);
	void challenge(std::vector<Datagram> &out, const WireEndpoint &to, const TreffMessage &m, std::uint32_t nowMs);
	bool isProven(const WireEndpoint &from, const TreffMessage &m, std::uint32_t nowMs);
	void rotateSecrets(std::uint32_t nowMs);

	Config m_config;
	std::map<std::string, Room> m_rooms;
	/// Room the last LIST answer to a client ended with; the next one goes on after it.
	struct Listed
	{
		WireEndpoint client;
		std::string room;
	};
	std::vector<Listed> m_listed;		///< the last clients that asked, a ring
	std::size_t m_nextListed = 0;
	std::string m_listedLast;			///< of any client: where one starts that is not in m_listed
	std::map<std::uint64_t, Relay> m_relays;
	AddressBudget m_budget;
	std::uint8_t m_secrets[2][32] = {};		///< for cookies: the current one and the one before
	std::uint32_t m_secretTime = 0;
	bool m_haveSecrets = false;
	std::uint32_t m_totalWindow = 0;
	std::uint64_t m_totalWindowBytes = 0;
	std::uint64_t m_unprovenWindowBytes = 0;	///< part of it: relays without membersProve
	Stats m_stats;
};

} // namespace Engine

#endif // ENGINE_RENDEZVOUSSERVER_H
