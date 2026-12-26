// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An object-tracker parameter through the adapter and the mini host: its OpenFX form, and the
// analysis pass writing its samples and keyframing the linked center point.
#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

constexpr ParameterId kAnalyze = 1;
constexpr ParameterId kTracker = 2;
constexpr ParameterId kCenter = 3;

/*! Moves the box right by 0.125 each frame. */
class StepEngine final : public TrackerEngine {
public:
	std::optional<TrackerSample> start(const TrackerFrame& frame, const RectD& region, bool) override
	{
		EXPECT_EQ(frame.width, 8);
		EXPECT_EQ(frame.height, 4);
		box_ = region;
		return TrackerSample{region, 0, 1};
	}
	std::optional<TrackerSample> track(const TrackerFrame&) override
	{
		box_ = {box_.x1 + 0.125, box_.y1, box_.x2 + 0.125, box_.y2};
		return TrackerSample{box_, 0, 0.5f};
	}
	void reset() override {}

private:
	RectD box_;
};

std::unique_ptr<TrackerEngine> makeStepEngine(TrackerLevel)
{
	return std::make_unique<StepEngine>();
}

class TrackerEffect final : public Effect {
public:
	Error render(RenderContext&) override { return Error::none(); }
};

EffectManifest trackerManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.trackertest";
	m.identity.uuid = "88888888-8888-4888-8888-888888888888";
	m.identity.name = "Tracker Test";
	m.identity.grouping = "OfxGrip Tests";
	m.version = Version{1, 0, 0};
	m.capabilities.depths = {BitDepth::Float};
	m.capabilities.supportsTiles = false;
	ParameterSpec analyze;
	analyze.id = kAnalyze;
	analyze.key = "analyze";
	analyze.type = ParameterType::Analyzer;
	analyze.label = "Analyze";
	m.parameters.push_back(analyze);
	ObjectTrackerData data;
	data.initialBox = {0.25, 0.25, 0.5, 0.75};
	data.centerParameter = kCenter;
	m.parameters.push_back(ParameterSpec::trackerParam(kTracker, "tracker", "Tracker", data.toText()));
	m.parameters.push_back(ParameterSpec::pointParam(kCenter, "center", "Center", {0, 0}));
	return m;
}

class ObjectTrackerEffect : public ::testing::Test {
protected:
	void SetUp() override
	{
		PluginRegistry::instance().clear();
		setTrackerEngineFactory(makeStepEngine);
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TrackerEffect>>(trackerManifest()));
		ASSERT_GE(index, 0);
		host_ = std::make_unique<MiniHost>(HostOptions::spec());
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(index), "/tmp/tracker.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 8;
		project.height = 4;
		project.lastFrame = 2;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance_, nullptr);
		instance_->setInput("Source", makeRampImage(8, 4, BitDepth::Float));
	}
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
		setTrackerEngineFactory(nullptr);
	}
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST_F(ObjectTrackerEffect, LowersToAStaticCustomParameter)
{
	const minihost::ParamSet* params = host_->contextParams(kOfxImageEffectContextFilter);
	ASSERT_NE(params, nullptr);
	const Param* tracker = params->find("tracker");
	ASSERT_NE(tracker, nullptr);
	EXPECT_EQ(tracker->type(), kOfxParamTypeCustom);
	EXPECT_FALSE(tracker->animates());
}

TEST_F(ObjectTrackerEffect, TheAnalysisPassTracksAndKeyframesTheCenter)
{
	ASSERT_EQ(instance_->instanceChanged("analyze"), kOfxStatOK);

	ObjectTrackerData data;
	ASSERT_TRUE(ObjectTrackerData::fromText(instance_->param("tracker")->stringValueAt(0), data).ok());
	EXPECT_EQ(data.sampleFrames(), (std::vector<int>{0, 1, 2}));
	EXPECT_NEAR(data.sampleAt(2)->box.x1, 0.5, 1e-12);

	const Param* center = instance_->param("center");
	ASSERT_NE(center, nullptr);
	EXPECT_EQ(center->keyTimes(), (std::vector<Time>{0, 1, 2}));
	// The box's center in canonical coordinates of the 8 × 4 frame: x 3, 4, 5 and y 2.
	for (int frame = 0; frame <= 2; ++frame) {
		const std::vector<double> at = center->numericValueAt(frame);
		ASSERT_EQ(at.size(), 2u);
		EXPECT_NEAR(at[0], 3.0 + frame, 1e-9) << "frame " << frame;
		EXPECT_NEAR(at[1], 2.0, 1e-9) << "frame " << frame;
	}
}
