// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The native archetypes that render through a kernel, a model, or a scene.
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/ofx/archetypes/InferenceImageEffect.hpp>
#include <ofxgrip/ofx/archetypes/KernelImageEffect.hpp>
#include <ofxgrip/ofx/archetypes/SpaceImageEffect.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>

#include "PixelRig.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using namespace ofxgrip::testing;

OFXGRIP_DECLARE_KERNEL(GripInspect);

namespace {

using Names = std::vector<std::string>;

// ---- a kernel -----------------------------------------------------------------------------------

/*! `GripInspect` with a control for each kind of record. */
KernelRecord inspectRecord()
{
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	const auto replace = [&](const std::string& from, const std::string& to) {
		const std::size_t at = record.slangSource.find(from);
		if (at == std::string::npos) {
			throw OfxGripException(Error::make(ErrorCode::NotFound, "The kernel's metadata changed").with("text", from));
		}
		record.slangSource.replace(at, from.size(), to);
	};
	replace(R"({ id: 2, type: "float", name: "Gain", key: "gain", default: 1 })",
	        R"({ id: 20, type: "group", name: "More Options", flags: "collapsed", parameters: [ { id: 2, type: "float", name: "Gain", key: "gain", default: 1, range: [0, 4], slidermax: 2, increment: 0.5, digits: 3, hint: "The gain", flags: ["hidden", "-disabled"] } ] })");
	replace(R"({ id: 5, type: "integer", name: "Count", key: "count" })", R"({ id: 5, type: "menu", name: "Count", key: "count", options: ["None", { key: "one", label: "One" }, "Two"], default: 1 })");
	replace(R"(type: "gradient", name: "Ramp", key: "ramp")", R"(type: "curves", name: "Ramp", key: "ramp", curves: [ { key: "luma", label: "Luma" }, { key: "hue", role: "shift", domain: "circular" } ])");
	return record;
}

const KernelPrograms& inspectPrograms()
{
	static const KernelPrograms programs({inspectRecord()});
	return programs;
}

class Inspect final : public KernelImageEffect {
public:
	Inspect() : KernelImageEffect(inspectPrograms()) {}
	Names sources() const { return kernelSources(); }
	static inline GpuApi accelerator{GpuApi::None};
	static inline bool managed{false};

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Inspect";
		effect.colourManagement = managed;
	}
	void declare(ContextDescriptor& context) override { context.add<MaskMix>(); }
	GpuApi cpuAccelerator() const override { return accelerator; }
};

class Broken final : public KernelImageEffect {
public:
	Broken() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Broken"; }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms broken({KernelRecord{"Broken", "/* FxGripShader { parameters: [ { type: \"nothing\" } ] } */", {}}});
		return broken;
	}
};

/*! Runs `check` on the frame of each backend the effect renders on: the CPU and Metal. */
void onKernelApis(Instance& instance, const std::function<void(const RenderResult&)>& check)
{
	onEveryApi(instance, check);
}

// ---- a model ------------------------------------------------------------------------------------

/*! Doubles an image, or fills a frame with a level, or answers with a file. */
class Model final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return ready.load(); }
	std::string identifier() const override { return "model"; }
	Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		++runs;
		if (fails) {
			return Error::make(ErrorCode::Render, "The model failed");
		}
		if (!file.empty()) {
			result.outputs["video"] = InferenceItem(Value(file));
			return Error::none();
		}
		const auto image = request.inputs.find("image");
		const double strength = request.parameters.contains("strength") ? request.parameters.at("strength").toDouble(1) : 1;
		std::shared_ptr<ImageBuffer> out;
		if (image != request.inputs.end()) {
			const ImageView source = image->second.image->view();
			out = paint([&](int x, int y) {
				Pixel pixel{};
				for (std::size_t c = 0; c < 4; ++c) {
					pixel[c] = readComponent(source.pixel(x, y), source.desc.depth, c) * (c == 3 ? 1.0f : static_cast<float>(strength));
				}
				return pixel;
			});
		} else {
			const float level = static_cast<float>(request.inputs.at("level").value.toDouble(0));
			out = flat({level, level, level, 1});
		}
		result.outputs["image"] = InferenceItem(InferenceImage(std::move(out)));
		return Error::none();
	}
	std::atomic<bool> ready{true};
	std::atomic<bool> fails{false};
	std::atomic<int> runs{0};
	std::string file;
};

std::shared_ptr<Model> model;

class Strength final : public InferenceImageEffect {
public:
	std::map<std::string, Value> modelParameters(const RenderSnapshot& snapshot) const override { return {{"strength", Value(snapshot.number(strength_.id))}}; }

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Strength"; }
	void declare(ContextDescriptor& context) override
	{
		strength_ = context.params().addDouble("strength").defaultValue(2);
		context.add<MaskMix>();
	}
	Error created() override
	{
		pass().setBackend(model);
		return Error::none();
	}

private:
	DoubleParam strength_;
};

class Level final : public InferenceImageGenerator {
protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Level"; }
	void declare(ContextDescriptor& context) override { level_ = context.params().addDouble("level").defaultValue(0.25); }
	Error created() override
	{
		pass().setBackend(model);
		return Error::none();
	}
	std::map<std::string, InferenceItem> modelInputs(const RenderSnapshot& snapshot) const override { return {{"level", InferenceItem(Value(snapshot.number(level_.id)))}}; }

private:
	DoubleParam level_;
};

class Movie final : public InferenceSequenceEffect {
public:
	~Movie() override { cancel(); }
	static inline std::atomic<bool> draws{true};
	static inline std::atomic<int> failures{0};

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Movie"; }
	void declare(ContextDescriptor& context) override { start_ = context.params().addPushButton("start"); }
	Error created() override
	{
		setBackend(model);
		return Error::none();
	}
	Error changed(const InstanceChangedArgs& change) override
	{
		if (change.name == start_.name) {
			begin(change.time);
		}
		return Error::none();
	}
	void clipChanged(InferenceClipState state) override { failures += state == InferenceClipState::Failed ? 1 : 0; }
	Error renderClip(RenderFrame& frame, const std::filesystem::path&, const RectI& window) override
	{
		if (!draws) {
			return Error::make(ErrorCode::Render, "The file has no such frame");
		}
		return convertInferenceImage(flat({1, 0, 0, 1})->view(), frame.output, window);
	}

private:
	ButtonParam start_;
};

template <typename Condition>
bool waitFor(Condition condition)
{
	for (int i = 0; i < 2000 && !condition(); ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return condition();
}

// ---- a scene --------------------------------------------------------------------------------------

class Dot final : public SpaceImageEffect {
public:
	static inline bool drawsDot{false};

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Dot"; }
	Error particles(const RenderFrame&, const SceneSnapshot&, std::vector<ParticleSprite>& out) override
	{
		if (drawsDot) {
			ParticleSetup setup;
			setup.configuration.birthRate = 400;
			setup.configuration.lifeSpan = 5;
			setup.configuration.velocity = 0;
			setup.configuration.size = 1.5f;
			setup.configuration.color = {0, 1, 0, 1};
			stage().emitter().appendSpritesAt(setup, 1, Float4x4::translation({0, 0, 0.2f}), out);
		}
		return Error::none();
	}
};

class Painted final : public SpaceImageEffect {
protected:
	class Engine final : public SceneEngine {
	public:
		std::string name() const override { return "Painted"; }
		Error render(const SceneRenderRequest& request) override
		{
			return request.destination.copyFrom(flat({0, 0, 1, 1})->view()).ok() ? Error::none() : Error::make(ErrorCode::Render, "No copy");
		}
	};
	void configure(EffectDescriptor& effect) override { effect.label = "Painted"; }
	std::unique_ptr<SceneEngine> makeEngine() const override { return std::make_unique<Engine>(); }
	bool hasEngine() const override { return true; }
};

}  // namespace

// ---- KernelImageEffect ----------------------------------------------------------------------------

TEST(KernelImageEffect, DeclaresWhatTheKernelStates)
{
	EffectRig<Inspect> rig;
	const minihost::ParamSet& params = *rig.host.contextParams(kOfxImageEffectContextFilter);
	const PropSet& gain = params.find("gain")->props();
	EXPECT_EQ(gain.getString(kOfxParamPropParent), "More_Options");
	EXPECT_EQ(gain.getString(kOfxPropLabel), "Gain");
	EXPECT_EQ(gain.getString(kOfxParamPropHint), "The gain");
	EXPECT_EQ(gain.getInt(kOfxParamPropSecret), 1);
	EXPECT_EQ(gain.getInt(kOfxParamPropEnabled, 1), 1);
	EXPECT_EQ(gain.getDouble(kOfxParamPropDefault), 1);
	EXPECT_EQ(gain.getDouble(kOfxParamPropMax), 4);
	EXPECT_EQ(gain.getDouble(kOfxParamPropDisplayMax), 2);
	EXPECT_EQ(gain.getDouble(kOfxParamPropIncrement), 0.5);
	EXPECT_EQ(gain.getInt(kOfxParamPropDigits), 3);
	EXPECT_EQ(params.find("More_Options")->props().getInt(kOfxParamPropGroupOpen, 1), 0);
	EXPECT_EQ(params.find("count")->props().getStrings(kOfxParamPropChoiceOption), (Names{"None", "One", "Two"}));
	EXPECT_EQ(params.find("mask"), nullptr);

	// The kernel's image is an optional clip. The mask of `MaskMix` is a clip of its own.
	EXPECT_EQ(rig.host.contextClips(kOfxImageEffectContextFilter), (Names{"Source", "mask", "Mask", "Output"}));
	EXPECT_EQ(rig.host.contextClipProps(kOfxImageEffectContextFilter, "mask")->getInt(kOfxImageClipPropOptional), 1);
	rig.open(kOfxImageEffectContextGeneral);
	EXPECT_EQ(rig.effect().sources(), Names{"Source"});
}

TEST(KernelImageEffect, TheRenderReadsTheParametersAndTheClips)
{
	EffectRig<Inspect> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
	instance.setInput("mask", flat({0.5f, 0.125f, 0, 1}));
	instance.setParam("radius", {3});
	instance.setParam("gain", {2});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {3, 2, 1, 1}, 1e-5f); });

	instance.setParam("center", {5, 7});
	instance.setParam("count", {2});
	instance.setParam("MODE", {4});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {5, 7, 0, 2}, 1e-5f); });

	instance.setParam("MODE", {7});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.25f, 0, 0, 1}, 1e-5f); });

	instance.setParam("MODE", {6});
	CurveSet curves;
	const std::array<Point2D, 2> points{Point2D{0, 0.6}, Point2D{1, 0.9}};
	const CurveData lifted(points, CurveRole::Remap, CurveDomain::Linear);
	curves.setCurve("luma", lifted);
	instance.setStringParam("ramp", curves.toText());
	const float ramp = static_cast<float>(lifted.evaluate(2.5 / kCurveTextureWidth));
	onKernelApis(instance, [&](const RenderResult& r) { expectPixel(r, 2, 2, {0.5f, 0.125f, ramp, 5}, 1e-5f); });
}

TEST(KernelImageEffect, ABlockLimitsTheKernel)
{
	EffectRig<Inspect> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setParam("radius", {3});
	instance.setParam("mix", {0.5});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {1.5f, 0.5f, 0.5f, 1}, 1e-5f); });
}

TEST(KernelImageEffect, AnAcceleratorRendersTheSameFrame)
{
	Inspect::accelerator = GpuApi::Vulkan;
	EffectRig<Inspect> rig(HostOptions::spec());
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	Inspect::accelerator = GpuApi::None;
	instance.setInput("Source", flat({0.25f, 0.5f, 0.75f, 1}));
	instance.setParam("MODE", {7});
	expectPixel(instance.render({}), 2, 2, {0.25f, 0, 0, 1}, 1e-5f);
}

TEST(KernelImageEffect, DeclaresTheGpusThatRunIt)
{
	for (const bool managed : {false, true}) {
		Inspect::managed = managed;
		EffectRig<Inspect> rig;
		const PropSet& descriptor = *rig.host.descriptorProps();
		const bool metal = inspectPrograms().loadOn(GpuApi::Metal, nullptr) && (!managed || kernelsConvertColorOn(GpuApi::Metal, nullptr));
		EXPECT_EQ(descriptor.getString(kOfxImageEffectPropMetalRenderSupported, "false"), metal ? "true" : "false");
		EXPECT_EQ(descriptor.getString(kOfxImageEffectPropOpenCLRenderSupported, "false"), "false");
	}
	Inspect::managed = false;
}

TEST(KernelImageEffect, AKernelThatDoesNotReadFailsTheDescription)
{
	PluginRegistry::instance().clear();
	const int index = registerEffect<Broken>({.identifier = "com.belisoful.ofxgrip.test.broken"});
	MiniHost host;
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index)), kOfxStatOK);
	EXPECT_NE(host.describe(), kOfxStatOK);
	host.unload();
	PluginRegistry::instance().clear();
}

// ---- the inference archetypes -----------------------------------------------------------------------

TEST(InferenceImageEffect, TheModelsImageIsKept)
{
	model = std::make_shared<Model>();
	EffectRig<Strength> rig;
	EXPECT_EQ(rig.host.descriptorProps()->getInt(kOfxImageEffectPropSupportsTiles, 1), 0);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.125f, 0.25f, 0.5f, 1}));
	expectPixel(instance.render({}), 2, 2, {0.25f, 0.5f, 1, 1});
	expectPixel(instance.render({}), 2, 2, {0.25f, 0.5f, 1, 1});
	EXPECT_EQ(model->runs, 1);
	instance.setParam("strength", {4});
	expectPixel(instance.render({}), 2, 2, {0.5f, 1, 2, 1});
	EXPECT_EQ(model->runs, 2);
	// The mix changes the output and not the model's image.
	instance.setParam("mix", {0.5});
	expectPixel(instance.render({}), 2, 2, {0.3125f, 0.625f, 1.25f, 1});
	EXPECT_EQ(model->runs, 2);
}

TEST(InferenceImageEffect, AModelThatIsNotReadyLeavesTheSource)
{
	model = std::make_shared<Model>();
	model->ready = false;
	EffectRig<Strength> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.125f, 0.25f, 0.5f, 1}));
	expectPixel(instance.render({}), 2, 2, {0.125f, 0.25f, 0.5f, 1});
	model->ready = true;
	model->fails = true;
	EXPECT_FALSE(instance.render({}).ok());
}

TEST(InferenceImageGenerator, TheInputsMakeTheImage)
{
	model = std::make_shared<Model>();
	EffectRig<Level> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGenerator);
	expectPixel(instance.render({}), 2, 2, {0.25f, 0.25f, 0.25f, 1});
	expectPixel(instance.render({}), 2, 2, {0.25f, 0.25f, 0.25f, 1});
	EXPECT_EQ(model->runs, 1);
	instance.setParam("level", {0.75});
	expectPixel(instance.render({}), 2, 2, {0.75f, 0.75f, 0.75f, 1});
	model->fails = true;
	instance.setParam("level", {0.5});
	expectPixel(instance.render({}), 2, 2, {0, 0, 0, 0});
	model->ready = false;
	expectPixel(instance.render({}), 2, 2, {0, 0, 0, 0});
}

TEST(InferenceSequenceEffect, ShowsTheFileOnceItIsMade)
{
	model = std::make_shared<Model>();
	model->file = "file:///tmp/a%20clip.mov";
	EffectRig<Movie> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 1, 0, 1}));
	expectPixel(instance.render({}), 2, 2, {0, 1, 0, 1});
	EXPECT_EQ(rig.effect().clip().state(), InferenceClipState::Idle);

	instance.instanceChanged("start");
	ASSERT_TRUE(waitFor([&] { return rig.effect().clip().state() == InferenceClipState::Ready; }));
	EXPECT_EQ(rig.effect().clip().path(), std::filesystem::path("/tmp/a clip.mov"));
	expectPixel(instance.render({}), 2, 2, {1, 0, 0, 1});
	Movie::draws = false;
	expectPixel(instance.render({}), 2, 2, {0, 1, 0, 1});
	Movie::draws = true;
	rig.effect().reset();
	expectPixel(instance.render({}), 2, 2, {0, 1, 0, 1});

	model->fails = true;
	Movie::failures = 0;
	instance.instanceChanged("start");
	ASSERT_TRUE(waitFor([&] { return rig.effect().clip().state() == InferenceClipState::Failed; }));
	EXPECT_EQ(rig.effect().clip().error().code(), ErrorCode::Render);
	// A second report of the same run would come at once.
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	EXPECT_EQ(Movie::failures, 1);
}

// ---- SpaceImageEffect --------------------------------------------------------------------------------

TEST(SpaceImageEffect, DrawsTheSourceAndTheParticles)
{
	EffectRig<Dot> rig;
	EXPECT_NE(rig.host.contextParams(kOfxImageEffectContextFilter)->find(sceneParameterKey("focalLength")), nullptr);
	EXPECT_NE(rig.host.contextParams(kOfxImageEffectContextFilter)->find(sceneParameterKey("kind", 1)), nullptr);
	Dot::drawsDot = false;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.5f, 0.25f, 0.125f, 1}));
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 6, 3, {0.5f, 0.25f, 0.125f, 1}, 1e-3f); });
	Dot::drawsDot = true;
	onKernelApis(instance, [](const RenderResult& r) {
		EXPECT_GT(readComponent(r.image.view().pixel(6, 3), BitDepth::Float, 1), 0.5f);
	});
	// The particles need no source.
	Instance& general = rig.open(kOfxImageEffectContextGeneral);
	onKernelApis(general, [](const RenderResult& r) { EXPECT_GT(readComponent(r.image.view().pixel(6, 3), BitDepth::Float, 1), 0.25f); });
	Dot::drawsDot = false;
}

TEST(SpaceImageEffect, AnEngineOfItsOwnDrawsCpuFrames)
{
	EffectRig<Painted> rig;
	EXPECT_EQ(rig.host.descriptorProps()->getString(kOfxImageEffectPropMetalRenderSupported, "false"), "false");
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	expectPixel(instance.render({}), 6, 3, {0, 0, 1, 1});
}
