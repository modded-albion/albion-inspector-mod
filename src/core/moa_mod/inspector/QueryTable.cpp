/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <exception>
#include <format>
#include <future>
#include <memory>
#include <utility>

#include <moa_mod/inspector/QueryTable.h>

namespace moa_mod::inspector
{

moa::Result<std::vector<RemoteQuery>> ParseRemoteQueries(const nlohmann::json& list)
{
	if (!list.is_array())
	{
		return moa::MakeError("the list of the queries is not a JSON array");
	}
	std::vector<RemoteQuery> queries;
	for (const auto& item : list)
	{
		if (!item.is_object() || !item.contains("name") || !item.at("name").is_string())
		{
			return moa::MakeError("an item of the list of the queries has no name");
		}
		queries.push_back(RemoteQuery {.name = item.at("name").get<std::string>(),
		                               .help = item.value("help", std::string()),
		                               .mod = item.value("mod", std::string())});
	}
	return queries;
}

void QueryTable::Add(const std::string& name, std::string help, Query query)
{
	_local[name] = Local {.help = std::move(help), .query = std::move(query)};
}

std::vector<RemoteQuery> QueryTable::Remote()
{
	if (_remote == nullptr)
	{
		return {};
	}
	auto list = _remote->List();
	return list ? std::move(*list) : std::vector<RemoteQuery>();
}

std::vector<std::string> QueryTable::Names()
{
	std::vector<std::string> names;
	for (const auto& [name, local] : _local)
	{
		names.push_back(name);
	}
	for (const auto& query : Remote())
	{
		names.push_back(query.name);
	}
	std::ranges::sort(names);
	const auto [first, last] = std::ranges::unique(names);
	names.erase(first, last);
	return names;
}

nlohmann::json QueryTable::Describe()
{
	auto list = nlohmann::json::array();
	for (const auto& [name, local] : _local)
	{
		list.push_back({{"name", name}, {"help", local.help}, {"mod", "Inspector"}});
	}
	for (const auto& query : Remote())
	{
		if (!_local.contains(query.name))
		{
			list.push_back({{"name", query.name}, {"help", query.help}, {"mod", query.mod}});
		}
	}
	std::sort(list.begin(), list.end(), [](const nlohmann::json& a, const nlohmann::json& b) {
		return a.at("name").get<std::string>() < b.at("name").get<std::string>();
	});
	return list;
}

nlohmann::json QueryTable::Answer(const Request& request)
{
	try
	{
		if (const auto local = _local.find(request.query); local != _local.end())
		{
			return Success(request.id, local->second.query(request.params));
		}
		const auto remote = Remote();
		if (std::ranges::find(remote, request.query, &RemoteQuery::name) != remote.end())
		{
			auto answer = _remote->Call(request.query, request.params);
			return answer ? Success(request.id, std::move(*answer)) : Failure(request.id, answer.GetError().message);
		}
		return Failure(request.id,
		               std::format("the query '{}' is not known; queries: {}", request.query, nlohmann::json(Names()).dump()));
	}
	catch (const std::exception& error)
	{
		return Failure(request.id, error.what());
	}
	catch (...)
	{
		return Failure(request.id, "an unknown exception in the query");
	}
}

moa::Result<nlohmann::json> RunAndWait(const MainThreadPoster& post, std::function<nlohmann::json()> work,
                                       std::chrono::milliseconds timeout)
{
	// The promise is shared: after a timeout, the task can still run and set it.
	auto promise = std::make_shared<std::promise<nlohmann::json>>();
	auto future = promise->get_future();
	const bool posted = post([promise, work = std::move(work)] {
		try
		{
			promise->set_value(work());
		}
		catch (...)
		{
			promise->set_exception(std::current_exception());
		}
	});
	if (!posted)
	{
		return moa::MakeError("the loader did not take the task for the main thread");
	}
	if (future.wait_for(timeout) != std::future_status::ready)
	{
		return moa::MakeError("the main thread did not do the query in {} ms; the game can be in a load", timeout.count());
	}
	try
	{
		return future.get();
	}
	catch (const std::exception& error)
	{
		return moa::MakeError("{}", error.what());
	}
	catch (...)
	{
		return moa::MakeError("an unknown exception in the query");
	}
}

} // namespace moa_mod::inspector
