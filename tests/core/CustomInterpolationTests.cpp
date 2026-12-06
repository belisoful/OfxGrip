// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/CustomInterpolation.hpp>

#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cmath>

using namespace ofxgrip;

namespace {

std::string dictionaryText(double number)
{
	ValueDictionary d;
	d.setNumber(number);
	return base64Encode(d.encode());
}

std::string pathText(double x)
{
	const std::array<Point2D, 2> points{{{0, 0}, {x, 10}}};
	return base64Encode(PathData::fromLocations(points, false).encode());
}

std::string curveText(double y)
{
	const std::array<Point2D, 3> points{{{0, 0}, {0.5, y}, {1, 1}}};
	CurveSet set;
	set.setCurve("luma", CurveData(points, CurveRole::Remap, CurveDomain::Linear));
	return base64Encode(set.encode());
}

}  // namespace

TEST(CustomInterpolation, NamesTheKindOfEachEncodedValue)
{
	EXPECT_EQ(customValueKind(dictionaryText(1)), CustomValueKind::Dictionary);
	EXPECT_EQ(customValueKind(pathText(1)), CustomValueKind::Path);
	EXPECT_EQ(customValueKind(curveText(0.5)), CustomValueKind::CurveSet);
	EXPECT_EQ(customValueKind("plain text"), CustomValueKind::Unknown);
	EXPECT_EQ(customValueKind(""), CustomValueKind::Unknown);
}

TEST(CustomInterpolation, BlendsTwoDictionaries)
{
	const std::string mid = interpolateCustomText(dictionaryText(0), dictionaryText(10), 0.25);
	Bytes bytes;
	ASSERT_TRUE(base64Decode(mid, bytes));
	ValueDictionary d;
	ASSERT_TRUE(ValueDictionary::decode(bytes, d).ok());
	ASSERT_TRUE(d.numberAt().has_value());
	EXPECT_DOUBLE_EQ(*d.numberAt(), 2.5);
}

TEST(CustomInterpolation, PassesTheCustomHookToDictionaries)
{
	ValueDictionary left;
	left.set("blob", Value(Bytes{1}));
	ValueDictionary right;
	right.set("blob", Value(Bytes{2}));
	int calls = 0;
	const ValueDictionary::CustomInterpolator hook = [&](const ValueNode&, const ValueNode& r, std::string_view, double) -> std::optional<ValueNode> {
		++calls;
		return r;
	};
	const std::string mid = interpolateCustomText(base64Encode(left.encode()), base64Encode(right.encode()), 0.5, hook);
	Bytes bytes;
	ASSERT_TRUE(base64Decode(mid, bytes));
	ValueDictionary d;
	ASSERT_TRUE(ValueDictionary::decode(bytes, d).ok());
	EXPECT_EQ(calls, 1);
	ASSERT_NE(d.value("blob"), nullptr);
	EXPECT_EQ(d.value("blob")->as<Bytes>(), Bytes{2});
}

TEST(CustomInterpolation, BlendsTwoPathsVertexByVertex)
{
	const std::string mid = interpolateCustomText(pathText(0), pathText(20), 0.5);
	Bytes bytes;
	ASSERT_TRUE(base64Decode(mid, bytes));
	PathData path;
	ASSERT_TRUE(PathData::decode(bytes, path).ok());
	ASSERT_EQ(path.vertices().size(), 2u);
	EXPECT_DOUBLE_EQ(path.vertices()[1].location.x, 10.0);
}

TEST(CustomInterpolation, BlendsTwoCurveSets)
{
	const std::string mid = interpolateCustomText(curveText(0.2), curveText(0.8), 0.5);
	Bytes bytes;
	ASSERT_TRUE(base64Decode(mid, bytes));
	CurveSet set;
	ASSERT_TRUE(CurveSet::decode(bytes, set).ok());
	ASSERT_NE(set.curve("luma"), nullptr);
	EXPECT_NEAR(set.curve("luma")->evaluate(0.5), 0.5, 1e-9);
}

TEST(CustomInterpolation, StepsBetweenMismatchedOrUnknownValues)
{
	EXPECT_EQ(interpolateCustomText("left", "right", 0.5), "left");
	EXPECT_EQ(interpolateCustomText("left", "right", 1.0), "right");
	EXPECT_EQ(interpolateCustomText(pathText(0), dictionaryText(1), 0.5), pathText(0));
	EXPECT_EQ(interpolateCustomText(dictionaryText(0), dictionaryText(10), -3), dictionaryText(0));
	EXPECT_EQ(interpolateCustomText(dictionaryText(0), dictionaryText(10), std::nan("")), dictionaryText(0));
}
