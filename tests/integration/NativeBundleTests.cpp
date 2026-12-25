// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Loads the native test bundle and drives it through the mini host, as a host would.
#include <ofxgrip/minihost/BundleLoader.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include "ofxParam.h"

#include <gtest/gtest.h>

#include <memory>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

class NativeBundle : public ::testing::Test {
protected:
	void SetUp() override
	{
		const Error e = bundle_.open(OFXGRIP_NATIVE_BUNDLE);
		ASSERT_TRUE(e.ok()) << e.describe();
		ASSERT_EQ(bundle_.pluginCount(), 2);
	}
	void start(const HostOptions& options, const std::string& page = {}, int plugin = 0)
	{
		host_ = std::make_unique<MiniHost>(options);
		bundle_.setHost(host_->ofxHost());
		ASSERT_EQ(host_->load(bundle_.plugin(plugin), OFXGRIP_NATIVE_BUNDLE), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		EXPECT_EQ(host_->contextProblems(), std::vector<std::string>{});
		Project project;
		project.width = 64;
		project.height = 32;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project, page);
		ASSERT_NE(instance_, nullptr);
		source_ = makeRampImage(64, 32, BitDepth::Float);
		instance_->setInput("Source", source_);
	}
	void TearDown() override
	{
		instance_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
	}
	float input(int x, int y, std::size_t c) const { return readComponent(source_->view().pixel(x, y), BitDepth::Float, c); }
	static float output(const RenderResult& r, int x, int y, std::size_t c) { return readComponent(r.image.view().pixel(x, y), BitDepth::Float, c); }

	Bundle bundle_;
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
	std::shared_ptr<ImageBuffer> source_;
};

}  // namespace

TEST_F(NativeBundle, ExportsARecordForEachMajorVersion)
{
	EXPECT_STREQ(bundle_.plugin(0)->pluginIdentifier, "com.belisoful.ofxgrip.test.nativeprobe");
	EXPECT_EQ(bundle_.plugin(0)->pluginVersionMajor, 2u);
	EXPECT_EQ(bundle_.plugin(0)->pluginVersionMinor, 1u);
	EXPECT_EQ(bundle_.plugin(1)->pluginVersionMajor, 1u);
	start(HostOptions::spec(), {}, 1);
	EXPECT_TRUE(instance_->render({}).ok());
}

TEST_F(NativeBundle, RendersOnEveryHostProfile)
{
	for (const HostOptions& options : {HostOptions::spec(), HostOptions::resolve21(), HostOptions::nuke(), HostOptions::natron()}) {
		start(options, options.colorPageDropsCreationWrites ? "Color" : "");
		// Resolve lacks normalized defaults, so the framework converts the center (Q-RESOLVE-005).
		if (options.colorPageDropsCreationWrites) {
			EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{32, 16})) << options.label;
		}
		instance_->setParam("center", {32, 16});
		RenderRequest request;
		request.threads = 3;
		request.tileSize = 16;
		const RenderResult r = instance_->render(request);
		ASSERT_TRUE(r.ok()) << options.label;
		EXPECT_FLOAT_EQ(output(r, 32, 16, 0), 2 * input(32, 16, 0)) << options.label;
		EXPECT_FLOAT_EQ(output(r, 32, 16, 3), 1) << options.label;
		EXPECT_FLOAT_EQ(output(r, 2, 2, 1), input(2, 2, 1)) << options.label;
		TearDown();
	}
}

TEST_F(NativeBundle, TheComponentTheButtonAndTheOverlayWork)
{
	start(HostOptions::spec());
	instance_->setParam("center", {32, 16});
	instance_->setParam("master", {0.5});
	EXPECT_FLOAT_EQ(output(instance_->render({}), 32, 16, 1), input(32, 16, 1));

	ASSERT_TRUE(instance_->hasOverlay());
	ASSERT_EQ(instance_->overlayDraw(), kOfxStatOK);
	EXPECT_FALSE(instance_->drawCalls().empty());
	instance_->overlayPenDown({32, 16});
	instance_->overlayPenMotion({10, 8});
	instance_->overlayPenUp({10, 8});
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{10, 8}));

	ASSERT_EQ(instance_->instanceChanged("reset"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{32, 16}));
	EXPECT_EQ(instance_->editNames().back(), "Reset the disc");
	EXPECT_EQ(instance_->editDepth(), 0);

	instance_->setParam("master", {1});
	instance_->setParam("gain", {1});
	const RenderResult r = instance_->render({});
	EXPECT_TRUE(r.wasIdentity);
	EXPECT_EQ(r.identityClip, "Source");
}
