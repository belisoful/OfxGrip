// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Loads the OfxGripChecker bundle the build produced and drives it through the mini host in the
// generator context.
#include <ofxgrip/minihost/BundleLoader.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

class CheckerBundle : public ::testing::Test {
protected:
	void SetUp() override { start(HostOptions::spec()); }
	void start(const HostOptions& options)
	{
		Error e = bundle_.open(OFXGRIP_CHECKER_BUNDLE);
		ASSERT_TRUE(e.ok()) << e.describe();
		ASSERT_EQ(bundle_.pluginCount(), 1);
		plugin_ = bundle_.plugin(0);
		ASSERT_NE(plugin_, nullptr);
		host_ = std::make_unique<MiniHost>(options);
		bundle_.setHost(host_->ofxHost());
		ASSERT_EQ(host_->load(plugin_, OFXGRIP_CHECKER_BUNDLE), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 32;
		project.height = 16;
		instance_ = host_->createInstance(kOfxImageEffectContextGenerator, project);
		ASSERT_NE(instance_, nullptr);
	}
	void TearDown() override { stop(); }
	void stop()
	{
		instance_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
	}
	Bundle bundle_;
	OfxPlugin* plugin_{nullptr};
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST_F(CheckerBundle, DescribesTheGeneratorContextOnly)
{
	EXPECT_STREQ(plugin_->pluginIdentifier, "com.belisoful.ofxgrip.checker");
	EXPECT_EQ(host_->descriptorProps()->getString(kOfxPropLabel), "OfxGrip Checker");
	ASSERT_EQ(host_->describedContexts().size(), 1u);
	EXPECT_EQ(host_->describedContexts()[0], kOfxImageEffectContextGenerator);
}

TEST_F(CheckerBundle, DrawsCellsAcrossDepthsTilesAndThreads)
{
	instance_->setParam("size", {4.0});
	instance_->setParam("colorA", {1.0, 0.5, 0.25, 1.0});
	instance_->setParam("colorB", {0.0, 0.0, 1.0, 1.0});
	for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		RenderRequest whole;
		whole.depth = depth;
		RenderResult a = instance_->render(whole);
		ASSERT_TRUE(a.ok()) << toString(depth);
		RenderRequest tiled = whole;
		tiled.tileSize = 7;
		tiled.threads = 4;
		RenderResult b = instance_->render(tiled);
		ASSERT_TRUE(b.ok()) << toString(depth);
		EXPECT_EQ(a.image.bytes(), b.image.bytes()) << toString(depth);
		const ImageView v = a.image.view();
		EXPECT_NEAR(readComponent(v.pixel(0, 0), depth, 0), 1.0f, 0.01f) << toString(depth);
		EXPECT_NEAR(readComponent(v.pixel(0, 0), depth, 1), 0.5f, 0.01f) << toString(depth);
		EXPECT_NEAR(readComponent(v.pixel(4, 0), depth, 2), 1.0f, 0.01f) << toString(depth);
		EXPECT_NEAR(readComponent(v.pixel(4, 0), depth, 0), 0.0f, 0.01f) << toString(depth);
		EXPECT_NEAR(readComponent(v.pixel(4, 4), depth, 0), 1.0f, 0.01f) << toString(depth);
	}
}

TEST_F(CheckerBundle, DrawsWhenTheOutputStatesNoComponents)
{
	stop();
	start(HostOptions::resolve21());
	instance_->setParam("size", {4.0});
	for (Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
		for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Float}) {
			RenderRequest request;
			request.components = components;
			request.depth = depth;
			RenderResult result = instance_->render(request);
			ASSERT_TRUE(result.ok()) << toString(components) << toString(depth);
			const ImageView v = result.image.view();
			const std::size_t last = componentCount(components) - 1;
			EXPECT_EQ(readComponent(v.pixel(0, 0), depth, last), 1.0f) << toString(components) << toString(depth);
			EXPECT_EQ(readComponent(v.pixel(4, 0), depth, 0), components == Components::Alpha ? 1.0f : 0.0f) << toString(components) << toString(depth);
		}
	}
}

TEST_F(CheckerBundle, CellsScaleWithTheRenderScale)
{
	instance_->setParam("size", {4.0});
	RenderRequest half;
	half.renderScale = {0.5, 0.5};
	RenderResult result = instance_->render(half);
	ASSERT_TRUE(result.ok());
	const ImageView v = result.image.view();
	EXPECT_EQ(readComponent(v.pixel(0, 0), v.desc.depth, 0), 1.0f);
	EXPECT_EQ(readComponent(v.pixel(2, 0), v.desc.depth, 0), 0.0f);
	EXPECT_EQ(readComponent(v.pixel(2, 2), v.desc.depth, 0), 1.0f);
}
