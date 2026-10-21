/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <filesystem>
#include <optional>
#include <string>

#include <moa/common/Result.h>
#include <nlohmann/json.hpp>

#include "moa_mod/Il2Cpp.h"

namespace moa_mod::inspector
{

struct DumpSummary
{
	std::filesystem::path folder;
	size_t assemblies = 0;
	size_t classes = 0;
	size_t fields = 0;
	size_t methods = 0;
	size_t skipped = 0; ///< Classes that IL2CPP could not describe.
};

/// Find the classes that the dump needs to mark serialized fields. Call one time after IL2CPP starts.
class Dumper
{
public:
	explicit Dumper(const Il2CppApi& api);

	/// Describe one class: its parent, flags, fields with offsets, and methods with RVAs.
	[[nodiscard]] nlohmann::json DescribeClass(const Il2CppClass* klass, const std::string& assembly) const;

	/// Describe one class, but return an empty value if IL2CPP causes an access violation.
	[[nodiscard]] std::optional<nlohmann::json> TryDescribeClass(const Il2CppClass* klass, const std::string& assembly) const;

	/// Write every class to `types.jsonl`, the method names to `methods.tsv`, and the counts to `summary.json`.
	[[nodiscard]] moa::Result<DumpSummary> Write(const std::filesystem::path& folder) const;

private:
	[[nodiscard]] bool HasAttribute(FieldInfo* field, const Il2CppClass* attribute) const;

	const Il2CppApi& _api;
	const Il2CppClass* _serializeField = nullptr;
	const Il2CppClass* _serializeReference = nullptr;
};

} // namespace moa_mod::inspector
