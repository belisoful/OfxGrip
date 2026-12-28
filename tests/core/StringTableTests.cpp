// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/StringTable.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

TEST(StringTable, ATextKeepsAKeyWhileOneHasIt)
{
	StringTable table;
	table.set("ok", "OK");
	table.set("confirm", "OK");
	table.set("ok", "Fine");
	EXPECT_EQ(table.delocalize("OK"), "confirm");
	EXPECT_EQ(table.delocalize("Fine"), "ok");
	table.set("ok", "OK");
	table.set("ok", "Good");
	EXPECT_EQ(table.delocalize("OK"), "confirm");
	table.set("confirm", "Yes");
	EXPECT_EQ(table.delocalize("OK"), "OK");
	EXPECT_EQ(table.localize("ok"), "Good");
}
