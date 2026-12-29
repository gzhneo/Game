/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// NetworkTests.cpp -- the Linux sockets of the game: UdpSocket, the adapter queries (PosixNetwork),
// GetUserName and PortMapper against a router of the test's own. Everything stays on the loopback.
// The IPv6 checks need IPv6 on the system; without it the test checks that IPv4 works alone. The
// check of the reply address needs a second global address on the loopback (2001:db8::1 and ::2).
// No framework, like Code/Tests/EngineTests.

#include "PreRTS.h"

#include "GameNetwork/PortMapper.h"
#include "GameNetwork/PosixNetwork.h"
#include "GameNetwork/SecuritySoftware.h"
#include "GameNetwork/UdpSocket.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static int s_checks = 0;
static int s_failures = 0;

#define CHECK(condition) \
	do { \
		++s_checks; \
		if (!(condition)) { \
			++s_failures; \
			std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
		} \
	} while (0)

namespace
{
	using Engine::NetAddress;

	constexpr std::uint32_t LOOPBACK = 0x7F000001u;

	NetAddress v4(std::uint32_t ip, std::uint16_t port) { return NetAddress::fromIPv4(ip, port); }

	/// A port nothing uses right now.
	std::uint16_t freePort(int type = SOCK_DGRAM)
	{
		const int s = socket(AF_INET, type, 0);
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		socklen_t length = sizeof(addr);
		std::uint16_t port = 0;
		if (s >= 0 && bind(s, reinterpret_cast<sockaddr *>(&addr), length) == 0
			&& getsockname(s, reinterpret_cast<sockaddr *>(&addr), &length) == 0)
		{
			port = ntohs(addr.sin_port);
		}
		if (s >= 0)
			close(s);
		return port;
	}

	/// receive() until a datagram comes or the time is up; the last result.
	Int receiveWithin(UdpSocket &socket, unsigned char *buffer, Int capacity, NetAddress &from, int ms = 500)
	{
		for (int waited = 0; ; waited += 5)
		{
			const Int got = socket.receive(buffer, capacity, from);
			if (got != 0 || waited >= ms)
				return got;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	}

	bool sends(UdpSocket &socket, const char *text, const NetAddress &to)
	{
		const Int length = static_cast<Int>(std::strlen(text));
		return socket.send(reinterpret_cast<const unsigned char *>(text), length, to) == length;
	}

	bool receives(UdpSocket &socket, const char *text, NetAddress *sender = nullptr, int ms = 500)
	{
		unsigned char buffer[2048];
		NetAddress from;
		const Int got = receiveWithin(socket, buffer, static_cast<Int>(sizeof(buffer)), from, ms);
		if (sender != nullptr)
			*sender = from;
		return got == static_cast<Int>(std::strlen(text)) && std::memcmp(buffer, text, static_cast<size_t>(got)) == 0;
	}

	int openDescriptors()
	{
		int count = 0;
		for (int fd = 0; fd < 1024; ++fd)
			count += fcntl(fd, F_GETFD) >= 0 ? 1 : 0;
		return count;
	}

	/// Every socket among the descriptors is closed in a program started from here.
	bool socketsAreCloseOnExec()
	{
		for (int fd = 3; fd < 1024; ++fd)
		{
			struct stat info{};
			if (fstat(fd, &info) == 0 && S_ISSOCK(info.st_mode) && (fcntl(fd, F_GETFD) & FD_CLOEXEC) == 0)
				return false;
		}
		return true;
	}

	bool haveIPv6()
	{
		const int s = socket(AF_INET6, SOCK_DGRAM, 0);
		if (s < 0)
			return false;
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_addr = in6addr_loopback;
		const bool ok = bind(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0;
		close(s);
		return ok;
	}
}

// ------------------------------------------------------------------ UdpSocket

static void testUdpSocket()
{
	std::printf("UdpSocket\n");
	const int descriptorsBefore = openDescriptors();
	{
		const std::uint16_t portA = freePort();
		UdpSocket a;
		CHECK(!a.isOpen());
		unsigned char buffer[64];
		NetAddress from;
		CHECK(a.receive(buffer, 64, from) == 0);			// not open: nothing
		CHECK(a.send(buffer, 1, v4(LOOPBACK, portA)) == -1);
		CHECK(!a.allowBroadcasts(TRUE));

		CHECK(a.open(LOOPBACK, portA, FALSE));
		CHECK(a.isOpen() && !a.hasIPv6() && a.port() == portA);
		CHECK(a.receive(buffer, 64, from) == 0);			// nothing waiting, not an error
		CHECK(socketsAreCloseOnExec());

		// the port is held: a second bind of it fails (after retrying for a while)
		UdpSocket second;
		const auto start = std::chrono::steady_clock::now();
		CHECK(!second.open(LOOPBACK, portA, FALSE));
		CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(900));
		CHECK(!second.open(0, portA, FALSE));				// every address overlaps the one held
		CHECK(!second.isOpen());

		const std::uint16_t portB = freePort();
		UdpSocket b;
		CHECK(b.open(0, portB, FALSE));
		CHECK(sends(a, "hello", v4(LOOPBACK, portB)));
		NetAddress sender;
		CHECK(receives(b, "hello", &sender));
		CHECK(sender == v4(LOOPBACK, portA));
		CHECK(sends(b, "answer", sender));
		CHECK(receives(a, "answer"));

		// larger than the buffer: dropped, the next one arrives
		CHECK(sends(a, "0123456789", v4(LOOPBACK, portB)));
		CHECK(sends(a, "ok", v4(LOOPBACK, portB)));
		unsigned char small[4];
		CHECK(receiveWithin(b, small, 4, from) == 2 && std::memcmp(small, "ok", 2) == 0);

		// an empty one as well, in the same call
		a.send(small, 0, v4(LOOPBACK, portB));
		CHECK(sends(a, "ok", v4(LOOPBACK, portB)));
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		CHECK(b.receive(small, 4, from) == 2);

		// a closed port: the ICMP answer is no failure of the socket
		const std::uint16_t closedPort = freePort();
		CHECK(sends(a, "nobody", v4(LOOPBACK, closedPort)));
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		CHECK(a.receive(buffer, 64, from) == 0);
		CHECK(sends(b, "still", v4(LOOPBACK, portA)));
		CHECK(receives(a, "still"));

		// too large for a datagram
		std::vector<unsigned char> huge(70000, 1);
		CHECK(a.send(huge.data(), static_cast<Int>(huge.size()), v4(LOOPBACK, portB)) == -1);
		CHECK(!a.addressLost());

		// reopening the same port right after closing
		a.close();
		CHECK(!a.isOpen());
		CHECK(a.open(LOOPBACK, portA, FALSE));
	}
	CHECK(openDescriptors() == descriptorsBefore);
}

// A bound socket does not receive broadcasts on Linux by itself: allowBroadcasts adds what Windows
// does without it.
static void testBroadcasts()
{
	std::printf("UdpSocket broadcasts\n");
	const int descriptorsBefore = openDescriptors();
	{
		const std::uint16_t port = freePort();
		UdpSocket two, three, any, sender;
		CHECK(two.open(0x7F000002u, port, FALSE));
		CHECK(three.open(0x7F000003u, port, FALSE));
		const std::uint16_t anyPort = freePort();
		CHECK(any.open(0, anyPort, FALSE));
		const std::uint16_t senderPort = freePort();
		CHECK(sender.open(LOOPBACK, senderPort, FALSE));

		const NetAddress directed = v4(0x7FFFFFFFu, port);
		const NetAddress limited = v4(0xFFFFFFFFu, port);
		// sending a broadcast needs the permission
		CHECK(!sends(sender, "no", directed));
		CHECK(sender.allowBroadcasts(TRUE));
		CHECK(sends(sender, "early", directed));
		CHECK(!receives(two, "early", nullptr, 50));		// not allowed yet: not received

		CHECK(two.allowBroadcasts(TRUE));
		CHECK(three.allowBroadcasts(TRUE));				// both may listen on the broadcast addresses
		CHECK(socketsAreCloseOnExec());
		for (const NetAddress &to : { directed, limited })
		{
			CHECK(sends(sender, "all", to));
			NetAddress from;
			CHECK(receives(two, "all", &from));
			CHECK(from == v4(LOOPBACK, senderPort));
			CHECK(receives(three, "all"));
		}
		CHECK(sends(sender, "one", v4(0x7F000002u, port)));	// unicast still goes to one
		CHECK(receives(two, "one"));
		CHECK(!receives(three, "one", nullptr, 50));

		// bound to every address the socket gets broadcasts itself
		CHECK(any.allowBroadcasts(TRUE));
		CHECK(sends(sender, "any", v4(0x7FFFFFFFu, anyPort)));
		CHECK(receives(any, "any"));

		CHECK(two.allowBroadcasts(FALSE));
		CHECK(sends(sender, "late", directed));
		CHECK(!receives(two, "late", nullptr, 50));
		CHECK(receives(three, "late"));
	}
	CHECK(openDescriptors() == descriptorsBefore);
}

static void testIPv6()
{
	if (!haveIPv6())
	{
		std::printf("UdpSocket: this system has no IPv6, checking that IPv4 works alone\n");
		const std::uint16_t port = freePort();
		UdpSocket a;
		CHECK(a.open(0, port, TRUE));
		CHECK(a.isOpen() && !a.hasIPv6());
		NetAddress to;
		to.family = NetAddress::Family::V6;
		to.bytes[15] = 1;
		to.port = port;
		unsigned char byte = 0;
		CHECK(a.send(&byte, 1, to) == -1);
		return;
	}
	std::printf("UdpSocket IPv6\n");
	const std::uint16_t portA = freePort();
	const std::uint16_t portB = freePort();
	UdpSocket a, b;
	CHECK(a.open(LOOPBACK, portA, TRUE) && a.hasIPv6());
	CHECK(b.open(0, portB, TRUE) && b.hasIPv6());		// [::] beside 0.0.0.0: IPv6 only
	std::uint8_t one[16] = {};
	one[15] = 1;
	NetAddress toB = NetAddress::fromIPv6(one);
	toB.port = portB;
	CHECK(sends(a, "six", toB));
	NetAddress sender;
	CHECK(receives(b, "six", &sender));
	CHECK(sender.isV6() && sender.port == portA);
	CHECK(sends(b, "back", sender));					// with the remembered reply route
	NetAddress back;
	CHECK(receives(a, "back", &back));
	CHECK(back == toB);
	CHECK(sends(a, "four", v4(LOOPBACK, portB)));		// both protocols on one object
	CHECK(receives(b, "four"));

	// larger than the buffer or empty: the next datagram arrives in the same call
	unsigned char small[4] = {};
	NetAddress from;
	CHECK(sends(a, "0123456789", toB));
	a.send(small, 0, toB);
	CHECK(sends(a, "ok", toB));
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	CHECK(b.receive(small, 4, from) == 2 && std::memcmp(small, "ok", 2) == 0);
	CHECK(socketsAreCloseOnExec());

	// The answer leaves from the address the peer wrote to, not from the one the system would take
	// for the peer's address.
	sockaddr_in6 first{};
	first.sin6_family = AF_INET6;
	inet_pton(AF_INET6, "2001:db8::1", &first.sin6_addr);
	const int raw = socket(AF_INET6, SOCK_DGRAM, 0);
	if (raw >= 0 && bind(raw, reinterpret_cast<sockaddr *>(&first), sizeof(first)) == 0)
	{
		sockaddr_in6 second{};
		second.sin6_family = AF_INET6;
		second.sin6_port = htons(portB);
		inet_pton(AF_INET6, "2001:db8::2", &second.sin6_addr);
		CHECK(sendto(raw, "to two", 6, 0, reinterpret_cast<sockaddr *>(&second), sizeof(second)) == 6);
		CHECK(receives(b, "to two", &sender));
		CHECK(sends(b, "from two", sender));
		pollfd entry{ raw, POLLIN, 0 };
		CHECK(poll(&entry, 1, 500) == 1);
		sockaddr_in6 source{};
		socklen_t length = sizeof(source);
		char answer[32];
		CHECK(recvfrom(raw, answer, sizeof(answer), MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&source), &length) == 8);
		CHECK(std::memcmp(&source.sin6_addr, &second.sin6_addr, 16) == 0);
		std::printf("  reply address checked with 2001:db8::1 and ::2\n");
	}
	else
	{
		std::printf("  no 2001:db8::1 on this machine: reply address checked on ::1 only\n");
	}
	if (raw >= 0)
		close(raw);
}

// ------------------------------------------------------------------ PosixNetwork

static void testPosixNetwork()
{
	std::printf("PosixNetwork\n");
	const std::string table =
		"Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
		"eth0\t00000000\t0101A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
		"wlp2s0\t00000000\t0100A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
		"eth0\t0001A8C0\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n"
		"tun0\t00000000\t00000000\t0001\t0\t0\t50\t00000000\t0\t0\t0\n"
		"broken line\n";
	const std::vector<PosixNetwork::Route> routes = PosixNetwork::parseRouteTable(table);
	CHECK(routes.size() == 4);
	CHECK(!routes.empty() && routes[0].interfaceName == "eth0" && routes[0].gateway == 0xC0A80101u && routes[0].metric == 100);
	CHECK(routes.size() > 2 && routes[2].destination == 0xC0A80100u && routes[2].mask == 0xFFFFFF00u);
	CHECK(PosixNetwork::defaultRoute(routes, "").interfaceName == "eth0");		// lowest metric, with a gateway
	CHECK(PosixNetwork::defaultRoute(routes, "wlp2s0").gateway == 0xC0A80001u);	// the asked adapter first
	CHECK(PosixNetwork::defaultRoute(routes, "eth1").interfaceName == "eth0");
	CHECK(PosixNetwork::defaultRoute({}, "eth0").gateway == 0);
	CHECK(PosixNetwork::parseRouteTable("").empty());

	const std::string inet6 =
		"00000000000000000000000000000001 01 80 10 80       lo\n"
		"fe800000000000000000000000000001 02 40 20 80     eth0\n"
		"20010db8000000000000000000000001 02 40 00 01     eth0\n"	// temporary
		"20010db8000000000000000000000002 02 40 00 20     eth0\n"	// deprecated
		"20010db8000000000000000000000003 02 40 00 80     eth0\n"	// stable
		"20010db8000000000000000000000004 02 40 00 40     eth0\n"	// tentative
		"20010db8000000000000000000000005 05 40 00 80     sit0\n"
		"20010db8 short\n";
	const std::vector<PosixNetwork::IPv6Entry> entries = PosixNetwork::parseInet6Table(inet6);
	CHECK(entries.size() == 7);
	const NetAddress chosen = PosixNetwork::chooseIPv6(entries, { "sit0" });
	CHECK(chosen.isV6() && chosen.bytes[15] == 3);
	const std::vector<PosixNetwork::IPv6Entry> temporaryOnly = { entries.size() > 2 ? entries[2] : PosixNetwork::IPv6Entry() };
	CHECK(PosixNetwork::chooseIPv6(temporaryOnly, {}).bytes[15] == 1);
	CHECK(!PosixNetwork::chooseIPv6({}, {}).isV6());

	// this machine: whatever it has, the answers hold together
	const std::vector<std::uint32_t> local = PosixNetwork::localIPv4Addresses();
	CHECK(!local.empty());
	for (const std::uint32_t address : local)
		CHECK(local.size() == 1 || (address >> 24) != 127);
	for (const Engine::LocalNetwork &network : PosixNetwork::ipv4Networks())
		CHECK((network.address >> 24) != 127 && network.prefixLength <= 32);
	bool loopbackListed = false;
	for (const PosixNetwork::Adapter &adapter : PosixNetwork::adapters())
		loopbackListed = loopbackListed || (adapter.loopback && adapter.address == LOOPBACK && adapter.prefixLength == 8);
	CHECK(loopbackListed);
	const std::uint32_t gateway = PosixNetwork::defaultGateway(local.front());
	CHECK(gateway != local.front());
	const NetAddress published = PosixNetwork::publishedIPv6Address();
	CHECK(!published.isV4() && (!published.isV6() || (published.bytes[0] & 0xE0) == 0x20));

	CHECK(DescribeSecuritySoftware().size() == 1);
	CHECK(DescribeSecuritySoftware().front().find("not determined") != std::string::npos);
}

static void testNames()
{
	std::printf("Names\n");
	char name[UNLEN + 1];
	unsigned long size = sizeof(name);
	CHECK(GetUserName(name, &size) != 0);
	const unsigned long needed = size;
	CHECK(needed > 1 && needed == std::strlen(name) + 1);
	char one[1];
	size = sizeof(one);
	CHECK(GetUserName(one, &size) == 0 && size == needed);
	char computer[MAX_COMPUTERNAME_LENGTH + 1];
	size = sizeof(computer);
	CHECK(GetComputerName(computer, &size) != 0 && std::strlen(computer) == size);
}

// ------------------------------------------------------------------ PortMapper

namespace
{
	/// A home router on the loopback: NAT-PMP, the UPnP search, the description and SOAP over HTTP.
	class Router
	{
	public:
		bool natpmp = false;			///< answer NAT-PMP
		std::uint16_t natpmpResult = 0;	///< result of a mapping request
		bool ssdp = false;				///< answer the search
		bool dropSoap = false;			///< close the connection on a SOAP request instead of answering

		std::uint16_t natpmpPort = 0;
		std::uint16_t ssdpPort = 0;
		std::uint16_t httpPort = 0;

		bool start()
		{
			m_natpmp = bound(SOCK_DGRAM, natpmpPort);
			m_ssdp = bound(SOCK_DGRAM, ssdpPort);
			m_http = bound(SOCK_STREAM, httpPort);
			if (m_natpmp < 0 || m_ssdp < 0 || m_http < 0 || listen(m_http, 8) != 0)
				return false;
			m_thread = std::thread([this] { run(); });
			return true;
		}

		~Router()
		{
			m_stop = true;
			if (m_thread.joinable())
				m_thread.join();
			for (const int s : { m_natpmp, m_ssdp, m_http })
				if (s >= 0)
					close(s);
		}

		std::vector<std::string> seen()
		{
			const std::lock_guard<std::mutex> lock(m_mutex);
			return m_seen;
		}

		int count(const std::string &what)
		{
			int n = 0;
			for (const std::string &entry : seen())
				n += entry == what ? 1 : 0;
			return n;
		}

	private:
		static int bound(int type, std::uint16_t &port)
		{
			const int s = socket(AF_INET, type | SOCK_CLOEXEC, 0);
			sockaddr_in addr{};
			addr.sin_family = AF_INET;
			addr.sin_addr.s_addr = htonl(LOOPBACK);
			socklen_t length = sizeof(addr);
			if (s < 0 || bind(s, reinterpret_cast<sockaddr *>(&addr), length) != 0
				|| getsockname(s, reinterpret_cast<sockaddr *>(&addr), &length) != 0)
			{
				return -1;
			}
			port = ntohs(addr.sin_port);
			return s;
		}

		void note(const std::string &what)
		{
			const std::lock_guard<std::mutex> lock(m_mutex);
			m_seen.push_back(what);
		}

		void answerNatpmp()
		{
			std::uint8_t request[64] = {};
			sockaddr_in from{};
			socklen_t length = sizeof(from);
			const ssize_t n = recvfrom(m_natpmp, request, sizeof(request), 0, reinterpret_cast<sockaddr *>(&from), &length);
			if (n < 2 || !natpmp)
				return;
			std::uint8_t answer[16] = {};
			answer[1] = static_cast<std::uint8_t>(128 + request[1]);
			size_t size = 12;
			if (request[1] == 0)
			{
				const std::uint8_t external[4] = { 203, 0, 113, 7 };
				std::memcpy(answer + 8, external, 4);
				note("natpmp address");
			}
			else
			{
				const bool removal = n >= 12 && request[8] == 0 && request[9] == 0 && request[10] == 0 && request[11] == 0;
				note(removal ? "natpmp remove" : "natpmp map");
				answer[3] = static_cast<std::uint8_t>(removal ? 0 : natpmpResult);
				std::memcpy(answer + 8, request + 4, 4);	// internal and external port as asked
				std::memcpy(answer + 12, request + 8, 4);	// lifetime
				size = 16;
			}
			sendto(m_natpmp, answer, size, 0, reinterpret_cast<sockaddr *>(&from), length);
		}

		void answerSearch()
		{
			char request[1500];
			sockaddr_in from{};
			socklen_t length = sizeof(from);
			const ssize_t n = recvfrom(m_ssdp, request, sizeof(request), 0, reinterpret_cast<sockaddr *>(&from), &length);
			if (n <= 0 || !ssdp)
				return;
			note("search");
			// one answer longer than the buffer of the client, which must drop it
			const std::string longAnswer = "HTTP/1.1 200 OK\r\nLOCATION: http://127.0.0.1:1/x\r\nX: " + std::string(2000, 'x') + "\r\n\r\n";
			sendto(m_ssdp, longAnswer.data(), longAnswer.size(), 0, reinterpret_cast<sockaddr *>(&from), length);
			const std::string answer = "HTTP/1.1 200 OK\r\nLOCATION: http://127.0.0.1:" + std::to_string(httpPort)
				+ "/root.xml\r\nSERVER: test router\r\n\r\n";
			sendto(m_ssdp, answer.data(), answer.size(), 0, reinterpret_cast<sockaddr *>(&from), length);
		}

		void answerHttp()
		{
			const int client = accept(m_http, nullptr, nullptr);
			if (client < 0)
				return;
			std::string request;
			char buffer[4096];
			for (;;)
			{
				const size_t end = request.find("\r\n\r\n");
				if (end != std::string::npos)
				{
					const size_t at = request.find("Content-Length: ");
					const size_t body = at == std::string::npos ? 0 : std::stoul(request.substr(at + 16));
					if (request.size() >= end + 4 + body)
						break;
				}
				pollfd entry{ client, POLLIN, 0 };
				if (poll(&entry, 1, 500) != 1)
					break;
				const ssize_t n = recv(client, buffer, sizeof(buffer), 0);
				if (n <= 0)
					break;
				request.append(buffer, static_cast<size_t>(n));
			}
			std::string body;
			if (request.rfind("GET /root.xml", 0) == 0)
			{
				note("description");
				body = "<?xml version=\"1.0\"?><root><device><serviceList><service>"
					"<serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>"
					"<controlURL>/ctl/IPConn</controlURL></service></serviceList></device></root>";
			}
			else
			{
				const size_t hash = request.find('#');
				const size_t quote = hash == std::string::npos ? std::string::npos : request.find('"', hash);
				note(quote == std::string::npos ? "unknown" : request.substr(hash + 1, quote - hash - 1));
				if (dropSoap)
				{
					close(client);
					return;
				}
				body = "<s:Envelope><s:Body><NewExternalIPAddress>203.0.113.9</NewExternalIPAddress></s:Body></s:Envelope>";
			}
			const std::string response = "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size())
				+ "\r\nConnection: close\r\n\r\n" + body;
			::send(client, response.data(), response.size(), MSG_NOSIGNAL);
			close(client);
		}

		void run()
		{
			while (!m_stop)
			{
				pollfd entries[3] = { { m_natpmp, POLLIN, 0 }, { m_ssdp, POLLIN, 0 }, { m_http, POLLIN, 0 } };
				if (poll(entries, 3, 20) <= 0)
					continue;
				if (entries[0].revents & POLLIN)
					answerNatpmp();
				if (entries[1].revents & POLLIN)
					answerSearch();
				if (entries[2].revents & POLLIN)
					answerHttp();
			}
		}

		std::atomic<bool> m_stop{ false };
		std::thread m_thread;
		std::mutex m_mutex;
		std::vector<std::string> m_seen;
		int m_natpmp = -1;
		int m_ssdp = -1;
		int m_http = -1;
	};

	PortMapper::Settings settingsFor(const Router &router)
	{
		PortMapper::Settings settings;
		settings.localIP = LOOPBACK;
		settings.ports[0] = 8086;
		settings.ports[1] = 8088;
		settings.portCount = 2;
		settings.gateway = LOOPBACK;
		settings.natpmpPort = router.natpmpPort;
		settings.ssdpTarget = LOOPBACK;
		settings.ssdpPort = router.ssdpPort;
		settings.timeoutMs = 400;
		settings.directDescriptions = { { static_cast<std::uint16_t>(1), "/nothing.xml" } };	// a refused connection
		return settings;
	}

	bool waitFor(const PortMapper &mapper, PortMapper::State state)
	{
		for (int i = 0; i < 1000 && mapper.state() != state; ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		return mapper.state() == state;
	}

	bool logHas(const PortMapper &mapper, const char *text)
	{
		for (const std::string &line : mapper.log())
		{
			if (line.find(text) != std::string::npos)
				return true;
		}
		return false;
	}
}

static void testPortMapper()
{
	std::printf("PortMapper\n");
	const int descriptorsBefore = openDescriptors();
	{
		Router router;
		router.natpmp = true;
		CHECK(router.start());
		PortMapper mapper;
		mapper.start(settingsFor(router));
		CHECK(waitFor(mapper, PortMapper::STATE_MAPPED));
		CHECK(mapper.method() == PortMapper::METHOD_NATPMP);
		CHECK(mapper.externalIP() == 0xCB007107u);
		mapper.stop();
		CHECK(mapper.state() == PortMapper::STATE_OFF);
		CHECK(router.count("natpmp map") == 2);
		CHECK(router.count("natpmp remove") == 2);
	}
	{
		Router router;
		router.natpmp = true;
		router.natpmpResult = 2;		// not authorized
		CHECK(router.start());
		PortMapper mapper;
		PortMapper::Settings settings = settingsFor(router);
		settings.tryUpnp = false;
		mapper.start(settings);
		CHECK(waitFor(mapper, PortMapper::STATE_FAILED));
		CHECK(mapper.failure() == PortMapper::FAILURE_REFUSED && mapper.refusalCode() == 2);
		CHECK(logHas(mapper, "not determined on Linux"));
	}
	{
		Router router;				// silent: neither NAT-PMP nor a search answer
		CHECK(router.start());
		PortMapper mapper;
		mapper.start(settingsFor(router));
		CHECK(waitFor(mapper, PortMapper::STATE_FAILED));
		CHECK(mapper.failure() == PortMapper::FAILURE_NO_ROUTER);
		CHECK(mapper.searchOutcome() == PortMapper::SEARCH_SILENT);
		CHECK(logHas(mapper, "does not answer"));
	}
	{
		Router router;
		router.ssdp = true;
		CHECK(router.start());
		PortMapper mapper;
		PortMapper::Settings settings = settingsFor(router);
		settings.tryNatPmp = false;
		mapper.start(settings);
		CHECK(waitFor(mapper, PortMapper::STATE_MAPPED));
		CHECK(mapper.method() == PortMapper::METHOD_UPNP);
		CHECK(mapper.searchOutcome() == PortMapper::SEARCH_ANSWERED);
		CHECK(mapper.externalIP() == 0xCB007109u);
		mapper.stop();
		CHECK(router.count("description") == 1);
		CHECK(router.count("AddPortMapping") == 2);
		CHECK(router.count("DeletePortMapping") == 2);
	}
	{
		Router router;				// the search stays silent, the description is asked directly
		CHECK(router.start());
		PortMapper mapper;
		PortMapper::Settings settings = settingsFor(router);
		settings.tryNatPmp = false;
		settings.directDescriptions = { { router.httpPort, "/root.xml" } };
		mapper.start(settings);
		CHECK(waitFor(mapper, PortMapper::STATE_MAPPED));
		CHECK(mapper.searchOutcome() == PortMapper::SEARCH_FILTERED);
		mapper.stop();
	}
	{
		Router router;				// the connection closes without an answer
		router.ssdp = true;
		router.dropSoap = true;
		CHECK(router.start());
		PortMapper mapper;
		PortMapper::Settings settings = settingsFor(router);
		settings.tryNatPmp = false;
		mapper.start(settings);
		CHECK(waitFor(mapper, PortMapper::STATE_FAILED));
		CHECK(logHas(mapper, "unreadable answer"));
	}
	{
		Router router;				// stop() while the worker waits ends it at once
		CHECK(router.start());
		PortMapper mapper;
		PortMapper::Settings settings = settingsFor(router);
		settings.timeoutMs = 60000;
		mapper.start(settings);
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		const auto start = std::chrono::steady_clock::now();
		mapper.stop();
		CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2000));
	}
	CHECK(openDescriptors() == descriptorsBefore);
}

int main()
{
	testUdpSocket();
	testBroadcasts();
	testIPv6();
	testPosixNetwork();
	testNames();
	testPortMapper();
	std::printf("%d checks, %d failures\n", s_checks, s_failures);
	return s_failures == 0 ? 0 : 1;
}
