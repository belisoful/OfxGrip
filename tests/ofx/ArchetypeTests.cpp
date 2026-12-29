// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The native archetypes and the blocks they bring, on CPU, Metal, and OpenCL frames of the mini host.
#include <ofxgrip/ofx/archetypes/GeneratorEffect.hpp>
#include <ofxgrip/ofx/archetypes/RetimerEffect.hpp>
#include <ofxgrip/ofx/archetypes/TransformEffect.hpp>
#include <ofxgrip/ofx/archetypes/TransitionEffect.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>
#include <ofxgrip/ofx/components/Shutter.hpp>
#include <ofxgrip/ofx/components/TransformParameters.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include "PixelRig.hpp"

#include <atomic>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using namespace ofxgrip::testing;

namespace {

using Names = std::vector<std::string>;

void runOnGpus(EffectDescriptor& effect, const char* label)
{
	effect.label = label;
	effect.metalRender = true;
	effect.openCLRender = true;
	effect.cudaRender = true;
}

struct IdentityAnswer {
	bool same{false};
	std::string clip;
	Time time{0};
	bool operator==(const IdentityAnswer&) const = default;
};

IdentityAnswer identityOf(Instance& instance, Time time = 0)
{
	IdentityAnswer answer;
	answer.same = instance.isIdentity(time, {1, 1}, {0, 0, 4, 4}, answer.clip, answer.time);
	return answer;
}

// ---- the effects ------------------------------------------------------------------------------

class Doubler final : public FilterEffect {
public:
	static inline std::atomic<int> renders{0};

protected:
	void configure(EffectDescriptor& effect) override { runOnGpus(effect, "Doubler"); }
	void declare(ContextDescriptor& context) override { context.add<MaskMix>(); }
	Error filter(RenderFrame& frame, const InputImage& source) override
	{
		++renders;
		PixelStage stage;
		stage.operation = PixelOperation::Premultiply;
		stage.image = stageImage(&source);
		stage.destination = stageOutput(frame);
		stage.window = frame.args.renderWindow;
		return runRenderStage(frame, std::move(stage));
	}
};

class Plain final : public GeneratorEffect {
public:
	RectD size(const RenderSnapshot& snapshot) const { return extent().region(snapshot); }

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Plain"; }
	void declare(ContextDescriptor& context) override { color_ = context.params().addRGBA("color").label("Color").defaultValue({1, 0.5, 0, 1}); }
	Error render(RenderFrame& frame) override
	{
		const RGBA c = color_.in(frame.snapshot);
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					const std::array<double, 4> values{c.r, c.g, c.b, c.a};
					for (std::size_t i = 0; i < 4; ++i) {
						writeComponent(frame.output.pixel(x, y), frame.output.desc.depth, i, static_cast<float>(values[i]));
					}
				}
			}
		});
	}

private:
	RGBAParam color_;
};

class Dissolve final : public TransitionEffect {
protected:
	void configure(EffectDescriptor& effect) override { runOnGpus(effect, "Dissolve"); }
};

class FrameBlend final : public RetimerEffect {
protected:
	void configure(EffectDescriptor& effect) override { runOnGpus(effect, "Frame Blend"); }
};

/*! Finds its own time, in the Filter context. */
class Slower final : public RetimerEffect {
protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Slower";
		effect.contexts = {EffectKind::Filter};
	}
	void declare(ContextDescriptor& context) override { speed_ = context.params().addDouble("speed").defaultValue(0.5); }
	Time sourceTime(const RenderSnapshot& snapshot) const override { return snapshot.info().time * speed_.in(snapshot, 1); }

private:
	DoubleParam speed_;
};

class Mover final : public TransformEffect {
public:
	Transform2D transform(const RenderSnapshot& snapshot) const override { return parameters_->matrix(snapshot); }

protected:
	void configure(EffectDescriptor& effect) override
	{
		runOnGpus(effect, "Mover");
		effect.overlay = true;
	}
	void declare(ContextDescriptor& context) override
	{
		parameters_ = &context.add<TransformParameters>();
		declareFilter(context);
	}

private:
	TransformParameters* parameters_{nullptr};
};

class Blurred final : public ImageEffect {
public:
	const Shutter& shutter() const { return *shutter_; }
	void describe(EffectDescriptor& effect) override { effect.label = "Blurred"; }
	void describeInContext(ContextDescriptor& context) override { shutter_ = &context.add<Shutter>(ShutterOptions{.clips = {"Source", "Absent"}}); }
	Error render(RenderFrame&) override { return Error::none(); }

private:
	Shutter* shutter_{nullptr};
};

/*! The red channel holds the column and the green channel the row. */
Pixel place(int x, int y)
{
	return {static_cast<float>(x) / 16.0f, static_cast<float>(y) / 16.0f, 1, 1};
}

}  // namespace

// ---- FilterEffect -----------------------------------------------------------------------------

TEST(FilterEffect, RendersInBothContexts)
{
	EffectRig<Doubler> rig;
	for (const char* context : {kOfxImageEffectContextFilter, kOfxImageEffectContextGeneral}) {
		Instance& instance = rig.open(context);
		EXPECT_EQ(rig.effect().clips().front().name, "Source");
		EXPECT_FALSE(rig.effect().clips().front().optional);
		instance.setInput("Source", flat({0.5f, 1, 0.25f, 0.5f}));
		onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.25f, 0.5f, 0.125f, 0.5f}, 1e-5f); });
	}
}

TEST(FilterEffect, WithoutASourceTheFrameIsTransparent)
{
	EffectRig<Doubler> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGeneral);
	Doubler::renders = 0;
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0, 0, 0, 0}); });
	EXPECT_EQ(Doubler::renders, 0);
}

TEST(FilterEffect, AnOpenGLRenderNeedsTheEffectsOwn)
{
	EffectRig<Doubler> rig;
	EXPECT_NE(rig.open(kOfxImageEffectContextFilter).renderInOpenGL({}), kOfxStatOK);
}

// ---- GeneratorEffect --------------------------------------------------------------------------

TEST(GeneratorEffect, FillsTheProjectUntilTheUserPicksARectangle)
{
	EffectRig<Plain> rig;
	for (const char* context : {kOfxImageEffectContextGenerator, kOfxImageEffectContextGeneral}) {
		Instance& instance = rig.open(context);
		EXPECT_EQ(instance.paramNames(), (Names{"extent", "extentLowerLeft", "extentUpperRight", "color", kInstanceStateParameterKey}));
		const auto enabled = [&instance](const char* name) { return instance.param(name)->props().getInt(kOfxParamPropEnabled, 1) != 0; };
		RectD region;
		ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{0, 0, kWidth, kHeight}));
		EXPECT_FALSE(enabled("extentLowerLeft"));

		instance.setParam("extent", {1});
		ASSERT_EQ(instance.instanceChanged("extent"), kOfxStatOK);
		EXPECT_TRUE(enabled("extentLowerLeft"));
		EXPECT_TRUE(enabled("extentUpperRight"));
		ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{0, 0, kWidth, kHeight})) << "the rectangle starts as the project";
		instance.setParam("extentLowerLeft", {8, 5});
		instance.setParam("extentUpperRight", {2, 1});
		ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{2, 1, 8, 5}));
		EXPECT_EQ(rig.effect().size(rig.effect().snapshotAt({})), region);
		expectPixel(instance.render({}), 3, 2, {1, 0.5f, 0, 1});
	}
}

// ---- TransitionEffect -------------------------------------------------------------------------

TEST(TransitionEffect, DissolvesBetweenTheTwoClips)
{
	EffectRig<Dissolve> rig;
	Instance& instance = rig.open(kOfxImageEffectContextTransition);
	instance.setInput("SourceFrom", flat({1, 0, 0, 1}));
	instance.setInput("SourceTo", flat({0, 1, 0, 1}));
	instance.setParam("Transition", {0});
	EXPECT_EQ(identityOf(instance, 3), (IdentityAnswer{true, "SourceFrom", 3}));
	instance.setParam("Transition", {1});
	EXPECT_EQ(identityOf(instance, 3), (IdentityAnswer{true, "SourceTo", 3}));
	instance.setParam("Transition", {0.25});
	EXPECT_FALSE(identityOf(instance).same);
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.75f, 0.25f, 0, 1}, 1e-5f); });
	instance.disconnect("SourceTo");
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.75f, 0, 0, 0.75f}, 1e-5f); });
}

// ---- RetimerEffect ----------------------------------------------------------------------------

TEST(RetimerEffect, BlendsTheFramesAroundTheSourceTime)
{
	EffectRig<FrameBlend> rig;
	Instance& instance = rig.open(kOfxImageEffectContextRetimer);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setInputAt("Source", 4, flat({1, 0, 0, 1}));
	instance.setInputAt("Source", 5, flat({0, 1, 0, 1}));
	instance.setParam("SourceTime", {4.25});
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance.framesNeeded(0, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{4, 5}}));
	EXPECT_FALSE(identityOf(instance).same);
	expectPixel(instance.render({}), 2, 2, {0.75f, 0.25f, 0, 1});

	for (const double time : {5.0, 5 - 1e-9, 5 + 1e-9}) {
		instance.setParam("SourceTime", {time});
		EXPECT_EQ(identityOf(instance, 1), (IdentityAnswer{true, "Source", 5}));
	}
	frames.clear();
	ASSERT_EQ(instance.framesNeeded(0, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{5, 5}}));

	instance.setParam("SourceTime", {4.25});
	instance.disconnect("Source");
	expectPixel(instance.render({}), 2, 2, {0, 0, 0, 0});
}

TEST(RetimerEffect, AnEffectMayFindTheTimeItself)
{
	EffectRig<Slower> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setInputAt("Source", 1, flat({1, 0, 0, 1}));
	instance.setInputAt("Source", 2, flat({0, 1, 0, 1}));
	EXPECT_EQ(identityOf(instance, 4), (IdentityAnswer{true, "Source", 2}));
	RenderRequest request;
	request.time = 3;
	expectPixel(instance.render(request), 2, 2, {0.5f, 0.5f, 0, 1});
}

// ---- TransformEffect --------------------------------------------------------------------------

TEST(TransformEffect, MovesTheImageAndItsRegion)
{
	EffectRig<Mover> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", paint(place));
	EXPECT_EQ(identityOf(instance), (IdentityAnswer{true, "Source", 0}));
	instance.setParam("translate", {3, 1});
	EXPECT_FALSE(identityOf(instance).same);
	onEveryApi(instance, [](const RenderResult& r) {
		expectPixel(r, 5, 3, place(2, 2), 1e-5f);
		expectPixel(r, 2, 3, {0, 0, 0, 0});
		expectPixel(r, 5, 0, {0, 0, 0, 0});
	});
	RectD region;
	ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{1, -1, 17, 9}));  // two pixels wider for the cubic filter
	RegionArgs args;
	args.regionOfInterest = {4, 2, 6, 4};
	EXPECT_EQ(rig.effect().regionsOfInterest(args, rig.effect().snapshotAt({})), (ClipRegions{{"Source", {-1, -1, 5, 5}}}));
	instance.setParam("filter", {1});
	EXPECT_EQ(rig.effect().regionsOfInterest(args, rig.effect().snapshotAt({})), (ClipRegions{{"Source", {0, 0, 4, 4}}}));
}

TEST(TransformEffect, TurnsAroundTheCenter)
{
	EffectRig<Mover> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", paint(place));
	instance.setParam("rotate", {180});
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 1, 1, place(kWidth - 2, kHeight - 2), 1e-5f); });
	instance.setParam("rotate", {0});
	instance.setParam("scale", {2, 7});
	onEveryApi(instance, [](const RenderResult& r) {
		// Uniform: the second number is not used. The center is a corner of four pixels.
		expectPixel(r, 6, 3, {(6.0f - 0.25f) / 16.0f, (3.0f - 0.25f) / 16.0f, 1, 1}, 1e-5f);
	});
	instance.setParam("uniformScale", {0});
	const Transform2D matrix = rig.effect().transform(rig.effect().snapshotAt({}));
	EXPECT_EQ(matrix, Transform2D::scaling({2, 7}).about({6, 3}));
}

TEST(TransformEffect, TheRenderScaleScalesTheMove)
{
	EffectRig<Mover> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", paint(place, Components::RGBA, {0, 0, kWidth / 2, kHeight / 2}));
	instance.setParam("translate", {4, 0});
	RenderRequest request;
	request.renderScale = {0.5, 0.5};
	request.window = {0, 0, kWidth / 2, kHeight / 2};
	expectPixel(instance.render(request), 3, 1, place(1, 1), 1e-5f);
}

TEST(TransformEffect, AnImageScaledToNothingIsTransparent)
{
	EffectRig<Mover> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", paint(place));
	instance.setParam("scale", {0, 0});
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 6, 3, {0, 0, 0, 0}); });
	RegionArgs args;
	args.regionOfInterest = {4, 2, 6, 4};
	EXPECT_EQ(rig.effect().regionsOfInterest(args, rig.effect().snapshotAt({})), (ClipRegions{{"Source", {0, 0, kWidth, kHeight}}}));
}

TEST(TransformEffect, TheOverlayMovesTheCenter)
{
	EffectRig<Mover> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	ASSERT_TRUE(instance.hasOverlay());
	ASSERT_EQ(instance.overlayPenDown({6, 3}), kOfxStatOK);
	ASSERT_EQ(instance.overlayPenMotion({8, 4}), kOfxStatOK);
	ASSERT_EQ(instance.overlayPenUp({8, 4}), kOfxStatOK);
	EXPECT_EQ(numericValue(instance, "center"), (std::vector<double>{8, 4}));
}

// ---- Shutter ----------------------------------------------------------------------------------

TEST(Shutter, OpensAroundTheFrame)
{
	EffectRig<Blurred> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_EQ(instance.paramNames(), (Names{"shutter", "shutterPhase", "shutterOffset", "shutterSamples", kInstanceStateParameterKey}));
	const auto interval = [&rig] { return rig.effect().shutter().interval(rig.effect().snapshotAt({}), 10); };
	EXPECT_EQ(interval(), (FrameRange{9.75, 10.25}));
	instance.setParam("shutter", {1});
	instance.setParam("shutterPhase", {1});
	EXPECT_EQ(interval(), (FrameRange{10, 11}));
	instance.setParam("shutterPhase", {2});
	EXPECT_EQ(interval(), (FrameRange{9, 10}));
	EXPECT_EQ(instance.param("shutterOffset")->props().getInt(kOfxParamPropEnabled, 1), 0);
	instance.setParam("shutterPhase", {3});
	instance.instanceChanged("shutterPhase");
	EXPECT_EQ(instance.param("shutterOffset")->props().getInt(kOfxParamPropEnabled, 1), 1);
	instance.setParam("shutterOffset", {2});
	EXPECT_EQ(interval(), (FrameRange{12, 13}));
}

TEST(Shutter, TheTimesSplitTheIntervalEvenly)
{
	EffectRig<Blurred> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	const auto times = [&rig] { return rig.effect().shutter().times(rig.effect().snapshotAt({}), 4); };
	EXPECT_EQ(times().size(), 8u);
	instance.setParam("shutter", {2});
	instance.setParam("shutterSamples", {4});
	EXPECT_EQ(times(), (std::vector<Time>{3.25, 3.75, 4.25, 4.75}));
	instance.setParam("shutter", {0});
	EXPECT_EQ(times(), std::vector<Time>{4});
}

TEST(Shutter, TheClipsAreReadWhileItIsOpen)
{
	EffectRig<Blurred> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	EXPECT_TRUE(rig.effect().clips().front().temporalAccess);
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance.framesNeeded(4, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{3, 5}}));
}
