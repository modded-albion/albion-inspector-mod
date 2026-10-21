/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>

#include <array>
#include <system_error>

#include <moa_mod/Folders.h>
#include <moa_mod/inspector/InspectorSettings.h>

namespace moa_mod::inspector
{

using settings::Field;
using settings::FieldKind;
using settings::ReadField;

namespace
{
constexpr int k_LowestPort = 1024;
constexpr int k_HighestPort = 65535;

const std::array k_Fields {
    Field<InspectorSettings> {
        .group = "Inspector",
        .section = "inspector",
        .key = "enabled",
        .label = "Inspector on",
        .help = "Answer the queries of the tools on 127.0.0.1 only. The change works after a restart of the game.",
        .restartOnly = true,
        .getToggle = [](const InspectorSettings& s) { return s.enabled; },
        .setToggle = [](InspectorSettings& s, bool v) { s.enabled = v; }},
    Field<InspectorSettings> {.group = "Inspector",
                              .section = "inspector",
                              .key = "port",
                              .label = "Port",
                              .help = "The TCP port on 127.0.0.1. MOA_INSPECT_PORT replaces it. The change works after "
                                      "a restart of the game.",
                              .kind = FieldKind::Number,
                              .min = k_LowestPort,
                              .max = k_HighestPort,
                              .step = 1.0,
                              .format = "%.0f",
                              .restartOnly = true,
                              .getNumber = [](const InspectorSettings& s) { return static_cast<double>(s.port); },
                              .setNumber = [](InspectorSettings& s, double v) { s.port = static_cast<int>(std::lround(v)); }},
    Field<InspectorSettings> {.group = "Inspector",
                              .section = "inspector",
                              .key = "dumpAtStart",
                              .label = "Dump at the start",
                              .help =
                                  "Write the dump of the managed types at the start, if the folder of this build has no dump.",
                              .restartOnly = true,
                              .getToggle = [](const InspectorSettings& s) { return s.dumpAtStart; },
                              .setToggle = [](InspectorSettings& s, bool v) { s.dumpAtStart = v; }},
};
} // namespace

moa::Result<InspectorSettings> ReadInspectorSettings(const nlohmann::json& object)
{
	if (!object.is_object())
	{
		return moa::MakeError("the object 'inspector' is not a JSON object");
	}
	InspectorSettings settings;
	double port = settings.port;
	if (!ReadField(object, "enabled", settings.enabled) || !ReadField(object, "port", port) ||
	    !ReadField(object, "dumpAtStart", settings.dumpAtStart) || !ReadField(object, "dumpFolder", settings.dumpFolder))
	{
		return moa::MakeError("the object 'inspector' has a field with a wrong type");
	}
	if (!(port >= k_LowestPort && port <= k_HighestPort) || port != std::floor(port))
	{
		return moa::MakeError("'inspector.port' must be a whole number from {} to {}", k_LowestPort, k_HighestPort);
	}
	settings.port = static_cast<int>(port);
	return settings;
}

nlohmann::json InspectorSettingsJson(const InspectorSettings& settings)
{
	return {{"enabled", settings.enabled},
	        {"port", settings.port},
	        {"dumpAtStart", settings.dumpAtStart},
	        {"dumpFolder", settings.dumpFolder}};
}

std::span<const Field<InspectorSettings>> InspectorFields()
{
	return k_Fields;
}

moa::Result<settings::SettingsEdit> EditInspectorField(InspectorSettings& settings, const Field<InspectorSettings>& field,
                                                       const settings::FieldValue& value)
{
	return settings::EditField(settings, field, value, settings::FieldRange {.min = field.min, .max = field.max},
	                           [](const InspectorSettings& next) -> moa::Result<void> {
		                           if (auto read = ReadInspectorSettings(InspectorSettingsJson(next)); !read)
		                           {
			                           return read.GetError();
		                           }
		                           return {};
	                           });
}

std::vector<std::string> ChangedFields(const InspectorSettings& current, const InspectorSettings& next)
{
	std::vector<std::string> changed;
	const auto before = InspectorSettingsJson(current);
	const auto after = InspectorSettingsJson(next);
	for (const auto& [key, value] : after.items())
	{
		if (before.at(key) != value)
		{
			changed.push_back("inspector." + key);
		}
	}
	return changed;
}

std::filesystem::path PathOf(const std::string& utf8)
{
	return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::filesystem::path DumpFolder(const InspectorSettings& settings, const std::optional<std::string>& notesRoot,
                                 const std::filesystem::path& settingsFolder, const std::string& buildGuid)
{
	std::filesystem::path root;
	if (!settings.dumpFolder.empty())
	{
		root = PathOf(settings.dumpFolder);
	}
	else if (notesRoot && !notesRoot->empty())
	{
		root = PathOf(*notesRoot) / "dump";
	}
	else
	{
		root = settingsFolder / "dump";
	}
	return root / PathOf(buildGuid.empty() ? std::string("unknown-build") : buildGuid);
}

moa::Result<void> CheckOutsideGameFolders(const std::filesystem::path& folder,
                                          std::span<const std::filesystem::path> gameFolders)
{
	std::error_code error;
	const auto absolute = std::filesystem::absolute(folder, error);
	if (error || folder.empty())
	{
		return moa::MakeError("the folder '{}' is not correct", folder.string());
	}
	for (const auto& game : gameFolders)
	{
		if (!game.empty() && IsInsideFolder(absolute, game))
		{
			return moa::MakeError("the folder '{}' is in the game folder '{}'", folder.string(), game.string());
		}
	}
	return {};
}

} // namespace moa_mod::inspector
