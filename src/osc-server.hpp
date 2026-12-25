// osc-server.hpp - UDP listener thread for incoming OSC messages
#pragma once

#include "osc.hpp"

#include <winsock2.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace oscobs {

class OscServer {
public:
	using MessageHandler = std::function<void(const OscMessage &)>;

	~OscServer();

	// Binds a UDP socket and starts the receive thread. The handler is invoked
	// on the server thread - implementations must be thread-safe.
	// Returns false and fills `err` on failure (e.g. port in use).
	bool start(const std::string &ip, uint16_t port, MessageHandler handler, std::string &err);
	void stop();
	bool running() const { return run.load(); }
	uint16_t port() const { return boundPort; }

private:
	void loop();

	SOCKET sock = INVALID_SOCKET;
	std::thread thread;
	std::atomic<bool> run{false};
	MessageHandler handler;
	uint16_t boundPort = 0;
};

} // namespace oscobs