// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/MacClassNames.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

TEST(MacClassNames, ThePrefixComesFromTheIdentifierAndTheVersion)
{
	EXPECT_EQ(macClassPrefixFor("com.example.gain", "0.5.0"), "OG_com_example_gain_0_5_0_");
	EXPECT_EQ(macClassPrefixFor("com.example-two.Gain2", "1.0"), "OG_com_example_two_Gain2_1_0_");
	EXPECT_EQ(macClassPrefixFor("", ""), "OG___");
}

TEST(MacClassNames, AClassNameCarriesTheRecordedPrefix)
{
	const std::string saved = macClassPrefix();
	setMacClassPrefix("OG_test_");
	EXPECT_EQ(macClassPrefix(), "OG_test_");
	EXPECT_EQ(macClassName("WindowController"), "OG_test_WindowController");
	setMacClassPrefix(saved);
}
