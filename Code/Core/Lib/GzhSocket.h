/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// The Winsock names that the network code calls, on top of BSD sockets, for the sources that use
// sockets directly (name lookup, port mapping). UdpSocket has its own POSIX implementation.
//
// Under _WIN32 this header defines nothing. The socket calls with a character buffer and int lengths
// are overloads of the POSIX functions, so that the call sites stay as written; a source that includes
// this header must pass the lengths as int.
#pragma once

#ifndef GZH_SOCKET_H
#define GZH_SOCKET_H

#include "Lib/GzhTypes.h"

#if !defined(_WIN32)

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)

// There is no library to start or stop: BSD sockets are part of the system.
struct WSADATA
{
	unsigned short wVersion;
};
#define MAKEWORD(low, high) (static_cast<unsigned short>((static_cast<unsigned>(low) & 0xFFu) | ((static_cast<unsigned>(high) & 0xFFu) << 8)))
#define LOBYTE(w) (static_cast<unsigned char>(static_cast<unsigned>(w) & 0xFFu))
#define HIBYTE(w) (static_cast<unsigned char>((static_cast<unsigned>(w) >> 8) & 0xFFu))
inline int WSAStartup(unsigned short version, WSADATA *data)
{
	data->wVersion = version;
	return 0;
}
inline int WSACleanup() { return 0; }

// The values the callers compare with. A call that was interrupted, would block or (connect) is still
// under way all report "would block": the callers wait and go on.
#define WSAEWOULDBLOCK EWOULDBLOCK
#define WSAEMSGSIZE EMSGSIZE
#define WSAEADDRNOTAVAIL EADDRNOTAVAIL
#define WSAECONNRESET ECONNREFUSED
inline int WSAGetLastError()
{
	const int error = errno;
	return error == EAGAIN || error == EINPROGRESS || error == EINTR ? WSAEWOULDBLOCK : error;
}

inline int closesocket(SOCKET s) { return ::close(s); }

/// Only FIONBIO.
inline int ioctlsocket(SOCKET s, unsigned long command, unsigned long *value)
{
	if (command != static_cast<unsigned long>(FIONBIO))
	{
		errno = EINVAL;
		return SOCKET_ERROR;
	}
	int flag = *value != 0 ? 1 : 0;
	return ::ioctl(s, FIONBIO, &flag) == 0 ? 0 : SOCKET_ERROR;
}

// MSG_NOSIGNAL: a connection the other side closed is an error of the call, not a SIGPIPE.
inline int send(SOCKET s, const char *data, int length, int flags)
{
	return static_cast<int>(::send(s, static_cast<const void *>(data), static_cast<size_t>(length), flags | MSG_NOSIGNAL));
}

inline int recv(SOCKET s, char *buffer, int length, int flags)
{
	return static_cast<int>(::recv(s, static_cast<void *>(buffer), static_cast<size_t>(length), flags));
}

inline int sendto(SOCKET s, const char *data, int length, int flags, const sockaddr *to, int toLength)
{
	return static_cast<int>(::sendto(s, static_cast<const void *>(data), static_cast<size_t>(length), flags | MSG_NOSIGNAL,
		to, static_cast<socklen_t>(toLength)));
}

/// A datagram larger than the buffer is an error (EMSGSIZE), as in Winsock.
inline int recvfrom(SOCKET s, char *buffer, int length, int flags, sockaddr *from, int *fromLength)
{
	socklen_t size = static_cast<socklen_t>(*fromLength);
	const ssize_t got = ::recvfrom(s, static_cast<void *>(buffer), static_cast<size_t>(length), flags | MSG_TRUNC, from, &size);
	*fromLength = static_cast<int>(size);
	if (got > length)
	{
		errno = EMSGSIZE;
		return SOCKET_ERROR;
	}
	return static_cast<int>(got);
}

inline int getsockopt(SOCKET s, int level, int name, char *value, int *length)
{
	socklen_t size = static_cast<socklen_t>(*length);
	const int result = ::getsockopt(s, level, name, static_cast<void *>(value), &size);
	*length = static_cast<int>(size);
	return result;
}

#endif // !_WIN32

#endif // GZH_SOCKET_H
