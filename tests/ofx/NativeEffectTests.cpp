// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// In-process tests of the native effect: an `ImageEffect` registered with the PluginRegistry is
// driven through the mini host, action by action.
#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/api/Names.hpp>
#include <ofxgrip/ofx/api/Properties.hpp>
#include <ofxgrip/ofx/api/SuiteApi.hpp>
#include <ofxgrip/ofx/components/Component.hpp>
#include <ofxgrip/ofx/effect/DialogRequest.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>
#include <ofxgrip/ofx/ext/Resolve.hpp>

#include "ofxColour.h"
#include "ofxDialog.h"
#include "ofxGPURender.h"
#include "ofxMultiThread.h"
#include "ofxParam.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <mutex>
#include <stdexcept>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

class Probe;

/*! What a test has the effect do, and what the effect saw. */
struct Script {
	std::function<void(EffectDescriptor&)> describe;
	std::function<void(ContextDescriptor&)> declare;
	std::function<void(ContextDescriptor&, Probe&)> addComponents;
	std::function<Error(Probe&)> created;
	std::function<Error(Probe&, const InstanceChangedArgs&)> changed;
	std::function<Error(Probe&, RenderFrame&)> render;
	std::function<std::optional<Identical>(const IsIdentityArgs&, const RenderSnapshot&)> identity;
	std::function<std::optional<RectD>(const RegionArgs&, const RenderSnapshot&)> definition;
	std::function<std::optional<ClipRegions>(const RegionArgs&)> interest;
	std::function<std::optional<ClipFrames>(Time)> frames;
	std::optional<ClipPreferences> preferences;
	std::optional<FrameRange> domain;
	std::optional<std::string> colourspace;
	std::function<std::unique_ptr<OverlayControl>(OverlayParameters&)> overlay;
	std::function<std::string(const ParamDeclaration&, double)> interpolate;
	Error hook;                        /*!< What every plain hook returns. */

	std::mutex mutex;
	std::vector<std::string> calls;
	RenderSnapshot snapshot;
	Probe* probe{nullptr};
	void call(const std::string& name)
	{
		std::lock_guard<std::mutex> lock(mutex);
		calls.push_back(name);
	}
	bool saw(const std::string& name) const { return std::find(calls.begin(), calls.end(), name) != calls.end(); }
};

/*! The running test's script. */
Script*& script()
{
	static Script* current = nullptr;
	return current;
}

class Probe final : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Native <Test> Effect";
		effect.grouping = "OfxGrip Tests";
		effect.contexts = {EffectKind::Filter, EffectKind::General, EffectKind::Generator, EffectKind::Transition, EffectKind::Retimer, EffectKind::Paint};
		if (script()->describe) {
			script()->describe(effect);
		}
	}
	void describeInContext(ContextDescriptor& context) override
	{
		gain = context.params().addDouble("gain").defaultValue(1).range(0, 10);
		if (script()->declare) {
			script()->declare(context);
		}
		if (script()->addComponents) {
			script()->addComponents(context, *this);
		}
	}
	Error created() override
	{
		script()->probe = this;
		script()->call("created");
		return script()->created ? script()->created(*this) : Error::none();
	}
	void destroyed() noexcept override { script()->call("destroyed"); }
	Error changesBegan() override { return plain("changesBegan"); }
	Error changesEnded() override { return plain("changesEnded"); }
	Error changed(const InstanceChangedArgs& change) override
	{
		script()->call("changed " + change.name);
		return script()->changed ? script()->changed(*this, change) : Error::none();
	}
	Error editBegan() override { return plain("editBegan"); }
	Error editEnded() override { return plain("editEnded"); }
	Error syncPrivateData() override { return plain("sync"); }
	void purgeCaches() override { script()->call("purge"); }
	void buildSnapshot(RenderSnapshotBuilder& builder) override { builder.setExtra("mine", Bytes{7}); }
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override { return script()->definition ? script()->definition(args, snapshot) : std::nullopt; }
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot&) override { return script()->interest ? script()->interest(args) : std::nullopt; }
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot&) override { return script()->frames ? script()->frames(time) : std::nullopt; }
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override { return script()->identity ? script()->identity(args, snapshot) : std::nullopt; }
	std::optional<ClipPreferences> clipPreferences() override { return script()->preferences; }
	std::optional<FrameRange> timeDomain() override { return script()->domain; }
	std::optional<std::string> outputColourspace(const std::vector<std::string>& preferred) override
	{
		for (const std::string& name : preferred) {
			script()->call("preferred " + name);
		}
		return script()->colourspace;
	}
	Error sequenceBegan(const SequenceRenderArgs&) override { return plain("sequenceBegan"); }
	Error sequenceEnded(const SequenceRenderArgs&) override { return plain("sequenceEnded"); }
	Error openGLAttached() override { return plain("openGLAttached"); }
	Error openGLDetached() override { return plain("openGLDetached"); }
	std::string interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time) override
	{
		return script()->interpolate ? script()->interpolate(param, amount) : ImageEffect::interpolateCustom(param, left, right, amount, time);
	}
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override { return script()->overlay ? script()->overlay(parameters) : nullptr; }
	Error render(RenderFrame& frame) override
	{
		{
			std::lock_guard<std::mutex> lock(script()->mutex);
			script()->snapshot = frame.snapshot;
		}
		if (script()->render) {
			return script()->render(*this, frame);
		}
		const InputImage* source = frame.source();
		const float factor = static_cast<float>(gain.in(frame.snapshot));
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					for (std::size_t c = 0; c < 4; ++c) {
						const float in = source != nullptr && source->connected ? readComponent(source->view.pixel(x, y), source->view.desc.depth, c) : 0.25f;
						writeComponent(frame.output.pixel(x, y), frame.output.desc.depth, c, in * factor);
					}
				}
			}
		});
	}

	DoubleParam gain;

private:
	static Error plain(const char* name)
	{
		script()->call(name);
		return script()->hook;
	}
};

class NativeEffect : public ::testing::Test {
protected:
	void SetUp() override
	{
		script() = &script_;
		PluginRegistry::instance().clear();
		EffectRegistration registration;
		registration.identifier = "com.belisoful.ofxgrip.test.native";
		registration.major = 3;
		registration.minor = 4;
		registration.deprecatedMajors = {2, 2, 3, 9};
		registration.onLoad = [this](const HostProfile&, LogService&) { script_.call("load"); };
		registration.onUnload = [this] { script_.call("unload"); };
		index_ = registerEffect<Probe>(std::move(registration));
		ASSERT_GE(index_, 0);
	}
	void TearDown() override
	{
		instance_.reset();
		if (host_) {
			host_->unload();
		}
		host_.reset();
		PluginRegistry::instance().clear();
		script() = nullptr;
	}
	OfxPlugin* plugin() const { return PluginRegistry::instance().plugin(index_); }
	void describe(const HostOptions& options = HostOptions::spec())
	{
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(plugin(), "/tmp/native.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
	}
	static Project project(int width = 16, int height = 8)
	{
		Project p;
		p.width = width;
		p.height = height;
		p.lastFrame = 9;
		return p;
	}
	void create(const char* context = kOfxImageEffectContextFilter, const std::string& page = {}, const Project& p = project())
	{
		instance_ = host_->createInstance(context, p, page);
		ASSERT_NE(instance_, nullptr);
		if (std::string_view(context) != kOfxImageEffectContextGenerator && std::string_view(context) != kOfxImageEffectContextGeneral && std::string_view(context) != kOfxImageEffectContextTransition) {
			instance_->setInput("Source", makeRampImage(p.width, p.height, BitDepth::Float));
		}
	}
	void start(const HostOptions& options = HostOptions::spec(), const char* context = kOfxImageEffectContextFilter, const std::string& page = {})
	{
		describe(options);
		create(context, page);
	}
	static float pixel(const RenderResult& r, int x, int y, std::size_t c = 0) { return readComponent(r.image.view().pixel(x, y), r.image.desc().depth, c); }

	Script script_;
	int index_{-1};
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

// ---- registration and description ------------------------------------------------------------

TEST_F(NativeEffect, RegistersOneRecordPerMajorVersion)
{
	EXPECT_EQ(PluginRegistry::instance().count(), 2);
	EXPECT_STREQ(plugin()->pluginIdentifier, "com.belisoful.ofxgrip.test.native");
	EXPECT_EQ(plugin()->pluginVersionMajor, 3u);
	EXPECT_EQ(plugin()->pluginVersionMinor, 4u);
	EXPECT_EQ(PluginRegistry::instance().plugin(index_ + 1)->pluginVersionMajor, 2u);
	EXPECT_EQ(registerEffect<Probe>({.identifier = "com.belisoful.ofxgrip.test.native"}), -1);
	EXPECT_EQ(registerEffect<Probe>({}), -1);
	EXPECT_EQ(registerEffect({.identifier = "com.belisoful.other"}, nullptr), -1);
}

TEST_F(NativeEffect, DescribesTheEffectAndItsContexts)
{
	script_.describe = [](EffectDescriptor& e) {
		e.threadSafety = ThreadSafety::InstanceSafe;
		e.sequentialRender = SequentialRender::Preferred;
		e.metalRender = true;
		e.overlay = true;
		e.tiles = false;
		e.clipPreferencesParams = {"gain", "mode"};
		resolve::declareNoSpatialAwareness(e);
	};
	describe();
	PropSet* p = host_->descriptorProps();
	EXPECT_EQ(p->getString(kOfxPropLabel), "Native  Test  Effect");
	EXPECT_EQ(p->getString(kOfxImageEffectPluginPropGrouping), "OfxGrip Tests");
	EXPECT_EQ(p->getString(kOfxImageEffectPluginRenderThreadSafety), kOfxImageEffectRenderInstanceSafe);
	EXPECT_EQ(p->getInt(kOfxImageEffectInstancePropSequentialRender), 2);
	EXPECT_EQ(p->getInt(kOfxImageEffectPropSupportsTiles, 1), 0);
	EXPECT_EQ(p->getString(kOfxImageEffectPropMetalRenderSupported), "true");
	EXPECT_EQ(p->getString(resolve::kPropNoSpatialAwareness), "true");
	EXPECT_NE(p->getPointer(kOfxImageEffectPluginPropOverlayInteractV2), nullptr);
	EXPECT_EQ(p->getString(kOfxImageEffectPropClipPreferencesSlaveParam, {}, 0), "gain");
	EXPECT_EQ(p->getString(kOfxImageEffectPropClipPreferencesSlaveParam, {}, 1), "mode");
	// The retimer reads its source at other times, so the effect declares temporal access.
	EXPECT_EQ(p->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	EXPECT_EQ(host_->describedContexts().size(), 6u);
	EXPECT_EQ(host_->contextProblems(), std::vector<std::string>{});
	EXPECT_NE(host_->contextParams(kOfxImageEffectContextFilter)->find("gain"), nullptr);
	EXPECT_NE(host_->contextParams(kOfxImageEffectContextFilter)->find(kInstanceStateParameterKey), nullptr);
	host_->unload();
	EXPECT_TRUE(script_.saw("load"));
	EXPECT_TRUE(script_.saw("unload"));
}

TEST_F(NativeEffect, AWrongDescriptionFailsTheDescribeAction)
{
	const auto status = [&] {
		MiniHost host(HostOptions::spec());
		EXPECT_EQ(host.load(plugin(), {}), kOfxStatOK);
		return host.describe();
	};
	script_.describe = [](EffectDescriptor& e) { e.label.clear(); };
	EXPECT_NE(status(), kOfxStatOK);
	script_.describe = [](EffectDescriptor&) { throw std::runtime_error("describe"); };
	EXPECT_EQ(status(), kOfxStatFailed);
	script_.describe = nullptr;
	script_.declare = [](ContextDescriptor& c) { c.params().addDouble("gain"); };
	EXPECT_NE(status(), kOfxStatOK);
}

TEST_F(NativeEffect, EveryParameterTypeReachesTheHost)
{
	script_.declare = [](ContextDescriptor& c) {
		ParamSetDescriptor& p = c.params();
		p.addDouble3D("d3").defaultValue({1, 2, 3});
		p.addInteger("i").defaultValue(4).range(0, 9);
		p.addInteger2D("i2").defaultValue({1, 2});
		p.addInteger3D("i3").defaultValue({1, 2, 3});
		p.addRGB("rgb").defaultValue({0.1, 0.2, 0.3});
		p.addRGBA("rgba");
		p.addBoolean("b").defaultValue(true);
		p.addChoice("c").option("One", 5).option("Two").defaultIndex(1);
		p.addStrChoice("sc").option("a", "Letter A").option("b", "Letter B").defaultValue("b");
		p.addString("s").defaultValue("text").mode(StringMode::MultiLine);
		p.addBytes("by").defaultValue({1, 2, 3});
		p.addCustom("cu").defaultValue("{}");
		p.addParametric("curve").curves(2).point(1, 0, 1).point(1, 1, 0).curveLabels({"A", "B"}).curveColours({{1, 0, 0}, {0, 1, 0}});
		p.addPushButton("button");
		p.addPage("page").child(ParamHandle{"i", 1}).skipRow().child(ParamHandle{"b", 1});
	};
	HostOptions options;
	options.apiMinor = 5;
	options.supportsStrChoice = true;
	options.supportsParametric = true;
	options.maxPages = 1;
	start(options);
	const minihost::ParamSet* described = host_->contextParams(kOfxImageEffectContextFilter);
	EXPECT_EQ(described->find("page")->props().getStrings(kOfxParamPropPageChild), (std::vector<std::string>{"i", kOfxParamPageSkipRow, "b"}));
	EXPECT_EQ(described->find("c")->props().getInts(kOfxParamPropChoiceOrder), (std::vector<int>{5, 1}));
	EXPECT_EQ(described->find("sc")->props().getStrings(kOfxParamPropChoiceEnum), (std::vector<std::string>{"a", "b"}));
	EXPECT_EQ(described->find("rgba")->props().getDoubles(kOfxParamPropDefault), (std::vector<double>{0, 0, 0, 1}));

	ofxgrip::ParamSet& params = script_.probe->params();
	const auto value = [&](const char* name) {
		Value out;
		EXPECT_TRUE(params.read(params.declaration(name)->id, 0.0, out).ok()) << name;
		return out;
	};
	EXPECT_EQ(value("d3"), Value(Point3D{1, 2, 3}));
	EXPECT_EQ(value("i").toInt(0), 4);
	EXPECT_EQ(value("i2"), Value(Point2D{1, 2}));
	EXPECT_EQ(value("rgb"), Value(RGB{0.1, 0.2, 0.3}));
	EXPECT_TRUE(value("b").toBool());
	EXPECT_EQ(value("c").toInt(0), 1);
	EXPECT_EQ(value("sc"), Value("b"));
	EXPECT_EQ(value("s"), Value("text"));
	EXPECT_EQ(value("by"), Value(Bytes{1, 2, 3}));
	Value none;
	EXPECT_EQ(params.read(params.declaration("button")->id, 0.0, none).code(), ErrorCode::Unsupported);

	// A render reads the curves from the snapshot.
	ASSERT_TRUE(instance_->render({}).ok());
	const ParametricParam curve{{"curve", 1}};
	EXPECT_NEAR(curve.in(script_.snapshot, 0, 0.3), 0.3, 1e-9);
	EXPECT_NEAR(curve.in(script_.snapshot, 1, 0.3), 0.7, 1e-9);
}

TEST_F(NativeEffect, AHostWithoutATypeLeavesTheParameterOut)
{
	script_.declare = [](ContextDescriptor& c) {
		c.params().addBytes("bytes");
		c.params().addStrChoice("words").option("x", "X");
		c.params().addParametric("curve").point(0, 0, 0.5).point(0, 1, 1);
		const Integer2DParam grid = c.params().addInteger2D("grid").defaultValue({3, 4});
		c.params().addPage("page").child(ParamHandle{"bytes", 1}).child(grid);
	};
	start(HostOptions::resolve21());
	EXPECT_EQ(instance_->param("page")->props().getStrings(kOfxParamPropPageChild), std::vector<std::string>{"grid"});
	EXPECT_EQ(instance_->param("bytes"), nullptr);
	EXPECT_EQ(instance_->param("words"), nullptr);
	EXPECT_EQ(instance_->param("curve"), nullptr);
	EXPECT_EQ(instance_->param("grid")->type(), kOfxParamTypeDouble2D);
	ofxgrip::ParamSet& params = script_.probe->params();
	Value value;
	ASSERT_TRUE(params.read(params.declaration("words")->id, std::nullopt, value).ok());
	EXPECT_EQ(value, Value("x"));
	EXPECT_EQ(params.write(params.declaration("words")->id, std::nullopt, Value("x")).code(), ErrorCode::Unsupported);
	ASSERT_TRUE(instance_->render({}).ok());
	EXPECT_NEAR((ParametricParam{{"curve", 1}}).in(script_.snapshot, 0, 0.5), 0.75, 1e-9);
}

// ---- the instance -----------------------------------------------------------------------------

TEST_F(NativeEffect, ADescribingObjectIsNoInstance)
{
	Probe probe;
	EXPECT_THROW(probe.host(), OfxGripException);
	EXPECT_THROW(probe.params(), OfxGripException);
	EXPECT_THROW(probe.snapshotAt({}), OfxGripException);
}

TEST_F(NativeEffect, AnInstanceKnowsItsContextClipsAndBundle)
{
	script_.declare = [](ContextDescriptor& c) {
		if (c.context() == EffectKind::Filter) {
			c.addClip("Mask").mask().components({Components::Alpha}).label("Matte");
		}
	};
	start();
	const Probe& probe = *script_.probe;
	EXPECT_EQ(probe.context(), EffectKind::Filter);
	EXPECT_EQ(probe.bundlePath(), "/tmp/native.ofx.bundle");
	ASSERT_EQ(probe.clips().size(), 2u);
	EXPECT_TRUE(probe.clip("Source").connected());
	EXPECT_FALSE(probe.clip(ClipHandle{"Mask"}).connected());
	EXPECT_EQ(probe.clip("Source").depth(), BitDepth::Float);
	EXPECT_EQ(probe.clip("Source").components(), Components::RGBA);
	instance_.reset();
	EXPECT_TRUE(script_.saw("destroyed"));
}

TEST_F(NativeEffect, ACreationThatFailsLeavesNoInstance)
{
	describe();
	script_.created = [](Probe&) { return Error::make(ErrorCode::Failed, "no"); };
	EXPECT_EQ(host_->createInstance(kOfxImageEffectContextFilter, project()), nullptr);
	script_.created = [](Probe&) -> Error { throw std::runtime_error("no"); };
	EXPECT_EQ(host_->createInstance(kOfxImageEffectContextFilter, project()), nullptr);
	EXPECT_FALSE(script_.saw("destroyed"));
	// A declaration that differs from the description fails too.
	script_.created = nullptr;
	script_.declare = [](ContextDescriptor& c) { c.params().addDouble("late"); };
	EXPECT_EQ(host_->createInstance(kOfxImageEffectContextFilter, project()), nullptr);
	script_.declare = nullptr;
	EXPECT_NE(host_->createInstance(kOfxImageEffectContextFilter, project()), nullptr);
}

TEST_F(NativeEffect, TheInstanceActionsReachTheirHooks)
{
	start();
	EXPECT_EQ(instance_->instanceChanged("gain"), kOfxStatOK);
	EXPECT_EQ(instance_->clipChanged("Source"), kOfxStatOK);
	EXPECT_EQ(instance_->beginInstanceEdit(), kOfxStatOK);
	EXPECT_EQ(instance_->endInstanceEdit(), kOfxStatOK);
	EXPECT_EQ(instance_->syncPrivateData(), kOfxStatOK);
	EXPECT_EQ(instance_->purgeCaches(), kOfxStatOK);
	EXPECT_EQ(instance_->openGLContextAttached(), kOfxStatOK);
	EXPECT_EQ(instance_->openGLContextDetached(), kOfxStatOK);
	EXPECT_TRUE(instance_->render({}).ok());
	for (const char* name : {"changesBegan", "changed gain", "changed Source", "changesEnded", "editBegan", "editEnded", "sync", "purge", "openGLAttached", "openGLDetached", "sequenceBegan", "sequenceEnded"}) {
		EXPECT_TRUE(script_.saw(name)) << name;
	}
	// Q-RESOLVE-035: a name the effect never declared.
	EXPECT_EQ(instance_->instanceChanged("elsewhere"), kOfxStatOK);
	EXPECT_FALSE(script_.saw("changed elsewhere"));

	script_.hook = Error::make(ErrorCode::Failed, "no");
	EXPECT_NE(instance_->beginInstanceEdit(), kOfxStatOK);
	EXPECT_NE(instance_->syncPrivateData(), kOfxStatOK);
	EXPECT_NE(instance_->openGLContextAttached(), kOfxStatOK);
	script_.hook = Error::cancelled();
	EXPECT_EQ(instance_->syncPrivateData(), kOfxStatOK);
}

TEST_F(NativeEffect, TheEffectsOwnWriteIsNotAChange)
{
	script_.changed = [](Probe& p, const InstanceChangedArgs&) { return p.params().set(p.gain, 5); };
	HostOptions options;
	options.changeInsideParamSet = true;
	start(options);
	ASSERT_EQ(instance_->instanceChanged("gain"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "gain"), std::vector<double>{5});
	EXPECT_EQ(std::count(script_.calls.begin(), script_.calls.end(), "changed gain"), 1);
}

TEST_F(NativeEffect, StateSurvivesASaveAndReopen)
{
	script_.created = [](Probe& p) { return p.host().state().store("mine", Bytes{1, 2}); };
	start();
	const std::string state = stringValue(*instance_, kInstanceStateParameterKey);
	instance_.reset();
	Bytes found;
	script_.created = [&found](Probe& p) { return p.host().state().load("mine", found); };
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, project(), {}, [&state](minihost::ParamSet& set) { set.find(kInstanceStateParameterKey)->setStringValue(state); });
	ASSERT_NE(instance_, nullptr);
	EXPECT_EQ(found, (Bytes{1, 2}));
}

TEST_F(NativeEffect, ANormalizedDefaultIsConvertedOnceWhereTheHostCannot)
{
	script_.declare = [](ContextDescriptor& c) {
		c.params().addDouble2D("center").doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.25});
		c.params().addDouble("height").doubleType(DoubleType::Y).defaultCoordinates(CoordinateSystem::Normalised).defaultValue(0.5);
		c.params().addDouble3D("depth").defaultCoordinates(CoordinateSystem::Normalised).defaultValue({1, 1, 7});
	};
	start(HostOptions::resolve21());
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{8, 2}));
	EXPECT_EQ(numericValue(*instance_, "height"), std::vector<double>{4});
	EXPECT_EQ(numericValue(*instance_, "depth"), (std::vector<double>{16, 8, 7}));
	const std::string state = stringValue(*instance_, kInstanceStateParameterKey);
	instance_.reset();

	// A person set the center to the value of the raw default, and the saved record keeps it.
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, project(), {}, [&state](minihost::ParamSet& set) {
		set.find(kInstanceStateParameterKey)->setStringValue(state);
		set.find("center")->setNumericValue({0.5, 0.25});
	});
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{0.5, 0.25}));
	// A project whose state was lost keeps a value that is not the default.
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, project(), {}, [](minihost::ParamSet& set) { set.find("center")->setNumericValue({3, 3}); });
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{3, 3}));
	const std::string kept = stringValue(*instance_, kInstanceStateParameterKey);
	instance_.reset();

	// The project grew: a converted default follows it, and a person's value does not.
	const auto reopened = [&](const std::string& saved, const std::vector<double>& center) {
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project(32, 16), {}, [&](minihost::ParamSet& set) {
			set.find(kInstanceStateParameterKey)->setStringValue(saved);
			set.find("center")->setNumericValue(center);
		});
		return numericValue(*instance_, "center");
	};
	EXPECT_EQ(reopened(state, {8, 2}), (std::vector<double>{16, 4}));
	EXPECT_EQ(reopened(state, {9, 2}), (std::vector<double>{9, 2}));
	EXPECT_EQ(reopened(kept, {3, 3}), (std::vector<double>{3, 3}));
	instance_.reset();

	// A later version adds a normalized parameter to a saved project.
	const auto declared = script_.declare;
	script_.declare = [declared](ContextDescriptor& c) {
		declared(c);
		c.params().addDouble2D("pivot").defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5});
	};
	host_->unload();
	describe(HostOptions::resolve21());
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, project(), {}, [&state](minihost::ParamSet& set) {
		set.find(kInstanceStateParameterKey)->setStringValue(state);
		set.find("center")->setNumericValue({8, 2});
	});
	EXPECT_EQ(numericValue(*instance_, "pivot"), (std::vector<double>{8, 4}));
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{8, 2}));

	instance_.reset();
	host_->unload();
	start();
	// This host converts the default itself, and the framework leaves its value alone.
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{8, 2}));
	EXPECT_EQ(instance_->param("center")->keyCount(), 0);
}

TEST_F(NativeEffect, TheColorPageStateWriteIsRepeated)
{
	start(HostOptions::resolve21(), kOfxImageEffectContextFilter, "Color");
	EXPECT_EQ(stringValue(*instance_, kInstanceStateParameterKey), "");
	EXPECT_FALSE(instance_->prepareToSave());
	ASSERT_TRUE(instance_->render({}).ok());
	EXPECT_TRUE(instance_->prepareToSave());
	EXPECT_NE(stringValue(*instance_, kInstanceStateParameterKey), "");
}

TEST_F(NativeEffect, ADefaultPlacedAtReducedPlaybackMovesToTheFullSize)
{
	script_.declare = [](ContextDescriptor& c) { c.params().addDouble2D("center").defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5}); };
	describe(HostOptions::resolve21());
	create(kOfxImageEffectContextFilter, "Edit", project(8, 4));
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{4, 2}));
	instance_->props().setDoubles(kOfxImageEffectPropProjectSize, {16, 8});
	RectD rod;
	instance_->regionOfDefinition(0, {1, 1}, rod);
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{4, 2}));
	// A render cannot write the move, and it draws at the moved place.
	const ParameterId center = script_.probe->params().declaration("center")->id;
	RenderRequest request;
	request.window = RectI{0, 0, 8, 4};
	ASSERT_TRUE(instance_->render(request).ok());
	ASSERT_NE(script_.snapshot.value(center), nullptr);
	EXPECT_EQ(script_.snapshot.value(center)->as<Point2D>(), (Point2D{8, 4}));
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{4, 2}));
	instance_->instanceChanged("gain");
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{8, 4}));
	// Back at the reduced size the full size stays the reference.
	instance_->props().setDoubles(kOfxImageEffectPropProjectSize, {8, 4});
	instance_->syncPrivateData();
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{8, 4}));
}

TEST_F(NativeEffect, APositionTheUserSetStaysWhenTheProjectGrows)
{
	script_.declare = [](ContextDescriptor& c) { c.params().addDouble2D("center").defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5}); };
	describe(HostOptions::resolve21());
	create(kOfxImageEffectContextFilter, "Color", project(8, 4));
	instance_->param("center")->setNumericValue({1, 3});
	instance_->props().setDoubles(kOfxImageEffectPropProjectSize, {16, 8});
	const ParameterId center = script_.probe->params().declaration("center")->id;
	RenderRequest request;
	request.window = RectI{0, 0, 8, 4};
	ASSERT_TRUE(instance_->render(request).ok());
	ASSERT_NE(script_.snapshot.value(center), nullptr);
	EXPECT_EQ(script_.snapshot.value(center)->as<Point2D>(), (Point2D{1, 3}));
	instance_->syncPrivateData();
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{1, 3}));
}

TEST_F(NativeEffect, AConvertedPositionTheUserTypesAgainStaysWhenTheProjectGrows)
{
	script_.declare = [](ContextDescriptor& c) { c.params().addDouble2D("center").defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5}); };
	describe(HostOptions::resolve21());
	create(kOfxImageEffectContextFilter, "Color", project(8, 4));
	ASSERT_EQ(numericValue(*instance_, "center"), (std::vector<double>{4, 2}));
	instance_->instanceChanged("center");
	instance_->props().setDoubles(kOfxImageEffectPropProjectSize, {16, 8});
	const ParameterId center = script_.probe->params().declaration("center")->id;
	RenderRequest request;
	request.window = RectI{0, 0, 8, 4};
	ASSERT_TRUE(instance_->render(request).ok());
	ASSERT_NE(script_.snapshot.value(center), nullptr);
	EXPECT_EQ(script_.snapshot.value(center)->as<Point2D>(), (Point2D{4, 2}));
	instance_->syncPrivateData();
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{4, 2}));
}

TEST_F(NativeEffect, AnUndeclaredContextGetsTheMainOne)
{
	describe();
	// After the next load the effect no longer lists a context that the host keeps in its cache.
	script_.describe = [](EffectDescriptor& e) { e.contexts = {EffectKind::Filter}; };
	ASSERT_EQ(host_->load(plugin(), "/tmp/native.ofx.bundle"), kOfxStatOK);
	instance_ = host_->createInstance(kOfxImageEffectContextGeneral, project());
	ASSERT_NE(instance_, nullptr);
	EXPECT_EQ(script_.probe->context(), EffectKind::Filter);
	EXPECT_EQ(script_.probe->clips().size(), 1u);
}

// ---- questions --------------------------------------------------------------------------------

TEST_F(NativeEffect, AnEffectWithoutAnswersKeepsTheHostsDefaults)
{
	start();
	RectD rod;
	EXPECT_EQ(instance_->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod, (RectD{0, 0, 16, 8}));
	std::map<std::string, std::vector<FrameRange>> frames;
	EXPECT_EQ(instance_->framesNeeded(3, frames), kOfxStatReplyDefault);
	FrameRange range;
	EXPECT_EQ(instance_->timeDomain(range), kOfxStatReplyDefault);
	std::string colourspace;
	EXPECT_EQ(instance_->outputColourspace({"a"}, colourspace), kOfxStatReplyDefault);
	std::string clip;
	Time time = 0;
	EXPECT_FALSE(instance_->isIdentity(0, {1, 1}, {0, 0, 4, 4}, clip, time));
}

TEST_F(NativeEffect, TheAnswersReachTheHost)
{
	script_.definition = [](const RegionArgs& a, const RenderSnapshot& s) { return RectD{-1, -2, s.info().projectSize.x + a.time, 9}; };
	script_.frames = [](Time t) { return ClipFrames{{"Source", {{t - 1, t + 1}}}}; };
	script_.domain = FrameRange{5, 25};
	script_.colourspace = "lin_ap1";
	script_.identity = [](const IsIdentityArgs& a, const RenderSnapshot&) { return Identical{"", a.time + 2}; };
	start();
	RectD rod;
	ASSERT_EQ(instance_->regionOfDefinition(1, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod, (RectD{-1, -2, 17, 9}));
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance_->framesNeeded(3, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{2, 4}}));
	FrameRange range;
	ASSERT_EQ(instance_->timeDomain(range), kOfxStatOK);
	EXPECT_EQ(range, (FrameRange{5, 25}));
	std::string colourspace;
	ASSERT_EQ(instance_->outputColourspace({"a", "b"}, colourspace), kOfxStatOK);
	EXPECT_EQ(colourspace, "lin_ap1");
	EXPECT_TRUE(script_.saw("preferred b"));
	std::string clip;
	Time time = 0;
	EXPECT_TRUE(instance_->isIdentity(1, {1, 1}, {0, 0, 4, 4}, clip, time));
	EXPECT_EQ(clip, "Source");
	EXPECT_EQ(time, 3);
	script_.definition = [](const RegionArgs&, const RenderSnapshot&) -> std::optional<RectD> { throw OfxGripException(Error::make(ErrorCode::Memory, "region")); };
	EXPECT_EQ(instance_->regionOfDefinition(1, {1, 1}, rod), kOfxStatErrMemory);
}

TEST_F(NativeEffect, APartOfTheFrameKnowsTheWholeRegion)
{
	std::mutex mutex;
	std::vector<ImageDesc> seen;
	script_.render = [&](Probe&, RenderFrame& frame) {
		std::lock_guard<std::mutex> lock(mutex);
		seen.push_back(frame.output.desc);
		return Error::none();
	};
	script_.definition = [](const RegionArgs&, const RenderSnapshot&) { return RectD{-1, -2, 17, 9}; };
	start();
	RenderRequest request;
	request.window = {2, 1, 6, 5};
	for (const int tileSize : {0, 3}) {
		request.tileSize = tileSize;
		seen.clear();
		ASSERT_TRUE(instance_->render(request).ok());
		ASSERT_FALSE(seen.empty());
		for (const ImageDesc& desc : seen) {
			EXPECT_EQ(desc.regionOfDefinition, (RectI{-1, -2, 17, 9})) << "tiles of " << tileSize;
			EXPECT_EQ(desc.bounds.intersect(request.window), desc.bounds);
		}
	}
	// The region is in pixels, as the bounds are.
	request.tileSize = 0;
	request.renderScale = {0.5, 0.5};
	request.window = {1, 1, 3, 3};
	seen.clear();
	ASSERT_TRUE(instance_->render(request).ok());
	ASSERT_EQ(seen.size(), 1u);
	EXPECT_EQ(seen[0].regionOfDefinition, (RectI{-1, -1, 9, 5}));
	// An endless region ends with the project.
	script_.definition = [](const RegionArgs&, const RenderSnapshot&) {
		return RectD{kOfxFlagInfiniteMin, kOfxFlagInfiniteMin, kOfxFlagInfiniteMax, kOfxFlagInfiniteMax};
	};
	request.renderScale = {1, 1};
	seen.clear();
	ASSERT_TRUE(instance_->render(request).ok());
	ASSERT_EQ(seen.size(), 1u);
	const Point2D size = script_.snapshot.info().projectSize;
	EXPECT_EQ(seen[0].regionOfDefinition, (RectI{0, 0, static_cast<int>(size.x), static_cast<int>(size.y)}));
}

TEST_F(NativeEffect, TheClipPreferencesReachTheHost)
{
	ClipPreferences preferences;
	preferences.frameVarying = true;
	preferences.components["Source"] = Components::Alpha;
	script_.preferences = preferences;
	start();
	EXPECT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance_->frameVarying());
}

TEST_F(NativeEffect, AnImageThatChangesWithTheTimeIsStatedToTheHost)
{
	start();
	ASSERT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_FALSE(instance_->frameVarying());
	// The declaration counts with and without an answer of the effect's own.
	instance_.reset();
	script_.describe = [](EffectDescriptor& e) { e.frameVarying = true; };
	start();
	ASSERT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance_->frameVarying());
	script_.preferences.emplace().components["Source"] = Components::Alpha;
	ASSERT_EQ(instance_->clipPreferences(), kOfxStatOK);
	EXPECT_TRUE(instance_->frameVarying());
	EXPECT_EQ(instance_->clipProps("Source")->getString(kOfxImageEffectPropComponents), kOfxImageComponentAlpha);
}

TEST_F(NativeEffect, AGeneratorAsksResolveForItsDeepestDepth)
{
	const auto depthAsked = [this](const HostOptions& options, const char* context) {
		instance_.reset();
		start(options, context);
		instance_->clipProps("Output")->setString(kOfxImageEffectPropPixelDepth, kOfxBitDepthByte);
		EXPECT_EQ(instance_->clipPreferences(), kOfxStatOK);
		return instance_->clipProps("Output")->getString(kOfxImageEffectPropPixelDepth);
	};
	const auto severalDepths = [this] { return host_->descriptorProps()->getInt(kOfxImageEffectPropSupportsMultipleClipDepths, 0); };
	script_.describe = [](EffectDescriptor& e) { e.contexts = {EffectKind::Generator, EffectKind::General}; };
	EXPECT_EQ(depthAsked(HostOptions::resolve21(), kOfxImageEffectContextGenerator), kOfxBitDepthFloat);
	EXPECT_EQ(severalDepths(), 1);
	// Another host picks the depth itself.
	EXPECT_EQ(depthAsked(HostOptions::spec(), kOfxImageEffectContextGenerator), kOfxBitDepthByte);
	EXPECT_EQ(severalDepths(), 0);
	// The deepest depth the effect lists, not the first one.
	script_.describe = [](EffectDescriptor& e) {
		e.contexts = {EffectKind::Generator};
		e.depths = {BitDepth::UInt8, BitDepth::UInt16};
	};
	EXPECT_EQ(depthAsked(HostOptions::resolve21(), kOfxImageEffectContextGenerator), kOfxBitDepthShort);
	// The effect's own statement wins.
	script_.preferences.emplace().depths["Output"] = BitDepth::UInt8;
	EXPECT_EQ(depthAsked(HostOptions::resolve21(), kOfxImageEffectContextGenerator), kOfxBitDepthByte);
	script_.preferences.reset();
	// An effect that is a filter too follows its source.
	script_.describe = [](EffectDescriptor& e) { e.contexts = {EffectKind::Filter, EffectKind::Generator}; };
	EXPECT_EQ(depthAsked(HostOptions::resolve21(), kOfxImageEffectContextGenerator), kOfxBitDepthByte);
	EXPECT_EQ(severalDepths(), 0);
}

TEST_F(NativeEffect, AHostThatDoesNotTellTheTimeGivesTheChangesTime)
{
	std::vector<Time> seen;
	script_.changed = [&seen](Probe& p, const InstanceChangedArgs&) {
		seen.push_back(p.host().time().currentTime());
		return Error::none();
	};
	HostOptions options = HostOptions::resolve21();
	options.timeLineRefuses = true;
	start(options);
	EXPECT_EQ(script_.probe->host().time().currentTime(), 0.0);
	ASSERT_EQ(instance_->instanceChanged("gain", 5), kOfxStatOK);
	ASSERT_EQ(instance_->instanceChanged("gain", 7), kOfxStatOK);
	// A script's change states no time.
	ASSERT_EQ(instance_->instanceChanged("gain", -2000000000.0), kOfxStatOK);
	EXPECT_EQ(seen, (std::vector<Time>{5, 7, 7}));
	EXPECT_EQ(script_.probe->host().time().currentTime(), 7.0) << "a window asks outside a change";
	// A host that tells the time is believed.
	instance_.reset();
	seen.clear();
	start(HostOptions::resolve21());
	instance_->setCurrentTime(3);
	ASSERT_EQ(instance_->instanceChanged("gain", 5), kOfxStatOK);
	EXPECT_EQ(seen, std::vector<Time>{3});
}

TEST_F(NativeEffect, ResolveShowsTheTextOfAnError)
{
	script_.changed = [](Probe& p, const InstanceChangedArgs&) {
		EXPECT_FALSE(p.host().feedback().message(MessageKind::Error, "test", "No tracker here"));
		return Error::make(ErrorCode::Unsupported, "No tracker here");
	};
	// The host would replace the text of an error with its own. The failure stays in the status.
	start(HostOptions::resolve21());
	EXPECT_EQ(instance_->instanceChanged("gain"), kOfxStatErrUnsupported);
	ASSERT_EQ(instance_->messages().size(), 1u);
	EXPECT_EQ(instance_->messages()[0], std::string(kOfxMessageMessage) + "|test|No tracker here");
	instance_.reset();
	start();
	EXPECT_EQ(instance_->instanceChanged("gain"), kOfxStatErrUnsupported);
	ASSERT_EQ(instance_->messages().size(), 1u);
	EXPECT_EQ(instance_->messages()[0], std::string(kOfxMessageError) + "|test|No tracker here");
}

TEST_F(NativeEffect, ARetimerReadsTheFramesAroundItsSourceTime)
{
	script_.identity = [](const IsIdentityArgs&, const RenderSnapshot&) { return Identical{}; };
	start(HostOptions::spec(), kOfxImageEffectContextRetimer);
	instance_->setParam(kParamSourceTime, {4.5});
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance_->framesNeeded(2, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{4, 5}}));
	std::string clip;
	Time time = 0;
	ASSERT_TRUE(instance_->isIdentity(2, {1, 1}, {0, 0, 4, 4}, clip, time));
	EXPECT_EQ(time, 4.5);
}

// ---- render -----------------------------------------------------------------------------------

TEST_F(NativeEffect, RendersEveryDepthInTilesOnThreads)
{
	start();
	instance_->setParam("gain", {0.5});
	const std::shared_ptr<ImageBuffer> ramp = makeRampImage(16, 8, BitDepth::Float);
	for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		RenderRequest request;
		request.depth = depth;
		request.threads = 4;
		request.tileSize = 4;
		const RenderResult r = instance_->render(request);
		ASSERT_TRUE(r.ok());
		EXPECT_EQ(r.tileCount, 8);
		EXPECT_NEAR(pixel(r, 12, 5), readComponent(ramp->view().pixel(12, 5), BitDepth::Float, 0) * 0.5f, 0.01);
	}
	ASSERT_NE(script_.snapshot.extra("mine"), nullptr);
	EXPECT_EQ(script_.snapshot.info().projectSize, (Point2D{16, 8}));
}

TEST_F(NativeEffect, ADepthTheEffectLeavesOutIsRefused)
{
	script_.describe = [](EffectDescriptor& e) { e.depths = {BitDepth::UInt8, BitDepth::Float}; };
	start();
	EXPECT_TRUE(instance_->render({}).ok());
	RenderRequest half;
	half.depth = BitDepth::Half;
	EXPECT_FALSE(instance_->render(half).ok());
}

TEST_F(NativeEffect, ARenderChangesNoParameter)
{
	ErrorCode code = ErrorCode::None;
	script_.render = [&code](Probe& p, RenderFrame&) {
		code = p.params().set(p.gain, 3).code();
		return Error::none();
	};
	start();
	EXPECT_TRUE(instance_->render({}).ok());
	EXPECT_EQ(code, ErrorCode::WrongPhase);
	EXPECT_EQ(numericValue(*instance_, "gain"), std::vector<double>{1});
}

TEST_F(NativeEffect, AnExceptionInABandFailsTheRender)
{
	script_.render = [](Probe&, RenderFrame& frame) {
		return frame.forEachBand([](const RectI& band) {
			if (band.y1 > 0) {
				throw std::runtime_error("band");
			}
		});
	};
	RenderRequest request;
	request.window = {0, 0, 64, 64};
	for (const bool ownThreads : {false, true}) {
		HostOptions options;
		if (ownThreads) {
			options.withheldSuites.insert(kOfxMultiThreadSuite);
		}
		describe(options);
		create(kOfxImageEffectContextFilter, {}, project(64, 64));
		EXPECT_EQ(instance_->render(request).tileStatuses.front(), kOfxStatFailed);
		instance_.reset();
		host_->unload();
	}
}

TEST_F(NativeEffect, AnOpenEditDoesNotLetARenderWrite)
{
	Error direct;
	Error edited;
	std::atomic<int> refused{0};
	std::atomic<int> bands{0};
	script_.render = [&](Probe& p, RenderFrame& frame) {
		direct = p.params().set(p.gain, 5.0);
		edited = p.host().beginEdit("render");
		return frame.forEachBand([&](const RectI&) {
			++bands;
			refused += p.host().canWrite() ? 0 : 1;
		});
	};
	HostOptions options;
	options.withheldSuites.insert(kOfxMultiThreadSuite);
	start(options);
	{
		const HostInstance::PhaseScope scope(Phase::Interact);
		ASSERT_TRUE(script_.probe->host().beginEdit("drag").ok());
	}
	RenderRequest request;
	request.window = {0, 0, 16, 8};
	ASSERT_TRUE(instance_->render(request).ok());
	EXPECT_EQ(direct.code(), ErrorCode::WrongPhase);
	EXPECT_EQ(edited.code(), ErrorCode::WrongPhase);
	EXPECT_GT(bands.load(), 0);
	EXPECT_EQ(refused.load(), bands.load());
	EXPECT_EQ(numericValue(*instance_, "gain"), std::vector<double>{1});
	EXPECT_EQ(instance_->editDepth(), 1);
	script_.probe->host().endEdit();
}

TEST_F(NativeEffect, AFailedRenderFailsAndACancelledOneDoesNot)
{
	start();
	script_.render = [](Probe&, RenderFrame&) { return Error::make(ErrorCode::Memory, "no"); };
	EXPECT_EQ(instance_->render({}).tileStatuses.front(), kOfxStatErrMemory);
	script_.render = [](Probe&, RenderFrame&) { return Error::cancelled(); };
	EXPECT_TRUE(instance_->render({}).ok());
	script_.render = [](Probe&, RenderFrame&) -> Error { throw 3; };
	EXPECT_EQ(instance_->render({}).tileStatuses.front(), kOfxStatFailed);
}

TEST_F(NativeEffect, ATemporalClipIsReadAtOtherTimes)
{
	script_.declare = [](ContextDescriptor& c) {
		if (c.context() == EffectKind::Filter) {
			c.clip("Source").temporalAccess();
		}
	};
	float seen = 0;
	script_.render = [&seen](Probe&, RenderFrame& frame) {
		const InputImage* before = frame.inputAt("Source", frame.args.time - 1);
		seen = before != nullptr && before->connected ? readComponent(before->view.pixel(3, 3), before->view.desc.depth, 2) : -1;
		return Error::none();
	};
	start();
	const std::shared_ptr<ImageBuffer> other = makeRampImage(16, 8, BitDepth::Float);
	writeComponent(other->view().pixel(3, 3), BitDepth::Float, 2, 9);
	instance_->setInputAt("Source", 4, other);
	RenderRequest request;
	request.time = 5;
	ASSERT_TRUE(instance_->render(request).ok());
	EXPECT_EQ(seen, 9);
}

TEST_F(NativeEffect, AnOpenGLRenderHasNoImages)
{
	bool openGL = false;
	bool images = true;
	script_.render = [&](Probe&, RenderFrame& frame) {
		openGL = frame.args.openGLEnabled;
		images = frame.output.data != nullptr || !frame.inputs.empty();
		return Error::none();
	};
	script_.describe = [](EffectDescriptor& e) { e.openGLRender = true; };
	start();
	EXPECT_EQ(instance_->renderInOpenGL({}), kOfxStatOK);
	EXPECT_TRUE(openGL);
	EXPECT_FALSE(images);
}

TEST_F(NativeEffect, ATransitionAndAGeneratorRender)
{
	describe();
	create(kOfxImageEffectContextGenerator);
	const RenderResult generated = instance_->render({});
	ASSERT_TRUE(generated.ok());
	EXPECT_FLOAT_EQ(pixel(generated, 1, 1), 0.25f);
	create(kOfxImageEffectContextTransition);
	instance_->setInput("SourceFrom", makeRampImage(16, 8, BitDepth::Float));
	instance_->setInput("SourceTo", makeRampImage(16, 8, BitDepth::Float));
	RenderRequest request;
	request.time = 9;
	ASSERT_TRUE(instance_->render(request).ok());
	EXPECT_EQ(script_.snapshot.info().transition, std::optional<double>(1));
}

TEST_F(NativeEffect, TheColourspaceIsReadWhenTheEffectAsks)
{
	HostOptions options;
	options.apiMinor = 5;
	options.colourManagementStyle = kOfxImageEffectColourManagementFull;
	start(options);
	ASSERT_TRUE(instance_->render({}).ok());
	EXPECT_EQ(script_.snapshot.info().colourspace, "");
	instance_.reset();
	host_->unload();
	script_.describe = [](EffectDescriptor& e) { e.colourManagement = true; };
	start(options);
	ASSERT_TRUE(instance_->render({}).ok());
	EXPECT_EQ(script_.snapshot.info().colourspace, "lin_rec709_srgb");
}

// ---- components -------------------------------------------------------------------------------

namespace {

/*! Records its turns, and answers what the test gives it. */
class Part final : public Component {
public:
	Part(std::string name, int priority) : name_(std::move(name)), priority_(priority) {}
	int priority() const noexcept override { return priority_; }
	void describe(ContextDescriptor& context) override { amount_ = context.params().addDouble(name_ + "_amount").defaultValue(2); }
	Error created(ImageEffect&) override { return note("created"); }
	void destroyed(ImageEffect&) noexcept override { script()->call(name_ + " destroyed"); }
	Error changed(ImageEffect&, const InstanceChangedArgs&) override { return note("changed"); }
	Error flush(ImageEffect&) override { return note("flush"); }
	void sequenceBegan(ImageEffect&, const SequenceRenderArgs&) override { note("sequence"); }
	Error syncPrivateData(ImageEffect&) override { return note("sync"); }
	void purgeCaches(ImageEffect&) override { note("purge"); }
	void buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder) override { builder.setExtra(name_, Bytes{1}); }
	void regionOfDefinition(ImageEffect&, const RegionArgs&, const RenderSnapshot&, std::optional<RectD>& answer) override
	{
		if (answer) {
			answer->x2 += amount_.id != 0 ? 1 : 0;
		}
	}
	void regionsOfInterest(ImageEffect&, const RegionArgs&, const RenderSnapshot&, std::optional<ClipRegions>&) override { note("interest"); }
	void framesNeeded(ImageEffect&, Time time, const RenderSnapshot&, std::optional<ClipFrames>& answer) override { answer = ClipFrames{{"Source", {{time, time + 3}}}}; }
	void identity(ImageEffect&, const IsIdentityArgs&, const RenderSnapshot&, std::optional<Identical>& answer) override { answer.reset(); }
	void clipPreferences(ImageEffect&, std::optional<ClipPreferences>& answer) override { answer.emplace().frameVarying = true; }
	Error rendered(ImageEffect&, RenderFrame& frame) override
	{
		if (!frame.args.openGLEnabled) {
			writeComponent(frame.output.pixel(0, 0), frame.output.desc.depth, 0, static_cast<float>(amount_.in(frame.snapshot)));
		}
		return note("rendered");
	}
	std::optional<WatermarkConfiguration> watermark(ImageEffect&, const RenderSnapshot&) override { return mark; }
	std::optional<WatermarkConfiguration> mark;
	Error result;

private:
	Error note(const char* what)
	{
		script()->call(name_ + " " + what);
		return result;
	}
	std::string name_;
	int priority_;
	DoubleParam amount_;
};

}  // namespace

TEST_F(NativeEffect, ComponentsRunByPriorityAroundTheEffect)
{
	script_.addComponents = [](ContextDescriptor& c, Probe&) {
		c.add<Part>("late", 5);
		c.add<Part>("early", -5);
	};
	script_.definition = [](const RegionArgs&, const RenderSnapshot&) { return RectD{0, 0, 4, 4}; };
	script_.identity = [](const IsIdentityArgs&, const RenderSnapshot&) { return Identical{}; };
	start();
	EXPECT_EQ(script_.calls, (std::vector<std::string>{"load", "early created", "late created", "created", "early flush", "late flush"}));
	RectD rod;
	ASSERT_EQ(instance_->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod.x2, 6);
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance_->framesNeeded(1, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{1, 4}}));
	EXPECT_EQ(instance_->clipPreferences(), kOfxStatOK);
	RenderRequest request;
	request.window = {0, 0, 16, 8};
	const RenderResult r = instance_->render(request);
	ASSERT_TRUE(r.ok());
	EXPECT_FALSE(r.wasIdentity);
	EXPECT_FLOAT_EQ(pixel(r, 0, 0), 2);
	EXPECT_NE(script_.snapshot.extra("early"), nullptr);
	script_.calls.clear();
	instance_->instanceChanged("early_amount");
	instance_->syncPrivateData();
	instance_->purgeCaches();
	instance_.reset();
	EXPECT_EQ(script_.calls, (std::vector<std::string>{"changesBegan", "early changed", "late changed", "changed early_amount", "early flush", "late flush", "changesEnded", "early sync", "late sync", "sync", "early purge", "late purge", "purge", "destroyed", "late destroyed", "early destroyed"}));
}

TEST_F(NativeEffect, AFailedCreationDestroysTheComponentsItCreated)
{
	script_.addComponents = [](ContextDescriptor& c, Probe&) {
		c.add<Part>("first", 0);
		c.add<Part>("second", 1);
		c.add<Part>("third", 2).result = Error::make(ErrorCode::Value, "no");
	};
	describe();
	EXPECT_EQ(host_->createInstance(kOfxImageEffectContextFilter, project()), nullptr);
	EXPECT_EQ(script_.calls, (std::vector<std::string>{"load", "first created", "second created", "third created", "second destroyed", "first destroyed"}));
}

TEST_F(NativeEffect, AFailedSyncStillSavesTheState)
{
	Part* part = nullptr;
	script_.addComponents = [&part](ContextDescriptor& c, Probe&) { part = &c.add<Part>("part", 0); };
	start();
	part->result = Error::make(ErrorCode::Value, "no");
	ASSERT_TRUE(script_.probe->host().state().store("mine", Bytes{1}).ok());
	const std::string before = stringValue(*instance_, kInstanceStateParameterKey);
	EXPECT_NE(instance_->syncPrivateData(), kOfxStatOK);
	EXPECT_NE(stringValue(*instance_, kInstanceStateParameterKey), before);
	EXPECT_TRUE(script_.saw("sync"));
}

TEST_F(NativeEffect, AComponentsWatermarkMarksTheFrameOrFailsIt)
{
	Part* part = nullptr;
	script_.addComponents = [&part](ContextDescriptor& c, Probe&) { part = &c.add<Part>("mark", 0); };
	start();
	RenderRequest request;
	request.window = {0, 0, 16, 8};
	const RenderResult plain = instance_->render(request);
	WatermarkConfiguration mark = WatermarkConfiguration::unlicensed("DEMO");
	mark.fontSize = 8;
	part->mark = mark;
	const RenderResult marked = instance_->render(request);
	ASSERT_TRUE(marked.ok());
	EXPECT_NE(plain.image.bytes(), marked.image.bytes());
	EXPECT_NE(instance_->renderInOpenGL({}), kOfxStatOK);
	part->result = Error::make(ErrorCode::Failed, "no");
	EXPECT_FALSE(instance_->render(request).ok());
}

// ---- parameters -------------------------------------------------------------------------------

TEST_F(NativeEffect, KeyframesDerivativesAndCopies)
{
	DoubleParam other;
	script_.declare = [&other](ContextDescriptor& c) { other = c.params().addDouble("other"); };
	start(HostOptions::resolve21());
	Probe& p = *script_.probe;
	ofxgrip::ParamSet& params = p.params();
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	ASSERT_TRUE(params.set(p.gain, 0, 0.0).ok());
	ASSERT_TRUE(params.set(p.gain, 4, 2.0).ok());
	unsigned keys = 0;
	ASSERT_TRUE(params.keyCount(p.gain, keys).ok());
	EXPECT_EQ(keys, 2u);
	EXPECT_EQ(params.get(p.gain, 1.0), 2);
	std::vector<double> out;
	ASSERT_TRUE(params.derivative(p.gain, 1, out).ok());
	EXPECT_NEAR(out.at(0), 2, 1e-6);
	ASSERT_TRUE(params.integral(p.gain, 0, 4, out).ok());
	EXPECT_NEAR(out.at(0), 12, 1e-9);
	// Resolve's paramCopy does nothing (Q-RESOLVE-006), and the copy still works.
	ASSERT_TRUE(params.copy(other, p.gain, 10).ok());
	std::vector<Time> times;
	ASSERT_TRUE(params.keyTimes(other, times).ok());
	EXPECT_EQ(times, (std::vector<Time>{10, 12}));
	EXPECT_EQ(params.get(other, 12.0), 4);
	ASSERT_TRUE(params.copy(other, other, 1).ok());
	ASSERT_TRUE(params.keyTimes(other, times).ok());
	EXPECT_EQ(times, (std::vector<Time>{11, 13}));
	EXPECT_EQ(params.get(other, 13.0), 4);
	ASSERT_TRUE(params.copy(other, other, -1).ok());
	ASSERT_TRUE(params.deleteKey(other, 10).ok());
	ASSERT_TRUE(params.deleteAllKeys(p.gain).ok());
	ASSERT_TRUE(params.keyCount(p.gain, keys).ok());
	EXPECT_EQ(keys, 0u);
}

TEST_F(NativeEffect, TheFirstKeyframeStandsAloneOnAHostThatAddsOneAtItsOwnTime)
{
	// Q-RESOLVE-048: the Fusion page puts a key with the old value at the current time.
	HostOptions options = HostOptions::resolve21();
	options.firstKeyAddsKeyNow = true;
	start(options);
	Probe& p = *script_.probe;
	ofxgrip::ParamSet& params = p.params();
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	// The host's time is apart from the keys, on the first key, and on the last.
	for (const Time now : {2.0, 0.0, 4.0}) {
		SCOPED_TRACE(now);
		instance_->setCurrentTime(now);
		ASSERT_TRUE(params.deleteAllKeys(p.gain).ok());
		ASSERT_TRUE(params.set(p.gain, 5).ok());
		ASSERT_TRUE(params.set(p.gain, 1, 0.0).ok());
		ASSERT_TRUE(params.set(p.gain, 3, 4.0).ok());
		std::vector<Time> times;
		ASSERT_TRUE(params.keyTimes(p.gain, times).ok());
		EXPECT_EQ(times, (std::vector<Time>{0, 4}));
		EXPECT_EQ(params.get(p.gain, 0.0), 1);
		EXPECT_EQ(params.get(p.gain, 4.0), 3);
	}
	// A key the user added between two edits stays.
	{
		const ofxgrip::ParamSet::Edit edit(params, "Animate");
		ASSERT_TRUE(params.deleteAllKeys(p.gain).ok());
		ASSERT_TRUE(params.set(p.gain, 1, 0.0).ok());
		ASSERT_TRUE(params.set(p.gain, 3, 6.0).ok());
	}
	instance_->param("gain")->setNumericValueAt(2, {7});
	const ofxgrip::ParamSet::Edit edit(params, "Animate");
	ASSERT_TRUE(params.set(p.gain, 5, 8.0).ok());
	std::vector<Time> times;
	ASSERT_TRUE(params.keyTimes(p.gain, times).ok());
	EXPECT_EQ(times, (std::vector<Time>{0, 2, 6, 8}));
}

TEST_F(NativeEffect, TheControlsChangeOnTheInstance)
{
	ChoiceParam mode;
	script_.declare = [&mode](ContextDescriptor& c) { mode = c.params().addChoice("mode").option("A"); };
	start();
	Probe& p = *script_.probe;
	ofxgrip::ParamSet& params = p.params();
	EXPECT_TRUE(params.setLabel(p.gain, "Amount").ok());
	EXPECT_TRUE(params.setSecret(p.gain, true).ok());
	EXPECT_TRUE(params.setEnabled(p.gain, false).ok());
	EXPECT_TRUE(params.setRange(p.gain, 1, 3).ok());
	EXPECT_TRUE(params.setDisplayRange(p.gain, 1, 2).ok());
	EXPECT_TRUE(params.setOptions(mode, {{"X", {}, {}}, {"Y", {}, {}}}).ok());
	PropSet& props = instance_->param("gain")->props();
	EXPECT_EQ(props.getString(kOfxPropLabel), "Amount");
	EXPECT_EQ(props.getInt(kOfxParamPropSecret), 1);
	EXPECT_EQ(props.getInt(kOfxParamPropEnabled), 0);
	EXPECT_EQ(props.getDouble(kOfxParamPropMax), 3);
	EXPECT_EQ(props.getDouble(kOfxParamPropDisplayMax), 2);
	EXPECT_EQ(instance_->param("mode")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"X", "Y"}));
	EXPECT_FALSE(params.setLabel(ParamHandle{"none", 12345}, "x").ok());

	instance_.reset();
	host_->unload();
	start(HostOptions::resolve21());
	EXPECT_EQ(script_.probe->params().setOptions(mode, {{"X", {}, {}}}).code(), ErrorCode::Unsupported);
}

TEST_F(NativeEffect, CurvePointsAreEditedThroughTheSuite)
{
	ParametricParam curve;
	script_.declare = [&curve](ContextDescriptor& c) { curve = c.params().addParametric("curve").curves(2).point(0, 0, 1); };
	HostOptions options;
	options.supportsParametric = true;
	start(options);
	ofxgrip::ParamSet& params = script_.probe->params();
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	ASSERT_TRUE(params.addCurvePoint(curve, 0, 0, {1, 0}).ok());
	double value = 0;
	ASSERT_TRUE(params.curveValue(curve, 0, 0, 0.25, value).ok());
	EXPECT_DOUBLE_EQ(value, 0.75);
	ASSERT_TRUE(params.setCurvePoint(curve, 0, 0, 1, {1, 1}).ok());
	std::vector<Point2D> points;
	ASSERT_TRUE(params.curvePoints(curve, 0, 0, points).ok());
	EXPECT_EQ(points, (std::vector<Point2D>{{0, 1}, {1, 1}}));
	ASSERT_TRUE(params.deleteCurvePoint(curve, 0, 0).ok());
	ASSERT_TRUE(params.deleteCurvePoints(curve, 0).ok());
	ASSERT_TRUE(params.curvePoints(curve, 0, 0, points).ok());
	EXPECT_TRUE(points.empty());
	EXPECT_FALSE(params.deleteCurvePoint(curve, 0, 4).ok());
	EXPECT_FALSE(params.addCurvePoint(curve, 5, 0, {0, 0}).ok());
}

TEST_F(NativeEffect, AnObserverSeesAndChangesTheTraffic)
{
	class Observer final : public ParamObserver {
	public:
		Error beforeWrite(const ParamDeclaration&, std::optional<Time>, Value& value, bool& answered) override
		{
			if (value.toDouble() < 0) {
				return Error::make(ErrorCode::Value, "negative");
			}
			answered = value.toDouble() > 100;
			value = Value(value.toDouble() + 1);
			return Error::none();
		}
		void afterWrite(const ParamDeclaration&, std::optional<Time>, const Value& value) override { written = value.toDouble(); }
		void afterRead(const ParamDeclaration& param, std::optional<Time>, Value& value) override
		{
			if (param.name == "gain") {
				value = Value(value.toDouble() * 10);
			}
		}
		double written{0};
	} observer;
	script_.created = [&observer](Probe& p) {
		p.params().addObserver(observer);
		return p.params().set(p.gain, 2);
	};
	start();
	Probe& p = *script_.probe;
	EXPECT_EQ(observer.written, 3);
	EXPECT_EQ(p.params().get(p.gain), 30);
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	EXPECT_EQ(p.params().set(p.gain, -1).code(), ErrorCode::Value);
	EXPECT_TRUE(p.params().set(p.gain, 200).ok());
	EXPECT_EQ(numericValue(*instance_, "gain"), std::vector<double>{3});
}

TEST_F(NativeEffect, AnObserverSeesAndChangesTheControls)
{
	class Observer final : public ParamObserver {
	public:
		Error beforeControlChange(const ParamDeclaration&, ParamControlChange& change, bool& answered) override
		{
			if (change.label) {
				*change.label += "!";
			}
			if (change.range && change.range->low.front() < 0) {
				return Error::make(ErrorCode::Value, "negative");
			}
			answered = change.enabled.has_value();
			return Error::none();
		}
		void afterControlChange(const ParamDeclaration& param, const ParamControlChange& change) override
		{
			seen.push_back(param.name + (change.label ? " " + *change.label : change.secret ? " secret" : change.enabled ? " enabled" : change.options ? " options" : change.range->display ? " display" : " range"));
		}
		std::vector<std::string> seen;
	} observer;
	ChoiceParam mode;
	script_.declare = [&mode](ContextDescriptor& c) { mode = c.params().addChoice("mode").option("A"); };
	script_.created = [&observer](Probe& p) {
		p.params().addObserver(observer);
		return Error::none();
	};
	start();
	Probe& p = *script_.probe;
	ofxgrip::ParamSet& params = p.params();
	EXPECT_TRUE(params.setLabel(p.gain, "Amount").ok());
	EXPECT_TRUE(params.setSecret(p.gain, true).ok());
	EXPECT_TRUE(params.setEnabled(p.gain, false).ok());
	EXPECT_TRUE(params.setRange(p.gain, 1, 3).ok());
	EXPECT_TRUE(params.setDisplayRange(p.gain, 1, 2).ok());
	EXPECT_EQ(params.setRange(p.gain, -1, 5).code(), ErrorCode::Value);
	EXPECT_TRUE(params.setOptions(mode, {{"X", {}, {}}}).ok());
	EXPECT_EQ(observer.seen, (std::vector<std::string>{"gain Amount!", "gain secret", "gain range", "gain display", "mode options"}));
	PropSet& props = instance_->param("gain")->props();
	EXPECT_EQ(props.getString(kOfxPropLabel), "Amount!");
	EXPECT_EQ(props.getInt(kOfxParamPropEnabled), 1);
	EXPECT_EQ(props.getDouble(kOfxParamPropMax), 3);
}

TEST_F(NativeEffect, ACustomParameterInterpolates)
{
	script_.declare = [](ContextDescriptor& c) { c.params().addCustom("cu").defaultValue("0").animates(true); };
	HostOptions options;
	options.supportsCustomAnimation = true;
	start(options);
	Param* cu = instance_->param("cu");
	cu->setStringValueAt(0, "10");
	cu->setStringValueAt(4, "20");
	EXPECT_EQ(stringValue(*instance_, "cu", 2), interpolateCustomText("10", "20", 0.5));
	script_.interpolate = [](const ParamDeclaration& d, double amount) { return d.name + "@" + std::to_string(static_cast<int>(amount * 100)); };
	EXPECT_EQ(stringValue(*instance_, "cu", 1), "cu@25");
}

// ---- the overlay, the dialog, Resolve ---------------------------------------------------------

TEST_F(NativeEffect, TheOverlayReadsAndWritesParameters)
{
	OverlayParameters* access = nullptr;
	Double2DParam center;
	Double3DParam place;
	BytesParam path;
	StringParam text;
	script_.describe = [](EffectDescriptor& e) { e.overlay = true; };
	script_.declare = [&](ContextDescriptor& c) {
		center = c.params().addDouble2D("center");
		place = c.params().addDouble3D("place").defaultValue({1, 2, 3});
		path = c.params().addBytes("path");
		text = c.params().addString("text");
	};
	script_.overlay = [&](OverlayParameters& p) {
		access = &p;
		auto control = std::make_unique<OverlayControl>(p);
		control->addPart(std::make_unique<PointHandlePart>(1, center.id));
		return control;
	};
	HostOptions options;
	options.apiMinor = 5;
	start(options);
	ASSERT_TRUE(instance_->hasOverlay());
	EXPECT_EQ(instance_->overlayPenDown({0, 0}), kOfxStatOK);
	instance_->overlayPenMotion({5, 6});
	instance_->overlayPenUp({5, 6});
	EXPECT_EQ(numericValue(*instance_, "center"), (std::vector<double>{5, 6}));

	ASSERT_NE(access, nullptr);
	const HostInstance::PhaseScope scope(Phase::InstanceChanged);
	Point2D point;
	ASSERT_TRUE(access->getPoint(place.id, 0, point));
	EXPECT_EQ(point, (Point2D{1, 2}));
	ASSERT_TRUE(access->setPoint(place.id, 0, {8, 9}));
	EXPECT_EQ(numericValue(*instance_, "place"), (std::vector<double>{8, 9, 3}));
	const ParameterId gain = script_.probe->gain.id;
	double number = 0;
	ASSERT_TRUE(access->getNumber(gain, 0, number));
	EXPECT_EQ(number, 1);
	// A drag writes a keyframe only where there are keyframes.
	ASSERT_TRUE(access->setNumber(gain, 3, 2));
	EXPECT_EQ(instance_->param("gain")->keyCount(), 0);
	instance_->param("gain")->setNumericValueAt(0, {1});
	ASSERT_TRUE(access->setNumber(gain, 3, 2));
	EXPECT_EQ(instance_->param("gain")->keyCount(), 2);
	EXPECT_FALSE(access->getNumber(center.id, 0, number));
	EXPECT_FALSE(access->getPoint(gain, 0, point));
	EXPECT_FALSE(access->getPoint(99999, 0, point));
	EXPECT_FALSE(access->hostDrawsHandle(center.id));

	PathData shape;
	ASSERT_TRUE(access->getPath(path.id, 0, shape));
	for (const ParameterId id : {path.id, text.id}) {
		ASSERT_TRUE(access->setPath(id, 0, shape));
		PathData back;
		ASSERT_TRUE(access->getPath(id, 0, back));
		EXPECT_EQ(back.encode(), shape.encode());
	}
}

TEST_F(NativeEffect, AnInterpolationMayBringTheHostBack)
{
	StringParam other;
	script_.declare = [&other](ContextDescriptor& c) {
		c.params().addCustom("cu").defaultValue("0").animates(true);
		other = c.params().addCustom("other").defaultValue("0").animates(true);
	};
	script_.interpolate = [&](const ParamDeclaration& d, double) { return d.name == "cu" ? "cu+" + script_.probe->params().get(other, 1.0) : d.name; };
	HostOptions options;
	options.supportsCustomAnimation = true;
	start(options);
	for (const char* name : {"cu", "other"}) {
		instance_->param(name)->setStringValueAt(0, "10");
		instance_->param(name)->setStringValueAt(4, "20");
	}
	EXPECT_EQ(stringValue(*instance_, "cu", 1), "cu+other");
}

TEST_F(NativeEffect, AnOverlayOutlivesItsEffect)
{
	Double2DParam center;
	int draws = 0;
	class Counting final : public OverlayControl {
	public:
		Counting(OverlayParameters& parameters, int& draws) : OverlayControl(parameters), draws_(draws) {}
		void drawBackground(DrawKit&, const OverlayGeometry&) override { ++draws_; }

	private:
		int& draws_;
	};
	script_.describe = [](EffectDescriptor& e) { e.overlay = true; };
	script_.declare = [&](ContextDescriptor& c) { center = c.params().addDouble2D("center"); };
	script_.overlay = [&](OverlayParameters& p) {
		auto control = std::make_unique<Counting>(p, draws);
		control->addPart(std::make_unique<PointHandlePart>(1, center.id));
		return control;
	};
	HostOptions options;
	options.apiMinor = 5;
	options.destroysEffectBeforeOverlay = true;
	start(options);
	ASSERT_EQ(instance_->overlayDraw(), kOfxStatOK);
	EXPECT_EQ(draws, 1);
	ASSERT_EQ(instance_->overlayPenDown({0, 0}), kOfxStatOK);
	EXPECT_EQ(instance_->editDepth(), 1);
	// The effect goes in the middle of the drag, and the overlay draws once more.
	instance_.reset();
	EXPECT_EQ(draws, 1);
}

TEST_F(NativeEffect, ADialogRunsOnceWhenTheHostSaysSo)
{
	HostOptions options;
	options.dialogSuite = true;
	start(options);
	int runs = 0;
	ASSERT_TRUE(requestDialog(*script_.probe, [&runs] { ++runs; }).ok());
	EXPECT_EQ(runs, 0);
	EXPECT_EQ(host_->runDialogs(), kOfxStatOK);
	EXPECT_EQ(runs, 1);
	EXPECT_EQ(host_->runDialogs(), kOfxStatReplyDefault);
	// A pointer that is no request, and a request whose instance ended.
	int stranger = 0;
	EXPECT_EQ(host_->sendDialog(&stranger), kOfxStatReplyDefault);
	ASSERT_TRUE(requestDialog(*script_.probe, [&runs] { ++runs; }).ok());
	instance_.reset();
	EXPECT_EQ(host_->runDialogs(), kOfxStatReplyDefault);
	EXPECT_EQ(runs, 1);
	host_->unload();
	start();
	EXPECT_EQ(requestDialog(*script_.probe, [] {}).code(), ErrorCode::Unsupported);
}

TEST_F(NativeEffect, TheResolveModuleAnswersNothingElsewhere)
{
	start();
	EXPECT_FALSE(resolve::available(script_.probe->host().profile()));
	EXPECT_EQ(resolve::page(*script_.probe), resolve::Page::None);
	EXPECT_EQ(resolve::sourceFilePath(*script_.probe), std::nullopt);
	EXPECT_FALSE(resolve::thumbnail(script_.probe->clip("Source")));
	RenderArgs args;
	EXPECT_EQ(resolve::sourceFrame(args), std::nullopt);
	EXPECT_EQ(resolve::eye(args), resolve::Eye::MonoOrLeft);
	EXPECT_FALSE(resolve::planarImages(args));
}

TEST_F(NativeEffect, TheResolveModuleReadsWhatResolveStates)
{
	describe(HostOptions::resolve21());
	for (const auto& [name, page] : {std::pair{"Edit", resolve::Page::Edit}, std::pair{"Color", resolve::Page::Color}, std::pair{"Fusion", resolve::Page::Fusion}}) {
		create(kOfxImageEffectContextFilter, name);
		EXPECT_EQ(resolve::page(*script_.probe), page);
	}
	EXPECT_TRUE(resolve::available(script_.probe->host().profile()));
	instance_->props().setString(resolve::kPropSourceFilePath, "/media/a.mov");
	EXPECT_EQ(resolve::sourceFilePath(*script_.probe), "/media/a.mov");
	instance_->clipProps("Source")->setInt(resolve::kClipPropThumbnail, 1);
	EXPECT_TRUE(resolve::thumbnail(script_.probe->clip("Source")));
	RenderArgs args;
	args.resolveSourceFrame = 12;
	args.resolveEye = 1;
	args.resolvePlanar = true;
	EXPECT_EQ(resolve::sourceFrame(args), 12);
	EXPECT_EQ(resolve::eye(args), resolve::Eye::Right);
	EXPECT_TRUE(resolve::planarImages(args));
}

// ---- the raw API ------------------------------------------------------------------------------

TEST_F(NativeEffect, AMissingSuiteAnswersUnsupported)
{
	const Suites none;
	OfxPropertySetHandle set = nullptr;
	EXPECT_FALSE(ImageEffectApiV1(none).available());
	EXPECT_EQ(ImageEffectApiV1(none).propertySet(nullptr, set).code(), ErrorCode::Unsupported);
	EXPECT_EQ(DialogApiV1(none).notifyRedrawPending().code(), ErrorCode::Unsupported);
	EXPECT_FALSE(ImageEffectApiV1(none).abortRequested(nullptr));
	start();
	const Properties<EffectOwner> props(script_.probe->host().properties());
	EXPECT_EQ(props.get(prop::effect::kLabel), std::nullopt);
	EXPECT_EQ(props.get(prop::effect::kLabel, std::string("none")), "none");

	EXPECT_TRUE(script_.probe->clip("Source").regionOfDefinition(0));
}
