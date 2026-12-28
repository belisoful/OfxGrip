// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Gradient.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>

#include <gtest/gtest.h>

#include <vector>

using namespace ofxgrip;

namespace {

GradientData redToBlue(double midpoint = 0.5)
{
	return GradientData({GradientStop{0.0, RGBA{1, 0, 0, 1}, midpoint}, GradientStop{1.0, RGBA{0, 0, 1, 1}, 0.5}});
}

void expectColor(const RGBA& actual, const RGBA& expected)
{
	EXPECT_NEAR(actual.r, expected.r, 1e-9);
	EXPECT_NEAR(actual.g, expected.g, 1e-9);
	EXPECT_NEAR(actual.b, expected.b, 1e-9);
	EXPECT_NEAR(actual.a, expected.a, 1e-9);
}

}  // namespace

TEST(Gradient, StopsSortAndClampToTheUnitRange)
{
	const GradientData g({GradientStop{1.5, RGBA{1, 1, 1, 1}, 2.0}, GradientStop{-1.0, RGBA{0, 0, 0, 1}, 0.5}});
	ASSERT_EQ(g.stops().size(), 2u);
	EXPECT_DOUBLE_EQ(g.stops()[0].location, 0.0);
	EXPECT_DOUBLE_EQ(g.stops()[1].location, 1.0);
	EXPECT_LT(g.stops()[1].midpoint, 1.0);
}

TEST(Gradient, ColorsHoldOutsideTheStopsAndBlendBetweenThem)
{
	const GradientData g({GradientStop{0.25, RGBA{1, 0, 0, 1}, 0.5}, GradientStop{0.75, RGBA{0, 0, 1, 0}, 0.5}});
	expectColor(g.colorAt(0.0), RGBA{1, 0, 0, 1});
	expectColor(g.colorAt(1.0), RGBA{0, 0, 1, 0});
	expectColor(g.colorAt(0.5), RGBA{0.5, 0, 0.5, 0.5});
	expectColor(GradientData().colorAt(0.5), RGBA{0, 0, 0, 0});
}

TEST(Gradient, TheMidpointPlacesTheEvenBlend)
{
	const GradientData g = redToBlue(0.25);
	expectColor(g.colorAt(0.25), RGBA{0.5, 0, 0.5, 1});
	expectColor(g.colorAt(0.125), RGBA{0.75, 0, 0.25, 1});
}

TEST(Gradient, SamplesSitAtCellCenters)
{
	const std::vector<RGBA> samples = redToBlue().sampled(4);
	ASSERT_EQ(samples.size(), 4u);
	expectColor(samples[0], RGBA{0.875, 0, 0.125, 1});
	expectColor(samples[3], RGBA{0.125, 0, 0.875, 1});
}

TEST(Gradient, BlendsStopByStopOrStepsWhenTheCountsDiffer)
{
	const GradientData a = redToBlue();
	const GradientData b = GradientData::blackToWhite();
	const GradientData half = a.interpolated(b, 0.5);
	expectColor(half.stops()[0].color, RGBA{0.5, 0, 0, 1});
	expectColor(half.stops()[1].color, RGBA{0.5, 0.5, 1, 1});
	const GradientData three({GradientStop{0, {}, 0.5}, GradientStop{0.5, {}, 0.5}, GradientStop{1, {}, 0.5}});
	EXPECT_EQ(a.interpolated(three, 0.4), a);
	EXPECT_EQ(a.interpolated(three, 0.6), three);
}

TEST(Gradient, RoundTripsThroughTheCodecAndText)
{
	const GradientData g = redToBlue(0.3);
	GradientData decoded;
	ASSERT_TRUE(GradientData::decode(g.encode(), decoded).ok());
	EXPECT_EQ(decoded, g);
	ASSERT_TRUE(GradientData::fromText(g.toText(), decoded).ok());
	EXPECT_EQ(decoded, g);
	ASSERT_TRUE(GradientData::fromText("", decoded).ok());
	EXPECT_EQ(decoded, GradientData::blackToWhite());
	Bytes truncated = g.encode();
	truncated.pop_back();
	EXPECT_FALSE(GradientData::decode(truncated, decoded).ok());
	EXPECT_TRUE(decoded.empty());
	EXPECT_FALSE(GradientData::fromText("not base64!", decoded).ok());
}

TEST(Gradient, CustomInterpolationBlendsTwoGradients)
{
	const std::string left = redToBlue().toText();
	const std::string right = GradientData::blackToWhite().toText();
	EXPECT_EQ(customValueKind(left), CustomValueKind::Gradient);
	GradientData mid;
	ASSERT_TRUE(GradientData::fromText(interpolateCustomText(left, right, 0.5), mid).ok());
	EXPECT_EQ(mid, redToBlue().interpolated(GradientData::blackToWhite(), 0.5));
}

TEST(Gradient, StopsOfAnyCountComeBack)
{
	const GradientData gradient(std::vector<GradientStop>(5000));
	GradientData back;
	ASSERT_TRUE(GradientData::decode(gradient.encode(), back).ok());
	EXPECT_EQ(back, gradient);
}
