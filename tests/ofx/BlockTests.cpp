// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The blocks of a native effect, on CPU, Metal, and OpenCL frames of the mini host.
#include <ofxgrip/core/ColorGamut.hpp>
#include <ofxgrip/core/FontCatalog.hpp>
#include <ofxgrip/ofx/components/ChannelSelect.hpp>
#include <ofxgrip/ofx/components/ColorSpaceMenu.hpp>
#include <ofxgrip/ofx/components/FontMenu.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>
#include <ofxgrip/ofx/components/Unpremultiply.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include "PixelRig.hpp"

#include <array>
#include <cmath>
#include <mutex>

using namespace ofxgrip;
using namespace ofxgrip::minihost;
using namespace ofxgrip::testing;

namespace {

/*! An effect whose own render is one stage from the source to the output. */
class BlockRig final : public ofxgrip::testing::FeatureRig {
public:
	using Declare = std::function<void(ContextDescriptor&)>;
	struct Script {
		Declare declare;
		PixelOperation operation{PixelOperation::Copy};
		std::function<std::optional<Identical>()> identity;
		std::function<void(RenderFrame&)> look;
		std::optional<RectD> region;
		std::optional<ClipRegions> interest;
		std::function<void(EffectDescriptor&)> describe;
	};

	explicit BlockRig(Script script, HostOptions options = gpuHost()) : FeatureRig(std::move(options))
	{
		current() = std::move(script);
		project.width = kWidth;
		project.height = kHeight;
		project.lastFrame = 9;
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.blocks";
		start(registerEffect<Staged>(std::move(registration)));
		instance->setInput("Source", flat({0.5f, 0.25f, 1, 0.5f}));
	}
	ImageEffect& effect() const { return *static_cast<ImageEffect*>(instance->props().getPointer(kOfxPropInstanceData)); }
	static Script& script() { return current(); }

	RenderResult render(GpuApi gpu = GpuApi::None, int tileSize = 0) const
	{
		RenderRequest request;
		request.gpu = gpu;
		request.tileSize = tileSize;
		return instance->render(request);
	}
	void onEveryApi(const std::function<void(const RenderResult&)>& check) const { ofxgrip::testing::onEveryApi(*instance, check); }

private:
	class Staged final : public ImageEffect {
	public:
		void describe(EffectDescriptor& effect) override
		{
			effect.label = "Blocks";
			effect.contexts = {EffectKind::Filter, EffectKind::Generator};
			effect.metalRender = true;
			effect.openCLRender = true;
			effect.cudaRender = true;
			if (script().describe) {
				script().describe(effect);
			}
		}
		void describeInContext(ContextDescriptor& context) override { script().declare(context); }
		std::optional<Identical> identity(const IsIdentityArgs&, const RenderSnapshot&) override { return script().identity ? script().identity() : std::nullopt; }
		std::optional<RectD> regionOfDefinition(const RegionArgs&, const RenderSnapshot&) override { return script().region; }
		std::optional<ClipRegions> regionsOfInterest(const RegionArgs&, const RenderSnapshot&) override { return script().interest; }
		Error render(RenderFrame& frame) override
		{
			if (script().look) {
				script().look(frame);
			}
			PixelStage stage;
			stage.operation = script().operation;
			stage.image = stageImage(frame.source());
			stage.destination = stageOutput(frame);
			stage.window = frame.args.renderWindow;
			if (!stage.image.connected) {
				// A generator's output is what the host gave, blended to nothing.
				stage.operation = PixelOperation::Blend;
				stage.mix = 0;
				stage.image = stage.destination;
			}
			return runRenderStage(frame, std::move(stage));
		}
	};
	static Script& current()
	{
		static Script script;
		return script;
	}
};

/*! The source is (0.5, 0.25, 1, 0.5), and the effect multiplies the color by the alpha. */
constexpr Pixel kSourcePixel{0.5f, 0.25f, 1, 0.5f};
constexpr Pixel kEffectPixel{0.25f, 0.125f, 0.5f, 0.5f};

Pixel between(const Pixel& a, const Pixel& b, float amount)
{
	Pixel out{};
	for (std::size_t c = 0; c < 4; ++c) {
		out[c] = a[c] + (b[c] - a[c]) * amount;
	}
	return out;
}

BlockRig::Script maskMix(MaskMix*& block, MaskMixOptions options = {})
{
	BlockRig::Script script;
	script.operation = PixelOperation::Premultiply;
	script.declare = [&block, options](ContextDescriptor& context) { block = &context.add<MaskMix>(options); };
	return script;
}

/*! An effect with a font menu over a list of the test's own. */
class FontRig {
public:
	explicit FontRig(std::vector<std::string> families, HostOptions options = HostOptions::spec())
	{
		list() = std::move(families);
		setFontCatalogProvider([] { return list(); });
		BlockRig::Script script;
		script.declare = [this](ContextDescriptor& context) { block = &context.add<FontMenu>(FontMenuOptions{.family = "Beta"}); };
		script.look = [this](RenderFrame& frame) { rendered = block->family(frame.snapshot); };
		rig = std::make_unique<BlockRig>(std::move(script), std::move(options));
	}
	~FontRig()
	{
		rig.reset();
		setFontCatalogProvider(nullptr);
	}
	FontRig(const FontRig&) = delete;
	FontRig& operator=(const FontRig&) = delete;
	/*! Opens a project that saved a place in the menu and a family. */
	void open(int index, const std::string& family)
	{
		rig->open([&](minihost::ParamSet& set) {
			set.find("font")->setNumericValue({static_cast<double>(index)});
			set.find(fontFamilyParameter("font"))->setStringValue(family);
		});
		rig->instance->setInput("Source", flat({0, 0, 0, 1}));
	}
	std::string family()
	{
		EXPECT_TRUE(rig->render().ok());
		return rendered;
	}
	std::string stored() const { return minihost::stringValue(*rig->instance, fontFamilyParameter("font")); }
	static std::vector<std::string>& list()
	{
		static std::vector<std::string> families;
		return families;
	}
	std::unique_ptr<BlockRig> rig;
	FontMenu* block{nullptr};
	std::string rendered;
};

}  // namespace

// ---- MaskMix ---------------------------------------------------------------------------------

TEST(MaskMix, DeclaresAnOptionalAlphaMaskAndTheMix)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	EXPECT_EQ(rig.instance->paramNames(), (std::vector<std::string>{"maskInvert", "mix", kInstanceStateParameterKey}));
	const ClipDeclaration& mask = rig.effect().clips().back();
	EXPECT_EQ(mask.name, "Mask");
	EXPECT_TRUE(mask.optional);
	EXPECT_TRUE(mask.mask);
	EXPECT_EQ(mask.components, std::vector<Components>{Components::Alpha});
}

TEST(MaskMix, WithoutAMaskTheEffectCoversTheFrame)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	rig.onEveryApi([](const RenderResult& r) { expectPixel(r, 3, 3, kEffectPixel); });
}

TEST(MaskMix, BlendsWithTheSourceByTheMix)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	rig.instance->setParam("mix", {0.25});
	rig.onEveryApi([](const RenderResult& r) { expectPixel(r, 7, 2, between(kSourcePixel, kEffectPixel, 0.25f), 1e-5f); });
}

TEST(MaskMix, LimitsTheEffectToTheMask)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	rig.instance->setInput("Mask", flat({0.5f}, Components::Alpha, {0, 0, 6, kHeight}));
	rig.onEveryApi([](const RenderResult& r) {
		expectPixel(r, 2, 2, between(kSourcePixel, kEffectPixel, 0.5f), 1e-5f);
		expectPixel(r, 9, 2, kSourcePixel, 1e-5f);  // outside the mask's image
	});
	rig.instance->setParam("maskInvert", {1});
	rig.instance->setParam("mix", {0.5});
	rig.onEveryApi([](const RenderResult& r) {
		expectPixel(r, 2, 2, between(kSourcePixel, kEffectPixel, 0.25f), 1e-5f);
		expectPixel(r, 9, 2, between(kSourcePixel, kEffectPixel, 0.5f), 1e-5f);
	});
}

TEST(MaskMix, AConnectedMaskWithoutAnImageCoversNothing)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	rig.instance->clipProps("Mask")->setInt(kOfxImageClipPropConnected, 1);
	expectPixel(rig.render(), 3, 3, kSourcePixel);
	EXPECT_EQ(rig.instance->param("maskApply"), nullptr);
}

// Q-RESOLVE-002: the host reports the mask as connected whether or not it is.
TEST(MaskMix, WhereEveryClipReportsConnectedAMissingImageIsNoMask)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block), HostOptions::resolve21());
	ASSERT_NE(rig.instance->param("maskApply"), nullptr);
	ASSERT_TRUE(rig.effect().clip("Mask").connected());
	expectPixel(rig.render(), 3, 3, kEffectPixel);
	rig.instance->setInput("Mask", flat({0}, Components::Alpha));
	expectPixel(rig.render(), 3, 3, kSourcePixel);
	rig.instance->setParam("maskApply", {0});
	expectPixel(rig.render(), 3, 3, kEffectPixel);
}

TEST(MaskMix, TheReadersStateWhatTheUserSet)
{
	MaskMix* block = nullptr;
	BlockRig::Script script = maskMix(block);
	std::vector<bool> applies;
	const BlockRig rig(std::move(script));
	std::mutex mutex;
	BlockRig::script().look = [&](RenderFrame& frame) {
		const std::lock_guard<std::mutex> lock(mutex);
		const MaskMix::Mask mask = block->mask(rig.effect(), frame);
		applies.push_back(mask.applies && mask.image != nullptr);
		EXPECT_DOUBLE_EQ(block->mix(frame.snapshot), 0.75);
		EXPECT_TRUE(block->inverted(frame.snapshot));
	};
	rig.instance->setParam("mix", {0.75});
	rig.instance->setParam("maskInvert", {1});
	ASSERT_TRUE(rig.render().ok());
	rig.instance->setInput("Mask", flat({1}, Components::Alpha));
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(applies, (std::vector<bool>{false, true}));
}

TEST(MaskMix, AMixOfZeroIsTheSource)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	std::string clip;
	Time time = 0;
	EXPECT_FALSE(rig.instance->isIdentity(2, {1, 1}, {0, 0, 4, 4}, clip, time));
	rig.instance->setParam("mix", {0});
	EXPECT_TRUE(rig.instance->isIdentity(2, {1, 1}, {0, 0, 4, 4}, clip, time));
	EXPECT_EQ(clip, "Source");
	EXPECT_EQ(time, 2);
	expectPixel(rig.render(), 3, 3, kSourcePixel);
}

TEST(MaskMix, AnotherImagesIdentityHoldsOnlyWithoutABlend)
{
	MaskMix* block = nullptr;
	BlockRig::Script script = maskMix(block);
	Identical answer{"Source", 5.0};
	script.identity = [&answer] { return answer; };
	const BlockRig rig(std::move(script));
	std::string clip;
	Time time = 0;
	const auto identical = [&] { return rig.instance->isIdentity(2, {1, 1}, {0, 0, 4, 4}, clip, time); };
	EXPECT_TRUE(identical());
	EXPECT_EQ(time, 5);
	rig.instance->setParam("mix", {0.5});
	EXPECT_FALSE(identical());
	answer = {"", std::nullopt};
	EXPECT_TRUE(identical());
	answer = {"Mask", std::nullopt};
	EXPECT_FALSE(identical());
}

TEST(MaskMix, TheRegionsCoverTheSourceWhileItShows)
{
	MaskMix* block = nullptr;
	BlockRig::Script script = maskMix(block);
	script.region = RectD{2, 1, 4, 3};
	script.interest = ClipRegions{{"Source", {2, 1, 4, 3}}};
	const BlockRig rig(std::move(script));
	RectD region;
	ASSERT_EQ(rig.instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{2, 1, 4, 3}));
	rig.instance->setParam("mix", {0.5});
	ASSERT_EQ(rig.instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{0, 0, kWidth, kHeight}));

	std::optional<ClipRegions> interest = BlockRig::script().interest;
	RegionArgs args;
	args.regionOfInterest = {0, 0, 3, 2};
	block->regionsOfInterest(rig.effect(), args, rig.effect().snapshotAt({}), interest);
	EXPECT_EQ(*interest, (ClipRegions{{"Mask", {0, 0, 3, 2}}, {"Source", {0, 0, 4, 3}}}));
	interest.reset();
	block->regionsOfInterest(rig.effect(), args, rig.effect().snapshotAt({}), interest);
	EXPECT_FALSE(interest);
}

TEST(MaskMix, TheOptionsLeavePartsOut)
{
	MaskMix* block = nullptr;
	{
		const BlockRig rig(maskMix(block, {.mask = false}));
		EXPECT_EQ(rig.instance->paramNames(), (std::vector<std::string>{"mix", kInstanceStateParameterKey}));
		EXPECT_EQ(rig.effect().clips().size(), 1u);
		expectPixel(rig.render(), 3, 3, kEffectPixel);
	}
	const BlockRig rig(maskMix(block, {.clip = "Matte", .mix = false}));
	EXPECT_EQ(rig.instance->paramNames(), (std::vector<std::string>{"maskInvert", kInstanceStateParameterKey}));
	rig.instance->setInput("Matte", flat({0}, Components::Alpha));
	expectPixel(rig.render(), 3, 3, kSourcePixel);
}

TEST(MaskMix, AGeneratorBlendsWithNothing)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	const std::unique_ptr<Instance> generator = const_cast<MiniHost&>(rig.host).createInstance(kOfxImageEffectContextGenerator, rig.project);
	ASSERT_NE(generator, nullptr);
	generator->setParam("mix", {0});
	std::string clip;
	Time time = 0;
	EXPECT_FALSE(generator->isIdentity(0, {1, 1}, {0, 0, 4, 4}, clip, time));
	expectPixel(generator->render({}), 3, 3, {0, 0, 0, 0});
}

// ---- Unpremultiply ---------------------------------------------------------------------------

namespace {

/*! Records the source pixel the effect reads. */
BlockRig::Script unpremultiply(std::vector<Pixel>& seen, UnpremultiplyOptions options = {})
{
	BlockRig::Script script;
	script.declare = [options](ContextDescriptor& context) {
		if (context.context() == EffectKind::Filter) {
			context.clip(kClipSource).temporalAccess();
		}
		context.add<Unpremultiply>(options);
	};
	script.look = [&seen](RenderFrame& frame) {
		if (frame.outputIsGpu()) {
			return;
		}
		for (const InputImage* image : {frame.source(), frame.inputAt("Source", 4), frame.hostInput("Source")}) {
			ASSERT_NE(image, nullptr);
			Pixel pixel{};
			for (std::size_t c = 0; c < 4; ++c) {
				pixel[c] = readComponent(image->view.pixel(1, 1), image->view.desc.depth, c);
			}
			seen.push_back(pixel);
		}
	};
	return script;
}

}  // namespace

TEST(Unpremultiply, TheEffectReadsColorWithoutTheAlphaProduct)
{
	std::vector<Pixel> seen;
	const BlockRig rig(unpremultiply(seen));
	const Pixel divided{1, 0.5f, 2, 0.5f};
	expectPixel(rig.render(), 1, 1, kSourcePixel, 1e-5f);
	EXPECT_EQ(seen, (std::vector<Pixel>{divided, divided, kSourcePixel}));
	rig.onEveryApi([](const RenderResult& r) { expectPixel(r, 1, 1, kSourcePixel, 1e-5f); });
	EXPECT_EQ(rig.instance->paramNames(), (std::vector<std::string>{"unpremultiply", kInstanceStateParameterKey}));

	seen.clear();
	rig.instance->setParam("unpremultiply", {0});
	expectPixel(rig.render(), 1, 1, kSourcePixel);
	EXPECT_EQ(seen, (std::vector<Pixel>{kSourcePixel, kSourcePixel, kSourcePixel}));
}

TEST(Unpremultiply, EachImageFollowsWhatTheHostStatesOfIt)
{
	std::vector<Pixel> seen;
	const BlockRig rig(unpremultiply(seen, {.parameter = false}));
	EXPECT_EQ(rig.instance->paramNames(), std::vector<std::string>{kInstanceStateParameterKey});
	RenderRequest request;
	request.premultiplication = Premultiplication::Unpremultiplied;
	expectPixel(rig.instance->render(request), 1, 1, {1, 0.5f, 2, 0.5f});  // from a premultiplied source
	rig.instance->setInput("Source", flat(kSourcePixel, Components::RGBA, {0, 0, kWidth, kHeight}, Premultiplication::Unpremultiplied));
	expectPixel(rig.instance->render(request), 1, 1, kSourcePixel);
}

TEST(Unpremultiply, AnUnconnectedClipStaysUnconnected)
{
	std::vector<Pixel> seen;
	BlockRig::Script script = unpremultiply(seen);
	script.look = [](RenderFrame& frame) { EXPECT_FALSE(frame.source()->connected); };
	const BlockRig rig(std::move(script));
	rig.instance->disconnect("Source");
	EXPECT_TRUE(rig.render().ok());
}

// ---- ChannelSelect ---------------------------------------------------------------------------

TEST(ChannelSelect, AChannelTurnedOffKeepsTheSource)
{
	ChannelSelect* block = nullptr;
	BlockRig::Script script;
	script.operation = PixelOperation::Premultiply;
	script.declare = [&block](ContextDescriptor& context) { block = &context.add<ChannelSelect>(ChannelSelectOptions{.defaults = {true, true, true, false}}); };
	const BlockRig rig(std::move(script));
	EXPECT_EQ(rig.instance->paramNames(), (std::vector<std::string>{"processRed", "processGreen", "processBlue", "processAlpha", kInstanceStateParameterKey}));
	rig.instance->setParam("processGreen", {0});
	rig.onEveryApi([](const RenderResult& r) { expectPixel(r, 4, 4, {0.25f, 0.25f, 0.5f, 0.5f}, 1e-5f); });
	EXPECT_EQ(block->channels(rig.effect().snapshotAt({})), (std::array<bool, 4>{true, false, true, false}));
	std::string clip;
	Time time = 0;
	EXPECT_FALSE(rig.instance->isIdentity(0, {1, 1}, {0, 0, 4, 4}, clip, time));
	rig.instance->setParam("processRed", {0});
	rig.instance->setParam("processBlue", {0});
	EXPECT_TRUE(rig.instance->isIdentity(0, {1, 1}, {0, 0, 4, 4}, clip, time));
	EXPECT_EQ(clip, "Source");
}

// ---- the color space menu --------------------------------------------------------------------

namespace {

BlockRig colorRig(std::string& name, bool managed, HostOptions options)
{
	BlockRig::Script script;
	script.describe = [managed](EffectDescriptor& effect) { effect.colourManagement = managed; };
	script.declare = [](ContextDescriptor& context) { context.add<ColorSpaceMenu>(); };
	script.look = [&name](RenderFrame& frame) { name = frame.snapshot.info().colourspace; };
	return BlockRig(std::move(script), std::move(options));
}

}  // namespace

TEST(ColorSpaceMenu, NamesTheSpaceOnAHostThatNamesNone)
{
	std::string name;
	const BlockRig rig = colorRig(name, true, gpuHost());
	Param* menu = rig.instance->param("colorSpace");
	ASSERT_NE(menu, nullptr);
	EXPECT_EQ(menu->props().getStrings(kOfxParamPropChoiceOption).size(), colorSpaceChoices().size() + 1);
	EXPECT_EQ(menu->props().getInt(kOfxParamPropAnimates, 1), 0);
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(name, "");
	rig.instance->setParam("colorSpace", {2});
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(name, "rec1886_rec709_display");
	rig.instance->setParam("colorSpace", {static_cast<double>(colorSpaceChoices().size())});
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(name, "ACES2065-1");
}

TEST(ColorSpaceMenu, FollowsTheHostUntilTheUserChooses)
{
	HostOptions options = gpuHost();
	options.colourManagementStyle = "OfxImageEffectColourManagementCore";
	options.colourspace = "ACEScg";
	std::string name;
	const BlockRig rig = colorRig(name, true, std::move(options));
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(name, "ACEScg");
	rig.instance->setParam("colorSpace", {1});
	ASSERT_TRUE(rig.render().ok());
	EXPECT_EQ(name, "srgb_display");
}

// ---- together --------------------------------------------------------------------------------

TEST(Blocks, WorkOnTheOutputInAFixedOrder)
{
	BlockRig::Script script;
	script.operation = PixelOperation::Copy;
	script.declare = [](ContextDescriptor& context) {
		context.add<MaskMix>();
		context.add<ChannelSelect>();
		context.add<Unpremultiply>();
	};
	const BlockRig rig(std::move(script));
	rig.instance->setParam("mix", {0.5});
	rig.instance->setParam("processRed", {0});
	// The product is back before the channels and the mix compare the output with the host's source.
	rig.onEveryApi([](const RenderResult& r) { expectPixel(r, 4, 4, kSourcePixel, 1e-5f); });
}

namespace {

class CpuOnly final : public Component {
public:
	bool rendersOn(GpuApi api) const override { return api != GpuApi::Metal && api != GpuApi::OpenGL; }
};

}  // namespace

TEST(Blocks, AnApiAComponentDoesNotServeIsNotDeclared)
{
	BlockRig::Script script;
	script.describe = [](EffectDescriptor& effect) {
		effect.openGLRender = true;
		effect.cudaRender = true;
		effect.cudaStream = true;
	};
	script.declare = [](ContextDescriptor& context) { context.add<CpuOnly>(); };
	const BlockRig rig(std::move(script));
	const PropSet* p = rig.host.descriptorProps();
	EXPECT_EQ(p->getString(kOfxImageEffectPropMetalRenderSupported), "false");
	EXPECT_EQ(p->getString(kOfxImageEffectPropOpenGLRenderSupported), "false");
	EXPECT_EQ(p->getString(kOfxImageEffectPropOpenCLRenderSupported), "true");
	EXPECT_EQ(p->getString(kOfxImageEffectPropCudaRenderSupported), "true");
}

TEST(Blocks, AStageThatFailsFailsTheRender)
{
	MaskMix* block = nullptr;
	const BlockRig rig(maskMix(block));
	rig.instance->setParam("mix", {0.5});
	EXPECT_NE(rig.instance->renderInOpenGL({}), kOfxStatOK);
}

// ---- FontMenu --------------------------------------------------------------------------------

TEST(FontMenuBlock, ARenderReadsTheFamilyAndTheProjectKeepsItsName)
{
	FontRig font({"Gamma", "Alpha", "Beta", "R&B"});
	// The label sanitizer would change the last name.
	EXPECT_EQ(font.rig->instance->param("font")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Alpha", "Beta", "Gamma"}));
	EXPECT_TRUE(font.rig->secret(fontFamilyParameter("font")));
	EXPECT_EQ(font.family(), "Beta");
	EXPECT_EQ(font.stored(), "Beta");
	EXPECT_EQ(font.rig->edit("font", 2), kOfxStatOK);
	EXPECT_EQ(font.family(), "Gamma");
	EXPECT_EQ(font.stored(), "Gamma");
}

TEST(FontMenuBlock, AProjectFindsItsFamilyInAnotherList)
{
	FontRig font({"Alpha", "Beta", "Gamma"});
	font.open(0, "Gamma");
	EXPECT_EQ(font.rig->value("font"), 2);
	EXPECT_EQ(font.family(), "Gamma");
	font.open(1, "Delta");
	EXPECT_EQ(font.rig->value("font"), 1) << "the machine lacks the family";
	EXPECT_EQ(font.stored(), "Delta");
	font.open(2, "");
	EXPECT_EQ(font.stored(), "Gamma");
}

TEST(FontMenuBlock, TheListOfTheHostsDescriptionNamesTheFamilies)
{
	FontRig font({"Beta", "Gamma"});
	FontRig::list() = {"Alpha", "Beta", "Gamma"};
	font.rig->open();
	font.rig->instance->setInput("Source", flat({0, 0, 0, 1}));
	EXPECT_EQ(font.family(), "Beta");
	EXPECT_EQ(font.rig->edit("font", 1), kOfxStatOK);
	EXPECT_EQ(font.family(), "Gamma");
}

TEST(FontMenuBlock, AStringChoiceKeepsTheNameItself)
{
	HostOptions options = HostOptions::spec();
	options.supportsStrChoice = true;
	FontRig font({"Alpha", "Beta"}, options);
	EXPECT_EQ(font.rig->instance->param("font")->type(), kOfxParamTypeStrChoice);
	EXPECT_EQ(font.rig->instance->param(fontFamilyParameter("font")), nullptr);
	EXPECT_EQ(font.family(), "Beta");
}

TEST(FontMenuBlock, AMachineWithoutFontsShowsTheDefault)
{
	FontRig font({});
	EXPECT_EQ(font.family(), "Beta");
}
