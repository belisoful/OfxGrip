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

OFXGRIP_DECLARE_KERNEL(GripCurves);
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

/*! Writes the first curve to red and the second one to green. */
class CurveRows final : public KernelImageEffect {
public:
	CurveRows() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Curve Rows"; }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms made({kernelRecordFor(OFXGRIP_KERNEL(GripCurves))});
		return made;
	}
};

/*! `GripInspect` whose second texture is the source `count` frames earlier. Mode 3 subtracts it from
    the source. */
KernelRecord differenceRecord()
{
	KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
	record.slangSource += "\n/* FxGripShader { frames: [ { key: 'second', offset: -1, offsetParameter: 'count' } ] } */\n";
	return record;
}

template <typename Base>
class Difference final : public KernelImageEffect {
public:
	Difference() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Difference";
		effect.contexts = {Base::context};
	}
	void declare(ContextDescriptor& context) override { (void)context; }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels({differenceRecord()});
		return kernels;
	}
};
struct InFilter {
	static constexpr EffectKind context = EffectKind::Filter;
};
struct InGenerator {
	static constexpr EffectKind context = EffectKind::Generator;
};

/*! `GripInspect` that shows its mask at a point, and draws in a circle around another. */
class Placed final : public KernelImageEffect {
public:
	Placed() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Placed";
		effect.contexts = {EffectKind::Filter, EffectKind::General, EffectKind::Generator};
	}

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels = [] {
			KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
			const std::string center = R"(name: "Center", key: "center")";
			record.slangSource.replace(record.slangSource.find(center), center.size(), center + ", pixelUnits: true, x: 0.5, y: 0.25");
			record.slangSource += R"(
/* FxGripShader { parameters: [ { id: 30, type: "float", name: "Size", key: "size", default: 1 }, { id: 31, type: "float", name: "Reach", key: "reach" } ],
   placements: [ { image: "mask", position: "center", scale: "size" } ], drawAreas: [ { center: "center", radius: "reach" } ] } */
)";
			return KernelPrograms({record});
		}();
		return kernels;
	}
};

/*! `GripInspect` that computes its center, its mode, and how far back its second texture lies from the
    count. */
class Computed final : public KernelImageEffect {
public:
	Computed() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Computed"; }
	void computeValues(const KernelProgram& program, const RenderSnapshot& snapshot, KernelValueMap& values) const override
	{
		const int count = snapshot.integer(5);
		setKernelValue(values, program.metadata, "center", Value(Point2D{count * 2.0, count * 3.0}));
		setKernelValue(values, program.metadata, "MODE", Value(count > 8 ? 3 : 4));
		setKernelValue(values, program.metadata, "back", Value(count));
		setKernelValue(values, program.metadata, "invert", Value(true));
	}

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels = [] {
			KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
			record.slangSource = R"(/* FxGripShader { parameters: [ { id: 5, type: "integer", name: "Count", key: "count" }, { id: 4, type: "toggle", name: "Invert", key: "invert" } ],
				values: [ { key: "center", type: "point" }, { key: "MODE", type: "integer", constant: true }, { key: "back", type: "integer" } ],
				frames: [ { key: "second", offset: -1, offsetParameter: "back" } ], drawAreas: [ { center: "center", radius: "count" } ] } */)";
			return KernelPrograms({record});
		}();
		return kernels;
	}
};

/*! `GripInspect` whose ramp has two texels, and shows and takes edits by rules. */
class Ruled final : public KernelImageEffect {
public:
	Ruled() : KernelImageEffect(programs()) {}
	mutable int rampWidth{0};

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Ruled"; }
	void prepareDispatch(KernelDispatch& dispatch, const KernelProgram&) const override { rampWidth = dispatch.keyedImages.at(12).desc().bounds.width(); }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels = [] {
			KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
			const auto replace = [&record](const std::string& from, const std::string& to) { record.slangSource.replace(record.slangSource.find(from), from.size(), to); };
			replace(R"(key: "ramp")", R"(key: "ramp", gradientsamples: 2, enabledWhen: "invert")");
			replace(R"(key: "count")", R"(key: "count", visibleWhen: "invert")");
			return KernelPrograms({record});
		}();
		return kernels;
	}
};

/*! `GripInspect` that draws its mask itself, shows it at the center, and takes its size from it. */
class Drawn final : public KernelImageGenerator {
public:
	Drawn() : KernelImageGenerator(programs()) {}
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override
	{
		// The base has the project's extent in place of a source.
		grown = KernelImageGenerator::regionOfDefinition(args, snapshot);
		return RectD{2, 1, 10, 5};
	}
	static inline std::optional<RectD> grown;

protected:
	bool userPicksExtent() const override { return false; }
	void configure(EffectDescriptor& effect) override { effect.label = "Drawn"; }
	void computeImages(const KernelProgram& program, const RenderSnapshot& snapshot, KernelImageMap& images) const override
	{
		if (snapshot.integer(5) == 0) {
			return;
		}
		ImageDesc desc;
		desc.bounds = desc.regionOfDefinition = RectI{0, 0, 4, 4};
		desc.renderScale = {2, 2};
		desc.depth = BitDepth::UInt8;
		desc.components = Components::RGB;
		ImageBuffer painted(desc);
		for (int y = 0; y < 4; ++y) {
			for (int x = 0; x < 4; ++x) {
				writeComponent(painted.view().pixel(x, y), desc.depth, 0, x < 2 ? 1.0f : 0.0f);
				writeComponent(painted.view().pixel(x, y), desc.depth, 1, y < 2 ? 1.0f : 0.0f);
			}
		}
		EXPECT_TRUE(setKernelImage(images, program.metadata, "mask", painted));
		EXPECT_FALSE(setKernelImage(images, program.metadata, "ramp", painted)) << "a parameter's texture";
		EXPECT_FALSE(setKernelImage(images, program.metadata, "none", painted));
	}

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels = [] {
			KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
			const std::string mask = R"({ id: 13, type: "imageref", name: "Mask", key: "mask" },)";
			record.slangSource.erase(record.slangSource.find(mask), mask.size());
			record.slangSource += R"(
/* FxGripShader { values: [ { key: "mask", type: "imageref" } ], placements: [ { image: "mask", position: "center" } ] } */
)";
			return KernelPrograms({record});
		}();
		return kernels;
	}
};

/*! `GripInspect` as a generator. */
class Pattern final : public KernelImageGenerator {
public:
	Pattern() : KernelImageGenerator(inspectPrograms()) {}

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Pattern"; }
};

/*! `GripInspect` as a transition that gets the amount in place of the gain. */
class Passage final : public KernelTransitionEffect {
public:
	Passage() : KernelTransitionEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Passage"; }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels = [] {
			KernelRecord record = kernelRecordFor(OFXGRIP_KERNEL(GripInspect));
			const std::string gain = R"({ id: 2, type: "float", name: "Gain", key: "gain", default: 1 },)";
			record.slangSource.erase(record.slangSource.find(gain), gain.size());
			record.slangSource += R"(
/* FxGripShader { values: [ { key: "transition", type: "float" } ] } */)";
			for (KernelImplementation& implementation : record.implementations) {
				std::string& layout = implementation.layoutJson;
				for (std::size_t at = layout.find("\"gain\""); at != std::string::npos; at = layout.find("\"gain\"", at)) {
					layout.replace(at, 6, "\"transition\"");
				}
				if (implementation.api == GpuApi::OpenCL) {
					const std::string value = "grip.values.gain";
					implementation.source.replace(implementation.source.find(value), value.size(), "grip.values.transition");
				}
			}
			return KernelPrograms({record});
		}();
		return kernels;
	}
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
public:
	Painted() { stage().startSimulationAtSource(2); }
	static inline std::optional<double> simulationStart{};

protected:
	class Engine final : public SceneEngine {
	public:
		std::string name() const override { return "Painted"; }
		Error render(const SceneRenderRequest& request) override
		{
			simulationStart = request.simulationStart;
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

TEST(KernelImageEffect, EachCurveOfASetHasItsOwnRow)
{
	EffectRig<CurveRows> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0.75f, 1}));
	// At a quarter of the width the neutral curves are 0.25 and 0.5.
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.25f, 0.5f, 0.75f, 1}, 1e-4f); });
}

TEST(KernelImageGenerator, TheKernelDrawsTheSizeTheUserPicks)
{
	EffectRig<Pattern> rig;
	for (const char* context : {kOfxImageEffectContextGenerator, kOfxImageEffectContextGeneral}) {
		Instance& instance = rig.open(context);
		instance.setParam("MODE", {1});
		onKernelApis(instance, [](const RenderResult& r) {
			EXPECT_EQ(r.image.desc().bounds, (RectI{0, 0, kWidth, kHeight}));
			expectPixel(r, 3, 2, {3.5f, 2.5f, 1, 1}, 1e-5f);
		});
		instance.setParam("extent", {1});
		instance.setParam("extentLowerLeft", {2, 1});
		instance.setParam("extentUpperRight", {8, 5});
		RectD region;
		EXPECT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
		EXPECT_EQ(region, (RectD{2, 1, 8, 5}));
	}
}

TEST(KernelImageGenerator, AKernelShowsAnImageTheEffectDraws)
{
	EffectRig<Drawn> rig;
	EXPECT_EQ(rig.host.contextParams(kOfxImageEffectContextGenerator)->find("extent"), nullptr);
	Instance& instance = rig.open(kOfxImageEffectContextGenerator);
	instance.setParam("MODE", {6});
	instance.setParam("center", {5, 3});
	RectD region;
	EXPECT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{2, 1, 10, 5}));
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 4, 2, {0, 0, 2.5f / 256, 5}, 1e-5f); });

	instance.setParam("count", {1});
	instance.setParam("center", {20, 3});
	EXPECT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(Drawn::grown, (RectD{0, 0, 21, kHeight})) << "the image is 2 wide at twice the resolution";
	instance.setParam("center", {5, 3});
	onKernelApis(instance, [](const RenderResult& r) {
		// Each pixel is the middle of four texels of one value. The sampler holds the edge outside.
		expectPixel(r, 4, 2, {1, 1, 2.5f / 256, 5}, 1e-5f);
		expectPixel(r, 5, 2, {0, 1, 2.5f / 256, 5}, 1e-5f);
		expectPixel(r, 4, 3, {1, 0, 2.5f / 256, 5}, 1e-5f);
		expectPixel(r, 3, 2, {1, 1, 2.5f / 256, 5}, 1e-5f);
		expectPixel(r, 6, 3, {0, 0, 2.5f / 256, 5}, 1e-5f);
	});
}

TEST(KernelTransitionEffect, TheKernelReadsBothClipsAndTheAmount)
{
	EffectRig<Passage> rig;
	EXPECT_EQ(rig.host.contextParams(kOfxImageEffectContextTransition)->find("transition"), nullptr);
	Instance& instance = rig.open(kOfxImageEffectContextTransition);
	instance.setInput("SourceFrom", flat({0.75f, 0.5f, 0.25f, 1}));
	instance.setInput("SourceTo", flat({0.25f, 0.125f, 0, 0.5f}));
	instance.setParam("Transition", {0.375});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {8, 0.375f, 1, 1}, 1e-5f); });
	instance.setParam("MODE", {3});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.5f, 0.375f, 0.25f, 0.5f}, 1e-5f); });
}

TEST(KernelImageEffect, AKernelReadsTheFramesItDeclares)
{
	EffectRig<Difference<InFilter>> rig;
	EXPECT_EQ(rig.host.descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	EXPECT_EQ(rig.host.contextClipProps(kOfxImageEffectContextFilter, "Source")->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.75f, 0.5f, 0.25f, 1}));
	instance.setInputAt("Source", 2, flat({0.25f, 0.125f, 0, 0.5f}));
	instance.setParam("MODE", {3});
	instance.setParam("count", {3});

	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance.framesNeeded(5, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{5, 5}, {2, 2}}));
	RenderRequest request;
	request.time = 5;
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.5f, 0.375f, 0.25f, 0.5f}, 1e-5f); }, request);

	// No offset names the current frame alone.
	instance.setParam("count", {0});
	ASSERT_EQ(instance.framesNeeded(5, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{5, 5}}));
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0, 0, 0, 0}, 1e-5f); }, request);

	// A frame the host has no image for reads as transparent black.
	instance.setInputAt("Source", 4, nullptr);
	instance.setParam("count", {1});
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.75f, 0.5f, 0.25f, 1}, 1e-5f); }, request);
}

TEST(KernelImageEffect, AKernelWithoutFramesNamesNone)
{
	EffectRig<Inspect> rig;
	EXPECT_EQ(rig.host.descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 0);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	std::map<std::string, std::vector<FrameRange>> frames;
	EXPECT_EQ(instance.framesNeeded(5, frames), kOfxStatReplyDefault);
}

TEST(KernelImageEffect, APlacedImageIsReadWhereTheOutputShowsIt)
{
	// Mode 6 also writes the third texel of the default gradient.
	constexpr float kRamp = 2.5f / 256;
	EffectRig<Placed> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGeneral);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	const auto logo = [](int x, int y) { return Pixel{static_cast<float>(x) / 8, static_cast<float>(y) / 8, 0, 1}; };
	instance.setInput("mask", paint(logo, Components::RGBA, {0, 0, 4, 2}));
	instance.setParam("MODE", {6});
	instance.setParam("center", {6, 4});
	// The image covers x 4 to 8 and y 3 to 5. Outside it a kernel reads the nearest edge.
	onKernelApis(instance, [](const RenderResult& r) {
		expectPixel(r, 4, 3, {0, 0, kRamp, 5}, 1e-5f);
		expectPixel(r, 6, 4, {0.25f, 0.125f, kRamp, 5}, 1e-5f);
		expectPixel(r, 7, 3, {0.375f, 0, kRamp, 5}, 1e-5f);
		expectPixel(r, 11, 5, {0.375f, 0.125f, kRamp, 5}, 1e-5f);
	});
	instance.setParam("size", {2});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 5, 4, {1.25f / 8, 0.75f / 8, kRamp, 5}, 1e-5f); });
	// A hidden image reads one texel everywhere.
	instance.setParam("size", {0});
	onKernelApis(instance, [](const RenderResult& r) {
		expectPixel(r, 6, 4, {0, 0, kRamp, 5}, 1e-5f);
		expectPixel(r, 11, 5, {0, 0, kRamp, 5}, 1e-5f);
	});

	// At half resolution the same image is half as large.
	instance.setInput("Source", flat({0, 0, 0, 1}, Components::RGBA, {0, 0, kWidth / 2, kHeight / 2}));
	instance.setInput("mask", paint(logo, Components::RGBA, {0, 0, 2, 1}));
	instance.setParam("size", {1});
	instance.setParam("center", {6, 3});
	RenderRequest half;
	half.renderScale = {0.5, 0.5};
	onEveryApi(instance, [](const RenderResult& r) {
		expectPixel(r, 2, 1, {0, 0, kRamp, 5}, 1e-5f);
		expectPixel(r, 3, 1, {0.125f, 0, kRamp, 5}, 1e-5f);
	}, half);
}

TEST(KernelImageEffect, PlacedImagesAndDrawAreasGrowTheOutput)
{
	EffectRig<Placed> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGeneral);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setInput("mask", flat({1, 1, 1, 1}, Components::RGBA, {0, 0, 4, 2}));
	instance.setParam("center", {12, 6});
	RectD region;
	ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, 14, 7}));
	instance.setParam("reach", {5});
	ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, 17, 11}));

	const auto needed = [&](std::vector<double> interest) {
		minihost::PropSet in;
		in.setDouble(kOfxPropTime, 0.0);
		in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
		in.setDoubles(kOfxImageEffectPropRegionOfInterest, std::move(interest));
		minihost::PropSet out;
		return instance.send(kOfxImageEffectActionGetRegionsOfInterest, in, out) == kOfxStatOK ? out.getDoubles("OfxImageClipPropRoI_mask") : std::vector<double>{};
	};
	EXPECT_EQ(needed({12, 5, 14, 7}), (std::vector<double>{1, 0, 4, 2}));
	EXPECT_EQ(needed({0, 0, 11, 6}), (std::vector<double>{0, 0, 2, 2}));
	EXPECT_TRUE(needed({0, 0, 4, 2}).empty());

	// A generator covers the project.
	Instance& generator = rig.open(kOfxImageEffectContextGenerator);
	generator.setParam("center", {12, 6});
	generator.setParam("reach", {2});
	ASSERT_EQ(generator.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, 14, 8}));
}

TEST(KernelImageEffect, ADrawAreaGrowsTheOutputWithoutAnImage)
{
	EffectRig<Placed> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGeneral);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setParam("center", {12, 6});
	RectD region;
	instance.setParam("reach", {1});
	ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, 13, 7}));
}

TEST(KernelImageEffect, APointInPixelUnitsStartsAtAFractionOfTheProject)
{
	EffectRig<Placed> rig;
	Instance& instance = rig.open(kOfxImageEffectContextGeneral);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	instance.setParam("MODE", {4});
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {6, 1.5f, 0, 0}, 1e-5f); });
	instance.setInput("Source", flat({0, 0, 0, 1}, Components::RGBA, {0, 0, kWidth / 2, kHeight / 2}));
	RenderRequest half;
	half.renderScale = {0.5, 0.5};
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {3, 0.75f, 0, 0}, 1e-5f); }, half);
}

TEST(KernelImageEffect, AnEffectComputesValuesItsHostHasNoParameterFor)
{
	EffectRig<Computed> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.75f, 0.5f, 0.25f, 1}));
	instance.setParam("count", {4});
	// Mode 4 writes the center, the toggle, and the count.
	onKernelApis(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {8, 12, 1, 4}, 1e-5f); });
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance.framesNeeded(9, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{9, 9}, {5, 5}}));
	RectD region;
	ASSERT_EQ(instance.regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, 12, 16}));
	// Mode 3 subtracts the frame nine earlier.
	instance.setInputAt("Source", 0, flat({0.25f, 0.5f, 0, 0}));
	instance.setParam("count", {9});
	RenderRequest request;
	request.time = 9;
	onEveryApi(instance, [](const RenderResult& r) { expectPixel(r, 2, 2, {0.5f, 0, 0.25f, 1}, 1e-5f); }, request);
}

TEST(KernelImageEffect, TheKernelsRulesShowAndEnableItsParameters)
{
	EffectRig<Ruled> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	for (const bool on : {false, true, false}) {
		instance.setParam("invert", {on ? 1.0 : 0.0});
		ASSERT_EQ(instance.instanceChanged("invert"), kOfxStatOK);
		EXPECT_EQ(instance.param("ramp")->props().getInt(kOfxParamPropEnabled, -1), on ? 1 : 0);
		EXPECT_EQ(instance.param("count")->props().getInt(kOfxParamPropSecret, -1), on ? 0 : 1);
	}
}

TEST(MiniHostClip, TheRegionOfAReducedImageIsCanonical)
{
	EffectRig<Ruled> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = RectI{2, 0, 12, 8};
	desc.renderScale = {0.5, 0.25};
	desc.pixelAspect = 2;
	instance.setInput("Source", std::make_shared<ImageBuffer>(desc));
	EXPECT_EQ(rig.effect().clip("Source").regionOfDefinition(0), (RectD{8, 0, 48, 32}));
}

TEST(MiniHostClip, AClipWithoutAnInputHasNoRegionWhateverTheHostStates)
{
	minihost::HostOptions options = gpuHost();
	options.emptyClipsStateRegion = true;
	EffectRig<Ruled> rig(options);
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	const ClipInstance& source = rig.effect().clip("Source");
	OfxRectD stated{};
	ASSERT_EQ(rig.effect().host().suites().imageEffect->clipGetRegionOfDefinition(source.raw(), 0, &stated), kOfxStatOK);
	EXPECT_EQ(stated.x2, kWidth);
	EXPECT_FALSE(source.regionOfDefinition(0));
	instance.setInput("Source", flat({0.5f, 0.5f, 0.5f, 1}));
	EXPECT_TRUE(source.regionOfDefinition(0));
	instance.disconnect("Source");
	EXPECT_FALSE(source.regionOfDefinition(0));
}

TEST(KernelImageEffect, AGradientsTextureHasTheSamplesTheKernelStates)
{
	EffectRig<Ruled> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 0, 0, 1}));
	EXPECT_TRUE(instance.render({}).ok());
	EXPECT_EQ(rig.effect().rampWidth, 2);
}

TEST(KernelImageEffect, FramesNeedASourceClip)
{
	PluginRegistry::instance().clear();
	const int index = registerEffect<Difference<InGenerator>>({.identifier = "com.belisoful.ofxgrip.test.difference"});
	MiniHost host;
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index)), kOfxStatOK);
	EXPECT_NE(host.describe(), kOfxStatOK);
	host.unload();
	PluginRegistry::instance().clear();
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
		const auto runsOn = [&](GpuApi api) { return inspectPrograms().loadOn(api, nullptr) && (!managed || kernelsConvertColorOn(api, nullptr)); };
		EXPECT_EQ(descriptor.getString(kOfxImageEffectPropMetalRenderSupported, "false"), runsOn(GpuApi::Metal) ? "true" : "false");
		EXPECT_EQ(descriptor.getString(kOfxImageEffectPropOpenCLRenderSupported, "false"), runsOn(GpuApi::OpenCL) ? "true" : "false");
	}
	Inspect::managed = false;
}

TEST(KernelImageGenerator, DeclaresTheGpusThatRunIt)
{
	EffectRig<Pattern> rig;
	const PropSet& descriptor = *rig.host.descriptorProps();
	const std::string metal = descriptor.getString(kOfxImageEffectPropMetalRenderSupported, "false");
	const std::string openCL = descriptor.getString(kOfxImageEffectPropOpenCLRenderSupported, "false");
	// The effect is the one that registers the backends when a bundle holds nothing else.
	registerKernelBackends();
	EXPECT_EQ(metal, inspectPrograms().loadOn(GpuApi::Metal, nullptr) ? "true" : "false");
	EXPECT_EQ(openCL, inspectPrograms().loadOn(GpuApi::OpenCL, nullptr) ? "true" : "false");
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
	// A host sends no tiles to an effect that states it takes none.
	RenderRequest tiled;
	tiled.tileSize = 4;
	EXPECT_EQ(instance.render(tiled).tileCount, 1);
	instance.setParam("strength", {4});
	expectPixel(instance.render({}), 2, 2, {0.5f, 1, 2, 1});
	EXPECT_EQ(model->runs, 2);
	// The mix changes the output and not the model's image.
	instance.setParam("mix", {0.5});
	expectPixel(instance.render({}), 2, 2, {0.3125f, 0.625f, 1.25f, 1});
	EXPECT_EQ(model->runs, 2);
}

TEST(InferenceImageEffect, AnotherSourceAtAFrameRunsAgainAndLeavesTheOtherFrames)
{
	model = std::make_shared<Model>();
	EffectRig<Strength> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0.125f, 0.25f, 0.5f, 1}));
	RenderRequest later;
	later.time = 3;
	instance.render({});
	instance.render(later);
	EXPECT_EQ(model->runs, 2);
	// An upstream change reaches the effect as other pixels and no action.
	instance.setInputAt("Source", 0, flat({0.25f, 0.125f, 0.5f, 1}));
	expectPixel(instance.render({}), 2, 2, {0.5f, 0.25f, 1, 1});
	EXPECT_EQ(model->runs, 3);
	expectPixel(instance.render({}), 2, 2, {0.5f, 0.25f, 1, 1});
	expectPixel(instance.render(later), 2, 2, {0.25f, 0.5f, 1, 1});
	EXPECT_EQ(model->runs, 3);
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

TEST(InferenceSequenceEffect, TellsTheHostThatItsImageChangesWithTheTime)
{
	EffectRig<Movie> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	ASSERT_EQ(instance.clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance.frameVarying());
}

TEST(InferenceSequenceEffect, TheFileIsSavedWithTheInstance)
{
	model = std::make_shared<Model>();
	model->file = "file:///tmp/a%20clip.mov";
	EffectRig<Movie> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({0, 1, 0, 1}));
	instance.instanceChanged("start");
	ASSERT_TRUE(waitFor([&] { return rig.effect().clip().state() == InferenceClipState::Ready; }));
	instance.render({});

	Instance& opened = rig.reopen(kOfxImageEffectContextFilter);
	opened.setInput("Source", flat({0, 1, 0, 1}));
	EXPECT_EQ(rig.effect().clip().state(), InferenceClipState::Ready);
	EXPECT_EQ(rig.effect().clip().path(), std::filesystem::path("/tmp/a clip.mov"));
	EXPECT_EQ(rig.effect().clip().progress(), 1);
	expectPixel(opened.render({}), 2, 2, {1, 0, 0, 1});
	EXPECT_EQ(model->runs, 1);

	// A clip the effect let go of does not come back.
	rig.effect().reset();
	opened.render({});
	Instance& again = rig.reopen(kOfxImageEffectContextFilter);
	again.setInput("Source", flat({0, 1, 0, 1}));
	EXPECT_EQ(rig.effect().clip().state(), InferenceClipState::Idle);
	expectPixel(again.render({}), 2, 2, {0, 1, 0, 1});
}

TEST(InferenceSequenceEffect, ASyncSavesAFileThatNoRenderShowed)
{
	model = std::make_shared<Model>();
	model->file = "/tmp/unseen.mov";
	EffectRig<Movie> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.instanceChanged("start");
	ASSERT_TRUE(waitFor([&] { return rig.effect().clip().state() == InferenceClipState::Ready; }));
	EXPECT_EQ(instance.syncPrivateData(), kOfxStatOK);
	rig.reopen(kOfxImageEffectContextFilter);
	EXPECT_EQ(rig.effect().clip().path(), std::filesystem::path("/tmp/unseen.mov"));
}

TEST(InferenceSequenceEffect, APathOutsideAsciiSurvivesASaveAndAnOpen)
{
	model = std::make_shared<Model>();
	model->file = "/tmp/caf\xC3\xA9 \xE5\x8B\x95\xE7\x94\xBB.mov";
	EffectRig<Movie> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.instanceChanged("start");
	ASSERT_TRUE(waitFor([&] { return rig.effect().clip().state() == InferenceClipState::Ready; }));
	const std::filesystem::path expected(u8"/tmp/caf\u00e9 \u52d5\u753b.mov");
	EXPECT_EQ(rig.effect().clip().path(), expected);
	rig.reopen(kOfxImageEffectContextFilter);
	EXPECT_EQ(rig.effect().clip().path(), expected);
}

TEST(InferenceClip, TheLastClipIsSavedWhileRunsAndSavesOverlap)
{
	/*! A state that takes its time. */
	class SlowState final : public PersistenceService {
	public:
		Error store(std::string_view, const Bytes& data) override
		{
			std::this_thread::sleep_for(std::chrono::microseconds(50));
			std::lock_guard<std::mutex> lock(mutex_);
			text_.assign(data.begin(), data.end());
			return Error::none();
		}
		Error load(std::string_view, Bytes& out) override
		{
			std::lock_guard<std::mutex> lock(mutex_);
			out.assign(text_.begin(), text_.end());
			return Error::none();
		}
		Error remove(std::string_view) override { return store({}, {}); }
		std::vector<std::string> keys() override { return {}; }
		Error commit() override { return Error::none(); }

	private:
		std::mutex mutex_;
		std::string text_;
	};
	SlowState state;
	const auto backend = std::make_shared<Model>();
	InferenceClip clip;
	std::atomic<bool> done{false};
	std::vector<std::thread> renders;
	for (int i = 0; i < 4; ++i) {
		renders.emplace_back([&] {
			while (!done) {
				EXPECT_TRUE(clip.save(state).ok());
			}
		});
	}
	for (int i = 0; i < 40; ++i) {
		backend->file = "/tmp/" + std::to_string(i) + ".mov";
		clip.begin(backend, [] { return InferenceRequest(); }, "video");
		EXPECT_TRUE(waitFor([&] { return clip.state() == InferenceClipState::Ready; }));
	}
	done = true;
	for (std::thread& render : renders) {
		render.join();
	}
	EXPECT_TRUE(clip.save(state).ok());
	InferenceClip opened;
	opened.restore(state);
	EXPECT_EQ(opened.path(), std::filesystem::path("/tmp/39.mov"));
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

TEST(SpaceImageEffect, TellsTheHostThatItsImageChangesWithTheTime)
{
	EffectRig<Dot> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	ASSERT_EQ(instance.clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance.frameVarying());
}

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

TEST(SpaceImageEffect, ATileNeedsAllOfTheSource)
{
	EffectRig<Dot> rig;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	RegionArgs args;
	args.regionOfInterest = {4, 2, 6, 4};
	EXPECT_EQ(rig.effect().regionsOfInterest(args, rig.effect().snapshotAt({})), (ClipRegions{{"Source", {0, 0, kWidth, kHeight}}}));
}

TEST(SpaceImageEffect, AnEngineOfItsOwnDrawsCpuFrames)
{
	EffectRig<Painted> rig;
	EXPECT_EQ(rig.host.descriptorProps()->getString(kOfxImageEffectPropMetalRenderSupported, "false"), "false");
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	expectPixel(instance.render({}), 6, 3, {0, 0, 1, 1});
}

TEST(SpaceStage, ASimulationStartsAtTheSourcesFirstFrame)
{
	EffectRig<Painted> rig;
	rig.project.firstFrame = 240;
	rig.project.lastFrame = 480;
	rig.project.frameRate = 24;
	Instance& instance = rig.open(kOfxImageEffectContextFilter);
	instance.setInput("Source", flat({1, 0, 0, 1}));
	minihost::RenderRequest request;
	request.time = 300;
	ASSERT_TRUE(instance.render(request).ok());
	EXPECT_EQ(Painted::simulationStart, std::optional<double>(8)) << "ten seconds, less a preroll of two";

	RenderInfo info;
	info.frameRate = 25;
	const auto startOf = [&](std::vector<ClipTiming> clips) {
		info.clips = std::move(clips);
		return SpaceStage::sourceStart(RenderSnapshotBuilder().setInfo(info).build());
	};
	const auto timed = [](const char* name, bool connected, Time first) {
		ClipTiming timing;
		timing.name = name;
		timing.connected = connected;
		timing.first = first;
		timing.last = first + 10;
		return timing;
	};
	EXPECT_EQ(startOf({timed("Source", true, 50), timed("Output", true, 25)}), std::optional<double>(2));
	EXPECT_EQ(startOf({timed("Source", false, 50), timed("Output", true, 25)}), std::optional<double>(1));
	EXPECT_EQ(startOf({timed("Source", true, std::numeric_limits<int>::min())}), std::nullopt) << "a clip without an end";
	EXPECT_EQ(startOf({}), std::nullopt);
}
