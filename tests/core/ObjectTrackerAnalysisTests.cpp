// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ObjectTrackerAnalysis.hpp>

#include "FakeServices.hpp"

#include <gtest/gtest.h>

#include <numbers>

using namespace ofxgrip;
using ofxgrip::testing::FakeParameterService;

namespace {

constexpr ParameterId kTracker = 10;
constexpr ParameterId kLowerLeft = 11;
constexpr ParameterId kUpperRight = 12;
constexpr ParameterId kCenter = 13;
constexpr ParameterId kAngle = 14;
constexpr ParameterId kAnchor = 15;
constexpr ParameterId kOther = 16;

/*! Moves the box right by 0.1 and widens it by 0.2 each frame. Seeds a turned rectangle at 0.3
    radians and turns it 0.1 per frame. */
class SlidingEngine final : public TrackerEngine {
public:
	std::optional<TrackerSample> start(const TrackerFrame&, const RectD& region, bool rotation) override
	{
		box_ = region;
		rotation_ = rotation ? 0.3 : 0.0;
		turning_ = rotation;
		return TrackerSample{{0, 0, 1, 1}, rotation_, 0.9f};
	}
	std::optional<TrackerSample> track(const TrackerFrame&) override
	{
		box_ = {box_.x1 + 0.1, box_.y1, box_.x2 + 0.3, box_.y2};
		rotation_ += turning_ ? 0.1 : 0.0;
		return TrackerSample{box_, rotation_, 0.8f};
	}
	void reset() override {}

private:
	RectD box_;
	double rotation_{0};
	bool turning_{false};
};

std::unique_ptr<TrackerEngine> makeSlidingEngine(TrackerLevel)
{
	return std::make_unique<SlidingEngine>();
}

std::unique_ptr<TrackerEngine> makeNoEngine(TrackerLevel)
{
	return nullptr;
}

class EngineScope {
public:
	explicit EngineScope(TrackerEngineFactory factory) { setTrackerEngineFactory(factory); }
	~EngineScope() { setTrackerEngineFactory(nullptr); }
	EngineScope(const EngineScope&) = delete;
	EngineScope& operator=(const EngineScope&) = delete;
};

EffectManifest manifest(const ObjectTrackerData& tracker)
{
	EffectManifest m;
	m.parameters.push_back(ParameterSpec::trackerParam(kTracker, "tracker", "Tracker", tracker.toText()));
	m.parameters.push_back(ParameterSpec::pointParam(kLowerLeft, "lowerLeft", "Lower Left", {40, 20}));
	m.parameters.push_back(ParameterSpec::pointParam(kUpperRight, "upperRight", "Upper Right", {80, 60}));
	m.parameters.push_back(ParameterSpec::pointParam(kCenter, "center", "Center", {0, 0}));
	m.parameters.push_back(ParameterSpec::angleParam(kAngle, "angle", "Angle", 0));
	m.parameters.push_back(ParameterSpec::pointParam(kAnchor, "anchor", "Anchor", {90, 40}));
	m.parameters.push_back(ParameterSpec::floatParam(kOther, "other", "Other", 0.5, 0, 1));
	return m;
}

ObjectTrackerData linked()
{
	ObjectTrackerData data;
	data.lowerLeftParameter = kLowerLeft;
	data.upperRightParameter = kUpperRight;
	data.centerParameter = kCenter;
	data.angleParameter = kAngle;
	data.anchorParameters = {kAnchor};
	// A stale sample the pass replaces.
	data.setSample(99, {{0, 0, 1, 1}, 0, 1});
	return data;
}

ImageBuffer frame()
{
	ImageDesc desc;
	desc.bounds = {0, 0, 4, 2};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	return ImageBuffer(desc);
}

Point2D keyedPoint(FakeParameterService& params, ParameterId id, Time time)
{
	const Value& v = params.keys.at(id).at(time);
	return *v.tryAs<Point2D>();
}

double keyedDouble(FakeParameterService& params, ParameterId id, Time time)
{
	return *params.keys.at(id).at(time).tryAs<double>();
}

ObjectTrackerData stored(FakeParameterService& params)
{
	Value v;
	EXPECT_TRUE(params.getCurrent(kTracker, v).ok());
	ObjectTrackerData out;
	EXPECT_TRUE(ObjectTrackerData::fromText(*v.tryAs<std::string>(), out).ok());
	return out;
}

constexpr RectD kExtent{0, 0, 200, 100};

}  // namespace

TEST(ObjectTrackerAnalysis, SeedsFromTheCornersAndKeyframesTheLinkedPoints)
{
	EngineScope scope(makeSlidingEngine);
	EventBus bus;
	FakeParameterService params(bus);
	params.animate = true;
	params.bind(manifest(linked()));

	ObjectTrackerAnalysis pass(params);
	pass.begin(0);
	ASSERT_TRUE(pass.active());
	EXPECT_EQ(pass.parameters(), (std::vector<ParameterId>{kTracker}));
	ImageBuffer image = frame();
	pass.analyze(image.view(), 10, 10, kExtent);
	pass.analyze(image.view(), 11, 11, kExtent);
	ASSERT_TRUE(pass.end().ok());

	const ObjectTrackerData data = stored(params);
	EXPECT_EQ(data.sampleFrames(), (std::vector<int>{10, 11}));
	// The corners (40, 20) and (80, 60) over a 200 × 100 frame.
	const RectD seed{0.2, 0.2, 0.4, 0.6};
	EXPECT_EQ(data.sampleAt(10)->box, seed);
	EXPECT_EQ(data.sampleAt(10)->rotation, 0.0);
	EXPECT_FLOAT_EQ(data.sampleAt(11)->confidence, 0.8f);

	// Frame 11: the box is 0.3 to 0.7 by 0.2 to 0.6, twice the seed's width.
	const Point2D center = keyedPoint(params, kCenter, 11);
	EXPECT_NEAR(center.x, 100, 1e-9);
	EXPECT_NEAR(center.y, 40, 1e-9);
	const Point2D seedCenter = keyedPoint(params, kCenter, 10);
	EXPECT_NEAR(seedCenter.x, 60, 1e-9);
	EXPECT_NEAR(seedCenter.y, 40, 1e-9);
	// The anchor sat 0.15 right of the seed's center, and the box doubled in width.
	const Point2D anchor = keyedPoint(params, kAnchor, 11);
	EXPECT_NEAR(anchor.x, 160, 1e-9);
	EXPECT_NEAR(anchor.y, 40, 1e-9);
	EXPECT_NEAR(keyedDouble(params, kAngle, 11), 0.0, 1e-12);
	// The corners are the user's region and get no keys.
	EXPECT_EQ(params.keys.count(kLowerLeft), 0u);
	EXPECT_EQ(params.keys.count(kUpperRight), 0u);
}

TEST(ObjectTrackerAnalysis, AQuadrilateralTurnsTheAngleFromItsFirstFrame)
{
	EngineScope scope(makeSlidingEngine);
	EventBus bus;
	FakeParameterService params(bus);
	params.animate = true;
	ObjectTrackerData data = linked();
	data.shape = TrackerShape::Quadrilateral;
	data.lowerLeftParameter = 0;
	data.initialBox = {0.1, 0.1, 0.3, 0.3};
	params.bind(manifest(data));

	ObjectTrackerAnalysis pass(params);
	pass.begin(0);
	ImageBuffer image = frame();
	pass.analyze(image.view(), 0, 0, kExtent);
	pass.analyze(image.view(), 1, 1, kExtent);
	ASSERT_TRUE(pass.end().ok());

	const ObjectTrackerData out = stored(params);
	// One linked corner is not enough: the seed is the value's own region.
	EXPECT_EQ(out.sampleAt(0)->box, data.initialBox);
	EXPECT_NEAR(keyedDouble(params, kAngle, 0), 0.3 * 180 / std::numbers::pi, 1e-9);
	EXPECT_NEAR(keyedDouble(params, kAngle, 1), 0.4 * 180 / std::numbers::pi, 1e-9);
}

TEST(ObjectTrackerAnalysis, SkipsADisabledTrackerAndReadsUnknownTextAsTheDefaults)
{
	EngineScope scope(makeSlidingEngine);
	EventBus bus;
	FakeParameterService params(bus);
	ObjectTrackerData off = linked();
	off.enabled = false;
	params.bind(manifest(off));
	ObjectTrackerAnalysis pass(params);
	pass.begin(0);
	EXPECT_FALSE(pass.active());
	EXPECT_TRUE(pass.end().ok());

	ASSERT_TRUE(params.setCurrent(kTracker, Value("not a tracker")).ok());
	pass.begin(0);
	ASSERT_TRUE(pass.active());
	ImageBuffer image = frame();
	pass.analyze(image.view(), 3, 3, kExtent);
	const ObjectTrackerData* working = pass.data(kTracker);
	ASSERT_NE(working, nullptr);
	EXPECT_EQ(working->sampleAt(3)->box, ObjectTrackerData{}.initialBox);
	EXPECT_EQ(pass.data(kOther), nullptr);
}

TEST(ObjectTrackerAnalysis, StoresTheSeedWithoutAnEngine)
{
	EngineScope scope(makeNoEngine);
	EventBus bus;
	FakeParameterService params(bus);
	params.animate = true;
	params.bind(manifest(linked()));
	ObjectTrackerAnalysis pass(params);
	pass.begin(0);
	ImageBuffer image = frame();
	pass.analyze(image.view(), 0, 0, kExtent);
	pass.analyze(image.view(), 1, 1, kExtent);
	ASSERT_TRUE(pass.end().ok());
	const ObjectTrackerData out = stored(params);
	EXPECT_EQ(out.sampleFrames(), (std::vector<int>{0}));
	// The seed holds forward, so the center keys at the seed frame only.
	EXPECT_EQ(params.keys.at(kCenter).size(), 1u);
}

TEST(ObjectTrackerAnalysis, ReportsAFailedWriteAfterTryingTheRest)
{
	EngineScope scope(makeSlidingEngine);
	EventBus bus;
	FakeParameterService params(bus);
	params.bind(manifest(linked()));
	ObjectTrackerAnalysis pass(params);
	pass.begin(0);
	ImageBuffer image = frame();
	pass.analyze(image.view(), 0, 0, kExtent);
	params.writable = false;
	EXPECT_FALSE(pass.end().ok());
}
