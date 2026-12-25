// osc-client.cpp
#include "osc-client.hpp"

#include <ws2tcpip.h>

#include <cmath>

namespace oscobs {

OscClient::~OscClient()
{
	close();
}

bool OscClient::open(std::string &err)
{
	close();
	sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock == INVALID_SOCKET) {
		err = "socket() failed (winerr " + std::to_string(WSAGetLastError()) + ")";
		return false;
	}
	return true;
}

void OscClient::close()
{
	std::lock_guard<std::mutex> lock(mtx);
	if (sock != INVALID_SOCKET) {
		closesocket(sock);
		sock = INVALID_SOCKET;
	}
	hasTarget = false;
}

bool OscClient::isOpen() const
{
	return sock != INVALID_SOCKET;
}

void OscClient::setTarget(const std::string &ip, uint16_t port)
{
	std::lock_guard<std::mutex> lock(mtx);
	target = sockaddr_in{};
	target.sin_family = AF_INET;
	target.sin_port = htons(port);
	target.sin_addr.s_addr = inet_addr(ip.c_str());
	hasTarget = target.sin_addr.s_addr != INADDR_NONE;
}

bool OscClient::send(const OscMessage &msg)
{
	std::lock_guard<std::mutex> lock(mtx);
	if (sock == INVALID_SOCKET || !hasTarget)
		return false;
	const std::vector<uint8_t> data = oscEncode(msg);
	const int sent =
		sendto(sock, reinterpret_cast<const char *>(data.data()), static_cast<int>(data.size()), 0,
		       reinterpret_cast<sockaddr *>(&target), sizeof(target));
	return sent == static_cast<int>(data.size());
}

bool OscClient::sendString(const std::string &address, const std::string &value)
{
	OscMessage msg;
	msg.address = address;
	msg.args.push_back(OscArg::makeString(value));
	return send(msg);
}

bool OscClient::sendInt(const std::string &address, int value)
{
	OscMessage msg;
	msg.address = address;
	msg.args.push_back(OscArg::makeInt(value));
	return send(msg);
}

bool OscClient::sendFloat(const std::string &address, float value)
{
	OscMessage msg;
	msg.address = address;
	msg.args.push_back(OscArg::makeFloat(value));
	return send(msg);
}

bool OscClient::sendBool(const std::string &address, bool value)
{
	OscMessage msg;
	msg.address = address;
	msg.args.push_back(OscArg::makeBool(value));
	return send(msg);
}

} // namespace oscobs