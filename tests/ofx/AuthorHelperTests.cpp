// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The short forms the native layer gives an effect's author.
#include <gtest/gtest.h>

#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>
#include <ofxgrip/ofx/effect/ClipInstance.hpp>
#include <ofxgrip/ofx/effect/FramePixels.hpp>
#include <ofxgrip/ofx/effect/InstanceValue.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>
#include <ofxgrip/ofx/features/Versioning.hpp>

#include "FeatureRig.hpp"
#include "PixelRig.hpp"

#include "../../src/ofx/effect/InstanceActions.hpp"

#include <cstdint>
#include <map>
#include <string>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using namespace ofxgrip::testing;

namespace {

/*! Swaps red and blue, and writes the column to green. */
class Swapper final : public FilterEffect {
protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Swapper"; }
	void declare(ContextDescriptor&) override {}
	Error filter(RenderFrame& frame, const InputImage& source) override
	{
		return forEachPixel(frame, source, [](PixelF pixel, int x, int) { return PixelF{pixel.b, static_cast<float>(x), pixel.r, pixel.a}; });
	}
};

/*! Moves the picture half a pixel to the right. */
class HalfPixel final : public FilterEffect {
protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Half Pixel";
		effect.metalRender = renderStageRunsOn(GpuApi::Metal);
		effect.openCLRender = renderStageRunsOn(GpuApi::OpenCL);
		effect.cudaRender = renderStageRunsOn(GpuApi::Cuda);
	}
	void declare(ContextDescriptor&) override {}
	Error filter(RenderFrame& frame, const InputImage& source) override
	{
		ResampleStage stage;
		stage.image = stageImage(&source);
		stage.sourceFromDestination = Transform2D::translation({-0.5, 0});
		stage.filter = ResampleFilter::Bilinear;
		return runRenderStage(frame, std::move(stage));
	}
};

/*! A parameter whose change runs a function, where the host allows a write. */
class Press final : public Component {
public:
	explicit Press(std::function<void(ImageEffect&)> work) : work_(std::move(work)) {}
	void describe(ContextDescriptor& context) override { context.params().addPushButton("press"); }
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override
	{
		if (change.name == "press") {
			work_(effect);
		}
		return Error::none();
	}

private:
	std::function<void(ImageEffect&)> work_;
};

struct Count {
	std::uint32_t value{7};
	void write(ByteWriter& out) const { out.u32(value); }
	bool read(ByteReader& in) { return in.u32(value); }
};

std::map<std::string, Bytes> savedBy(unsigned schema)
{
	return {{std::string(Versioning::kPersistenceKey), Versioning::encode(StoredVersion{schema, Version{1, 0, 0}})}};
}

}  // namespace

TEST(FramePixels, AFunctionDrawsEachPixel)
{
	EffectRig<Swapper> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
	const RenderResult result = instance.render({});
	expectPixel(result, 0, 0, {0.75f, 0, 0.25f, 1});
	expectPixel(result, kWidth - 1, kHeight - 1, {0.75f, static_cast<float>(kWidth - 1), 0.25f, 1});
}

TEST(RenderStage, StraightColorIsResampledByItsAlpha)
{
	EffectRig<HalfPixel> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	// Red beside a green that nobody sees.
	const PixelFunction half = [](int x, int) { return x < 6 ? Pixel{1, 0, 0, 1} : Pixel{0, 1, 0, 0}; };
	instance.setInput("Source", paint(half, Components::RGBA, {0, 0, kWidth, kHeight}, Premultiplication::Unpremultiplied));
	onEveryApi(instance, [](const RenderResult& r) {
		expectPixel(r, 3, 2, {1, 0, 0, 1}, 1e-5f);
		expectPixel(r, 6, 2, {1, 0, 0, 0.5f}, 1e-5f);
	});
	// Premultiplied color keeps the plain mean.
	instance.setInput("Source", paint([](int x, int) { return x < 6 ? Pixel{1, 0, 0, 1} : Pixel{}; }));
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 6, 2, {0.5f, 0, 0, 0.5f}, 1e-5f); });
}

TEST(ParamSetDescriptor, APercentIsAPartOfOne)
{
	NativeRig rig([](ContextDescriptor& context) { context.params().addPercent("amount").defaultValue(0.4); });
	auto& props = rig.instance->param("amount")->props();
	EXPECT_EQ(rig.value("amount"), 0.4);
	EXPECT_EQ(props.getString(kOfxParamPropDoubleType), kOfxParamDoubleTypeScale);
	EXPECT_EQ(props.getDouble(kOfxParamPropMin, 9), 0);
	EXPECT_EQ(props.getDouble(kOfxParamPropMax, 9), 1);
	EXPECT_EQ(props.getDouble(kOfxParamPropDisplayMax, 9), 1);
}

TEST(VersioningValues, AnOlderProjectGetsTheValueANewParameterHadBeforeItCame)
{
	NativeRig rig([](ContextDescriptor& context) {
		context.params().addBoolean("scales").defaultValue(true);
		context.params().addString("mode").defaultValue("new");
		context.add<Versioning>(StoredVersion{2, Version{2, 0, 0}}, std::vector<SchemaRenames>{{.fromSchemaVersion = 1, .values = {{"scales", Value(false)}, {"mode", Value("old")}, {"ghost", Value(1.0)}}}});
	});
	EXPECT_EQ(rig.value("scales"), 1);
	rig.openWith(savedBy(1));
	EXPECT_EQ(rig.value("scales"), 0);
	EXPECT_EQ(stringValue(*rig.instance, "mode"), "old");
	rig.openWith(savedBy(2));
	EXPECT_EQ(rig.value("scales"), 1);
	EXPECT_EQ(stringValue(*rig.instance, "mode"), "new");
}

TEST(SceneCaptureFeature, LightsWithoutACamera)
{
	NativeRig rig([](ContextDescriptor& context) { context.add<SceneCapture>(SceneCaptureOptions{.camera = false, .lights = 1}); });
	EXPECT_EQ(rig.instance->param("cameraPosition"), nullptr);
	EXPECT_NE(rig.instance->param("light1Kind"), nullptr);
	EXPECT_EQ(rig.instance->param("light2Kind"), nullptr);
	RenderSnapshotBuilder builder;
	InstanceActions::addToSnapshot(rig.effect(), builder);
	EXPECT_TRUE(sceneFrom(builder.build()).has_value());
}

TEST(MaskMixOptions, TheMixHasItsOwnLabelAndDefault)
{
	NativeRig rig([](ContextDescriptor& context) { context.add<MaskMix>(MaskMixOptions{.mixLabel = "Blend with Original", .mixDefault = 0.25}); });
	EXPECT_EQ(rig.value("mix"), 0.25);
	EXPECT_EQ(rig.instance->param("mix")->props().getString(kOfxPropLabel), "Blend with Original");
}

TEST(ClipInstance, GivesAnImageOutsideARender)
{
	NativeRig rig([](ContextDescriptor&) {});
	rig.instance->setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
	const ClipInstance source(rig.effect().host(), "Source");
	HostFrame frame;
	ASSERT_TRUE(source.image(3, frame).ok());
	const HostFrame copy = frame;
	frame = {};
	EXPECT_EQ(copy.time, 3);
	EXPECT_EQ(readPixel(copy.view, 1, 1), (PixelF{0.25f, 0.5f, 0.75f, 1}));
	EXPECT_EQ(ClipInstance(rig.effect().host(), "Missing").image(0, frame).code(), ErrorCode::NotFound);
}

TEST(InstanceValue, TheProjectKeepsATypedValue)
{
	const InstanceValue<Count> count{"count"};
	Error stored = Error::cancelled();
	NativeRig rig([&](ContextDescriptor& context) { context.add<Press>([&](ImageEffect& effect) { stored = count.set(effect.host(), Count{12}); }); });
	EXPECT_EQ(count.get(rig.effect().host()).value, 7u);
	rig.instance->instanceChanged("press");
	ASSERT_TRUE(stored.ok()) << stored.describe();
	EXPECT_EQ(count.get(rig.effect().host()).value, 12u);
	const std::map<std::string, Bytes> project = rig.saved();
	rig.openWith(project);
	EXPECT_EQ(count.get(rig.effect().host()).value, 12u);
	rig.openWith({{"count", Bytes{1}}});
	EXPECT_EQ(count.get(rig.effect().host()).value, 7u);
}

TEST(PathParam, HoldsAPathAsText)
{
	const std::vector<Point2D> corners{{0, 0}, {10, 0}, {10, 10}};
	PathParam path;
	Error written = Error::cancelled();
	NativeRig rig([&](ContextDescriptor& context) {
		path = context.params().addPath("path").label("Path").defaultValue(PathData::fromLocations(corners, true));
		context.params().addPath("empty");
		context.add<Press>([&](ImageEffect& effect) { written = effect.params().set(path, PathData::fromLocations(std::vector<Point2D>{{1, 2}, {3, 4}}, false)); });
	});
	ofxgrip::ParamSet& params = rig.effect().params();
	EXPECT_TRUE(params.get(path).closed());
	EXPECT_EQ(params.get(path).vertices().size(), 3u);
	rig.instance->instanceChanged("press");
	ASSERT_TRUE(written.ok()) << written.describe();
	EXPECT_EQ(params.get(path).vertices().at(1).location, (Point2D{3, 4}));
	RenderSnapshotBuilder builder;
	params.readInto(builder, 0);
	const RenderSnapshot snapshot = builder.build();
	EXPECT_EQ(path.in(snapshot).vertices().size(), 2u);
	PathParam none;
	static_cast<ParamHandle&>(none) = params.handle("empty");
	EXPECT_TRUE(none.in(snapshot).empty());
	// A text that holds no path gives the fallback.
	rig.instance->param("path")->setStringValue("not a path");
	EXPECT_EQ(params.get(path).vertices().size(), 0u);
}
