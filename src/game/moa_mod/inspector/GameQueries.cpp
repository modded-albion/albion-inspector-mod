/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa_mod/inspector/GameQueries.h"

#include <cstdint>
#include <cstring>

#include <format>
#include <regex>
#include <stdexcept>

#include <spdlog/spdlog.h>

namespace moa_mod::inspector
{

namespace
{
constexpr size_t k_DefaultFindLimit = 50;
} // namespace

const std::vector<ClassList::Entry>& ClassList::Get()
{
	std::call_once(_once, [this] {
		for (const auto& assembly : ListClasses(_api))
		{
			for (const auto* klass : assembly.classes)
			{
				_classes.push_back({_api.FullName(klass), assembly.name, klass});
			}
		}
	});
	return _classes;
}

nlohmann::json FindTypes(ClassList& classes, const nlohmann::json& params)
{
	const std::regex pattern(params.value("pattern", std::string(".*")), std::regex::icase);
	const auto limit = params.value("limit", k_DefaultFindLimit);
	auto found = nlohmann::json::array();
	size_t matches = 0;
	for (const auto& entry : classes.Get())
	{
		if (std::regex_search(entry.fullName, pattern) && ++matches <= limit)
		{
			found.push_back({{"fullName", entry.fullName}, {"assembly", entry.assembly}});
		}
	}
	return {{"matches", matches}, {"types", std::move(found)}};
}

nlohmann::json DescribeType(ClassList& classes, const Dumper& dumper, const nlohmann::json& params)
{
	const auto name = params.value("name", std::string());
	for (const auto& entry : classes.Get())
	{
		if (entry.fullName == name)
		{
			return dumper.DescribeClass(entry.klass, entry.assembly);
		}
	}
	throw std::runtime_error(std::format("no type has the full name '{}'; use types.find", name));
}

nlohmann::json CallMethod(const Managed& managed, const nlohmann::json& params)
{
	const auto space = params.value("namespace", std::string());
	const auto className = params.at("class").get<std::string>();
	const auto methodName = params.at("method").get<std::string>();
	const auto isStatic = params.value("static", false);
	// The arguments: "int" (one System.Int32, the first form of the query), or "args" (a list of numbers, true or false,
	// and texts for parameters of the types System.Int32, System.Single, System.Boolean and System.String).
	auto arguments = params.contains("args") ? params.at("args") : nlohmann::json::array();
	if (params.contains("int"))
	{
		arguments = nlohmann::json::array({params.at("int")});
	}
	if (!arguments.is_array())
	{
		throw std::runtime_error("'args' must be a list");
	}
	const auto& api = managed.Api();
	auto klass = managed.Class(space.c_str(), className.c_str());
	if (!klass)
	{
		throw std::runtime_error(klass.GetError().message);
	}
	const auto count = static_cast<int>(arguments.size());
	const auto* method = api.il2cpp_class_get_method_from_name(*klass, methodName.c_str(), count);
	if (method == nullptr)
	{
		throw std::runtime_error(std::format("the class {} has no method {} with {} parameters", className, methodName, count));
	}
	// The values live here until the call ends. Each parameter gets a pointer to its value.
	std::vector<int32_t> ints(arguments.size());
	std::vector<float> floats(arguments.size());
	std::vector<uint8_t> flags(arguments.size());
	std::vector<void*> pointers;
	for (size_t index = 0; index < arguments.size(); ++index)
	{
		const auto type = api.TypeName(api.il2cpp_method_get_param(method, static_cast<uint32_t>(index)));
		const auto& value = arguments[index];
		if (type == "System.Int32" && value.is_number_integer())
		{
			ints[index] = value.get<int32_t>();
			pointers.push_back(&ints[index]);
		}
		else if (type == "System.Single" && value.is_number())
		{
			floats[index] = value.get<float>();
			pointers.push_back(&floats[index]);
		}
		else if (type == "System.Boolean" && value.is_boolean())
		{
			flags[index] = value.get<bool>() ? 1 : 0;
			pointers.push_back(&flags[index]);
		}
		else if (type == "System.String" && value.is_string())
		{
			pointers.push_back(managed.String(value.get<std::string>().c_str()));
		}
		else
		{
			throw std::runtime_error(std::format("the parameter {} of {}.{} is {}; the value {} does not fit", index, className,
			                                     methodName, type, value.dump()));
		}
	}
	Il2CppObject* self = nullptr;
	if (!isStatic)
	{
		auto instance = managed.SingletonInstance(className.c_str());
		if (!instance)
		{
			throw std::runtime_error(instance.GetError().message);
		}
		self = *instance;
	}
	auto result = managed.InvokeArray(method, self, pointers);
	if (!result)
	{
		throw std::runtime_error(result.GetError().message);
	}
	spdlog::info("inspector: the query called {}.{}", className, methodName);
	const auto resultType = *result == nullptr ? std::string("null") : api.FullName(managed.il2cpp_object_get_class(*result));
	nlohmann::json answer {{"called", std::format("{}.{}", className, methodName)}, {"result", resultType}};
	// A boxed number or flag also gives its value.
	if (*result != nullptr)
	{
		const auto* raw = managed.il2cpp_object_unbox(*result);
		if (resultType == "System.Int32")
		{
			int32_t value = 0;
			std::memcpy(&value, raw, sizeof(value));
			answer["value"] = value;
		}
		else if (resultType == "System.Single")
		{
			float value = 0.0f;
			std::memcpy(&value, raw, sizeof(value));
			answer["value"] = value;
		}
		else if (resultType == "System.Boolean")
		{
			answer["value"] = *static_cast<const uint8_t*>(raw) != 0;
		}
	}
	return answer;
}

} // namespace moa_mod::inspector
