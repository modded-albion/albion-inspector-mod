/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <array>
#include <exception>
#include <utility>

#include <moa_mod/inspector/Protocol.h>
#include <moa_mod/inspector/Server.h>
#include <spdlog/spdlog.h>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace moa_mod::inspector
{

namespace
{
/// A socket that closes when the object goes out of scope.
class Socket
{
public:
	explicit Socket(SOCKET handle)
	    : _handle(handle)
	{
	}
	~Socket()
	{
		if (_handle != INVALID_SOCKET)
		{
			closesocket(_handle);
		}
	}
	Socket(const Socket&) = delete;
	Socket& operator=(const Socket&) = delete;

	[[nodiscard]] SOCKET Get() const { return _handle; }

private:
	SOCKET _handle;
};

/// Send all bytes of a text. Return false if the connection closed.
[[nodiscard]] bool SendAll(SOCKET socket, const std::string& text)
{
	size_t sent = 0;
	while (sent < text.size())
	{
		const auto count = send(socket, text.data() + sent, static_cast<int>(text.size() - sent), 0);
		if (count == SOCKET_ERROR || count <= 0)
		{
			return false;
		}
		sent += static_cast<size_t>(count);
	}
	return true;
}
} // namespace

Server::Server(Handler handler)
    : _handler(std::move(handler))
    , _listener(static_cast<uintptr_t>(INVALID_SOCKET))
{
}

Server::~Server()
{
	Stop();
	if (_acceptThread.joinable())
	{
		_acceptThread.join();
	}
}

moa::Result<void> Server::Start(uint16_t port)
{
	WSADATA data;
	if (const auto result = WSAStartup(MAKEWORD(2, 2), &data); result != 0)
	{
		return moa::MakeError("WSAStartup did not complete (error {})", result);
	}
	const auto listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (listener == INVALID_SOCKET)
	{
		return moa::MakeError("the inspector cannot make a socket (error {})", WSAGetLastError());
	}
	// Only programs on this computer can connect: the socket uses the loopback address and no other address.
	sockaddr_in address {};
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	// Another program must not take the port while the inspector listens on it.
	BOOL exclusive = TRUE;
	(void)setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
	if (bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 || listen(listener, SOMAXCONN) != 0)
	{
		const auto error = WSAGetLastError();
		closesocket(listener);
		return moa::MakeError("the inspector cannot listen on 127.0.0.1:{} (error {})", port, error);
	}
	// Port 0 lets the system choose a free port; the tests use it.
	sockaddr_in bound {};
	int length = sizeof(bound);
	_port = getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &length) == 0 ? ntohs(bound.sin_port) : port;
	_listener = static_cast<uintptr_t>(listener);
	_listening = true;
	_acceptThread = std::thread([this] { Accept(); });
	return {};
}

void Server::Stop()
{
	_stopping = true;
	if (_listening.exchange(false))
	{
		// The accept call of the other thread stops when the socket closes.
		closesocket(static_cast<SOCKET>(_listener));
	}
}

void Server::Accept()
{
	while (!_stopping.load())
	{
		const auto client = accept(static_cast<SOCKET>(_listener), nullptr, nullptr);
		if (client == INVALID_SOCKET)
		{
			if (_stopping.load())
			{
				return;
			}
			spdlog::warn("inspector: accept failed (error {})", WSAGetLastError());
			continue;
		}
		try
		{
			std::thread([this, client] { Serve(static_cast<uintptr_t>(client)); }).detach();
		}
		catch (const std::exception& error)
		{
			spdlog::error("inspector: no thread for a connection: {}", error.what());
			closesocket(client);
		}
	}
}

void Server::Serve(uintptr_t clientSocket)
{
	const Socket client(static_cast<SOCKET>(clientSocket));
	LineReader reader;
	std::array<char, 4096> chunk {};
	while (!_stopping.load())
	{
		const auto received = recv(client.Get(), chunk.data(), static_cast<int>(chunk.size()), 0);
		if (received <= 0)
		{
			return;
		}
		if (!reader.Append(std::string_view(chunk.data(), static_cast<size_t>(received))))
		{
			spdlog::warn("inspector: a request is longer than {} bytes; the connection closes", k_MaxRequestSize);
			return;
		}
		while (auto line = reader.Next())
		{
			if (_stopping.load())
			{
				return;
			}
			if (line->empty())
			{
				continue;
			}
			++_requests;
			if (!SendAll(client.Get(), _handler(*line)))
			{
				return;
			}
		}
	}
}

} // namespace moa_mod::inspector
