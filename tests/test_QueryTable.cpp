/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <chrono>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <moa_mod/inspector/QueryTable.h>

using namespace moa_mod::inspector;

namespace
{

/// The loader and the other mods for the tests.
class FakeRemote final: public RemoteQueries
{
public:
	moa::Result<std::vector<RemoteQuery>> List() override
	{
		if (broken)
		{
			return moa::MakeError("no list");
		}
		return queries;
	}
	moa::Result<nlohmann::json> Call(const std::string& name, const nlohmann::json& params) override
	{
		calls.push_back(name);
		if (name == "sky.fail")
		{
			return moa::MakeError("the sky mod is off");
		}
		return nlohmann::json {{"query", name}, {"params", params}};
	}

	std::vector<RemoteQuery> queries {{.name = "sky.state", .help = "The sky.", .mod = "Sky"},
	                                  {.name = "sky.fail", .help = "", .mod = "Sky"},
	                                  {.name = "ping", .help = "", .mod = "Other"}};
	std::vector<std::string> calls;
	bool broken = false;
};

[[nodiscard]] Request Make(std::string query, nlohmann::json params = nlohmann::json::object())
{
	return Request {.id = 3, .query = std::move(query), .params = std::move(params)};
}

} // namespace

TEST(QueryTable, AnswersALocalQueryAndGivesAnExceptionAsTheError)
{
	QueryTable table;
	table.Add("ping", "", [](const nlohmann::json& /*params*/) { return nlohmann::json {{"pid", 1}}; });
	table.Add("type.describe", "", [](const nlohmann::json& params) -> nlohmann::json {
		throw std::runtime_error("no type has the full name '" + params.value("name", std::string()) + "'");
	});
	EXPECT_EQ(table.Answer(Make("ping")), Success(3, {{"pid", 1}}));
	EXPECT_EQ(table.Answer(Make("type.describe", {{"name", "X"}})), Failure(3, "no type has the full name 'X'"));
}

TEST(QueryTable, CallsTheQueriesOfTheModsAndHidesThemBehindALocalQuery)
{
	FakeRemote remote;
	QueryTable table(&remote);
	table.Add("ping", "Local.", [](const nlohmann::json& /*params*/) { return nlohmann::json("local"); });
	EXPECT_EQ(table.Answer(Make("ping")).at("result"), "local");
	const auto sky = table.Answer(Make("sky.state", {{"on", true}}));
	EXPECT_EQ(sky.at("ok"), true);
	EXPECT_EQ(sky.at("result").at("params").at("on"), true);
	EXPECT_EQ(table.Answer(Make("sky.fail")), Failure(3, "the sky mod is off"));
	EXPECT_EQ(remote.calls, (std::vector<std::string> {"sky.state", "sky.fail"}));

	EXPECT_EQ(table.Names(), (std::vector<std::string> {"ping", "sky.fail", "sky.state"}));
	const auto described = table.Describe();
	ASSERT_EQ(described.size(), 3u);
	EXPECT_EQ(described[0].at("mod"), "Inspector");
	EXPECT_EQ(described[2].at("help"), "The sky.");
}

TEST(QueryTable, NamesAllQueriesWhenAQueryIsNotKnown)
{
	FakeRemote remote;
	QueryTable table(&remote);
	table.Add("dump.run", "", [](const nlohmann::json& /*params*/) { return nlohmann::json(); });
	const auto answer = table.Answer(Make("camera.state"));
	EXPECT_EQ(answer.at("ok"), false);
	EXPECT_EQ(answer.at("error"),
	          R"(the query 'camera.state' is not known; queries: ["dump.run","ping","sky.fail","sky.state"])");
	// With no list of the loader, the local queries still work.
	remote.broken = true;
	EXPECT_EQ(table.Names(), (std::vector<std::string> {"dump.run"}));
	EXPECT_EQ(table.Answer(Make("sky.state")).at("ok"), false);
}

TEST(ParseRemoteQueries, ReadsTheListOfTheLoader)
{
	const auto list = ParseRemoteQueries(nlohmann::json::parse(R"([{"name": "a.b", "help": "H", "mod": "M"}, {"name": "c"}])"));
	ASSERT_TRUE(list);
	ASSERT_EQ(list->size(), 2u);
	EXPECT_EQ((*list)[0].mod, "M");
	EXPECT_EQ((*list)[1].help, "");
	EXPECT_FALSE(ParseRemoteQueries(nlohmann::json::object()));
	EXPECT_FALSE(ParseRemoteQueries(nlohmann::json::parse(R"([{"help": "no name"}])")));
}

TEST(RunAndWait, RunsTheWorkOnTheOtherThreadAndGivesItsResultOrError)
{
	std::vector<std::function<void()>> tasks;
	const MainThreadPoster post = [&tasks](std::function<void()> task) {
		tasks.push_back(std::move(task));
		return true;
	};
	// The main thread of the test runs the task while the other thread waits.
	moa::Result<nlohmann::json> result = moa::MakeError("not run");
	std::thread waiter([&] { result = RunAndWait(post, [] { return nlohmann::json(5); }, std::chrono::seconds(10)); });
	while (true)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
		if (!tasks.empty())
		{
			break;
		}
	}
	tasks[0]();
	waiter.join();
	ASSERT_TRUE(result) << result.GetError().message;
	EXPECT_EQ(*result, 5);

	const MainThreadPoster now = [](std::function<void()> task) {
		task();
		return true;
	};
	const auto failed =
	    RunAndWait(now, []() -> nlohmann::json { throw std::runtime_error("the camera mod is off"); }, std::chrono::seconds(1));
	ASSERT_FALSE(failed);
	EXPECT_EQ(failed.GetError().message, "the camera mod is off");
}

TEST(RunAndWait, StopsAfterTheTimeoutAndWhenTheLoaderRefusesTheTask)
{
	std::function<void()> late;
	const MainThreadPoster keep = [&late](std::function<void()> task) {
		late = std::move(task);
		return true;
	};
	const auto timeout = RunAndWait(keep, [] { return nlohmann::json(1); }, std::chrono::milliseconds(10));
	ASSERT_FALSE(timeout);
	EXPECT_NE(timeout.GetError().message.find("did not do the query"), std::string::npos);
	// The task can still run after the timeout.
	late();

	const MainThreadPoster refuse = [](std::function<void()> /*task*/) { return false; };
	EXPECT_FALSE(RunAndWait(refuse, [] { return nlohmann::json(1); }, std::chrono::seconds(1)));
}
