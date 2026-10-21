/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include <moa/common/Result.h>

namespace moa_mod::inspector
{

/// A TCP server on 127.0.0.1 only. It reads one request on each line and writes one answer on each line. Each
/// connection gets its own thread, so a slow query does not stop the other connections.
class Server
{
public:
	/// Give the answer line (with its line end) for one request line.
	using Handler = std::function<std::string(const std::string& line)>;

	explicit Server(Handler handler);
	~Server();
	Server(const Server&) = delete;
	Server& operator=(const Server&) = delete;

	/// Open the socket on 127.0.0.1 and the port, and start the thread that accepts the connections. Return an error if
	/// the socket does not open, for example when another program uses the port. With port 0, the system chooses a free
	/// port; `Port` gives it.
	[[nodiscard]] moa::Result<void> Start(uint16_t port);

	/// Close the socket. The open connections stop after their current request.
	void Stop();

	[[nodiscard]] bool Listening() const { return _listening.load(); }
	[[nodiscard]] uint16_t Port() const { return _port; }
	[[nodiscard]] uint64_t Requests() const { return _requests.load(); }

private:
	void Accept();
	void Serve(uintptr_t client);

	Handler _handler;
	uintptr_t _listener;
	uint16_t _port = 0;
	std::atomic<bool> _listening = false;
	std::atomic<bool> _stopping = false;
	std::atomic<uint64_t> _requests = 0;
	std::thread _acceptThread;
};

} // namespace moa_mod::inspector
