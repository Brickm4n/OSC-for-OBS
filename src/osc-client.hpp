// osc-client.hpp - UDP sender used for OBS -> application OSC feedback
#pragma once

#include "osc.hpp"

#include <winsock2.h>

#include <mutex>
#include <string>

namespace oscobs {

class OscClient {
public:
	~OscClient();

	bool open(std::string &err);
	void close();
	bool isOpen() const;

	void setTarget(const std::string &ip, uint16_t port);

	// Thread-safe message send. Returns false on socket errors.
	bool send(const OscMessage &msg);

	// Convenience senders
	bool sendString(const std::string &address, const std::string &value);
	bool sendInt(const std::string &address, int value);
	bool sendFloat(const std::string &address, float value);
	bool sendBool(const std::string &address, bool value);

private:
	SOCKET sock = INVALID_SOCKET;
	sockaddr_in target{};
	bool hasTarget = false;
	std::mutex mtx;
};

} // namespace oscobs