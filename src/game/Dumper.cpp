/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "game/Dumper.h"

#include <chrono>
#include <format>
#include <fstream>

#include <spdlog/spdlog.h>
#include <windows.h>

namespace moa_mod::inspector
{

namespace
{
// Field attributes from ECMA-335.
constexpr int k_FieldAccessMask = 0x0007;
constexpr int k_FieldPublic = 0x0006;
constexpr int k_FieldStatic = 0x0010;
constexpr int k_FieldInitOnly = 0x0020;
constexpr int k_FieldLiteral = 0x0040;
constexpr int k_FieldNotSerialized = 0x0080;

// Method attributes from ECMA-335.
constexpr uint32_t k_MethodAccessMask = 0x0007;
constexpr uint32_t k_MethodPublic = 0x0006;
constexpr uint32_t k_MethodStatic = 0x0010;
constexpr uint32_t k_MethodVirtual = 0x0040;
constexpr uint32_t k_MethodAbstract = 0x0400;

/// Call the function, and return false if it causes an access violation. After an access violation, the stack
/// unwinds without destructors, so the memory of the call can leak. A leak is better than a crash of the game.
bool CallWithGuard(void (*function)(void*), void* context)
{
	__try
	{
		function(context);
		return true;
	}
	__except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		return false;
	}
}

[[nodiscard]] const Il2CppClass* FindClass(const Il2CppApi& api, const char* space, const char* name)
{
	size_t count = 0;
	const auto** assemblies = api.il2cpp_domain_get_assemblies(api.il2cpp_domain_get(), &count);
	for (size_t i = 0; i < count; ++i)
	{
		if (auto* klass = api.il2cpp_class_from_name(api.il2cpp_assembly_get_image(assemblies[i]), space, name);
		    klass != nullptr)
		{
			return klass;
		}
	}
	return nullptr;
}
} // namespace

Dumper::Dumper(const Il2CppApi& api)
    : _api(api)
    , _serializeField(FindClass(api, "UnityEngine", "SerializeField"))
    , _serializeReference(FindClass(api, "UnityEngine", "SerializeReference"))
{
}

bool Dumper::HasAttribute(FieldInfo* field, const Il2CppClass* attribute) const
{
	return attribute != nullptr && _api.il2cpp_field_has_attribute(field, attribute);
}

std::optional<nlohmann::json> Dumper::TryDescribeClass(const Il2CppClass* klass, const std::string& assembly) const
{
	struct Call
	{
		const Dumper* dumper;
		const Il2CppClass* klass;
		const std::string* assembly;
		nlohmann::json result;
	} call {this, klass, &assembly, {}};

	const auto run = [](void* context) {
		auto& item = *static_cast<Call*>(context);
		item.result = item.dumper->DescribeClass(item.klass, *item.assembly);
	};
	if (!CallWithGuard(run, &call))
	{
		return std::nullopt;
	}
	return std::move(call.result);
}

nlohmann::json Dumper::DescribeClass(const Il2CppClass* klass, const std::string& assembly) const
{
	const auto& api = _api;
	nlohmann::json out;
	out["assembly"] = assembly;
	out["namespace"] = api.il2cpp_class_get_namespace(klass);
	out["name"] = api.il2cpp_class_get_name(klass);
	out["fullName"] = api.FullName(klass);
	if (const auto* parent = api.il2cpp_class_get_parent(klass); parent != nullptr)
	{
		out["parent"] = api.FullName(parent);
	}
	out["flags"] = api.il2cpp_class_get_flags(klass);
	out["valueType"] = api.il2cpp_class_is_valuetype(klass);
	out["enum"] = api.il2cpp_class_is_enum(klass);
	out["interface"] = api.il2cpp_class_is_interface(klass);
	out["instanceSize"] = api.il2cpp_class_instance_size(klass);

	auto interfaces = nlohmann::json::array();
	void* iterator = nullptr;
	while (const auto* item = api.il2cpp_class_get_interfaces(klass, &iterator))
	{
		interfaces.push_back(api.FullName(item));
	}
	out["interfaces"] = std::move(interfaces);

	auto fields = nlohmann::json::array();
	iterator = nullptr;
	while (auto* field = api.il2cpp_class_get_fields(klass, &iterator))
	{
		const auto flags = api.il2cpp_field_get_flags(field);
		const bool isStatic = (flags & k_FieldStatic) != 0;
		const bool isLiteral = (flags & k_FieldLiteral) != 0;
		nlohmann::json item {
		    {"name", api.il2cpp_field_get_name(field)},
		    {"type", api.TypeName(api.il2cpp_field_get_type(field))},
		    {"flags", flags},
		    {"static", isStatic},
		};
		if (!isStatic)
		{
			item["offset"] = api.il2cpp_field_get_offset(field);
			// Unity serializes a field that is public or has [SerializeField], unless it has [NonSerialized] or is
			// read-only. The reader of the game data checks the type rules.
			const bool isPublic = (flags & k_FieldAccessMask) == k_FieldPublic;
			const bool notSerialized = (flags & (k_FieldNotSerialized | k_FieldInitOnly)) != 0;
			const bool serializeField = HasAttribute(field, _serializeField);
			const bool serializeReference = HasAttribute(field, _serializeReference);
			item["serialized"] = !notSerialized && (isPublic || serializeField || serializeReference);
			if (serializeReference)
			{
				item["serializeReference"] = true;
			}
		}
		if (isLiteral && api.il2cpp_class_is_enum(klass))
		{
			uint64_t value = 0;
			api.il2cpp_field_static_get_value(field, &value);
			item["value"] = value;
		}
		fields.push_back(std::move(item));
	}
	out["fields"] = std::move(fields);

	auto methods = nlohmann::json::array();
	iterator = nullptr;
	while (const auto* method = api.il2cpp_class_get_methods(klass, &iterator))
	{
		uint32_t implementationFlags = 0;
		const auto flags = api.il2cpp_method_get_flags(method, &implementationFlags);
		auto parameters = nlohmann::json::array();
		const auto count = api.il2cpp_method_get_param_count(method);
		for (uint32_t i = 0; i < count; ++i)
		{
			const auto* name = api.il2cpp_method_get_param_name(method, i);
			parameters.push_back(
			    {{"name", name != nullptr ? name : ""}, {"type", api.TypeName(api.il2cpp_method_get_param(method, i))}});
		}
		const auto rva = api.MethodRva(method);
		methods.push_back({
		    {"name", api.il2cpp_method_get_name(method)},
		    {"returnType", api.TypeName(api.il2cpp_method_get_return_type(method))},
		    {"parameters", std::move(parameters)},
		    {"flags", flags},
		    {"public", (flags & k_MethodAccessMask) == k_MethodPublic},
		    {"static", (flags & k_MethodStatic) != 0},
		    {"virtual", (flags & k_MethodVirtual) != 0},
		    {"abstract", (flags & k_MethodAbstract) != 0},
		    {"rva", rva == 0 ? std::string() : std::format("0x{:08X}", rva)},
		});
	}
	out["methods"] = std::move(methods);
	return out;
}

moa::Result<DumpSummary> Dumper::Write(const std::filesystem::path& folder) const
{
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	if (error)
	{
		return moa::MakeError("cannot make the folder {}: {}", folder.string(), error.message());
	}
	std::ofstream types(folder / "types.jsonl", std::ios::binary);
	std::ofstream methods(folder / "methods.tsv", std::ios::binary);
	if (!types || !methods)
	{
		return moa::MakeError("cannot open the dump files in {}", folder.string());
	}
	methods << "rva\tname\tsignature\n";

	DumpSummary summary {.folder = folder};
	for (const auto& assembly : ListClasses(_api))
	{
		++summary.assemblies;
		for (const auto* klass : assembly.classes)
		{
			auto described = TryDescribeClass(klass, assembly.name);
			if (!described)
			{
				++summary.skipped;
				spdlog::warn("dump: IL2CPP could not describe a class of {}", assembly.name);
				continue;
			}
			auto& description = *described;
			++summary.classes;
			summary.fields += description["fields"].size();
			for (const auto& method : description["methods"])
			{
				++summary.methods;
				const auto& rva = method["rva"].get_ref<const std::string&>();
				if (rva.empty())
				{
					continue;
				}
				std::string signature = method["returnType"].get<std::string>() + " (";
				for (size_t i = 0; i < method["parameters"].size(); ++i)
				{
					signature += (i == 0 ? "" : ", ") + method["parameters"][i]["type"].get<std::string>();
				}
				signature += ")";
				methods << rva << '\t' << description["fullName"].get<std::string>() << "$$"
				        << method["name"].get<std::string>() << '\t' << signature << '\n';
			}
			types << description.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
		}
	}

	const nlohmann::json summaryJson {
	    {"assemblies", summary.assemblies},
	    {"classes", summary.classes},
	    {"fields", summary.fields},
	    {"methods", summary.methods},
	    {"skipped", summary.skipped},
	    {"written",
	     std::format("{:%Y-%m-%dT%H:%M:%SZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()))},
	};
	std::ofstream(folder / "summary.json") << summaryJson.dump(2) << '\n';
	if (!types || !methods)
	{
		return moa::MakeError("the dump files in {} are not complete", folder.string());
	}
	return summary;
}

} // namespace moa_mod::inspector
