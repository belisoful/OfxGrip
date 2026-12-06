// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Histogram.hpp>

#include <ofxgrip/core/CustomInterpolation.hpp>

#include <gtest/gtest.h>

#include <cmath>

using namespace ofxgrip;

TEST(Histogram, TheDefaultLevelsChangeNothing)
{
	const HistogramLevels levels;
	const RGBA color{0.2, 0.4, 0.6, 0.8};
	const RGBA out = levels.apply(color);
	EXPECT_DOUBLE_EQ(out.r, 0.2);
	EXPECT_DOUBLE_EQ(out.g, 0.4);
	EXPECT_DOUBLE_EQ(out.b, 0.6);
	EXPECT_DOUBLE_EQ(out.a, 0.8);
}

TEST(Histogram, AChannelMapsInputRangeThroughGammaToOutputRange)
{
	const ChannelLevels c{0.2, 0.1, 0.6, 0.9, 2.0};
	EXPECT_DOUBLE_EQ(c.apply(0.0), 0.1);
	EXPECT_DOUBLE_EQ(c.apply(1.0), 0.9);
	EXPECT_NEAR(c.apply(0.3), 0.1 + 0.8 * std::sqrt(0.25), 1e-12);
	EXPECT_DOUBLE_EQ((ChannelLevels{0, 0, 1, 1, -3}).apply(0.25), 0.25);
	EXPECT_DOUBLE_EQ((ChannelLevels{0.5, 0, 0.5, 1, 1}).apply(0.4), 0.0);
	EXPECT_DOUBLE_EQ((ChannelLevels{0.5, 0, 0.5, 1, 1}).apply(0.6), 1.0);
}

TEST(Histogram, ColorComponentsPassTheirChannelThenTheRGBChannel)
{
	HistogramLevels levels;
	levels.channel(HistogramChannel::Red).whiteOut = 0.5;
	levels.channel(HistogramChannel::RGB).blackOut = 0.5;
	levels.channel(HistogramChannel::Alpha).whiteOut = 0.25;
	const RGBA out = levels.apply(RGBA{1, 1, 0, 1});
	EXPECT_DOUBLE_EQ(out.r, 0.75);
	EXPECT_DOUBLE_EQ(out.g, 1.0);
	EXPECT_DOUBLE_EQ(out.b, 0.5);
	EXPECT_DOUBLE_EQ(out.a, 0.25);
}

TEST(Histogram, RoundTripsAndBlendsThroughCustomInterpolation)
{
	HistogramLevels levels;
	levels.channel(HistogramChannel::Green).gamma = 3.0;
	HistogramLevels decoded;
	ASSERT_TRUE(HistogramLevels::fromText(levels.toText(), decoded).ok());
	EXPECT_EQ(decoded, levels);
	ASSERT_TRUE(HistogramLevels::fromText("", decoded).ok());
	EXPECT_EQ(decoded, HistogramLevels{});
	Bytes truncated = levels.encode();
	truncated.pop_back();
	EXPECT_FALSE(HistogramLevels::decode(truncated, decoded).ok());

	EXPECT_EQ(customValueKind(levels.toText()), CustomValueKind::Histogram);
	HistogramLevels mid;
	ASSERT_TRUE(HistogramLevels::fromText(interpolateCustomText(HistogramLevels{}.toText(), levels.toText(), 0.5), mid).ok());
	EXPECT_DOUBLE_EQ(mid.channel(HistogramChannel::Green).gamma, 2.0);
}
