/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "moa_mod/Il2Cpp.h"
#include "moa_mod/Managed.h"
#include "moa_mod/inspector/Dumper.h"

namespace moa_mod::inspector
{

/// The list of all managed classes, made one time at the first use. The query threads use it.
class ClassList
{
public:
	struct Entry
	{
		std::string fullName;
		std::string assembly;
		const Il2CppClass* klass;
	};

	explicit ClassList(const Il2CppApi& api)
	    : _api(api)
	{
	}

	/// The classes. Call it on a thread that IL2CPP attached.
	[[nodiscard]] const std::vector<Entry>& Get();

private:
	const Il2CppApi& _api;
	std::once_flag _once;
	std::vector<Entry> _classes;
};

/// Find the managed types whose full name matches a regular expression: {"pattern", "limit"}. Attached thread.
[[nodiscard]] nlohmann::json FindTypes(ClassList& classes, const nlohmann::json& params);

/// Describe one managed type by its full name: {"name"}. Attached thread.
[[nodiscard]] nlohmann::json DescribeType(ClassList& classes, const Dumper& dumper, const nlohmann::json& params);

/// Call a static method, or a method of the instance of a singleton of the game: {"namespace", "class", "method",
/// "static", "args"} or {"int"} for one System.Int32. Main thread only.
[[nodiscard]] nlohmann::json CallMethod(const Managed& managed, const nlohmann::json& params);

} // namespace moa_mod::inspector
