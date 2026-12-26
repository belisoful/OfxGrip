// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Curves Probe bundle: its curves parameter reaches the pixels, and its button is safe in a
// program without a window server. The window itself is a live run (Docs/Testing.md).
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/StringTable.hpp>
#include <ofxgrip/minihost/BundleLoader.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>

#include "ofxImageEffect.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

TEST(CurvesProbeBundle, AStoredCurveChangesOnlyItsChannel)
{
	Bundle bundle;
	const Error e = bundle.open(OFXGRIP_CURVES_BUNDLE);
	ASSERT_TRUE(e.ok()) << e.describe();
	ASSERT_EQ(bundle.pluginCount(), 1);
	MiniHost host(HostOptions::resolve21());
	bundle.setHost(host.ofxHost());
	ASSERT_EQ(host.load(bundle.plugin(0), OFXGRIP_CURVES_BUNDLE), kOfxStatOK);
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
		const std::array<Point2D, 2> flat{Point2D{0, 0.25}, Point2D{1, 0.25}};
		CurveSet set;
		set.setCurve("red", CurveData(flat, CurveRole::Remap, CurveDomain::Linear));
		instance->setStringParam("curves", set.toText());
		const std::array<float, 4> edited = pixel();
		EXPECT_NEAR(edited[0], 0.25, 1e-5);
		EXPECT_NE(neutral[0], edited[0]);
		for (std::size_t c = 1; c < 4; ++c) {
			EXPECT_EQ(edited[c], neutral[c]);
		}
	}
	host.unload();
}

TEST(CurvesProbeBundle, TheBuildCopiesTheResourcesOfTheBundle)
{
	const std::optional<StringTable> table = findStringTable(OFXGRIP_CURVES_BUNDLE, {"de"});
	ASSERT_TRUE(table.has_value());
	EXPECT_EQ(table->localize("Edit Curves"), "Kurven bearbeiten");
}
