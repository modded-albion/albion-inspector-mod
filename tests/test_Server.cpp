/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <array>
#include <string>

#include <gtest/gtest.h>
#include <moa_mod/inspector/Protocol.h>
#include <moa_mod/inspector/QueryTable.h>
#include <moa_mod/inspector/Server.h>
#include <winsock2.h>
#include <ws2tcpip.h>

using namespace moa_mod::inspector;

namespace
{

/// A client connection for the tests.
class Client
{
public:
	explicit Client(uint16_t port, const char* address = "127.0.0.1")
	{
		_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		sockaddr_in target {};
		target.sin_family = AF_INET;
		target.sin_port = htons(port);
		inet_pton(AF_INET, address, &target.sin_addr);
		_connected = connect(_socket, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) == 0;
	}
	~Client() { closesocket(_socket); }
	Client(const Client&) = delete;
	Client& operator=(const Client&) = delete;

	[[nodiscard]] bool Connected() const { return _connected; }

	void Send(const std::string& text) { (void)send(_socket, text.data(), static_cast<int>(text.size()), 0); }

	/// Send a text and read one answer line.
	[[nodiscard]] std::string Ask(const std::string& text)
	{
		Send(text);
		std::string answer;
		std::array<char, 1024> chunk {};
		while (answer.empty() || answer.back() != '\n')
		{
			const auto count = recv(_socket, chunk.data(), static_cast<int>(chunk.size()), 0);
			if (count <= 0)
			{
				break;
			}
			answer.append(chunk.data(), static_cast<size_t>(count));
		}
		return answer;
	}

private:
	SOCKET _socket = INVALID_SOCKET;
	bool _connected = false;
};

/// The handler of the game side in short: read the request and answer it with a table of queries.
[[nodiscard]] Server::Handler HandlerOf(QueryTable& table)
{
	return [&table](const std::string& line) {
		auto request = ParseRequest(line);
		if (!request)
		{
			return FormatAnswer(Failure(nullptr, request.GetError().message));
		}
		return FormatAnswer(table.Answer(*request));
	};
}

} // namespace

TEST(Server, AnswersEachLineOfAConnectionOnTheLoopbackAddress)
{
	QueryTable table;
	table.Add("ping", "", [](const nlohmann::json& params) { return nlohmann::json {{"echo", params.value("x", 0)}}; });
	Server server(HandlerOf(table));
	ASSERT_TRUE(server.Start(0));
	ASSERT_TRUE(server.Listening());
	ASSERT_NE(server.Port(), 0);

	Client client(server.Port());
	ASSERT_TRUE(client.Connected());
	EXPECT_EQ(client.Ask("{\"id\": 1, \"query\": \"ping\", \"params\": {\"x\": 4}}\n"),
	          "{\"id\":1,\"ok\":true,\"result\":{\"echo\":4}}\n");
	// A request can come in parts, and the answer comes when the line is complete.
	client.Send("{\"id\": 2, \"query\": \"pi");
	EXPECT_EQ(client.Ask("ng\"}\n"), "{\"id\":2,\"ok\":true,\"result\":{\"echo\":0}}\n");
	EXPECT_EQ(server.Requests(), 2u);
}

TEST(Server, GivesAnErrorForALineThatIsNotARequest)
{
	QueryTable table;
	Server server(HandlerOf(table));
	ASSERT_TRUE(server.Start(0));
	Client client(server.Port());
	ASSERT_TRUE(client.Connected());
	const auto answer = nlohmann::json::parse(client.Ask("hello\n"));
	EXPECT_EQ(answer.at("ok"), false);
	EXPECT_TRUE(answer.at("id").is_null());
	const auto unknown = nlohmann::json::parse(client.Ask("{\"id\": 5, \"query\": \"sky.state\"}\n"));
	EXPECT_EQ(unknown.at("id"), 5);
	EXPECT_EQ(unknown.at("error"), "the query 'sky.state' is not known; queries: []");
}

TEST(Server, RefusesAPortThatAnotherServerUsesAndStops)
{
	QueryTable table;
	Server first(HandlerOf(table));
	ASSERT_TRUE(first.Start(0));
	Server second(HandlerOf(table));
	const auto refused = second.Start(first.Port());
	ASSERT_FALSE(refused);
	EXPECT_NE(refused.GetError().message.find("127.0.0.1"), std::string::npos);
	first.Stop();
	EXPECT_FALSE(first.Listening());
	Client late(first.Port());
	EXPECT_FALSE(late.Connected());
}
