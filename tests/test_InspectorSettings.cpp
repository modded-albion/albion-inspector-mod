/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <array>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>
#include <moa_mod/inspector/InspectorSettings.h>

using namespace moa_mod;
using namespace moa_mod::inspector;

TEST(InspectorSettings, TheDefaultsListenOnThePortOfTheResearchMod)
{
	const auto settings = ReadInspectorSettings(nlohmann::json::object());
	ASSERT_TRUE(settings);
	EXPECT_TRUE(settings->enabled);
	EXPECT_EQ(settings->port, 47900);
	EXPECT_FALSE(settings->dumpAtStart);
	EXPECT_TRUE(settings->dumpFolder.empty());
}

TEST(InspectorSettings, ReadsTheObjectAndRefusesWrongValues)
{
	const auto settings = ReadInspectorSettings(
	    {{"enabled", false}, {"port", 48000}, {"dumpAtStart", true}, {"dumpFolder", "D:/notes/dump"}, {"other", 1}});
	ASSERT_TRUE(settings);
	EXPECT_FALSE(settings->enabled);
	EXPECT_EQ(settings->port, 48000);
	EXPECT_TRUE(settings->dumpAtStart);
	EXPECT_EQ(settings->dumpFolder, "D:/notes/dump");
	EXPECT_EQ(ReadInspectorSettings(InspectorSettingsJson(*settings)).Value(), *settings);

	EXPECT_FALSE(ReadInspectorSettings({{"enabled", 1}}));
	EXPECT_FALSE(ReadInspectorSettings({{"port", "47900"}}));
	EXPECT_FALSE(ReadInspectorSettings({{"port", 80}}));
	EXPECT_FALSE(ReadInspectorSettings({{"port", 47900.5}}));
	EXPECT_FALSE(ReadInspectorSettings(nlohmann::json::array()));
}

TEST(InspectorSettings, TheFieldsChangeTheSettingsAndGiveThePatch)
{
	InspectorSettings settings;
	const auto fields = InspectorFields();
	ASSERT_EQ(fields.size(), 3u);
	for (const auto& field : fields)
	{
		EXPECT_TRUE(field.restartOnly);
	}
	const auto* enabled = settings::FindField(fields, "inspector", "enabled");
	ASSERT_NE(enabled, nullptr);
	auto edit = EditInspectorField(settings, *enabled, false);
	ASSERT_TRUE(edit);
	EXPECT_FALSE(settings.enabled);
	EXPECT_EQ(edit->patch, nlohmann::json({{"inspector", {{"enabled", false}}}}));

	const auto* port = settings::FindField(fields, "inspector", "port");
	ASSERT_NE(port, nullptr);
	ASSERT_TRUE(EditInspectorField(settings, *port, 48000.4));
	EXPECT_EQ(settings.port, 48000);
	// A number goes into the range of the field.
	ASSERT_TRUE(EditInspectorField(settings, *port, 10.0));
	EXPECT_EQ(settings.port, 1024);
	EXPECT_FALSE(EditInspectorField(settings, *port, true));

	EXPECT_EQ(ChangedFields(InspectorSettings {}, settings),
	          (std::vector<std::string> {"inspector.enabled", "inspector.port"}));
}

TEST(InspectorSettings, FindsTheDumpFolderOfTheBuild)
{
	const std::filesystem::path settingsFolder = "C:/Users/u/AppData/Local/MastersOfAlbionReforged";
	InspectorSettings settings;
	EXPECT_EQ(DumpFolder(settings, std::nullopt, settingsFolder, "abc"), settingsFolder / "dump" / "abc");
	EXPECT_EQ(DumpFolder(settings, std::string("D:/masters_of_albion"), settingsFolder, "abc"),
	          std::filesystem::path("D:/masters_of_albion") / "dump" / "abc");
	settings.dumpFolder = "E:/dumps";
	EXPECT_EQ(DumpFolder(settings, std::string("D:/masters_of_albion"), settingsFolder, "abc"),
	          std::filesystem::path("E:/dumps") / "abc");
	EXPECT_EQ(DumpFolder(settings, std::nullopt, settingsFolder, ""), std::filesystem::path("E:/dumps") / "unknown-build");
}

TEST(InspectorSettings, RefusesADumpFolderInAGameFolder)
{
	const std::array<std::filesystem::path, 2> games {"F:/SteamLibrary/steamapps/common/Masters of Albion",
	                                                  "D:/masters_of_Albion_original"};
	EXPECT_TRUE(CheckOutsideGameFolders("D:/masters_of_albion/dump/abc", games));
	EXPECT_FALSE(CheckOutsideGameFolders("F:/SteamLibrary/steamapps/common/Masters of Albion/dump", games));
	EXPECT_FALSE(CheckOutsideGameFolders("d:\\Masters_of_Albion_original", games));
	EXPECT_FALSE(CheckOutsideGameFolders("", games));
}
