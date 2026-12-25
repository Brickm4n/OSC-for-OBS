// osc-server.cpp
#include "osc-server.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cstdio>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

namespace oscobs {

OscServer::~OscServer()
{
	stop();
}

bool OscServer::start(const std::string &ip, uint16_t port, MessageHandler h, std::string &err)
{
	stop();
	handler = std::move(h);

	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		err = "socket() failed";
		return false;
	}

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	if (ip.empty() || ip == "0.0.0.0" || ip == "*") {
		addr.sin_addr.s_addr = INADDR_ANY;
	} else if (inet_addr(ip.c_str()) == INADDR_NONE) {
		closesocket(sock);
		sock = INVALID_SOCKET;
		err = "invalid bind IP: " + ip;
		return false;
	} else {
		addr.sin_addr.s_addr = inet_addr(ip.c_str());
	}

	// Allow quick restart on the same port
	BOOL reuse = TRUE;
	setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&reuse), sizeof(reuse));

	if (bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == SOCKET_ERROR) {
		err = "bind() failed on " + ip + ":" + std::to_string(port) + " (winerr " +
		      std::to_string(WSAGetLastError()) + ")";
		closesocket(sock);
		sock = INVALID_SOCKET;
		return false;
	}

	// Receive timeout so the loop can notice the stop flag promptly
	DWORD timeout = 200;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));

	sockaddr_in bound{};
	int boundLen = sizeof(bound);
	if (getsockname(sock, reinterpret_cast<sockaddr *>(&bound), &boundLen) == 0)
		boundPort = ntohs(bound.sin_port);
	else
		boundPort = port;

	run = true;
	thread = std::thread([this] { loop(); });
	return true;
}

void OscServer::stop()
{
	if (run.exchange(false)) {
		if (thread.joinable())
			thread.join();
	}
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	boundPort = 0;
}

void OscServer::loop()
{
	std::vector<uint8_t> buf(65536);
	while (run.load()) {
		int received = recv(sock, reinterpret_cast<char *>(buf.data()), static_cast<int>(buf.size()), 0);
		if (received == SOCKET_ERROR) {
			const int err = WSAGetLastError();
			if (err == WSAEINTR || err == WSAECONNRESET)
				continue;
			if (!run.load())
				break;
			// timeout or transient error
			if (err != WSAETIMEDOUT)
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			continue;
		}
		if (received <= 0)
			continue;

		std::vector<OscMessage> messages = oscParse(buf.data(), size_t(received));
		for (const OscMessage &msg : messages) {
			if (handler)
				handler(msg);
		}
	}
}

} // namespace oscobs