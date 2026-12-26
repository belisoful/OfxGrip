// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The string table and the languages it is looked up in.
#include <ofxgrip/core/StringTable.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

const char* kStrings = R"(/* A comment */
"Gain" = "Verstärkung";
// a line comment
"Per-channel gains" = "Kanalweise";
"Soft" = "Weich";
"Hard" = "Hart";
hello = "Hallo \"Welt\"\n";
"About" = "Info";
"Gain" = "Pegel";
)";

std::filesystem::path freshBundle()
{
	static int counter = 0;
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-i18n-" + ofxgrip::testing::currentTestTag() + "-" + std::to_string(++counter)) / "Test.ofx.bundle";
	std::error_code ec;
	std::filesystem::remove_all(dir.parent_path(), ec);
	std::filesystem::create_directories(dir / "Contents" / "Resources" / "de.lproj", ec);
	std::ofstream(dir / "Contents" / "Resources" / "de.lproj" / "Localizable.strings") << kStrings;
	std::filesystem::create_directories(dir / "Contents" / "Resources" / "Base.lproj", ec);
	std::ofstream(dir / "Contents" / "Resources" / "Base.lproj" / "Localizable.strings") << "\"Gain\" = \"Gain (base)\";";
	return dir;
}

}  // namespace

TEST(StringTable, ParsesStringsFilesAndMapsBothWays)
{
	StringTable table;
	Error e = StringTable::parseStrings(kStrings, table);
	ASSERT_TRUE(e.ok()) << e.describe();
	EXPECT_EQ(table.size(), 6u);
	EXPECT_EQ(table.localize("Gain"), "Pegel");  // the later entry wins
	EXPECT_EQ(table.delocalize("Pegel"), "Gain");
	EXPECT_EQ(table.delocalize("Verstärkung"), "Verstärkung");  // the replaced value no longer maps back
	EXPECT_EQ(table.localize("hello"), "Hallo \"Welt\"\n");
	EXPECT_EQ(table.localize("unknown"), "unknown");
	EXPECT_EQ(table.delocalize("unknown"), "unknown");
	EXPECT_TRUE(table.has("Soft"));
	EXPECT_FALSE(table.has("soft"));
	EXPECT_FALSE(table.empty());
	EXPECT_EQ(table.entries().at("About"), "Info");
	StringTable bom;
	ASSERT_TRUE(StringTable::parseStrings("\xEF\xBB\xBF\"a\" = \"b\";", bom).ok());
	EXPECT_EQ(bom.localize("a"), "b");
	StringTable empty;
	ASSERT_TRUE(StringTable::parseStrings("  /* nothing */ ", empty).ok());
	EXPECT_TRUE(empty.empty());
	for (const char* bad : {"\"a\" \"b\";", "\"a\" = b;", "\"a\" = \"b\"", "= \"b\";", "\"a\" = \"unterminated;", "\"unterminated = \"b\";"}) {
		StringTable out;
		EXPECT_EQ(StringTable::parseStrings(bad, out).code(), ErrorCode::Codec) << bad;
	}
	StringTable missing;
	EXPECT_EQ(StringTable::loadFile(std::filesystem::temp_directory_path() / "ofxgrip-no-such.strings", missing).code(), ErrorCode::NotFound);
}

TEST(StringTable, FindsTheBundleTableByLanguage)
{
	const std::filesystem::path bundle = freshBundle();
	std::optional<StringTable> de = findStringTable(bundle / "Contents" / "MacOS" / "Test.ofx", {"de", "en"});
	ASSERT_TRUE(de.has_value());
	EXPECT_EQ(de->localize("Gain"), "Pegel");
	std::optional<StringTable> base = findStringTable(bundle, {"fr"});
	ASSERT_TRUE(base.has_value());
	EXPECT_EQ(base->localize("Gain"), "Gain (base)");
	EXPECT_FALSE(findStringTable({}, {"de"}).has_value());
	EXPECT_FALSE(findStringTable(std::filesystem::temp_directory_path() / "ofxgrip-no-bundle", {"de"}).has_value());
	std::ofstream(bundle / "Contents" / "Resources" / "Base.lproj" / "Localizable.strings") << "broken";
	std::ofstream(bundle / "Contents" / "Resources" / "Localizable.strings") << "\"Gain\" = \"Gain (bare)\";";
	std::optional<StringTable> bare = findStringTable(bundle, {"fr"});
	ASSERT_TRUE(bare.has_value());
	EXPECT_EQ(bare->localize("Gain"), "Gain (bare)");

	const std::vector<std::string> languages = preferredLanguages();
	EXPECT_FALSE(languages.empty());
	EXPECT_EQ(languages.back(), "en");
	setTestEnv("OFXGRIP_LANGUAGE", "de_DE.UTF-8");
	setTestEnv("LC_ALL", "C");
	const std::vector<std::string> withOverride = preferredLanguages();
	EXPECT_EQ(withOverride.front(), "de");
	EXPECT_EQ(std::count(withOverride.begin(), withOverride.end(), "C"), 0);
	unsetTestEnv("OFXGRIP_LANGUAGE");
	unsetTestEnv("LC_ALL");
}

TEST(StringTable, TheSystemsLanguagesComeAfterTheOverride)
{
	setSystemLanguagesProvider([] { return std::vector<std::string>{"zh-Hans-CN", "fr-CA", "zh"}; });
	setTestEnv("OFXGRIP_LANGUAGE", "de");
	setTestEnv("LC_ALL", "sv_SE.UTF-8");
	const std::vector<std::string> languages = preferredLanguages();
	unsetTestEnv("OFXGRIP_LANGUAGE");
	unsetTestEnv("LC_ALL");
	setSystemLanguagesProvider(nullptr);
	ASSERT_GE(languages.size(), 7u);
	EXPECT_EQ((std::vector<std::string>(languages.begin(), languages.begin() + 7)), (std::vector<std::string>{"de", "zh-Hans-CN", "zh-Hans", "zh", "fr-CA", "fr", "sv"}));
	EXPECT_EQ(std::count(languages.begin(), languages.end(), "zh"), 1);
}
