/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// UdpSocketPosix.cpp -- UdpSocket on BSD sockets (UdpSocket.cpp holds the Winsock implementation and
// what both share).
//
// Where Linux differs from Windows:
// - A socket bound to one address does not receive broadcasts. allowBroadcasts() therefore adds
//   sockets on 255.255.255.255 and on the directed broadcast address of the bound adapter, and takes
//   from them only what arrived at that adapter.
// - SO_REUSEADDR lets two UDP sockets share a port there, so it is set on those broadcast sockets only.
// - A datagram that does not fit the buffer is cut off instead of refused; it is dropped here.
// - A send does not report that the bound address went away by itself; a failed send looks for it.

#if !defined(_WIN32)

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameNetwork/UdpSocket.h"

#include <cerrno>
#include <cstring>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
	constexpr int SOCKET_BUFFER = 256 * 1024;
	constexpr UnsignedInt BIND_RETRY_MS = 1000;
	constexpr int REFUSED_LIMIT = 64;

	int native( UnsignedInt64 s ) { return static_cast<int>(s); }

	int newSocket( int family )
	{
		return socket(family, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_UDP);
	}

	void setBuffers( int s )
	{
		const int buffer = SOCKET_BUFFER;
		setsockopt(s, SOL_SOCKET, SO_RCVBUF, &buffer, static_cast<socklen_t>(sizeof(buffer)));
		setsockopt(s, SOL_SOCKET, SO_SNDBUF, &buffer, static_cast<socklen_t>(sizeof(buffer)));
	}

	sockaddr_in addressOf( UnsignedInt ipv4, UnsignedShort port )
	{
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(ipv4);
		addr.sin_port = htons(port);
		return addr;
	}

	/// The adapter that holds `ipv4`: its index and directed broadcast address (0 if it has none).
	/// Loopback holds every address of 127/8.
	Bool findAdapter( UnsignedInt ipv4, UnsignedInt &index, UnsignedInt &broadcast )
	{
		ifaddrs *list = nullptr;
		if (getifaddrs(&list) != 0)
			return FALSE;
		Bool found = FALSE;
		for (const ifaddrs *entry = list; entry != nullptr && !found; entry = entry->ifa_next)
		{
			if (entry->ifa_addr == nullptr || entry->ifa_netmask == nullptr || entry->ifa_addr->sa_family != AF_INET)
				continue;
			const UnsignedInt address = ntohl(reinterpret_cast<const sockaddr_in *>(entry->ifa_addr)->sin_addr.s_addr);
			const UnsignedInt mask = ntohl(reinterpret_cast<const sockaddr_in *>(entry->ifa_netmask)->sin_addr.s_addr);
			const Bool loopback = (entry->ifa_flags & IFF_LOOPBACK) != 0;
			if (address != ipv4 && !(loopback && (address & mask) == (ipv4 & mask)))
				continue;
			index = if_nametoindex(entry->ifa_name);
			broadcast = mask != 0 && mask < 0xFFFFFFFEu ? address | ~mask : 0;
			found = index != 0;
		}
		freeifaddrs(list);
		return found;
	}

	/// The next datagram of an IPv4 socket, or -1 with errno. Datagrams larger than the buffer and empty
	/// ones are dropped; with `interfaceIndex` other than 0 also those that arrived at another adapter.
	Int receiveFrom( int s, unsigned char *buffer, Int capacity, ::Engine::NetAddress &from, UnsignedInt interfaceIndex )
	{
		for (int attempt = 0; attempt < REFUSED_LIMIT; ++attempt)
		{
			sockaddr_in from4{};
			iovec data{ buffer, static_cast<size_t>(capacity) };
			alignas(cmsghdr) char control[CMSG_SPACE(sizeof(in_pktinfo))] = {};
			msghdr message{};
			message.msg_name = &from4;
			message.msg_namelen = static_cast<socklen_t>(sizeof(from4));
			message.msg_iov = &data;
			message.msg_iovlen = 1;
			message.msg_control = control;
			message.msg_controllen = sizeof(control);
			const ssize_t got = recvmsg(s, &message, 0);
			if (got < 0)
			{
				// an ICMP "port unreachable" reports as refused: look at the next datagram
				if (errno == EINTR || errno == ECONNREFUSED)
					continue;
				return -1;
			}
			if (got == 0 || (message.msg_flags & MSG_TRUNC) != 0)
				continue;
			if (interfaceIndex != 0)
			{
				UnsignedInt arrived = 0;
				for (cmsghdr *header = CMSG_FIRSTHDR(&message); header != nullptr; header = CMSG_NXTHDR(&message, header))
				{
					if (header->cmsg_level == IPPROTO_IP && header->cmsg_type == IP_PKTINFO)
					{
						in_pktinfo info{};
						std::memcpy(&info, CMSG_DATA(header), sizeof(info));
						arrived = static_cast<UnsignedInt>(info.ipi_ifindex);
					}
				}
				if (arrived != interfaceIndex)
					continue;
			}
			from = ::Engine::NetAddress::fromIPv4(ntohl(from4.sin_addr.s_addr), ntohs(from4.sin_port));
			return static_cast<Int>(got);
		}
		errno = EAGAIN;
		return -1;
	}
}

Bool UdpSocket::open( UnsignedInt ipv4, UnsignedShort port, Bool withIPv6 )
{
	close();
	// the port may still be held by a socket closed a moment ago
	Bool bound = FALSE;
	const UnsignedInt start = timeGetTime();
	while (!bound && timeGetTime() - start < BIND_RETRY_MS)
	{
		bound = openIPv4(ipv4, port);
		if (!bound)
			Sleep(10);
	}
	if (!bound)
	{
		DEBUG_LOG(("UdpSocket::open - cannot bind 0x%8.8X:%d, error %d\n", ipv4, port, errno));
		return FALSE;
	}
	m_port = port;
	m_boundIPv4 = ipv4;
	m_addressLost = FALSE;
	if (withIPv6)
		openIPv6(port);
	return TRUE;
}

void UdpSocket::close( void )
{
	closeBroadcastListeners();
	if (m_socket4 != NONE)
		::close(native(m_socket4));
	if (m_socket6 != NONE)
		::close(native(m_socket6));
	m_socket4 = NONE;
	m_socket6 = NONE;
	m_boundIPv4 = 0;
	for (ReplyRoute &route : m_replyRoutes)
		route = ReplyRoute();
	m_nextReplyRoute = 0;
}

Bool UdpSocket::openIPv4( UnsignedInt ipv4, UnsignedShort port )
{
	const int s = newSocket(AF_INET);
	if (s < 0)
		return FALSE;
	const sockaddr_in addr = addressOf(ipv4, port);
	if (bind(s, reinterpret_cast<const sockaddr *>(&addr), static_cast<socklen_t>(sizeof(addr))) != 0)
	{
		const int error = errno;
		::close(s);
		errno = error;
		return FALSE;
	}
	setBuffers(s);
	m_socket4 = static_cast<UnsignedInt64>(s);
	return TRUE;
}

// [::]:port for IPv6 only; IPv4 stays on its own socket and address. Without IPv6 on the system
// the port works with IPv4 alone.
void UdpSocket::openIPv6( UnsignedShort port )
{
	const int s = newSocket(AF_INET6);
	if (s < 0)
	{
		DEBUG_LOG(("UdpSocket::openIPv6 - no IPv6 on this system\n"));
		return;
	}
	const int on = 1;
	setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &on, static_cast<socklen_t>(sizeof(on)));
	sockaddr_in6 addr{};
	addr.sin6_family = AF_INET6;
	addr.sin6_addr = in6addr_any;
	addr.sin6_port = htons(port);
	if (bind(s, reinterpret_cast<const sockaddr *>(&addr), static_cast<socklen_t>(sizeof(addr))) != 0)
	{
		DEBUG_LOG(("UdpSocket::openIPv6 - cannot bind [::]:%d, error %d\n", port, errno));
		::close(s);
		return;
	}
	setBuffers(s);
	// the address each datagram arrived at; without it answers leave from the system's choice
	setsockopt(s, IPPROTO_IPV6, IPV6_RECVPKTINFO, &on, static_cast<socklen_t>(sizeof(on)));
	m_socket6 = static_cast<UnsignedInt64>(s);
}

Bool UdpSocket::openBroadcastListeners( void )
{
	closeBroadcastListeners();
	UnsignedInt index = 0;
	UnsignedInt directed = 0;
	if (!findAdapter(m_boundIPv4, index, directed))
		return FALSE;
	const UnsignedInt addresses[BROADCAST_LISTENERS] = { 0xFFFFFFFFu, directed };
	for (Int i = 0; i < BROADCAST_LISTENERS; ++i)
	{
		if (addresses[i] == 0)
			continue;
		const int s = newSocket(AF_INET);
		const int on = 1;
		const sockaddr_in addr = addressOf(addresses[i], m_port);
		if (s < 0 || setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, static_cast<socklen_t>(sizeof(on))) != 0
			|| setsockopt(s, IPPROTO_IP, IP_PKTINFO, &on, static_cast<socklen_t>(sizeof(on))) != 0
			|| bind(s, reinterpret_cast<const sockaddr *>(&addr), static_cast<socklen_t>(sizeof(addr))) != 0)
		{
			DEBUG_LOG(("UdpSocket - cannot listen for broadcasts on 0x%8.8X:%d, error %d\n", addresses[i], m_port, errno));
			if (s >= 0)
				::close(s);
			closeBroadcastListeners();
			return FALSE;
		}
		m_broadcast[i] = static_cast<UnsignedInt64>(s);
	}
	m_broadcastInterface = index;
	return TRUE;
}

void UdpSocket::closeBroadcastListeners( void )
{
	for (UnsignedInt64 &listener : m_broadcast)
	{
		if (listener != NONE)
			::close(native(listener));
		listener = NONE;
	}
	m_broadcastInterface = 0;
}

Int UdpSocket::receiveIPv6( unsigned char *buffer, Int capacity, ::Engine::NetAddress &from )
{
	sockaddr_in6 from6{};
	iovec data{ buffer, static_cast<size_t>(capacity) };
	alignas(cmsghdr) char control[CMSG_SPACE(sizeof(in6_pktinfo))] = {};
	msghdr message{};
	ssize_t got = 0;
	do
	{
		message.msg_name = &from6;
		message.msg_namelen = static_cast<socklen_t>(sizeof(from6));
		message.msg_iov = &data;
		message.msg_iovlen = 1;
		message.msg_control = control;
		message.msg_controllen = sizeof(control);
		got = recvmsg(native(m_socket6), &message, 0);
	}
	while (got < 0 && errno == EINTR);
	if (got < 0)
		return errno == ECONNREFUSED ? -1 : 0;
	if (got == 0 || message.msg_namelen < sizeof(from6) || (message.msg_flags & MSG_TRUNC) != 0)
		return -1;
	from = ::Engine::NetAddress::fromIPv6(reinterpret_cast<const std::uint8_t *>(&from6.sin6_addr), ntohs(from6.sin6_port));
	for (cmsghdr *header = CMSG_FIRSTHDR(&message); header != nullptr; header = CMSG_NXTHDR(&message, header))
	{
		if (header->cmsg_level == IPPROTO_IPV6 && header->cmsg_type == IPV6_PKTINFO)
		{
			in6_pktinfo info{};
			std::memcpy(&info, CMSG_DATA(header), sizeof(info));
			rememberReplyRoute(from, reinterpret_cast<const std::uint8_t *>(&info.ipi6_addr), info.ipi6_ifindex);
		}
	}
	return static_cast<Int>(got);
}

Bool UdpSocket::allowBroadcasts( Bool on )
{
	if (m_socket4 == NONE)
		return FALSE;
	const int value = on ? 1 : 0;
	if (setsockopt(native(m_socket4), SOL_SOCKET, SO_BROADCAST, &value, static_cast<socklen_t>(sizeof(value))) != 0)
		return FALSE;
	if (!on)
		closeBroadcastListeners();
	// bound to every adapter the socket receives broadcasts itself
	return !on || m_boundIPv4 == 0 || openBroadcastListeners();
}

Int UdpSocket::receive( unsigned char *buffer, Int capacity, ::Engine::NetAddress &from )
{
	Int result = 0;
	if (m_socket4 != NONE)
	{
		const Int got = receiveFrom(native(m_socket4), buffer, capacity, from, 0);
		if (got > 0)
			return got;
		if (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
		{
			m_addressLost = errno == EADDRNOTAVAIL;
			result = -1;
		}
	}
	for (const UnsignedInt64 listener : m_broadcast)
	{
		if (listener == NONE)
			continue;
		const Int got = receiveFrom(native(listener), buffer, capacity, from, m_broadcastInterface);
		if (got > 0)
			return got;
	}
	for (int attempt = 0; m_socket6 != NONE && attempt < REFUSED_LIMIT; ++attempt)
	{
		const Int got = receiveIPv6(buffer, capacity, from);
		if (got > 0)
			return got;
		if (got == 0)
			break;
	}
	return result;
}

Int UdpSocket::send( const unsigned char *data, Int length, const ::Engine::NetAddress &to )
{
	if (to.isV4())
	{
		if (m_socket4 == NONE)
			return -1;
		const sockaddr_in addr = addressOf(to.ipv4(), to.port);
		ssize_t sent = 0;
		do
			sent = sendto(native(m_socket4), data, static_cast<size_t>(length), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&addr), static_cast<socklen_t>(sizeof(addr)));
		while (sent < 0 && errno == EINTR);
		if (sent < 0 && m_boundIPv4 != 0)
		{
			UnsignedInt index = 0;
			UnsignedInt directed = 0;
			if (errno == EADDRNOTAVAIL || !findAdapter(m_boundIPv4, index, directed))
				m_addressLost = TRUE;
		}
		return sent > 0 ? static_cast<Int>(sent) : -1;
	}
	if (!to.isV6() || m_socket6 == NONE)
		return -1;
	sockaddr_in6 addr{};
	addr.sin6_family = AF_INET6;
	std::memcpy(&addr.sin6_addr, to.bytes, 16);
	addr.sin6_port = htons(to.port);
	for (const ReplyRoute &route : m_replyRoutes)
	{
		if (route.peer != to)
			continue;
		iovec buffer{ const_cast<unsigned char *>(data), static_cast<size_t>(length) };
		alignas(cmsghdr) char control[CMSG_SPACE(sizeof(in6_pktinfo))] = {};
		msghdr message{};
		message.msg_name = &addr;
		message.msg_namelen = static_cast<socklen_t>(sizeof(addr));
		message.msg_iov = &buffer;
		message.msg_iovlen = 1;
		message.msg_control = control;
		message.msg_controllen = sizeof(control);
		cmsghdr *header = CMSG_FIRSTHDR(&message);
		header->cmsg_level = IPPROTO_IPV6;
		header->cmsg_type = IPV6_PKTINFO;
		header->cmsg_len = CMSG_LEN(sizeof(in6_pktinfo));
		in6_pktinfo info{};
		std::memcpy(&info.ipi6_addr, route.local, 16);
		info.ipi6_ifindex = route.interfaceIndex;
		std::memcpy(CMSG_DATA(header), &info, sizeof(info));
		ssize_t sent = 0;
		do
			sent = sendmsg(native(m_socket6), &message, MSG_NOSIGNAL);
		while (sent < 0 && errno == EINTR);
		if (sent > 0)
			return static_cast<Int>(sent);
		break;	// the address may be gone: let the system choose
	}
	ssize_t sent = 0;
	do
		sent = sendto(native(m_socket6), data, static_cast<size_t>(length), MSG_NOSIGNAL, reinterpret_cast<const sockaddr *>(&addr), static_cast<socklen_t>(sizeof(addr)));
	while (sent < 0 && errno == EINTR);
	return sent > 0 ? static_cast<Int>(sent) : -1;
}

#endif // !_WIN32
