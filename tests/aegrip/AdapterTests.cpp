// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Runs an AEGrip effect as an OpenFX plug-in in the mini host.
#include "../ofx/PixelRig.hpp"
#include "Sample.hpp"

#include <ofxgrip/adapters/aegrip/EntryPoint.hpp>
#include <ofxgrip/adapters/aegrip/FrameKernel.hpp>
#include <ofxgrip/adapters/aegrip/InstanceState.hpp>
#include <ofxgrip/ofx/components/MaskMix.hpp>

#include "ofxKeySyms.h"

#include <atomic>
#include <optional>
#include <stdexcept>

OFXGRIP_DECLARE_KERNEL(Soften);

using namespace sample;
using ofxgrip::testing::flat;
using ofxgrip::testing::paint;
using ofxgrip::testing::Pixel;

namespace {

namespace mini = ofxgrip::minihost;

/*! `Everything` with each hook a test's. */
struct Probe : Everything {
	std::function<Error(const Probe&, const RenderFrame&)> work;
	std::function<Error(const Probe&, ParamChange&)> change;
	std::function<Error(const Probe&, ParamAppearance&, const Instance&)> appearance;
	std::function<void(const std::string&, const Instance&)> sequence;
	std::function<void(ParamDeclarations&)> more;
	std::function<Error(Instance&)> dialog;
	std::optional<FrameKernel> kernel;

	void declareParams(ParamDeclarations& params) override
	{
		Everything::declareParams(params);
		if (more) {
			more(params);
		}
	}
	Error render(const RenderFrame& frame) const override { return work ? work(*this, frame) : Effect::render(frame); }
	Error paramChanged(ParamChange& edit) const override { return change ? change(*this, edit) : Error::none(); }
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override { return appearance ? appearance(*this, params, instance) : Error::none(); }
	Error options(Instance& instance) const override { return dialog ? dialog(instance) : Error::none(); }
	Error sequenceCreated(Instance& instance) const override { return tell("created", instance); }
	Error sequenceRestored(Instance& instance) const override { return tell("restored", instance); }
	void sequenceDestroyed(const Instance& instance) const override { (void)tell("destroyed", instance); }

private:
	Error tell(const char* what, const Instance& instance) const
	{
		if (sequence) {
			sequence(what, instance);
		}
		return Error::none();
	}
};

constexpr int kWide = 64;
constexpr int kHigh = 32;

/*! The mini host with one effect. */
class Rig {
public:
	explicit Rig(std::function<void(Probe&)> prepare = {}, mini::HostOptions options = mini::HostOptions::spec()) : host(std::move(options))
	{
		ofxgrip::PluginRegistry::instance().clear();
		project.width = kWide;
		project.height = kHigh;
		project.lastFrame = 48;
		const int index = registerEffect("com.belisoful.ofxgrip.test.aegrip", [prepare] {
			auto effect = std::make_unique<Probe>();
			if (prepare) {
				prepare(*effect);
			}
			return effect;
		});
		EXPECT_EQ(host.load(ofxgrip::PluginRegistry::instance().plugin(index), "/tmp/aegrip.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host.describe(), kOfxStatOK);
		EXPECT_EQ(host.contextProblems(), std::vector<std::string>{});
		open();
	}
	Rig(const Rig&) = delete;
	Rig& operator=(const Rig&) = delete;
	~Rig()
	{
		instance.reset();
		host.unload();
		ofxgrip::PluginRegistry::instance().clear();
	}
	void open(const std::function<void(mini::ParamSet&)>& restore = {}, const char* context = kOfxImageEffectContextFilter)
	{
		std::unique_ptr<mini::Instance> opened = host.createInstance(context, project, {}, restore);
		ASSERT_NE(opened, nullptr);
		instance = std::move(opened);
		instance->setInput("Source", ofxgrip::testing::flat({0.5f, 0.25f, 0, 0.5f}, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
	}
	/*! Saves the instance and opens what the project holds. */
	void reopen()
	{
		instance->prepareToSave();
		open([this](mini::ParamSet& params) { instance->copySavedTo(params); });
	}
	bool flag(const std::string& name, const char* property, int fallback) const { return instance->param(name)->props().getInt(property, fallback) != 0; }

	mini::MiniHost host;
	mini::Project project;
	std::unique_ptr<mini::Instance> instance;
};

/*! A color that names its place, with an alpha of one half. */
std::shared_ptr<ofxgrip::ImageBuffer> places(const RectI& bounds = {0, 0, kWide, kHigh})
{
	return paint([](int x, int y) { return Pixel{static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f}; }, ofxgrip::Components::RGBA, bounds);
}

void expectPixel(const mini::RenderResult& result, int x, int y, Pixel expected, float tolerance = 1e-5f)
{
	ofxgrip::testing::expectPixel(result, x, y, expected, tolerance);
}

std::vector<double> regionOfInterest(mini::Instance& instance, const RectD& region, const std::string& clip)
{
	mini::PropSet in;
	mini::PropSet out;
	in.setDoubles(kOfxPropTime, {0});
	in.setDoubles(kOfxImageEffectPropRenderScale, {1, 1});
	in.setDoubles(kOfxImageEffectPropRegionOfInterest, {region.x1, region.y1, region.x2, region.y2});
	EXPECT_EQ(instance.send(kOfxImageEffectActionGetRegionsOfInterest, in, out), kOfxStatOK);
	return out.getDoubles("OfxImageClipPropRoI_" + clip);
}

/*! Grows the output by four pixels and fills it with white. */
void grow(Probe& probe)
{
	probe.describe = [](EffectDescriptor& descriptor) { descriptor.expandsOutput = true; };
	probe.pre = [](const Everything&, PreRender& pre) {
		pre.request(Effect::kInput, pre.requested().grownBy(4));
		pre.resultFrom(Effect::kInput, 4);
		return Error::none();
	};
	probe.work = [](const Probe&, const RenderFrame& frame) { return frame.forEachPixel([](int, int) { return PixelF{1, 1, 1, 1}; }); };
}

}  // namespace

TEST(AegripAdapter, EveryHostProfileTakesTheDescriptionAndRenders)
{
	for (const mini::HostOptions& options : {mini::HostOptions::spec(), mini::HostOptions::resolve21(), mini::HostOptions::nuke(), mini::HostOptions::natron()}) {
		SCOPED_TRACE(options.label);
		Rig rig({}, options);
		rig.instance->setInput("Source", places());
		mini::RenderRequest request;
		request.threads = 3;
		request.tileSize = 16;
		const mini::RenderResult result = rig.instance->render(request);
		ASSERT_TRUE(result.ok());
		expectPixel(result, 40, 3, {40.0f / 128, 3.0f / 128, 0.125f, 0.5f});
		rig.reopen();
		EXPECT_TRUE(rig.instance->render({}).ok());
	}
}

TEST(AegripAdapter, TheParametersBecomeOpenFxParametersAndClips)
{
	const Rig rig;
	const mini::Instance& instance = *rig.instance;
	EXPECT_EQ(ofxgrip::minihost::numericValue(instance, "p1"), std::vector<double>{10});
	EXPECT_EQ(ofxgrip::minihost::numericValue(instance, "p2"), std::vector<double>{3});
	EXPECT_EQ(ofxgrip::minihost::numericValue(instance, "p3"), std::vector<double>{1}) << "the separator is no entry";
	EXPECT_EQ(ofxgrip::minihost::numericValue(instance, "p7"), (std::vector<double>{32, 16}));
	EXPECT_EQ(ofxgrip::minihost::numericValue(instance, "p8"), (std::vector<double>{50, 50, 0}));
	EXPECT_EQ(instance.param("p3")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Soft", "Hard"}));
	EXPECT_EQ(instance.param("p3")->props().getString(kOfxParamPropParent), "p20");
	EXPECT_EQ(instance.param("p1")->props().getString(kOfxPropLabel), "Radius");
	EXPECT_EQ(instance.param("p10"), nullptr) << "OpenFX has no masks";
	EXPECT_EQ(instance.param("p21"), nullptr);
	const std::vector<std::string> clips = rig.host.contextClips(kOfxImageEffectContextFilter);
	EXPECT_NE(std::find(clips.begin(), clips.end(), "p9"), clips.end());
}

TEST(AegripAdapter, ValuesArriveInTheEffectsOwnTerms)
{
	struct Seen {
		std::string mode;
		double angle{0};
		Point2D center;
		Point3D target;
		RGB tint;
		bool invert{false};
		Gradient gradient;
	};
	auto seen = std::make_shared<Seen>();
	Rig rig([seen](Probe& probe) {
		probe.work = [seen](const Probe& effect, const RenderFrame& frame) {
			*seen = {frame.entry(effect.mode), frame.value(effect.angle), frame.value(effect.center), frame.value(effect.target), frame.value(effect.tint), frame.value(effect.invert),
			         frame.value(effect.gradient)};
			return frame.copy(Effect::kInput);
		};
	});
	rig.instance->setParam("p3", {0});
	rig.instance->setParam("p4", {0.1, 0.2, 0.3});
	rig.instance->setParam("p5", {1});
	rig.instance->setParam("p6", {-30});
	rig.instance->setParam("p7", {48, 24});
	rig.instance->setParam("p8", {25, 100, 50});
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(seen->mode, "soft");
	EXPECT_EQ(seen->tint, (RGB{0.1, 0.2, 0.3}));
	EXPECT_TRUE(seen->invert);
	EXPECT_EQ(seen->angle, 30) << "an OpenFX host counts counterclockwise, and an effect clockwise";
	EXPECT_EQ(seen->center, (Point2D{48, 8}));
	EXPECT_EQ(seen->target, (Point3D{16, 32, 16}));
	EXPECT_EQ(seen->gradient, Gradient{});

	mini::RenderRequest half;
	half.renderScale = {0.5, 0.5};
	rig.instance->setInput("Source", places({0, 0, kWide / 2, kHigh / 2}));
	ASSERT_TRUE(rig.instance->render(half).ok());
	EXPECT_EQ(seen->center, (Point2D{24, 4})) << "a point is in the pixels of the render";
}

TEST(AegripAdapter, TheDefaultRenderKeepsEveryDepth)
{
	Rig rig;
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Float}) {
		rig.instance->setInput("Source", ofxgrip::minihost::makeRampImage(kWide, kHigh, depth));
		mini::RenderRequest request;
		request.depth = depth;
		request.threads = 2;
		request.tileSize = 13;
		const mini::RenderResult result = rig.instance->render(request);
		ASSERT_TRUE(result.ok());
		const auto input = ofxgrip::minihost::makeRampImage(kWide, kHigh, depth);
		for (const auto& [x, y] : {std::pair{0, 0}, std::pair{63, 31}, std::pair{20, 14}}) {
			for (std::size_t c = 0; c < 4; ++c) {
				EXPECT_EQ(ofxgrip::readComponent(result.image.view().pixel(x, y), depth, c), ofxgrip::readComponent(input->view().pixel(x, y), depth, c)) << static_cast<int>(depth);
			}
		}
	}
}

TEST(AegripAdapter, RowsCountFromTheTopAndColorIsStraight)
{
	auto color = std::make_shared<PixelF>();
	Rig rig([color](Probe& probe) {
		probe.work = [color](const Probe&, const RenderFrame& frame) {
			*color = frame.layer(Effect::kInput).at(10, 0);
			return frame.forEachPixel([](int x, int y) { return PixelF{static_cast<float>(x) / 64, static_cast<float>(y) / 32, 1, 0.5f}; });
		};
	});
	rig.instance->setInput("Source", places());
	const mini::RenderResult result = rig.instance->render({});
	expectPixel(result, 16, 31, {0.125f, 0, 0.5f, 0.5f});
	expectPixel(result, 0, 23, {0, 0.125f, 0.5f, 0.5f});
	EXPECT_NEAR(color->r, 20.0f / 128, 1e-5f);
	EXPECT_NEAR(color->g, 62.0f / 128, 1e-5f) << "the top row";
	EXPECT_EQ(color->a, 0.5f);
}

TEST(AegripAdapter, ASampleBlendsByAlphaAndEndsAtTheEdge)
{
	auto samples = std::make_shared<std::vector<PixelF>>();
	Rig rig([samples](Probe& probe) {
		probe.work = [samples](const Probe&, const RenderFrame& frame) {
			const FrameImage& image = frame.layer(Effect::kInput);
			*samples = {image.sample(1.5, 0.5), image.sample(2, 0.5), image.sample(0, 0.5), image.sample(-5, 0.5), image.at(-1, 0)};
			return frame.copy(Effect::kInput);
		};
	});
	// Column 1 is clear, and column 2 is solid red.
	rig.instance->setInput("Source", paint([](int x, int) { return x == 2 ? Pixel{1, 0, 0, 1} : x == 0 ? Pixel{0, 1, 0, 1} : Pixel{}; }, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
	ASSERT_TRUE(rig.instance->render({}).ok());
	ASSERT_EQ(samples->size(), 5U);
	EXPECT_EQ((*samples)[0], PixelF{});
	EXPECT_EQ((*samples)[1], (PixelF{1, 0, 0, 0.5f}));
	EXPECT_EQ((*samples)[2], (PixelF{0, 1, 0, 0.5f}));
	EXPECT_EQ((*samples)[3], PixelF{});
	EXPECT_EQ((*samples)[4], PixelF{});
}

TEST(AegripAdapter, AGrownOutputAsksForWhatItReadsAndIsClearOutside)
{
	Rig rig(grow);
	RectD region;
	ASSERT_EQ(rig.instance->regionOfDefinition(0, {1, 1}, region), kOfxStatOK);
	EXPECT_EQ(region, (RectD{-4, -4, kWide + 4, kHigh + 4}));
	EXPECT_EQ(regionOfInterest(*rig.instance, {10, 10, 20, 20}, "Source"), (std::vector<double>{6, 6, 24, 24}));

	mini::RenderRequest request;
	request.window = {-8, -8, 10, 10};
	const mini::RenderResult result = rig.instance->render(request);
	expectPixel(result, -4, -4, {1, 1, 1, 1});
	expectPixel(result, -5, 0, {0, 0, 0, 0});
	expectPixel(result, 0, -8, {0, 0, 0, 0});
}

TEST(AegripAdapter, AHostWithAFixedOutputGetsTheLayersPart)
{
	mini::HostOptions fixed = mini::HostOptions::spec();
	fixed.supportsMultiResolution = false;
	Rig whole(grow, fixed);
	const mini::RenderResult inside = whole.instance->render({});
	expectPixel(inside, 0, 0, {1, 1, 1, 1});
}

TEST(AegripAdapter, ALayerParameterIsAClip)
{
	const auto matte = [](LayerDefault start) {
		return [start](Probe& probe) {
			auto layer = std::make_shared<LayerParam>();
			probe.more = [layer, start](ParamDeclarations& params) { *layer = params.layer(30, "Other").defaultLayer(start); };
			probe.pre = [layer](const Everything&, PreRender& pre) {
				pre.request(Everything::kMatte, *layer, pre.requested());
				pre.setResult(pre.requested(), pre.info().layerRect());
				return Error::none();
			};
			probe.work = [](const Probe&, const RenderFrame& frame) { return frame.copy(Everything::kMatte); };
		};
	};
	for (const mini::HostOptions& options : {mini::HostOptions::spec(), mini::HostOptions::resolve21()}) {
		SCOPED_TRACE(options.label);
		Rig rig(matte(LayerDefault::None), options);
		expectPixel(rig.instance->render({}), 5, 5, {0, 0, 0, 0});
		rig.instance->setInput("p30", flat({0, 0, 1, 1}, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
		expectPixel(rig.instance->render({}), 5, 5, {0, 0, 1, 1});
	}
	Rig self(matte(LayerDefault::Self));
	expectPixel(self.instance->render({}), 5, 5, {0.5f, 0.25f, 0, 0.5f});
}

TEST(AegripAdapter, AnotherFrameIsAskedForAndRead)
{
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.readsOtherTimes = true; };
		probe.pre = [](const Everything&, PreRender& pre) {
			const HostTime earlier = *HostTime::ofFrame(pre.info().frame() - 2, pre.info().frameRate);
			pre.request(Everything::kSource, pre.requested());
			pre.request(LayerRequest{3}, pre.requested(), earlier);
			pre.resultFrom(Everything::kSource);
			return Error::none();
		};
		probe.work = [](const Probe&, const RenderFrame& frame) { return frame.copy(LayerRequest{3}); };
	});
	rig.project.frameRate = 23.976;
	rig.open();
	rig.instance->setInputAt("Source", 10, flat({0, 1, 0, 1}, ofxgrip::Components::RGBA, {0, 0, kWide, kHigh}));
	std::map<std::string, std::vector<ofxgrip::FrameRange>> frames;
	ASSERT_EQ(rig.instance->framesNeeded(12, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<ofxgrip::FrameRange>{{10, 10}, {12, 12}}));
	mini::RenderRequest request;
	request.time = 12;
	expectPixel(rig.instance->render(request), 5, 5, {0, 1, 0, 1});
}

TEST(AegripAdapter, TheInstanceDataSurvivesASaveAndADuplicateGetsItsOwnIdentifier)
{
	auto events = std::make_shared<std::vector<std::string>>();
	auto ids = std::make_shared<std::vector<std::string>>();
	auto text = std::make_shared<std::string>();
	Rig rig([=](Probe& probe) {
		probe.sequence = [=](const std::string& what, const Instance& instance) {
			events->push_back(what);
			ids->push_back(instance.id());
		};
		probe.change = [=](const Probe&, ParamChange& change) {
			change.instance().edit<Note>().text = "clicked";
			ids->push_back(change.instance().id());
			return Error::none();
		};
		probe.work = [=](const Probe&, const RenderFrame& frame) {
			*text = frame.instanceData<Note>().text;
			return frame.copy(Effect::kInput);
		};
	});
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*text, "new");
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*text, "clicked");
	rig.reopen();
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*text, "clicked");
	EXPECT_EQ(*events, (std::vector<std::string>{"created", "restored", "destroyed"}));
	ASSERT_EQ(ids->size(), 4U);
	EXPECT_EQ((*ids)[2], (*ids)[1]) << "a reopened project keeps the identifier";
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_NE(ids->back(), (*ids)[1]) << "the first change gives a copy its own";
}

TEST(AegripAdapter, AParameterNewSinceTheSaveGetsItsValueForOldProjects)
{
	std::map<std::string, std::string> saved;
	const std::string state = ofxgrip::kInstanceStateParameterKey;
	{
		Rig old;
		old.instance->prepareToSave();
		saved[state] = ofxgrip::minihost::stringValue(*old.instance, state);
	}
	Rig rig([](Probe& probe) {
		probe.more = [](ParamDeclarations& params) {
			params.floatSlider(30, "Added").range(0, 100).defaultValue(80).valueInOldProjects(5.0);
			params.point(31, "Place").valueInOldProjects(Point2D{25, 25});
			params.floatSlider(32, "Plain").range(0, 100).defaultValue(80);
		};
	});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p30"), std::vector<double>{80}) << "a new effect starts with the default";
	rig.open([&](mini::ParamSet& params) { params.find(state)->setStringValue(saved[state]); });
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p30"), std::vector<double>{5});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p31"), (std::vector<double>{16, 24}));
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p32"), std::vector<double>{80});
	rig.instance->setParam("p30", {60});
	rig.reopen();
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p30"), std::vector<double>{60}) << "once only";
}

TEST(AegripAdapter, AChangeReachesTheEffectAndItsWritesTheHost)
{
	auto changed = std::make_shared<std::vector<ParameterId>>();
	Rig rig([=](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) {
			descriptor.updatesParameterUI = true;
			descriptor.optionsDialog = true;
		};
		probe.change = [=](const Probe& effect, ParamChange& change) {
			changed->push_back(change.changed());
			if (change.is(effect.reset)) {
				EXPECT_TRUE(change.set(effect.center, Point2D{8, 8}).ok());
				EXPECT_TRUE(change.set(effect.gradient, Gradient{2, 3}).ok());
				EXPECT_EQ(change.value(effect.gradient), (Gradient{2, 3}));
				EXPECT_TRUE(change.setEntry(effect.mode, "soft").ok());
			}
			return Error::none();
		};
		probe.appearance = [](const Probe& effect, ParamAppearance& params, const Instance&) {
			const bool soft = params.entry(effect.mode) == "soft";
			EXPECT_TRUE(params.setHidden(effect.tint, soft).ok());
			EXPECT_TRUE(params.setEnabled(effect.radius, !soft).ok());
			return params.setName(effect.count, soft ? "Soft Count" : "Count");
		};
		probe.dialog = [](Instance& instance) {
			instance.edit<Note>().text = "options";
			return Error::none();
		};
	});
	EXPECT_FALSE(rig.flag("p4", kOfxParamPropSecret, 0));
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	EXPECT_TRUE(changed->empty()) << "the radius does not notify";
	ASSERT_EQ(rig.instance->instanceChanged("p3"), kOfxStatOK);
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ(*changed, (std::vector<ParameterId>{3, 12}));
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p7"), (std::vector<double>{8, 24}));
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p3"), std::vector<double>{0});
	EXPECT_TRUE(rig.flag("p4", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p1", kOfxParamPropEnabled, 1));
	EXPECT_EQ(rig.instance->param("p2")->props().getString(kOfxPropLabel), "Soft Count");
	EXPECT_EQ(rig.instance->instanceChanged("options"), kOfxStatOK);
}

TEST(AegripAdapter, AnArbitraryParameterShowsOnlyTheSwitchOfItsControl)
{
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.updatesParameterUI = true; };
		probe.control = [](const Everything&, ParameterId, UiParameters&) -> std::unique_ptr<EffectControl> { return nullptr; };
		probe.appearance = [](const Probe& effect, ParamAppearance& params, const Instance&) { return params.setHidden(effect.gradient, params.entry(effect.mode) == "soft"); };
		probe.change = [](const Probe& effect, ParamChange& change) { return change.setEntry(effect.mode, "soft"); };
	});
	EXPECT_TRUE(rig.flag("p11", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p11control", kOfxParamPropSecret, 0));
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_TRUE(rig.flag("p11", kOfxParamPropSecret, 0));
	EXPECT_TRUE(rig.flag("p11control", kOfxParamPropSecret, 0));
}

TEST(AegripAdapter, AnArbitraryValueInterpolatesBetweenKeyframes)
{
	auto seen = std::make_shared<Gradient>();
	mini::HostOptions options = mini::HostOptions::spec();
	options.supportsCustomAnimation = true;
	Rig rig(
		[seen](Probe& probe) {
			probe.work = [seen](const Probe& effect, const RenderFrame& frame) {
				*seen = frame.value(effect.gradient);
				return frame.copy(Effect::kInput);
			};
			probe.change = [](const Probe& effect, ParamChange& change) { return change.set(effect.gradient, Gradient{10, 20}); };
		},
		options);
	const std::string first = ofxgrip::minihost::stringValue(*rig.instance, "p11");
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	const std::string last = ofxgrip::minihost::stringValue(*rig.instance, "p11");
	EXPECT_NE(first, last);
	rig.instance->param("p11")->setStringValueAt(0, first);
	rig.instance->param("p11")->setStringValueAt(10, last);
	mini::RenderRequest request;
	request.time = 5;
	ASSERT_TRUE(rig.instance->render(request).ok());
	EXPECT_EQ(*seen, (Gradient{5, 10.5}));
}

TEST(AegripAdapter, AControlWritesAnAngleInTheHostsDirection)
{
	/*! Turns the angle a quarter clockwise, in the effect's own degrees. */
	class Quarter final : public OverlayPart {
	public:
		Quarter(UiParameters& params, AngleParam angle) : OverlayPart(1), params_(params), angle_(angle) {}
		bool hitTest(const Point2D&, const OverlayGeometry&) override { return true; }
		bool drag(const Point2D&, const Point2D&, OverlayModifiers, const OverlayGeometry&) override { return params_.set(angle_, 90.0).ok(); }
		void draw(DrawKit&, bool, const OverlayGeometry&) override {}

	private:
		UiParameters& params_;
		AngleParam angle_;
	};
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.drawsOverlay = true; };
		probe.control = [](const Everything& effect, ParameterId id, UiParameters& params) -> std::unique_ptr<EffectControl> {
			auto control = std::make_unique<EffectControl>(params);
			if (id == kParameterIdNone) {
				control->addPart(std::make_unique<Quarter>(params, effect.angle));
			}
			return control;
		};
	});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p6"), std::vector<double>{-45}) << "the default is 45 clockwise";
	rig.instance->overlayPenDown({5, 5});
	rig.instance->overlayPenMotion({9, 9});
	rig.instance->overlayPenUp({9, 9});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p6"), std::vector<double>{-90});
}

TEST(AegripAdapter, ThePointsHaveHandlesAndTheOverlayUsesTheHostsCoordinates)
{
	/*! A square at the center point that sets the radius to its height above the layer's bottom. */
	class Square final : public OverlayPart {
	public:
		Square(UiParameters& params, FloatSliderParam radius) : OverlayPart(1), params_(params), radius_(radius) {}
		bool hitTest(const Point2D& at, const OverlayGeometry& geometry) override { return at.x > geometry.imageBounds.x2 - 6; }
		bool drag(const Point2D& at, const Point2D&, OverlayModifiers, const OverlayGeometry&) override { return params_.set(radius_, at.y).ok(); }
		void draw(DrawKit& kit, bool, const OverlayGeometry&) override { kit.rectangle({1, 2}, {3, 4}); }

	private:
		UiParameters& params_;
		FloatSliderParam radius_;
	};
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.drawsOverlay = true; };
		probe.control = [](const Everything& effect, ParameterId id, UiParameters& params) -> std::unique_ptr<EffectControl> {
			auto control = std::make_unique<EffectControl>(params);
			if (id == kParameterIdNone) {
				EXPECT_TRUE(params.hostDrawsHandle(effect.center.id));
				Point2D center;
				EXPECT_TRUE(params.getPoint(effect.center.id, 0, center));
				EXPECT_EQ(center, (Point2D{32, 16}));
				double angle = 0;
				EXPECT_TRUE(params.getNumber(effect.angle.id, 0, angle));
				EXPECT_NEAR(angle, -0.7853981633974483, 1e-12);
				control->addPart(std::make_unique<Square>(params, effect.radius));
			}
			return control;
		};
	});
	ASSERT_TRUE(rig.instance->hasOverlay());
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	const std::vector<mini::DrawCall>& calls = rig.instance->drawCalls();
	EXPECT_TRUE(std::any_of(calls.begin(), calls.end(), [](const mini::DrawCall& call) { return call.op == "rect" && call.points == std::vector<Point2D>{{1, 2}, {3, 4}}; }));
	rig.instance->overlayPenDown({32, 16});
	rig.instance->overlayPenMotion({20, 10});
	rig.instance->overlayPenUp({20, 10});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p7"), (std::vector<double>{20, 10}));
	rig.instance->overlayPenDown({62, 5});
	rig.instance->overlayPenMotion({62, 25});
	rig.instance->overlayPenUp({62, 25});
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p1"), std::vector<double>{25});
}

/*! A control without parts, which takes the events itself. */
class StandIn final : public EffectControl {
public:
	StandIn(UiParameters& params, FloatSliderParam radius, std::vector<std::string>& events) : EffectControl(params), radius_(radius), events_(events) {}
	int hoveredPart() const noexcept override { return over_ ? 1 : 0; }
	bool dragging() const noexcept override { return dragging_; }
	bool penDown(const Point2D&, OverlayModifiers, const OverlayGeometry&) override
	{
		dragging_ = over_;
		return note("down");
	}
	bool penMotion(const Point2D& at, OverlayModifiers, const OverlayGeometry&) override
	{
		if (dragging_) {
			EXPECT_TRUE(params().writer().write(radius_.id, {Value(at.y), nullptr}).ok());
			return note("drag");
		}
		return std::exchange(over_, at.x > 50) != over_ && note(over_ ? "enter" : "leave");
	}
	bool penUp(const Point2D&, OverlayModifiers, const OverlayGeometry&) override
	{
		dragging_ = false;
		return note("up");
	}
	bool keyDown(int, OverlayModifiers, const OverlayGeometry&) override { return note("key"); }
	void draw(DrawKit&, const OverlayGeometry&) override
	{
		note("draw");
		EXPECT_EQ(params().set(radius_, 1).code(), ErrorCode::WrongPhase);
		EXPECT_THROW((void)params().writer(), OfxGripException);
		EXPECT_THROW((void)params().editInstance(), OfxGripException);
		EXPECT_EQ(params().reader().read(radius_.id).value.as<double>(), params().value(radius_));
	}

private:
	bool note(const std::string& what)
	{
		events_.push_back(what + (params().isWritable() ? " writable" : ""));
		return true;
	}
	FloatSliderParam radius_;
	std::vector<std::string>& events_;
	bool over_{false};
	bool dragging_{false};
};

TEST(AegripAdapter, AControlWithoutPartsHearsEveryEvent)
{
	std::vector<std::string> events;
	Rig rig([&events](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.drawsOverlay = true; };
		probe.control = [&events](const Everything& effect, ParameterId id, UiParameters& params) -> std::unique_ptr<EffectControl> {
			return id == kParameterIdNone ? std::make_unique<StandIn>(params, effect.radius, events) : nullptr;
		};
	});
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	events.clear();
	rig.instance->overlayPenMotion({45, 5});
	rig.instance->overlayPenMotion({60, 5});
	rig.instance->overlayPenMotion({61, 5});
	rig.instance->overlayPenDown({61, 5});
	rig.instance->overlayPenMotion({61, 25});
	rig.instance->overlayPenUp({61, 25});
	rig.instance->overlayKeyDown(kOfxKey_a);
	rig.instance->overlayPenMotion({45, 5});
	EXPECT_EQ(events, (std::vector<std::string>{"enter", "down writable", "drag writable", "up writable", "key writable", "leave"}));
	EXPECT_EQ(ofxgrip::minihost::numericValue(*rig.instance, "p1"), std::vector<double>{25});
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	EXPECT_EQ(events.back(), "draw");
}

TEST(AegripAdapter, AControlReadsTheShapeOfTheLayersPixels)
{
	double aspect = 0;
	Rig rig([&aspect](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.drawsOverlay = true; };
		probe.control = [&aspect](const Everything&, ParameterId, UiParameters& params) -> std::unique_ptr<EffectControl> {
			aspect = params.reader().pixelAspect();
			return nullptr;
		};
	});
	rig.project.pixelAspect = 2;
	rig.open();
	ASSERT_EQ(rig.instance->overlayDraw(), kOfxStatOK);
	EXPECT_EQ(aspect, 2);
}

TEST(AegripAdapter, AFailureOfTheEffectFailsTheActionOnly)
{
	auto mode = std::make_shared<int>(0);
	Rig rig([mode](Probe& probe) {
		probe.pre = [mode](const Everything&, PreRender& pre) {
			if (*mode == 1) {
				return Error::make(ErrorCode::Render, "no", "refused");
			}
			if (*mode == 2) {
				throw std::runtime_error("broken");
			}
			pre.request(Effect::kInput, pre.requested());
			pre.resultFrom(Effect::kInput);
			return Error::none();
		};
		probe.work = [mode](const Probe&, const RenderFrame& frame) {
			if (*mode == 3) {
				(void)frame.layer(LayerRequest{9});
			}
			return *mode == 4 ? frame.forEachPixel([](int, int) -> PixelF { throw std::runtime_error("on a thread"); }) : frame.copy(Effect::kInput);
		};
	});
	for (const int broken : {1, 2, 3, 4}) {
		*mode = broken;
		EXPECT_FALSE(rig.instance->render({}).ok()) << broken;
		*mode = 0;
		EXPECT_TRUE(rig.instance->render({}).ok()) << broken;
	}
}

TEST(AegripAdapter, AnAbortEndsTheRender)
{
	auto rows = std::make_shared<std::atomic<int>>(0);
	Rig rig([rows](Probe& probe) {
		probe.work = [rows](const Probe&, const RenderFrame& frame) {
			return frame.forEachRow([rows](int, int, std::span<PixelF>) { ++*rows; });
		};
	});
	rig.instance->abortFlag = true;
	(void)rig.instance->render({});
	EXPECT_EQ(rows->load(), 0);
	rig.instance->abortFlag = false;
	EXPECT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(rows->load(), kHigh);
}

TEST(AegripAdapter, ABrokenDeclarationFailsTheLoad)
{
	class Wrong : public Effect {
		void setup(EffectDescriptor& descriptor) override { descriptor.name = "Wrong"; }
	};
	ofxgrip::PluginRegistry::instance().clear();
	const int index = registerEffect<Wrong>("com.belisoful.ofxgrip.test.wrong");
	mini::MiniHost host;
	EXPECT_NE(host.load(ofxgrip::PluginRegistry::instance().plugin(index), "/tmp/wrong.ofx.bundle"), kOfxStatOK);
	host.unload();
	ofxgrip::PluginRegistry::instance().clear();
}

TEST(AegripAdapter, AGpuFrameIsCopiedAndRenderedByTheKernel)
{
	auto copies = std::make_shared<bool>(true);
	Rig rig(
		[copies](Probe& probe) {
			probe.describe = [](EffectDescriptor& descriptor) { descriptor.rendersOnGpu = true; };
			probe.kernel.emplace(OFXGRIP_KERNEL(Soften));
			probe.work = [copies](const Probe& effect, const RenderFrame& frame) {
				return *copies ? frame.copy(Effect::kInput)
				               : effect.kernel->run(frame, {{"radius", 0.0}, {"edge", 1.0}, {"curve", 1.0}, {"hasMatte", false}}, {Effect::kInput, Effect::kInput});
			};
		},
		ofxgrip::testing::gpuHost());
	rig.instance->setInput("Source", places());
	for (const bool copy : {true, false}) {
		*copies = copy;
		int apis = 0;
		ofxgrip::testing::onEveryApi(*rig.instance, [&](const mini::RenderResult& result) {
			++apis;
			for (const auto& [x, y] : {std::pair{0, 0}, std::pair{40, 3}, std::pair{63, 31}}) {
				expectPixel(result, x, y, {static_cast<float>(x) / 128, static_cast<float>(y) / 128, 0.125f, 0.5f}, 1e-4f);
			}
		});
#if defined(__APPLE__)
		EXPECT_GE(apis, 2) << "the CPU and Metal";
#endif
	}
}

TEST(AegripAdapter, AKernelWithAWrongOrMissingKeyFailsTheRender)
{
	auto missing = std::make_shared<bool>(false);
	Rig rig([missing](Probe& probe) {
		probe.kernel.emplace(OFXGRIP_KERNEL(Soften));
		probe.work = [missing](const Probe& effect, const RenderFrame& frame) {
			return *missing ? effect.kernel->run(frame, {{"radius", 1.0}}) : effect.kernel->run(frame, {{"radius", 1.0}, {"edge", 1.0}, {"curve", 1.0}, {"hasMatte", false}, {"other", 1.0}});
		};
	});
	EXPECT_FALSE(rig.instance->render({}).ok());
	*missing = true;
	EXPECT_FALSE(rig.instance->render({}).ok());
}

TEST(AegripAdapter, AComponentOfOfxGripWorksOnTheEffect)
{
	Rig rig([](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.component<ofxgrip::MaskMix>(); };
		probe.work = [](const Probe&, const RenderFrame& frame) { return frame.forEachPixel([](int, int) { return PixelF{1, 1, 1, 1}; }); };
	});
	expectPixel(rig.instance->render({}), 5, 5, {1, 1, 1, 1});
	const std::vector<std::string> names = rig.instance->paramNames();
	const auto mix = std::find_if(names.begin(), names.end(), [](const std::string& name) { return name.find("mix") != std::string::npos || name.find("Mix") != std::string::npos; });
	ASSERT_NE(mix, names.end());
	rig.instance->setParam(*mix, {0});
	expectPixel(rig.instance->render({}), 5, 5, {0.5f, 0.25f, 0, 0.5f});
}

TEST(AegripAdapter, TheKeyedStateTravelsWithTheParameters)
{
	auto seen = std::make_shared<Bytes>();
	Rig rig([seen](Probe& probe) {
		probe.describe = [](EffectDescriptor& descriptor) { descriptor.state.emplace(); };
		probe.change = [](const Probe&, ParamChange& change) {
			InstanceState state = change.value(kInstanceState);
			state.entries["com.example.notes"] = {1, 2, 3};
			return change.set(kInstanceState, state);
		};
		probe.work = [seen](const Probe&, const RenderFrame& frame) {
			const Bytes* entry = frame.value(kInstanceState).find("com.example.notes");
			*seen = entry != nullptr ? *entry : Bytes{};
			return frame.copy(Effect::kInput);
		};
	});
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_TRUE(seen->empty());
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	rig.reopen();
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_EQ(*seen, (Bytes{1, 2, 3}));
}
