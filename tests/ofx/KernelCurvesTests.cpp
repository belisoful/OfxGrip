// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What a kernel's records become in a manifest effect, down to the pixels of a render: a curves
// parameter, the source frames at other times, and the places of its images.
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/KernelEffect.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

OFXGRIP_DECLARE_KERNEL(GripCurves);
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

TEST(KernelCurves, EachCurveOfAManifestEffectHasItsOwnRow)
{
	EffectManifest base;
	base.identity.ofxId = "com.belisoful.ofxgrip.test.curverows";
	base.identity.uuid = "66666666-6666-4666-8666-666666666666";
	base.identity.name = "Curve Rows";
	auto factory = std::make_unique<KernelEffectFactoryFor<KernelEffect>>(base, std::vector<KernelRecord>{kernelRecordFor(OFXGRIP_KERNEL(GripCurves))});
	ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(16, 16, BitDepth::Float));
		const RenderResult result = instance->render({});
		ASSERT_TRUE(result.ok());
		// At a quarter of the width the neutral curves are 0.25 and 0.5.
		const std::uint8_t* pixel = result.image.view().pixel(6, 4);
		EXPECT_NEAR(readComponent(pixel, BitDepth::Float, 0), 0.25f, 1e-4f);
		EXPECT_NEAR(readComponent(pixel, BitDepth::Float, 1), 0.5f, 1e-4f);
	}
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(KernelFrames, AManifestEffectReadsTheFramesItsKernelDeclares)
{
	// GripInspect in mode 3 subtracts its second texture from its first.
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	record.slangSource += "\n/* FxGripShader { frames: [ { key: 'second', offset: -1, offsetParameter: 'count' } ] } */\n";
	EffectManifest base;
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kernelframes";
	base.identity.uuid = "99999999-9999-4999-8999-999999999999";
	base.identity.name = "Kernel Frames";

	EffectManifest generator = base;
	generator.identity.kind = EffectKind::Generator;
	EXPECT_EQ(KernelEffectFactoryFor<KernelEffect>(generator, {record}).error().code(), ErrorCode::InvalidManifest);
	EffectManifest both = base;
	both.identity.extraContexts = {EffectKind::Generator};
	EXPECT_EQ(KernelEffectFactoryFor<KernelEffect>(both, {record}).error().code(), ErrorCode::InvalidManifest);

	auto factory = std::make_unique<KernelEffectFactoryFor<KernelEffect>>(base, std::vector<KernelRecord>{record});
	ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	EXPECT_EQ(host.descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		const auto ramp = makeRampImage(16, 16, BitDepth::Float);
		instance->setInput("Source", ramp);
		instance->setInputAt("Source", 3, std::make_shared<ImageBuffer>(ramp->desc()));
		instance->setParam("MODE", {3});
		instance->setParam("count", {2});
		std::map<std::string, std::vector<FrameRange>> frames;
		ASSERT_EQ(instance->framesNeeded(5, frames), kOfxStatOK);
		EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{5, 5}, {3, 3}}));
		const auto red = [&](Time time) {
			RenderRequest request;
			request.time = time;
			const RenderResult result = instance->render(request);
			EXPECT_TRUE(result.ok());
			return readComponent(result.image.view().pixel(6, 4), BitDepth::Float, 0);
		};
		const float source = readComponent(ramp->view().pixel(6, 4), BitDepth::Float, 0);
		ASSERT_GT(source, 0.0f);
		EXPECT_NEAR(red(5), source, 1e-5) << "frame 3 is empty";
		EXPECT_NEAR(red(6), 0, 1e-5) << "frame 4 is the same image";
	}
	host.unload();
	PluginRegistry::instance().clear();
}

namespace {

/*! Computes the fill of mode 8 from the gain. */
class FillEffect final : public KernelEffect {
public:
	void onKernelValues(const KernelProgram& kernel, const RenderSnapshot& snapshot, KernelValueMap& values) override
	{
		setKernelValue(values, kernel.metadata, "FILL", Value(snapshot.number(2) / 4));
		setKernelValue(values, kernel.metadata, "MODE", Value(8));
	}
};

}  // namespace

TEST(KernelValues, AManifestEffectComputesValuesForItsKernel)
{
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	record.slangSource = "/* FxGripShader { parameters: [ { id: 2, type: 'float', name: 'Gain', key: 'gain', default: 1 } ], "
	                     "values: [ { key: 'FILL', type: 'float', constant: true, allowContinuousConstant: true }, { key: 'MODE', type: 'integer', constant: true } ] } */";
	EffectManifest base;
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kernelvalues";
	base.identity.uuid = "77777777-7777-4777-8777-777777777777";
	base.identity.name = "Kernel Values";
	auto factory = std::make_unique<KernelEffectFactoryFor<FillEffect>>(base, std::vector<KernelRecord>{record});
	ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
	EXPECT_EQ(factory->manifest().parameters.size(), 1u);
	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(16, 16, BitDepth::Float));
		instance->setParam("gain", {2});
		const RenderResult result = instance->render({});
		ASSERT_TRUE(result.ok());
		EXPECT_FLOAT_EQ(readComponent(result.image.view().pixel(3, 3), BitDepth::Float, 0), 0.5f);
	}
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(KernelGeometry, AManifestEffectAnswersTheRegionsOfItsPlacements)
{
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	const std::string center = R"(name: "Center", key: "center")";
	record.slangSource.replace(record.slangSource.find(center), center.size(), center + ", x: 0.5, y: 0.25");
	record.slangSource += "\n/* FxGripShader { placements: [ { image: 'mask', position: 'center' } ] } */\n";
	EffectManifest base;
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kernelgeometry";
	base.identity.uuid = "88888888-8888-4888-8888-888888888888";
	base.identity.name = "Kernel Geometry";
	base.identity.extraContexts = {EffectKind::General};
	auto factory = std::make_unique<KernelEffectFactoryFor<KernelEffect>>(base, std::vector<KernelRecord>{record});
	ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	{
		Project project;
		project.width = 16;
		project.height = 16;
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextGeneral, project);
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(16, 16, BitDepth::Float));
		instance->setInput("mask", makeRampImage(8, 8, BitDepth::Float));
		auto* effect = static_cast<Effect*>(static_cast<ImageEffect*>(instance->props().getPointer(kOfxPropInstanceData)));
		ParameterService& parameters = effect->services().parameters();
		const ParameterId id = parameters.idForKey("center");
		ASSERT_NE(parameters.spec(id), nullptr);
		EXPECT_EQ(parameters.defaultValue(*parameters.spec(id)), Value(Point2D{8, 4}));
		Value value;
		ASSERT_TRUE(parameters.getCurrent(id, value).ok());
		EXPECT_EQ(value, Value(Point2D{8, 4}));

		RectD region;
		ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{0, 0, 16, 16}));
		instance->setParam("center", {16, 2});
		ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{0, -2, 20, 16}));

		minihost::PropSet in;
		in.setDouble(kOfxPropTime, 0.0);
		in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
		in.setDoubles(kOfxImageEffectPropRegionOfInterest, {0, 0, 16, 16});
		minihost::PropSet out;
		EXPECT_EQ(instance->send(kOfxImageEffectActionGetRegionsOfInterest, in, out), kOfxStatOK);
		EXPECT_EQ(out.getDoubles("OfxImageClipPropRoI_mask"), (std::vector<double>{0, 1, 5, 8}));
	}
	host.unload();
	PluginRegistry::instance().clear();
}
