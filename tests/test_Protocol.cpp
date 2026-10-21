/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <string>

#include <gtest/gtest.h>
#include <moa_mod/inspector/Protocol.h>

using namespace moa_mod::inspector;

TEST(LineReader, GivesEachCompleteLineAndKeepsTheRest)
{
	LineReader reader;
	ASSERT_TRUE(reader.Append("{\"a\":1}\n{\"b\""));
	EXPECT_EQ(reader.Next(), std::optional<std::string>("{\"a\":1}"));
	EXPECT_FALSE(reader.Next());
	ASSERT_TRUE(reader.Append(":2}\r\n\n"));
	EXPECT_EQ(reader.Next(), std::optional<std::string>("{\"b\":2}"));
	EXPECT_EQ(reader.Next(), std::optional<std::string>(""));
	EXPECT_FALSE(reader.Next());
}

TEST(LineReader, RefusesAnOpenLineThatIsTooLong)
{
	LineReader reader(8);
	EXPECT_TRUE(reader.Append("12345678"));
	EXPECT_FALSE(reader.Append("9"));
	LineReader complete(8);
	// The complete lines do not count against the limit.
	EXPECT_TRUE(complete.Append("1234567890\n12"));
}

TEST(Protocol, ReadsARequestWithItsIdAndParameters)
{
	const auto request = ParseRequest(R"({"id": 7, "query": "sky.state", "params": {"on": true}})");
	ASSERT_TRUE(request) << request.GetError().message;
	EXPECT_EQ(request->id, 7);
	EXPECT_EQ(request->query, "sky.state");
	EXPECT_EQ(request->params.at("on"), true);

	const auto bare = ParseRequest(R"({"query": "ping", "params": null})");
	ASSERT_TRUE(bare);
	EXPECT_TRUE(bare->id.is_null());
	EXPECT_TRUE(bare->params.is_object());
	EXPECT_TRUE(bare->params.empty());
}

TEST(Protocol, RefusesARequestThatIsNotCorrect)
{
	EXPECT_FALSE(ParseRequest("not json"));
	EXPECT_FALSE(ParseRequest("[1, 2]"));
	EXPECT_FALSE(ParseRequest(R"({"id": 1})"));
	EXPECT_FALSE(ParseRequest(R"({"query": 3})"));
	const auto params = ParseRequest(R"({"query": "ping", "params": [1]})");
	ASSERT_FALSE(params);
	EXPECT_NE(params.GetError().message.find("ping"), std::string::npos);
}

TEST(Protocol, WritesTheAnswersOfTheResearchMod)
{
	EXPECT_EQ(FormatAnswer(Success(1, {{"x", 2}})), "{\"id\":1,\"ok\":true,\"result\":{\"x\":2}}\n");
	EXPECT_EQ(FormatAnswer(Failure(nullptr, "bad")), "{\"error\":\"bad\",\"id\":null,\"ok\":false}\n");
	// A text that is not UTF-8 does not stop the answer.
	const auto answer = FormatAnswer(Success(1, std::string("\xff")));
	EXPECT_EQ(answer.back(), '\n');
}

TEST(Protocol, TakesThePortFromTheEnvironmentOrTheSettings)
{
	EXPECT_EQ(*ResolvePort(std::nullopt, 47900), 47900);
	EXPECT_EQ(*ResolvePort(std::string(), 47901), 47901);
	EXPECT_EQ(*ResolvePort(std::string("48000"), 47900), 48000);
	EXPECT_FALSE(ResolvePort(std::string("48k"), 47900));
	EXPECT_FALSE(ResolvePort(std::string("70000"), 47900));
	EXPECT_FALSE(ResolvePort(std::nullopt, 0));
}

TEST(Protocol, DescribesThePortFileForTheTools)
{
	EXPECT_EQ(PortFileName(1234), "1234.json");
	const auto entry = PortFileJson(1234, 47900, "guid", "F:/game");
	EXPECT_EQ(entry.at("pid"), 1234);
	EXPECT_EQ(entry.at("port"), 47900);
	EXPECT_EQ(entry.at("buildGuid"), "guid");
	EXPECT_EQ(entry.at("game"), "F:/game");
}
