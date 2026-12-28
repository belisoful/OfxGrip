// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/FileLogger.hpp>

#include <ofxgrip/core/PathText.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <utility>

using namespace ofxgrip;
namespace fs = std::filesystem;

namespace {

/*! Sets the folder variables of one test, and puts the old values back. */
class Folders : public ::testing::Test {
protected:
	void SetUp() override
	{
		for (auto& [name, value] : saved_) {
			value = environmentPath(name);
		}
		root = fs::temp_directory_path() / pathFromText("ofxgrip-\xD0\x96\xE6\x97\xA5-" + ofxgrip::testing::currentTestTag());
		fs::remove_all(root);
	}
	void TearDown() override
	{
		for (const auto& [name, value] : saved_) {
			value.empty() ? ofxgrip::testing::unsetTestEnv(name) : ofxgrip::testing::setTestEnvPath(name, value);
		}
		std::error_code ec;
		fs::remove_all(root, ec);
	}

	fs::path root;

private:
	std::array<std::pair<const char*, fs::path>, 6> saved_{{{"OFXGRIP_LOG_DIR", {}}, {"OFXGRIP_CACHE_DIR", {}}, {"OFXGRIP_SUPPORT_DIR", {}}, {"HOME", {}}, {"LOCALAPPDATA", {}}, {"APPDATA", {}}}};
};

}  // namespace

TEST_F(Folders, AVariableIsReadAsAPath)
{
	ofxgrip::testing::unsetTestEnv("OFXGRIP_LOG_DIR");
	EXPECT_TRUE(environmentPath("OFXGRIP_LOG_DIR").empty());
	ofxgrip::testing::setTestEnvPath("OFXGRIP_LOG_DIR", root);
	EXPECT_EQ(environmentPath("OFXGRIP_LOG_DIR"), root);
}

TEST_F(Folders, KeepAUserNameOutsideTheCodePage)
{
	ofxgrip::testing::setTestEnvPath("OFXGRIP_LOG_DIR", root / "log");
	ofxgrip::testing::setTestEnvPath("OFXGRIP_CACHE_DIR", root / "cache");
	ofxgrip::testing::setTestEnvPath("OFXGRIP_SUPPORT_DIR", root / "support");
	EXPECT_EQ(defaultLogDirectory(), root / "log");
	EXPECT_EQ(defaultCacheDirectory("com.test"), root / "cache" / "com.test");
	EXPECT_EQ(defaultUserSupportDirectory("com.test"), root / "support" / "com.test");
	EXPECT_EQ(defaultChannelDirectory(), root / "support" / "Channel");
	EXPECT_TRUE(fs::is_directory(root / "log"));
	EXPECT_TRUE(fs::is_directory(root / "cache" / "com.test"));
	EXPECT_TRUE(fs::is_directory(root / "support" / "com.test"));
	{
		FileLogger logger("com.test");
		logger.log(LogLevel::Error, "line");
	}
	EXPECT_GT(fs::file_size(root / "log" / "com.test.log"), 0u);
}

#if defined(_WIN32) || defined(__APPLE__)
TEST_F(Folders, OfTheSystemKeepAUserNameOutsideTheCodePage)
{
	for (const char* name : {"OFXGRIP_LOG_DIR", "OFXGRIP_CACHE_DIR", "OFXGRIP_SUPPORT_DIR"}) {
		ofxgrip::testing::unsetTestEnv(name);
	}
#if defined(_WIN32)
	ofxgrip::testing::setTestEnvPath("LOCALAPPDATA", root / "Local");
	ofxgrip::testing::setTestEnvPath("APPDATA", root / "Roaming");
	EXPECT_EQ(defaultLogDirectory(), root / "Local" / "OfxGrip" / "Logs");
	EXPECT_EQ(defaultCacheDirectory("com.test"), root / "Local" / "OfxGrip" / "Cache" / "com.test");
	EXPECT_EQ(defaultUserSupportDirectory("com.test"), root / "Roaming" / "OfxGrip" / "com.test");
	EXPECT_EQ(defaultChannelDirectory(), root / "Local" / "OfxGrip" / "Channel");
#else
	ofxgrip::testing::setTestEnvPath("HOME", root);
	EXPECT_EQ(defaultLogDirectory(), root / "Library" / "Logs" / "OfxGrip");
	EXPECT_EQ(defaultUserSupportDirectory("com.test"), root / "Library" / "Application Support" / "OfxGrip" / "com.test");
#endif
}
#endif
