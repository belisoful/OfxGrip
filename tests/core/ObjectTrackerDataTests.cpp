// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ObjectTrackerData.hpp>

#include <ofxgrip/core/Plist.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <optional>

using namespace ofxgrip;

namespace {

TrackerSample centered(double cx, double cy, double width, double height, double rotation = 0, float confidence = 1)
{
	return {{cx - width / 2, cy - height / 2, cx + width / 2, cy + height / 2}, rotation, confidence};
}

}  // namespace

TEST(ObjectTrackerData, HasFxGripsDefaults)
{
	const ObjectTrackerData data;
	EXPECT_EQ(data.label, "");
	EXPECT_EQ(data.shape, TrackerShape::Rectangle);
	EXPECT_EQ(data.behavior, TrackerBehavior::PositionAndScale);
	EXPECT_EQ(data.resolution, TrackerResolution::Full);
	EXPECT_EQ(data.smoothing, 0);
	EXPECT_FALSE(data.includeLeadingFilters);
	EXPECT_TRUE(data.enabled);
	EXPECT_EQ(data.initialBox, (RectD{0.4, 0.4, 0.6, 0.6}));
	EXPECT_TRUE(data.anchorParameters.empty());
	EXPECT_EQ(data.sampleCount(), 0u);
	EXPECT_FALSE(data.seedFrame().has_value());
	EXPECT_FALSE(data.transformAt(0).has_value());
}

TEST(ObjectTrackerData, HoldsTheLatestSampleForwardAcrossGaps)
{
	ObjectTrackerData data;
	data.setSample(10, centered(0.5, 0.5, 0.2, 0.2));
	data.setSample(0, centered(0.1, 0.5, 0.2, 0.2));
	EXPECT_EQ(data.sampleFrames(), (std::vector<int>{0, 10}));
	EXPECT_EQ(data.seedFrame(), 0);
	EXPECT_FALSE(data.latestSampleAtOrBefore(-1).has_value());
	EXPECT_NEAR(data.latestSampleAtOrBefore(5)->center().x, 0.1, 1e-12);
	EXPECT_NEAR(data.latestSampleAtOrBefore(10)->center().x, 0.5, 1e-12);
	EXPECT_NEAR(data.latestSampleAtOrBefore(99)->center().x, 0.5, 1e-12);
	EXPECT_FALSE(data.sampleAt(5).has_value());

	data.removeSample(0);
	EXPECT_EQ(data.seedFrame(), 10);
	data.removeAllSamples();
	EXPECT_EQ(data.sampleCount(), 0u);
}

TEST(ObjectTrackerData, ResolvesTheCenterSizeAndRotation)
{
	ObjectTrackerData data;
	data.setSample(4, centered(0.3, 0.6, 0.2, 0.1, 0.5));
	const std::optional<TrackerTransform> t = data.transformAt(4);
	ASSERT_TRUE(t.has_value());
	EXPECT_NEAR(t->location.x, 0.3, 1e-12);
	EXPECT_NEAR(t->location.y, 0.6, 1e-12);
	EXPECT_NEAR(t->width, 0.2, 1e-12);
	EXPECT_NEAR(t->height, 0.1, 1e-12);
	EXPECT_DOUBLE_EQ(t->rotation, 0.5);
	const std::optional<RectD> box = data.boxAt(6);
	ASSERT_TRUE(box.has_value());
	EXPECT_NEAR(box->x1, 0.2, 1e-12);
	EXPECT_NEAR(box->y1, 0.55, 1e-12);
	EXPECT_NEAR(box->x2, 0.4, 1e-12);
	EXPECT_NEAR(box->y2, 0.65, 1e-12);
}

TEST(ObjectTrackerData, SmoothsOverTheSamplesInTheWindow)
{
	ObjectTrackerData data;
	data.setSample(9, centered(0.1, 0.5, 0.2, 0.2, 0.0));
	data.setSample(10, centered(0.3, 0.5, 0.2, 0.2, 0.3));
	data.setSample(11, centered(0.5, 0.5, 0.4, 0.2, 0.6));
	data.setSample(20, centered(0.9, 0.5, 0.2, 0.2));
	data.smoothing = 1;
	const std::optional<TrackerTransform> t = data.transformAt(10);
	ASSERT_TRUE(t.has_value());
	// The box origins and sizes average, so the center follows the averaged origin.
	const double x1 = (0.0 + 0.2 + 0.3) / 3;
	const double width = (0.2 + 0.2 + 0.4) / 3;
	EXPECT_NEAR(t->location.x, x1 + width / 2, 1e-12);
	EXPECT_NEAR(t->width, width, 1e-12);
	EXPECT_NEAR(t->rotation, 0.3, 1e-12);
	// A frame whose window holds no sample keeps the held-forward sample.
	const std::optional<TrackerTransform> held = data.transformAt(15);
	ASSERT_TRUE(held.has_value());
	EXPECT_NEAR(held->location.x, 0.5, 1e-12);
	EXPECT_NEAR(held->width, 0.4, 1e-12);
}

TEST(ObjectTrackerData, MovesAnAnchorWithTheBoxAndItsScale)
{
	ObjectTrackerData data;
	data.setSample(0, centered(0.4, 0.5, 0.2, 0.2));
	data.setSample(1, centered(0.6, 0.5, 0.4, 0.2));
	const std::optional<Point2D> anchor = data.anchorAt(1, {0.45, 0.55}, 0);
	ASSERT_TRUE(anchor.has_value());
	EXPECT_NEAR(anchor->x, 0.6 + 0.05 * 2, 1e-12);
	EXPECT_NEAR(anchor->y, 0.5 + 0.05, 1e-12);
	EXPECT_FALSE(data.anchorAt(1, {0, 0}, -5).has_value());

	ObjectTrackerData flat;
	flat.setSample(0, {{0.5, 0.5, 0.5, 0.7}, 0, 1});
	EXPECT_FALSE(flat.anchorAt(0, {0, 0}, 0).has_value());
}

TEST(ObjectTrackerData, RoundTripsThroughItsTextForm)
{
	ObjectTrackerData data;
	data.label = "Logo ✓";
	data.shape = TrackerShape::Quadrilateral;
	data.behavior = TrackerBehavior::PositionOnly;
	data.resolution = TrackerResolution::Half;
	data.smoothing = 3;
	data.includeLeadingFilters = true;
	data.enabled = false;
	data.initialBox = {0.1, 0.2, 0.3, 0.4};
	data.lowerLeftParameter = 30;
	data.upperRightParameter = 31;
	data.centerParameter = 32;
	data.anchorParameters = {34, 35};
	data.angleParameter = 33;
	data.setSample(7, centered(0.5, 0.5, 0.2, 0.2, 0.25, 0.75f));
	data.setSample(-2, centered(0.1, 0.2, 0.05, 0.05, -1.0, 0.125f));

	ObjectTrackerData back;
	ASSERT_TRUE(ObjectTrackerData::fromText(data.toText(), back).ok());
	EXPECT_EQ(back, data);

	ObjectTrackerData empty;
	empty.label = "changed";
	ASSERT_TRUE(ObjectTrackerData::fromText("", empty).ok());
	EXPECT_EQ(empty, ObjectTrackerData{});
}

TEST(ObjectTrackerData, RefusesOtherBytes)
{
	ObjectTrackerData data;
	data.setSample(1, centered(0.5, 0.5, 0.1, 0.1));
	Bytes bytes = data.encode();

	ObjectTrackerData out;
	out.label = "kept?";
	EXPECT_FALSE(ObjectTrackerData::fromText("@@not base64@@", out).ok());
	EXPECT_EQ(out, ObjectTrackerData{});

	Bytes truncated(bytes.begin(), bytes.end() - 3);
	EXPECT_FALSE(ObjectTrackerData::decode(truncated, out).ok());
	EXPECT_EQ(out, ObjectTrackerData{});

	Bytes wrongMagic = bytes;
	wrongMagic[0] = 'X';
	EXPECT_FALSE(ObjectTrackerData::decode(wrongMagic, out).ok());

	Bytes newer = bytes;
	newer[4] = 2;
	const Error e = ObjectTrackerData::decode(newer, out);
	EXPECT_FALSE(e.ok());
	EXPECT_NE(e.describe().find("version"), std::string::npos);

	// The shape byte follows the magic, the version, and the label's length.
	Bytes badShape = bytes;
	badShape[12] = 9;
	EXPECT_FALSE(ObjectTrackerData::decode(badShape, out).ok());
}

TEST(ObjectTrackerData, ASmoothingOfAnySizeAveragesTheSamplesInReach)
{
	ObjectTrackerData data;
	data.smoothing = std::numeric_limits<int>::max();
	const RectD box{0.1, 0.1, 0.2, 0.2};
	for (const int frame : {std::numeric_limits<int>::min() + 2, -5, 1, 2, 3, std::numeric_limits<int>::max()}) {
		data.setSample(frame, TrackerSample{box, 0, 1});
	}
	for (const int frame : {std::numeric_limits<int>::min() + 2, 2, std::numeric_limits<int>::max()}) {
		const std::optional<TrackerTransform> transform = data.transformAt(frame);
		ASSERT_TRUE(transform.has_value()) << frame;
		EXPECT_NEAR(transform->location.x, 0.15, 1e-9) << frame;
	}
}
