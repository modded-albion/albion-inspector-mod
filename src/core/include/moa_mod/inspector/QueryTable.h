/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa_mod/inspector/Protocol.h>
#include <nlohmann/json.hpp>

namespace moa_mod::inspector
{

/// A query of the loader or of another mod, as the loader lists it.
struct RemoteQuery
{
	std::string name;
	std::string help;
	std::string mod;
};

/// The queries of the loader and of the other mods. The game side calls them through the loader; the tests give a fake.
class RemoteQueries
{
public:
	virtual ~RemoteQueries() = default;

	/// The queries that the loader knows now.
	[[nodiscard]] virtual moa::Result<std::vector<RemoteQuery>> List() = 0;
	/// Call one query and return its answer or its error.
	[[nodiscard]] virtual moa::Result<nlohmann::json> Call(const std::string& name, const nlohmann::json& params) = 0;
};

/// Read the JSON list of `listQueries` of the loader.
[[nodiscard]] moa::Result<std::vector<RemoteQuery>> ParseRemoteQueries(const nlohmann::json& list);

/// The queries that the inspector answers: its own queries first, then the queries of the loader and of the mods. A
/// query of the inspector hides a query of a mod with the same name.
class QueryTable
{
public:
	using Query = std::function<nlohmann::json(const nlohmann::json& params)>;

	explicit QueryTable(RemoteQueries* remote = nullptr)
	    : _remote(remote)
	{
	}

	/// Add a query of the inspector. A query with the same name replaces the old one.
	void Add(const std::string& name, std::string help, Query query);

	/// Answer one request. An exception of a query gives its message as the error.
	[[nodiscard]] nlohmann::json Answer(const Request& request);

	/// The names of all queries, in order, with no name two times.
	[[nodiscard]] std::vector<std::string> Names();

	/// The name, the help and the owner of each query.
	[[nodiscard]] nlohmann::json Describe();

private:
	struct Local
	{
		std::string help;
		Query query;
	};

	[[nodiscard]] std::vector<RemoteQuery> Remote();

	RemoteQueries* _remote;
	std::map<std::string, Local> _local;
};

/// Post a function to the main thread of the game. Return false if the loader did not take it.
using MainThreadPoster = std::function<bool(std::function<void()>)>;

/// Run `work` on the main thread through `post`, and wait for its result for not more than `timeout`. An exception of
/// `work` gives its message as the error. After a timeout, `work` can still run later; it must own what it uses.
[[nodiscard]] moa::Result<nlohmann::json> RunAndWait(const MainThreadPoster& post, std::function<nlohmann::json()> work,
                                                     std::chrono::milliseconds timeout);

} // namespace moa_mod::inspector
