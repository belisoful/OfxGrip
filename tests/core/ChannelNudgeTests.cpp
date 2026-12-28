// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ChannelNudge.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/core/PathText.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace ofxgrip;

TEST(ChannelNudge, ScriptAdvancesThePluginsChannelInputOnEveryClip)
{
	const std::string script = resolveChannelNudgeScript("com.test.spot");
	EXPECT_NE(script.find("local regId = \"ofx.com.test.spot\""), std::string::npos);
	EXPECT_NE(script.find(std::string("local key = \"") + kChannelNudgeParameterKey + "\""), std::string::npos);
	EXPECT_NE(script.find("local modulus = 1000000"), std::string::npos);
	EXPECT_NE(script.find("GetFusionCompByIndex"), std::string::npos);
	EXPECT_NE(script.find("tool:SetInput(key, (math.floor(value) + 1) % modulus)"), std::string::npos);
	// Identifiers are quoted as Lua string literals.
	const std::string odd = resolveChannelNudgeScript("a\"b\\c\nd");
	EXPECT_NE(odd.find("local regId = \"ofx.a\\\"b\\\\c\\010d\""), std::string::npos);
}

TEST(ChannelNudge, ScriptWalksResolvesListsInOrderOnly)
{
	// Resolve's list tables carry a `__flags` number beside the items (Resolve 21.1.1), so a
	// `pairs` walk hands the script a number where it expects a timeline item.
	const std::string script = resolveChannelNudgeScript("com.test.spot");
	EXPECT_NE(script.find("ipairs(timeline:GetItemListInTrack(\"video\", track) or {})"), std::string::npos);
	EXPECT_NE(script.find("ipairs(comp:GetToolList(false, regId) or {})"), std::string::npos);
	EXPECT_EQ(script.find(" pairs("), std::string::npos);
}

TEST(ChannelNudge, NamesResolvesFoldersAndWritesTheScript)
{
	const std::filesystem::path utility = resolveUtilityScriptsDirectory();
	if (!utility.empty()) {
		EXPECT_EQ(utility.filename(), "Utility");
		EXPECT_EQ(utility.parent_path().filename(), "Scripts");
	}
	EXPECT_NE(resolveFuscriptPath().filename().string().find("fuscript"), std::string::npos);
	EXPECT_EQ(resolveChannelNudgeFileName("Spot"), "OfxGrip Channel - Spot.lua");
	EXPECT_EQ(resolveChannelNudgeFileName("A/B: C"), "OfxGrip Channel - A_B_ C.lua");

	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-nudge-" + ofxgrip::testing::currentTestTag());
	std::filesystem::path written;
	ASSERT_TRUE(writeResolveChannelNudgeScript(dir, "com.test.spot", "Spot", &written).ok());
	EXPECT_EQ(written, dir / "OfxGrip Channel - Spot.lua");
	std::ifstream in(written);
	std::stringstream text;
	text << in.rdbuf();
	EXPECT_EQ(text.str(), resolveChannelNudgeScript("com.test.spot"));
	EXPECT_EQ(writeResolveChannelNudgeScript({}, "x", "y").code(), ErrorCode::Value);
	EXPECT_EQ(writeResolveChannelNudgeScript(dir, "", "y").code(), ErrorCode::Value);
	std::ofstream(dir / "blocked") << "file";
	EXPECT_EQ(writeResolveChannelNudgeScript(dir / "blocked", "x", "y").code(), ErrorCode::Failed);
}

TEST(ChannelNudge, AFolderOutsideTheCodePageIsWrittenAsUtf8)
{
	const std::string name = "\xD0\x96\xE6\x97\xA5";
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / pathFromText("ofxgrip-nudge-" + name + ofxgrip::testing::currentTestTag());
	const std::filesystem::path channel = dir / "Channel";
	const std::string script = resolveChannelNudgeScript("com.test.spot", channel);
	EXPECT_NE(script.find(name), std::string::npos);
	EXPECT_NE(script.find("/Channel\"\n"), std::string::npos);
	std::filesystem::path written;
	ASSERT_TRUE(writeResolveChannelNudgeScript(dir, "com.test.spot", name, &written, channel).ok());
	EXPECT_EQ(written, dir / pathFromText(resolveChannelNudgeFileName(name)));
	EXPECT_TRUE(std::filesystem::is_regular_file(written));
	EXPECT_TRUE(std::filesystem::is_directory(channel / "Timeline"));
}

TEST(ChannelNudge, ScriptStatesTheTimelineSizeGivenTheChannelFolder)
{
	// Without the channel folder the script states nothing.
	const std::string bare = resolveChannelNudgeScript("com.test.spot");
	EXPECT_NE(bare.find("local channelDirectory = \"\""), std::string::npos);
	// With it, the script exports an EDL named <pid>-<width>x<height> into the Timeline folder
	// (Q-RESOLVE-041), because the menu's Lua has no file library.
	const std::filesystem::path channel = std::filesystem::temp_directory_path() / ("ofxgrip-nudge-channel-" + ofxgrip::testing::currentTestTag());
	const std::string script = resolveChannelNudgeScript("com.test.spot", channel);
	EXPECT_NE(script.find("local channelDirectory = \"" + channel.generic_string() + "\""), std::string::npos);
	EXPECT_NE(script.find("timeline:GetSetting(\"timelineResolutionWidth\")"), std::string::npos);
	EXPECT_NE(script.find("timeline:GetSetting(\"timelineResolutionHeight\")"), std::string::npos);
	EXPECT_NE(script.find("channelDirectory .. \"/Timeline/\" .. string.format(\"%d-%dx%d.edl\", bmd.getpid(), width, height)"), std::string::npos);
	EXPECT_NE(script.find("timeline:Export(file, resolve.EXPORT_EDL, resolve.EXPORT_NONE)"), std::string::npos);
	ChannelTimelineSize parsed;
	EXPECT_TRUE(ChannelTimelineSize::fromStem("123-1920x1080", parsed));

	const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("ofxgrip-nudge-sized-" + ofxgrip::testing::currentTestTag());
	std::filesystem::path written;
	ASSERT_TRUE(writeResolveChannelNudgeScript(dir, "com.test.spot", "Spot", &written, channel).ok());
	EXPECT_TRUE(std::filesystem::is_directory(channel / "Timeline"));
	std::ifstream in(written);
	std::stringstream text;
	text << in.rdbuf();
	EXPECT_EQ(text.str(), script);
}
