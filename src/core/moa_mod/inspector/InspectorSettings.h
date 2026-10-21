/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <moa/common/Result.h>
#include <moa_mod/SettingsFields.h>
#include <moa_mod/inspector/Protocol.h>
#include <nlohmann/json.hpp>

namespace moa_mod::inspector
{

/// The settings of the inspector: the object `inspector` of mods.json. All of them work only after a restart of the
/// game. A missing field keeps its default.
struct InspectorSettings
{
	/// Listen on 127.0.0.1 for the tools. On by default, as in the research mod.
	bool enabled = true;
	/// The TCP port on 127.0.0.1. MOA_INSPECT_PORT replaces it.
	int port = k_DefaultPort;
	/// Write the dump of the managed types at the start if the dump folder of the build has no dump.
	bool dumpAtStart = false;
	/// The folder of the dumps; each build gets a folder with its build guid. Empty: see `DumpFolder`.
	std::string dumpFolder;

	friend bool operator==(const InspectorSettings&, const InspectorSettings&) = default;
};

/// Read the object `inspector` of mods.json. Return an error if a field has a wrong type or a value is out of range.
[[nodiscard]] moa::Result<InspectorSettings> ReadInspectorSettings(const nlohmann::json& object);

/// The settings as the object `inspector` of mods.json.
[[nodiscard]] nlohmann::json InspectorSettingsJson(const InspectorSettings& settings);

/// The fields of the menu Inspector.
[[nodiscard]] std::span<const settings::Field<InspectorSettings>> InspectorFields();

/// Change one field. Return the change of mods.json and a message, or an error and keep `settings`.
[[nodiscard]] moa::Result<settings::SettingsEdit> EditInspectorField(InspectorSettings& settings,
                                                                     const settings::Field<InspectorSettings>& field,
                                                                     const settings::FieldValue& value);

/// The names of the fields that differ between two settings. The inspector uses each change after a restart only.
[[nodiscard]] std::vector<std::string> ChangedFields(const InspectorSettings& current, const InspectorSettings& next);

/// The folder of the dump of one build: `<root>/<buildGuid>`. The root is `settings.dumpFolder`, else
/// `<notesRoot>/dump` if MOA_NOTES_ROOT (`notesRoot`) is set, else `<settingsFolder>/dump`.
[[nodiscard]] std::filesystem::path DumpFolder(const InspectorSettings& settings, const std::optional<std::string>& notesRoot,
                                               const std::filesystem::path& settingsFolder, const std::string& buildGuid);

/// Return an error if `folder` is in one of the game folders, or if it is not a correct path.
[[nodiscard]] moa::Result<void> CheckOutsideGameFolders(const std::filesystem::path& folder,
                                                        std::span<const std::filesystem::path> gameFolders);

/// Make a path from a UTF-8 text.
[[nodiscard]] std::filesystem::path PathOf(const std::string& utf8);

} // namespace moa_mod::inspector
