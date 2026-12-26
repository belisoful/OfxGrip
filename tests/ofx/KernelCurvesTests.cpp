// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A curves parameter from its kernel record to the pixels of a render.
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/KernelEffect.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <memory>
#include <string>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

OFXGRIP_DECLARE_KERNEL(GripInspect);

TEST(KernelCurves, AKernelReadsTheCurvesAUserStored)
{
	// GripInspect in mode 6 writes its ramp's third texel to blue. Its ramp becomes a curves parameter.
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	std::string& source = record.slangSource;
	const std::string gradient = R"(type: "gradient", name: "Ramp", key: "ramp")";
	const std::size_t at = source.find(gradient);
	ASSERT_NE(at, std::string::npos);
	source.replace(at, gradient.size(), R"(type: "curves", name: "Ramp", key: "ramp", curves: [ { key: "luma", label: "Luma" }, { key: "hue", role: "shift", domain: "circular" } ])");

	EffectManifest base;
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kernelcurves";
	base.identity.uuid = "88888888-8888-4888-8888-888888888888";
	base.identity.name = "Kernel Curves";
	auto factory = std::make_unique<KernelEffectFactoryFor<KernelEffect>>(base, std::vector<KernelRecord>{record});
	ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
	const ParameterSpec* spec = factory->manifest().find("ramp");
	ASSERT_NE(spec, nullptr);
	EXPECT_EQ(spec->type, ParameterType::Curves);
	const std::vector<CurveChannel> channels{{"luma", "Luma"}, {"hue", "hue", CurveRole::Shift, CurveDomain::Circular}};
	EXPECT_EQ(spec->curves, channels);

	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(16, 16, BitDepth::Float));
		instance->setParam("MODE", {6});
		const auto blue = [&] {
			const RenderResult result = instance->render(RenderRequest{});
			EXPECT_TRUE(result.ok());
			float value = 0;
			std::memcpy(&value, result.image.bytes().data() + 4 * result.image.rowBytes() + (4 * 4 + 2) * sizeof value, sizeof value);
			return value;
		};
		const double x = 2.5 / kCurveTextureWidth;
		EXPECT_NEAR(blue(), x, 1e-5);
		const std::array<Point2D, 2> points{Point2D{0, 0.6}, Point2D{1, 0.9}};
		const CurveData lifted(points, CurveRole::Remap, CurveDomain::Linear);
		CurveSet set;
		set.setCurve("luma", lifted);
		instance->setStringParam("ramp", set.toText());
		EXPECT_NEAR(blue(), lifted.evaluate(x), 1e-5);
		instance->setStringParam("ramp", "damaged");
		EXPECT_NEAR(blue(), x, 1e-5);
	}
	host.unload();
	PluginRegistry::instance().clear();
}
