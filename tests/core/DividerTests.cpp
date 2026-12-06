// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Divider.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

namespace {

std::size_t boxCount(const std::string& line)
{
	return line.size() / 3;
}

}  // namespace

TEST(Divider, TheDefaultsAreFxGrips)
{
	const DividerLayout layout;
	EXPECT_NEAR(layout.width, 0.618, 0.001);
	EXPECT_EQ(layout.marginTop, 7);
	EXPECT_EQ(layout.marginBottom, 12);
	EXPECT_EQ(layout.height(), 20);
	EXPECT_EQ(boxCount(layout.labelLine()), 12u);
}

TEST(Divider, TheMetaSetsEachKeyAndAnAbsentKeyKeepsTheDefault)
{
	std::map<std::string, Value> meta;
	meta["width"] = Value(0.25);
	meta["marginbottom"] = Value(3);
	const DividerLayout layout = DividerLayout::fromMeta(meta);
	EXPECT_DOUBLE_EQ(layout.width, 0.25);
	EXPECT_EQ(layout.marginTop, 7);
	EXPECT_EQ(layout.marginBottom, 3);
	EXPECT_EQ(boxCount(layout.labelLine()), 5u);

	std::map<std::string, Value> written;
	layout.writeMeta(written);
	EXPECT_EQ(DividerLayout::fromMeta(written), layout);
}

TEST(Divider, OutOfRangeAndNonNumericValuesAreClampedOrIgnored)
{
	std::map<std::string, Value> meta;
	meta["width"] = Value(3.0);
	meta["margintop"] = Value(-4);
	meta["marginbottom"] = Value("wide");
	const DividerLayout layout = DividerLayout::fromMeta(meta);
	EXPECT_DOUBLE_EQ(layout.width, 1.0);
	EXPECT_EQ(layout.marginTop, 0);
	EXPECT_EQ(layout.marginBottom, 12);
	EXPECT_EQ(boxCount(layout.labelLine()), DividerLayout::kFullLabelLength);
	EXPECT_EQ(boxCount(DividerLayout{0.0, 0, 0}.labelLine()), 1u) << "a zero width still shows one character";
}

TEST(Divider, ASetHeightSplitsTheMarginsWithTheOddPointBelow)
{
	DividerLayout layout;
	layout.setHeight(10);
	EXPECT_EQ(layout.marginTop, 4);
	EXPECT_EQ(layout.marginBottom, 5);
	EXPECT_EQ(layout.height(), 10);
	layout.setHeight(0);
	EXPECT_EQ(layout.marginTop, 0);
	EXPECT_EQ(layout.marginBottom, 0);
	EXPECT_EQ(layout.height(), 1) << "the line keeps its own height";
}
