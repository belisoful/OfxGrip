// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The system's dialog needs a person, so it is checked in a live host.
#include <ofxgrip/core/ColorPicker.hpp>

#include <ofxgrip/core/NativeWindow.hpp>

#include <gtest/gtest.h>

#include <thread>

using namespace ofxgrip;

namespace {

class ColorPickerTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		if (!isWindowThread()) {
			GTEST_SKIP() << "The test is not on the windows' thread";
		}
	}
	void TearDown() override { setColorPicker({}); }
};

}  // namespace

TEST_F(ColorPickerTest, AReplacementGetsTheTitleAndTheStart)
{
	setColorPicker([](const std::string& title, const RGB& start) -> Result<std::optional<RGB>> {
		EXPECT_EQ(title, "Pick");
		return std::optional<RGB>(RGB{start.b, start.g, start.r});
	});
	const Result<std::optional<RGB>> picked = pickColor("Pick", {0.25, 0.5, 1});
	ASSERT_TRUE(picked.ok());
	EXPECT_EQ(picked.value(), std::optional<RGB>(RGB{1, 0.5, 0.25}));
}

TEST_F(ColorPickerTest, ACancelIsNoError)
{
	setColorPicker([](const std::string&, const RGB&) -> Result<std::optional<RGB>> { return std::optional<RGB>(); });
	const Result<std::optional<RGB>> picked = pickColor("", {});
	ASSERT_TRUE(picked.ok());
	EXPECT_FALSE(picked.value().has_value());
}

TEST_F(ColorPickerTest, ASecondDialogDoesNotOpenInsideTheFirst)
{
	Error inner;
	setColorPicker([&](const std::string&, const RGB& start) -> Result<std::optional<RGB>> {
		inner = pickColor("", {}).error();
		return std::optional<RGB>(start);
	});
	EXPECT_TRUE(pickColor("", {}).ok());
	EXPECT_EQ(inner.code(), ErrorCode::WrongPhase);
	EXPECT_TRUE(pickColor("", {}).ok()) << "the first one is closed";
}

#if defined(__APPLE__) || defined(_WIN32)
TEST_F(ColorPickerTest, AnotherThreadGetsNoDialog)
{
	setColorPicker([](const std::string&, const RGB& start) -> Result<std::optional<RGB>> { return std::optional<RGB>(start); });
	Error error;
	std::thread([&] { error = pickColor("", {}).error(); }).join();
	EXPECT_EQ(error.code(), ErrorCode::WrongPhase);
}
#else
TEST_F(ColorPickerTest, ASystemWithoutADialogSaysSo)
{
	EXPECT_EQ(pickColor("", {}).error().code(), ErrorCode::Unsupported);
}
#endif
