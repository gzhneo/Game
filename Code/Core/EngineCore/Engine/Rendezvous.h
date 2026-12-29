/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// Rendezvous.h -- messages between players and a rendezvous server ("Treffpunkt").
//
//     'G' 'Z' 'T' 1 | type (1) | reserved (1) | body length (2) | body
//
// A server tells clients how the internet sees them (OBSERVE), keeps rooms that hosts register
// (REGISTER) and hands their endpoints to joiners (LOOKUP), telling the host about the joiner at
// the same time (KNOCK), lists public rooms (LIST), names other servers (SERVERS) and relays
// packets between players that cannot reach each other (RELAY_*, and frames 'G' 'Z' 'R' 1).
// Requests a server answers without knowing the sender are at least as large as the answer: the
// client pads them, so a forged sender cannot use a server to multiply traffic.
//
// A new room costs the server memory, so a host first shows that it receives at the address it sends
// from: the server answers REGISTER with a CHALLENGE and keeps nothing; the host sends the cookie back
// in REGISTER_PROVEN. Clients that know this say so in `protocol` (TREFF_ANSWERS_CHALLENGE), which
// servers without challenges ignore; a server never challenges the others.
//
// The same for the relay, which sends to the address a member binds: RELAY_BIND from a new address is
// answered with a CHALLENGE, and only RELAY_BIND_PROVEN with its cookie binds. The members of a relay run
// the version of its host, so the host says for all of them that they can (TREFF_MEMBERS_PROVE).
//
// No engine header: tested by EngineTests.

#pragma once

#ifndef ENGINE_RENDEZVOUS_H
#define ENGINE_RENDEZVOUS_H

#include "Engine/Wire.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Engine
{

enum class TreffType : std::uint8_t
{
	OBSERVE = 1,
	OBSERVED,
	REGISTER,
	REGISTER_ACK,
	UNREGISTER,
	LOOKUP,
	FOUND,
	KNOCK,
	LIST,
	GAMES,
	SERVERS,
	SERVER_LIST,
	RELAY_OPEN,
	RELAY_OPENED,
	RELAY_BIND,
	RELAY_BOUND,
	REFUSED,
	CHALLENGE,			///< REGISTER of a new room, RELAY_BIND from a new address: the cookie to send back
	REGISTER_PROVEN,	///< REGISTER with the cookie
	RELAY_BIND_PROVEN,	///< RELAY_BIND with the cookie
};

enum class TreffRefusal : std::uint8_t
{
	NONE = 0,
	ROOM_TAKEN,
	NO_ROOM,			///< unknown room or wrong owner secret
	LIMIT,				///< server full or too many rooms from this address
	RELAY_OFF,			///< this server does not relay
	BAD_TOKEN,
};

constexpr std::size_t TREFF_HEADER_SIZE = 8;
constexpr std::size_t MAX_TREFF_MESSAGE = 1200;
constexpr int TREFF_MAX_ENDPOINTS = 3;
constexpr int TREFF_MAX_GAMES = 16;
constexpr int TREFF_MAX_SERVERS = 16;
constexpr int TREFF_MAX_RELAY_MEMBERS = 8;
constexpr std::size_t TREFF_MAX_SERVER_TEXT = 96;
constexpr std::size_t TREFF_MAX_PADDING = 1100;
/// Bit of `protocol` in REGISTER: the client understands CHALLENGE.
constexpr std::uint32_t TREFF_ANSWERS_CHALLENGE = 0x80000000u;
/// Bit of `protocol` in REGISTER: joiners of this host name its fingerprint (treffLookupProof).
constexpr std::uint32_t TREFF_JOINERS_PROVE = 0x40000000u;
/// Bit of `protocol` in REGISTER: members of this host's relay understand CHALLENGE after RELAY_BIND.
constexpr std::uint32_t TREFF_MEMBERS_PROVE = 0x20000000u;

/// Smallest request sizes (the client pads): each is at least as large as the answer.
constexpr std::size_t TREFF_OBSERVE_SIZE = 64;
constexpr std::size_t TREFF_LOOKUP_SIZE = 256;
constexpr std::size_t TREFF_LIST_SIZE = 1100;

enum class TreffSocket : std::uint8_t { LOBBY = 0, GAME = 1 };

struct TreffGame
{
	std::string room;
	std::string gameName;
	std::string hostName;
	std::string mapName;
	std::string fingerprint;			///< of the host's key (8 characters, as in an invite code)
	std::uint8_t players = 0;
	std::uint8_t maxPlayers = 0;
	std::uint32_t programCRC = 0;
	std::uint32_t dataCRC = 0;
};

struct TreffRelayMember
{
	std::uint32_t identity = 0;
	std::uint8_t tokenHash[16] = {};
};

struct TreffMessage
{
	TreffType type = TreffType::OBSERVE;
	std::uint32_t tag = 0;				///< chosen by the client, echoed in the answer
	std::uint32_t protocol = 0;			///< REGISTER: version and TREFF_ bits; LOOKUP: treffLookupProof
	std::uint8_t cookie[16] = {};		///< CHALLENGE, REGISTER_PROVEN, RELAY_BIND_PROVEN

	std::string room;
	std::uint8_t owner[16] = {};		///< REGISTER, UNREGISTER, RELAY_OPEN: the host's secret for its room
	TreffSocket socket = TreffSocket::LOBBY;
	bool isPublic = false;
	TreffGame game;						///< REGISTER (lobby socket) summary for LIST

	WireEndpoint observed;				///< OBSERVED, REGISTER_ACK, RELAY_BOUND
	WireEndpoint lobby[TREFF_MAX_ENDPOINTS];	///< REGISTER, LOOKUP: reported; FOUND, KNOCK: of the other side
	WireEndpoint gameSocket[TREFF_MAX_ENDPOINTS];

	std::vector<TreffGame> games;		///< GAMES
	std::vector<std::string> servers;	///< SERVER_LIST: "host[:port]"

	std::uint64_t relayId = 0;
	std::vector<TreffRelayMember> relayMembers;	///< RELAY_OPEN
	std::uint32_t identity = 0;			///< RELAY_BIND
	std::uint8_t token[16] = {};		///< RELAY_BIND

	TreffRefusal reason = TreffRefusal::NONE;
	std::uint16_t padding = 0;			///< requests: zero bytes to reach the minimum size
};

std::size_t encodeTreff(const TreffMessage &message, std::uint8_t *out, std::size_t capacity);
bool decodeTreff(const std::uint8_t *data, std::size_t size, TreffMessage &out);
bool looksLikeTreff(const std::uint8_t *data, std::size_t size);

/// Sets `padding` so that the encoded request reaches at least minSize.
void padTreffRequest(TreffMessage &message, std::size_t minSize);

/// LOOKUP: shows that the joiner has the whole invite code, not only a guessed room. A hash of the
/// host's fingerprint, never 0. The server asks for it for rooms that are not public.
std::uint32_t treffLookupProof(const std::string &fingerprint);

/// Whether a reported endpoint can belong to a player: no broadcast, multicast or unspecified
/// address, no port 0. Loopback only if the one it comes from is on this machine as well.
bool isReachableEndpoint(const WireEndpoint &endpoint, bool allowLoopback);

/// Hash of a relay token as the host announces it to the server.
void relayTokenHash(const std::uint8_t token[16], std::uint8_t out[16]);

// --- relay frames -------------------------------------------------------------------------------

constexpr std::size_t RELAY_HEADER_SIZE = 20;	///< magic 4, relay id 8, from 4, to 4

struct RelayHeader
{
	std::uint64_t relayId = 0;
	std::uint32_t from = 0;		///< identity of the sender
	std::uint32_t to = 0;		///< identity of the receiver
};

bool looksLikeRelayFrame(const std::uint8_t *data, std::size_t size);
void writeRelayHeader(const RelayHeader &header, std::uint8_t out[RELAY_HEADER_SIZE]);
bool readRelayHeader(const std::uint8_t *data, std::size_t size, RelayHeader &out);

} // namespace Engine

#endif // ENGINE_RENDEZVOUS_H
