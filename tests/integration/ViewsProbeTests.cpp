// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Views Probe bundle: its gradient and its levels reach the pixels, and its buttons are safe in a
// program without a window server. The views themselves are a live run (Docs/Testing.md).
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/Histogram.hpp>
#include <ofxgrip/minihost/BundleLoader.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

TEST(ViewsProbeBundle, TheStoredLevelsAndGradientReachThePixels)
{
	Bundle bundle;
	const Error e = bundle.open(OFXGRIP_VIEWS_BUNDLE);
	ASSERT_TRUE(e.ok()) << e.describe();
#if defined(__APPLE__)
	ASSERT_EQ(bundle.pluginCount(), 2);
#else
	ASSERT_EQ(bundle.pluginCount(), 1);
#endif
	MiniHost host(HostOptions::resolve21());
	bundle.setHost(host.ofxHost());
	ASSERT_EQ(host.load(bundle.plugin(0), OFXGRIP_VIEWS_BUNDLE), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(32, 32, BitDepth::Float));
		const auto pixel = [&] {
			const RenderResult result = instance->render(RenderRequest{});
			EXPECT_TRUE(result.ok());
			std::array<float, 4> value{};
			std::memcpy(value.data(), result.image.bytes().data() + 9 * result.image.rowBytes() + 20 * sizeof value, sizeof value);
			return value;
		};
		const std::array<float, 4> neutral = pixel();
		HistogramLevels levels;
		levels.channel(HistogramChannel::Red).blackOut = 1;
		instance->setStringParam("levels", levels.toText());
		const std::array<float, 4> edited = pixel();
		EXPECT_NEAR(edited[0], 1.0, 1e-5);
		EXPECT_NE(neutral[0], edited[0]);
		EXPECT_NEAR(edited[1], neutral[1], 1e-5);
		instance->setParam("useGradient", {1});
		const std::array<float, 4> mapped = pixel();
		EXPECT_NEAR(mapped[0], mapped[1], 1e-5) << "black to white is gray";
		EXPECT_NE(mapped[0], edited[0]);
	}
	host.unload();
}

#if defined(__APPLE__)
TEST(ViewsProbeBundle, AMetalFrameIsTheSourceAtHalfBrightness)
{
	Bundle bundle;
	const Error e = bundle.open(OFXGRIP_VIEWS_BUNDLE);
	ASSERT_TRUE(e.ok()) << e.describe();
	MiniHost host(HostOptions::resolve21());
	bundle.setHost(host.ofxHost());
	ASSERT_EQ(host.load(bundle.plugin(1), OFXGRIP_VIEWS_BUNDLE), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		const std::shared_ptr<ImageBuffer> source = makeRampImage(32, 32, BitDepth::Float);
		instance->setInput("Source", source);
		RenderRequest request;
		request.gpu = GpuApi::Metal;
		const RenderResult result = instance->render(request);
		if (result.gpu == GpuApi::Metal) {
			ASSERT_TRUE(result.ok());
			for (std::size_t c = 0; c < 3; ++c) {
				EXPECT_NEAR(readComponent(result.image.view().pixel(20, 9), BitDepth::Float, c), 0.5f * readComponent(source->view().pixel(20, 9), BitDepth::Float, c), 1e-4f);
			}
		}
	}
	host.unload();
}
#endif
