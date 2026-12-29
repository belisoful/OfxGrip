// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// In-process adapter tests: a test effect registered with the PluginRegistry is driven through
// the mini host, so every action, service, and quirk path runs without a bundle on disk.
#include <ofxgrip/gpu/KernelEngine.hpp>
#include <ofxgrip/ofx/KernelEffect.hpp>
#include <ofxgrip/core/CustomInterpolation.hpp>
#include <ofxgrip/core/FontCatalog.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/Presets.hpp>
#include <ofxgrip/core/ParameterExtension.hpp>
#include <ofxgrip/core/Plist.hpp>
#include <ofxgrip/core/ValueDictionary.hpp>
#include <ofxgrip/minihost/MiniHost.hpp>
#include <ofxgrip/ofx/Descriptor.hpp>
#include <ofxgrip/ofx/OfxHostServices.hpp>
#include <ofxgrip/ofx/Plugin.hpp>

#include "ofxParam.h"

#include "../WindowThreadPump.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <atomic>

using namespace ofxgrip;
using namespace ofxgrip::minihost;

namespace {

enum : ParameterId { kGain = 100, kEnabled = 101, kMode = 102, kLabel = 103, kCenter = 104, kColor = 105, kButton = 106, kGroup = 200, kInner = 201, kNoState = 300 };

EffectManifest testManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.belisoful.ofxgrip.test";
	m.identity.uuid = "TEST-UUID";
	m.identity.name = "Test <Effect>";
	m.identity.grouping = "OfxGrip Tests";
	m.identity.description = "A test effect";
	m.identity.kind = EffectKind::Filter;
	m.identity.extraContexts = {EffectKind::General};
	m.version = Version{1, 2, 0};
	m.capabilities.depths = {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float};
	m.parameters.push_back(ParameterSpec::floatParam(kGain, "gain", "Gain", 1.0, 0.0, 10.0).withDisplayRange(0, 2));
	m.parameters.push_back(ParameterSpec::boolParam(kEnabled, "enabled", "Enabled", true));
	m.parameters.push_back(ParameterSpec::menuParam(kMode, "mode", "Mode", {{"a", "A"}, {"b", "B"}}, 1));
	m.parameters.push_back(ParameterSpec::stringParam(kLabel, "label", "Label", "hello"));
	m.parameters.push_back(ParameterSpec::pointParam(kCenter, "center", "Center", {3, 4}));
	m.parameters.push_back(ParameterSpec::rgbaParam(kColor, "color", "Color", {1, 0.5, 0.25, 1}));
	m.parameters.push_back(ParameterSpec::buttonParam(kButton, "button", "Button"));
	m.parameters.push_back(ParameterSpec::groupParam(kGroup, "group", "Group", {ParameterSpec::intParam(kInner, "inner", "Inner", 5, 0, 10)}).withFlags(HostFlags(HostFlag::Collapsed)));
	ParameterSpec unranged;
	unranged.id = kNoState;
	unranged.key = "unranged";
	unranged.type = ParameterType::Float;
	unranged.label = "Unranged";
	unranged.defaultValue = 0.5;
	unranged.appFlags = AppFlags(AppFlag::NoState);
	m.parameters.push_back(unranged);
	return m;
}

struct Trace {
	std::atomic<int> creates{0};
	std::atomic<int> changes{0};
	std::atomic<int> clicks{0};
	std::atomic<int> renders{0};
	std::atomic<int> snapshots{0};
	std::vector<EventId> events;
	std::mutex mutex;
	std::string lastPage;
	std::string lastChangedName;
	double lastGainAtRender{-1};
	std::vector<unsigned> threadIndices;
	bool sawDisconnectedSource{false};
	void reset()
	{
		creates = 0;
		changes = 0;
		clicks = 0;
		renders = 0;
		snapshots = 0;
		events.clear();
		lastPage.clear();
		lastChangedName.clear();
		lastGainAtRender = -1;
		threadIndices.clear();
		sawDisconnectedSource = false;
	}
};

Trace& trace()
{
	static Trace t;
	return t;
}

class Recorder final : public Extension {
public:
	std::string name() const override { return "Recorder"; }
	std::vector<EventId> interests() const override
	{
		return {EventId::CreateInstance, EventId::FinishSetup, EventId::AddedToDocument, EventId::InstanceChanged, EventId::ParameterClicked, EventId::Flush, EventId::BuildSnapshot, EventId::Render, EventId::DestroyInstance, EventId::ApiSetValuePre, EventId::ApiGetValue};
	}
	void handle(Event& e) override
	{
		std::lock_guard<std::mutex> lock(trace().mutex);
		trace().events.push_back(e.id);
		if (e.id == EventId::BuildSnapshot) {
			static_cast<SnapshotEvent&>(e).builder.setExtra("recorder", Bytes{42});
		}
		if (e.id == EventId::ApiSetValuePre) {
			auto& api = static_cast<ApiEvent&>(e);
			if (api.parameter == kLabel && api.value.is<std::string>() && api.value.as<std::string>() == "veto") {
				e.error = Error::make(ErrorCode::Value, "vetoed");
			}
		}
	}
};

class TestEffect final : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override { system.load(std::make_unique<Recorder>()); }
	Error onCreate() override
	{
		trace().creates++;
		std::lock_guard<std::mutex> lock(trace().mutex);
		trace().lastPage = ofxServices().resolvePage();
		return Error::none();
	}
	Error onInstanceChanged(const ChangeEvent& change) override
	{
		trace().changes++;
		std::lock_guard<std::mutex> lock(trace().mutex);
		trace().lastChangedName = change.name;
		return Error::none();
	}
	Error onParameterClicked(ParameterId id) override
	{
		if (id == kButton) {
			trace().clicks++;
			services().persistence().store("clicks", Bytes{static_cast<std::uint8_t>(trace().clicks.load())});
			services().feedback().message(MessageKind::Message, "clicked", "button clicked");
		}
		return Error::none();
	}
	Error onBuildSnapshot(RenderSnapshotBuilder& builder, const RenderInfo&) override
	{
		trace().snapshots++;
		builder.setExtra("effect", Bytes{7});
		return Error::none();
	}
	Error onIsIdentity(const IsIdentityArgs&, const RenderSnapshot& snapshot, std::string& clip, Time&, bool& identity) override
	{
		identity = !snapshot.boolean(kEnabled, true);
		clip = "Source";
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		trace().renders++;
		{
			std::lock_guard<std::mutex> lock(trace().mutex);
			trace().lastGainAtRender = context.snapshot.number(kGain);
			if (const InputImage* src = context.source(); src != nullptr && !src->connected) {
				trace().sawDisconnectedSource = true;
			}
		}
		const float gain = static_cast<float>(context.snapshot.number(kGain, 1.0));
		const InputImage* source = context.source();
		const ImageView& out = context.output;
		const std::size_t n = componentCount(out.desc.components);
		return context.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					std::uint8_t* dst = out.pixel(x, y);
					const std::uint8_t* src = source != nullptr && source->connected ? source->view.pixel(x, y) : nullptr;
					for (std::size_t c = 0; c < n; ++c) {
						const float v = src != nullptr ? readComponent(src, source->view.desc.depth, c) * gain : 0.25f;
						writeComponent(dst, out.desc.depth, c, v);
					}
				}
			}
		});
	}
};

class Fixture : public ::testing::Test {
protected:
	void SetUp() override
	{
		trace().reset();
		PluginRegistry::instance().clear();
		index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(testManifest()));
		ASSERT_GE(index_, 0);
		plugin_ = PluginRegistry::instance().plugin(index_);
		ASSERT_NE(plugin_, nullptr);
	}
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
	}
	void start(HostOptions options = HostOptions::spec(), const std::string& page = {})
	{
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(plugin_, "/tmp/test.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		project.width = 16;
		project.height = 8;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project, page);
		ASSERT_NE(instance_, nullptr);
	}
	int index_{-1};
	OfxPlugin* plugin_{nullptr};
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

namespace {

/*! A backend that counts the release calls it gets. */
class CountingBackend final : public KernelBackend {
public:
	explicit CountingBackend(int& releases) : releases_(releases) {}
	GpuApi api() const noexcept override { return GpuApi::D3D11; }
	bool available() const noexcept override { return false; }
	Error dispatch(const KernelDispatch&) override { return Error::none(); }
	void releaseDeviceState() override { ++releases_; }

private:
	int& releases_;
};

}  // namespace

TEST_F(Fixture, TheLastUnloadReleasesTheBackendsDeviceState)
{
	static int releases = 0;
	releases = 0;
	KernelEngine::shared().registerBackend(std::make_unique<CountingBackend>(releases));
	EffectManifest sibling = testManifest();
	sibling.identity.ofxId = "com.belisoful.ofxgrip.test.sibling";
	sibling.identity.uuid = "99999999-9999-4999-8999-999999999999";
	const int second = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(sibling));
	ASSERT_GE(second, 0);

	MiniHost first(HostOptions::spec());
	MiniHost other(HostOptions::spec());
	ASSERT_EQ(first.load(plugin_, "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(other.load(PluginRegistry::instance().plugin(second), "/tmp/test.ofx.bundle"), kOfxStatOK);
	// A second load of a loaded plug-in counts once.
	ASSERT_EQ(first.load(plugin_, "/tmp/test.ofx.bundle"), kOfxStatOK);
	first.unload();
	EXPECT_EQ(releases, 0);
	// An unload with no load before it changes nothing.
	first.unload();
	EXPECT_EQ(releases, 0);
	other.unload();
	EXPECT_EQ(releases, 1);

	// The backends build their state again for the next load, and release it again.
	ASSERT_EQ(first.load(plugin_, "/tmp/test.ofx.bundle"), kOfxStatOK);
	first.unload();
	EXPECT_EQ(releases, 2);
}

TEST_F(Fixture, RegistryFillsThePluginRecord)
{
	EXPECT_STREQ(plugin_->pluginApi, kOfxImageEffectPluginApi);
	EXPECT_STREQ(plugin_->pluginIdentifier, "com.belisoful.ofxgrip.test");
	EXPECT_EQ(plugin_->pluginVersionMajor, 1u);
	EXPECT_EQ(plugin_->pluginVersionMinor, 2u);
	EXPECT_NE(plugin_->mainEntry, nullptr);
	EXPECT_NE(plugin_->setHost, nullptr);
	EXPECT_EQ(PluginRegistry::instance().count(), 1);
	EXPECT_EQ(PluginRegistry::instance().plugin(5), nullptr);
	EXPECT_EQ(PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(testManifest())), -1);
	EXPECT_EQ(PluginRegistry::instance().registerFactory(std::unique_ptr<EffectFactory>()), -1);
}

TEST_F(Fixture, DescribeLowersTheManifest)
{
	start();
	PropSet* props = host_->descriptorProps();
	ASSERT_NE(props, nullptr);
	EXPECT_EQ(props->getString(kOfxPropLabel), "Test  Effect ");
	EXPECT_EQ(props->getString(kOfxImageEffectPluginPropGrouping), "OfxGrip Tests");
	EXPECT_EQ(props->getStrings(kOfxImageEffectPropSupportedContexts).size(), 2u);
	EXPECT_EQ(props->getStrings(kOfxImageEffectPropSupportedPixelDepths).size(), 4u);
	EXPECT_EQ(props->getString(kOfxImageEffectPluginRenderThreadSafety), kOfxImageEffectRenderFullySafe);
	const std::vector<std::string> contexts = host_->describedContexts();
	ASSERT_EQ(contexts.size(), 2u);
	const minihost::ParamSet* params = host_->contextParams(kOfxImageEffectContextFilter);
	ASSERT_NE(params, nullptr);
	EXPECT_EQ(params->params().size(), 11u);  // the manifest's ten plus the hidden state parameter
	Param* gain = params->find("gain");
	ASSERT_NE(gain, nullptr);
	EXPECT_EQ(gain->type(), kOfxParamTypeDouble);
	EXPECT_EQ(gain->props().getDouble(kOfxParamPropMin), 0.0);
	EXPECT_EQ(gain->props().getDouble(kOfxParamPropMax), 10.0);
	EXPECT_EQ(gain->props().getDouble(kOfxParamPropDisplayMax), 2.0);
	EXPECT_EQ(gain->props().getInt(kOfxParamPropAnimates, -1), 1);
	Param* unranged = params->find("unranged");
	ASSERT_NE(unranged, nullptr);
	EXPECT_LT(unranged->props().getDouble(kOfxParamPropMin), -1000.0);
	EXPECT_EQ(unranged->props().getDouble(kOfxParamPropDisplayMin, -9), 0.0);
	EXPECT_EQ(unranged->props().getDouble(kOfxParamPropDisplayMax, -9), 1.0);
	Param* inner = params->find("inner");
	ASSERT_NE(inner, nullptr);
	EXPECT_EQ(inner->props().getString(kOfxParamPropParent), "group");
	EXPECT_EQ(params->find("group")->props().getInt(kOfxParamPropGroupOpen, -1), 0);
	EXPECT_EQ(params->find("enabled")->props().getInt(kOfxParamPropAnimates, -1), 1);
	EXPECT_EQ(params->find("label")->props().getInt(kOfxParamPropAnimates, -1), 0);
	EXPECT_EQ(params->find("mode")->props().getStrings(kOfxParamPropChoiceOption).size(), 2u);
	Param* state = params->find(kInstanceStateParameterKey);
	ASSERT_NE(state, nullptr);
	EXPECT_EQ(state->props().getInt(kOfxParamPropSecret, -1), 1);
	const std::vector<std::string> clips = host_->contextClips(kOfxImageEffectContextFilter);
	ASSERT_EQ(clips.size(), 2u);
	EXPECT_EQ(clips[0], "Source");
	EXPECT_EQ(clips[1], "Output");
}

TEST_F(Fixture, CreateInstanceRunsTheLifecycleEvents)
{
	start(HostOptions::spec(), "Fusion");
	EXPECT_EQ(trace().creates.load(), 1);
	EXPECT_EQ(trace().lastPage, "Fusion");
	std::lock_guard<std::mutex> lock(trace().mutex);
	const std::vector<EventId>& events = trace().events;
	ASSERT_GE(events.size(), 4u);
	EXPECT_EQ(events[0], EventId::CreateInstance);
	EXPECT_EQ(events[1], EventId::FinishSetup);
	EXPECT_EQ(events[2], EventId::AddedToDocument);
	EXPECT_EQ(events[3], EventId::Flush);
}

TEST_F(Fixture, InstanceChangedReachesTheEffectAndClicksButtons)
{
	start();
	instance_->setParam("gain", {2.0});
	EXPECT_EQ(instance_->instanceChanged("gain"), kOfxStatOK);
	EXPECT_EQ(trace().changes.load(), 1);
	EXPECT_EQ(trace().lastChangedName, "gain");
	EXPECT_EQ(instance_->instanceChanged("button"), kOfxStatOK);
	EXPECT_EQ(trace().clicks.load(), 1);
	ASSERT_EQ(instance_->messages().size(), 1u);
	EXPECT_NE(instance_->messages()[0].find("button clicked"), std::string::npos);
	// Q-RESOLVE-035: an unknown name is ignored.
	EXPECT_EQ(instance_->instanceChanged("ResolveUseAlphaForTrackCompositing"), kOfxStatOK);
	EXPECT_EQ(trace().changes.load(), 2);
	EXPECT_EQ(instance_->clipChanged("Source"), kOfxStatOK);
	EXPECT_EQ(trace().changes.load(), 3);
}

TEST_F(Fixture, AHostThatReportsThePluginsOwnWriteInsideTheSetCallIsNotHeard)
{
	// Q-RESOLVE-039. The state write at the end of createInstance comes back as instanceChanged
	// before paramSetValue returns.
	HostOptions options = HostOptions::spec();
	options.changeInsideParamSet = true;
	start(options);
	EXPECT_EQ(trace().creates.load(), 1);
	EXPECT_EQ(trace().changes.load(), 0);
	EXPECT_EQ(stringValue(*instance_, kInstanceStateParameterKey).rfind("OGST1:", 0), 0u);

	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	{
		OfxHostServices::PhaseScope scope(effect->ofxServices(), Phase::InstanceChanged);
		EXPECT_FALSE(effect->ofxServices().isWriting());
		ASSERT_TRUE(effect->services().parameters().setCurrent(kGain, Value(3.0)).ok());
		EXPECT_FALSE(effect->ofxServices().isWriting(kGain));
	}
	EXPECT_EQ(trace().changes.load(), 0);
	EXPECT_DOUBLE_EQ(numericValue(*instance_, "gain")[0], 3.0);

	// A change the host reports outside the plug-in's write still arrives, whatever its reason.
	EXPECT_EQ(instance_->instanceChanged("gain", 0, kOfxChangePluginEdited), kOfxStatOK);
	EXPECT_EQ(trace().changes.load(), 1);
	EXPECT_EQ(instance_->instanceChanged("button"), kOfxStatOK);
	EXPECT_EQ(trace().clicks.load(), 1);
	EXPECT_EQ(trace().changes.load(), 2);
}

TEST_F(Fixture, PersistenceSurvivesSyncPrivateData)
{
	start();
	instance_->instanceChanged("button");
	EXPECT_EQ(instance_->syncPrivateData(), kOfxStatOK);
	const std::string stored = stringValue(*instance_, kInstanceStateParameterKey);
	EXPECT_EQ(stored.rfind("OGST1:", 0), 0u);
	EXPECT_GT(stored.size(), 6u);
	// A new instance created from the same host parameter store reads the blob back.
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	Bytes clicks;
	ASSERT_TRUE(effect->services().persistence().load("clicks", clicks).ok());
	ASSERT_EQ(clicks.size(), 1u);
	EXPECT_EQ(clicks[0], 1);
	// The framework keeps its version record and meta store beside the effect's own blob.
	const std::vector<std::string> keys = effect->services().persistence().keys();
	EXPECT_NE(std::find(keys.begin(), keys.end(), "clicks"), keys.end());
	EXPECT_NE(std::find(keys.begin(), keys.end(), std::string(VersioningExtension::kPersistenceKey)), keys.end());
	EXPECT_NE(std::find(keys.begin(), keys.end(), std::string(MetaExtension::kPersistenceKey)), keys.end());
}

TEST(PluginRandom, ARerollButtonDrawsAValueInTheRandomParametersRange)
{
	enum : ParameterId { kSeed = 600, kSeedReroll = 601 };
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.reroll";
	const ParameterSpec seed = ParameterSpec::randomParam(kSeed, "seed", "Seed", 5, 10, 20);
	m.parameters.push_back(seed);
	m.parameters.push_back(ParameterSpec::rerollButton(kSeedReroll, seed));
	ASSERT_TRUE(m.validate().ok()) << m.validate().describe();

	PluginRegistry::instance().clear();
	trace().reset();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/reroll.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.width = 16;
	project.height = 8;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	ASSERT_NE(instance->param("seedReroll"), nullptr);
	std::set<int> seen;
	for (int click = 0; click < 40; ++click) {
		ASSERT_EQ(instance->instanceChanged("seedReroll"), kOfxStatOK);
		const int value = static_cast<int>(instance->param("seed")->numericValueAt(0).at(0));
		EXPECT_GE(value, 10);
		EXPECT_LE(value, 20);
		seen.insert(value);
	}
	EXPECT_GT(seen.size(), 3u) << "the draws vary";
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(PluginClickAction, ASelectorNamingAnActionRunsItInPlaceOfTheDefault)
{
	enum : ParameterId { kSeed = 610, kSeedReroll = 611, kReset = 612, kUnbound = 613 };
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.clickaction";
	const ParameterSpec seed = ParameterSpec::randomParam(kSeed, "seed", "Seed", 5, 10, 20);
	m.parameters.push_back(seed);
	ParameterSpec reroll = ParameterSpec::rerollButton(kSeedReroll, seed);
	reroll.selector = "clickPinSeed";
	m.parameters.push_back(reroll);
	m.parameters.push_back(ParameterSpec::buttonParam(kReset, "reset", "Reset", "clickReset"));
	m.parameters.push_back(ParameterSpec::buttonParam(kUnbound, "unbound", "Unbound", "clickNothing"));
	ASSERT_TRUE(m.validate().ok()) << m.validate().describe();

	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/clickaction.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.width = 16;
	project.height = 8;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	std::vector<ParameterId> ran;
	effect->setClickAction("clickReset", [&ran](ParameterId id, Time) {
		ran.push_back(id);
		return Error::none();
	});
	effect->setClickAction("clickPinSeed", [&ran, effect](ParameterId id, Time time) {
		ran.push_back(id);
		return effect->ofxServices().parameters().set(kSeed, time, Value(7));
	});
	ASSERT_NE(effect->clickAction("clickReset"), nullptr);
	EXPECT_EQ(effect->clickAction("clickNothing"), nullptr);

	ASSERT_EQ(instance->instanceChanged("reset"), kOfxStatOK);
	ASSERT_EQ(instance->instanceChanged("unbound"), kOfxStatOK);
	for (int click = 0; click < 5; ++click) {
		ASSERT_EQ(instance->instanceChanged("seedReroll"), kOfxStatOK);
		EXPECT_EQ(static_cast<int>(instance->param("seed")->numericValueAt(0).at(0)), 7) << "the action replaces the draw";
	}
	ASSERT_EQ(ran.size(), 6u);
	EXPECT_EQ(ran.front(), kReset);
	EXPECT_EQ(ran.back(), kSeedReroll);

	effect->setClickAction("clickPinSeed", {});
	EXPECT_EQ(effect->clickAction("clickPinSeed"), nullptr);
	ASSERT_EQ(instance->instanceChanged("seedReroll"), kOfxStatOK);
	const int drawn = static_cast<int>(instance->param("seed")->numericValueAt(0).at(0));
	EXPECT_GE(drawn, 10) << "without the action the reroll draws again";
	EXPECT_LE(drawn, 20);
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(PluginChangeAction, ASelectorNamingAnActionRunsItOnAChange)
{
	enum : ParameterId { kSwitch = 620, kUnbound = 621, kLevel = 622 };
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.changeaction";
	ParameterSpec toggle = ParameterSpec::boolParam(kSwitch, "switch", "Switch", false);
	toggle.selector = "manageSwitch";
	m.parameters.push_back(toggle);
	ParameterSpec unbound = ParameterSpec::boolParam(kUnbound, "unbound", "Unbound", false);
	unbound.selector = "manageNothing";
	m.parameters.push_back(unbound);
	m.parameters.push_back(ParameterSpec::floatParam(kLevel, "level", "Level", 0, 0, 10));

	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/changeaction.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(instance, nullptr);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	std::vector<std::pair<ParameterId, Time>> ran;
	effect->setChangeAction("manageSwitch", [&](ParameterId id, Time time) {
		ran.emplace_back(id, time);
		// Its own entry goes while it runs.
		effect->setChangeAction("manageSwitch", {});
		return effect->ofxServices().parameters().set(kLevel, time, Value(4.0));
	});
	EXPECT_EQ(instance->instanceChanged("switch", 3, kOfxChangeTime), kOfxStatOK);
	EXPECT_EQ(instance->instanceChanged("unbound"), kOfxStatOK);
	EXPECT_EQ(instance->instanceChanged("level"), kOfxStatOK);
	EXPECT_TRUE(ran.empty());
	EXPECT_EQ(instance->instanceChanged("switch", 3, kOfxChangeUserEdited), kOfxStatOK);
	EXPECT_EQ(instance->instanceChanged("switch", 5, kOfxChangeUserEdited), kOfxStatOK);
	EXPECT_EQ(ran, (std::vector<std::pair<ParameterId, Time>>{{kSwitch, 3}}));
	EXPECT_EQ(instance->param("level")->numericValueAt(3), std::vector<double>{4});
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(PluginKeyframes, APresetAnimationSpansTheEffect)
{
	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(testManifest()));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/keyframes.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.firstFrame = 10;
	project.lastFrame = 30;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	const auto* gain = instance->param("gain");
	using Times = std::vector<Time>;

	const std::size_t steps = instance->editNames().size();
	ASSERT_TRUE(effect->setKeyframeValues("gain", {0, 2, 0}, {}, "Dip").ok());
	EXPECT_EQ(gain->keyTimes(), (Times{10, 20, 30}));
	EXPECT_EQ(gain->numericValueAt(20), std::vector<double>{2});
	EXPECT_EQ(gain->numericValueAt(30), std::vector<double>{0});
	ASSERT_EQ(instance->editNames().size(), steps + 1);
	EXPECT_EQ(instance->editNames().back(), "Dip");

	// Without a name the caller opens the scope. A refused write leaves the keyframes.
	EXPECT_EQ(effect->setKeyframeValues("gain", {1, 3}).code(), ErrorCode::WrongPhase);
	EXPECT_EQ(gain->keyCount(), 3);
	EditScope scope = effect->edit("Several");
	ASSERT_TRUE(effect->setKeyframeValues("gain", {1, 3}, {0.25, 0.75}).ok());
	EXPECT_EQ(gain->keyTimes(), (Times{15, 25}));
	EXPECT_EQ(instance->editNames().size(), steps + 2);
	ASSERT_TRUE(effect->setKeyframeValues("inner", {4.4, 7.6}).ok());
	EXPECT_EQ(instance->param("inner")->numericValueAt(10), std::vector<double>{4});
	EXPECT_EQ(instance->param("inner")->numericValueAt(30), std::vector<double>{8});

	// Wrong arguments leave the keyframes.
	const double nan = std::numeric_limits<double>::quiet_NaN();
	EXPECT_EQ(effect->setKeyframeValues("gain", {}).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(effect->setKeyframeValues("gain", {nan}).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(effect->setKeyframeValues("center", {1}).code(), ErrorCode::InvalidParameter);
	EXPECT_EQ(effect->setKeyframeValues("missing", {1}).code(), ErrorCode::InvalidParameter);
	for (const std::vector<double>& fractions : {std::vector<double>{0}, {0.5, 0.5}, {0.6, 0.4}, {-0.1, 1}, {0, 1.1}, {nan, 1}, {0, nan}}) {
		EXPECT_EQ(effect->setKeyframeValues("gain", {1, 2}, fractions).code(), ErrorCode::InvalidParameter);
	}
	EXPECT_EQ(gain->keyTimes(), (Times{15, 25}));

	// One value goes at the start.
	ASSERT_TRUE(effect->setKeyframeValues("gain", {5}).ok());
	EXPECT_EQ(gain->keyTimes(), Times{10});
	ASSERT_TRUE(effect->removeKeyframes("gain").ok());
	EXPECT_EQ(gain->keyCount(), 0);
	EXPECT_TRUE(effect->removeKeyframes("gain").ok());
	EXPECT_EQ(effect->removeKeyframes("missing").code(), ErrorCode::NotFound);
	scope.close();
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(PluginRandom, ARerollButtonMustNameARandomParameter)
{
	EffectManifest m = testManifest();
	ParameterSpec gainReroll = ParameterSpec::rerollButton(602, testManifest().parameters.front());
	m.parameters.push_back(gainReroll);
	EXPECT_NE(m.validate().describe().find("reroll"), std::string::npos);
}

TEST(PluginRgbAlpha, TheSnapshotReadsAnRgbParametersAlphaFromItsSource)
{
	enum : ParameterId { kTint = 500, kTintAlpha = 501, kWash = 502 };
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.rgbalpha";
	ParameterSpec tint = ParameterSpec::rgbParam(kTint, "tint", "Tint", {0.1, 0.2, 0.3});
	tint.alphaParameter = kTintAlpha;
	ParameterSpec wash = ParameterSpec::rgbParam(kWash, "wash", "Wash", {0.4, 0.5, 0.6});
	wash.alpha = 0.3;
	m.parameters.push_back(tint);
	m.parameters.push_back(ParameterSpec::percentParam(kTintAlpha, "tintAlpha", "Tint Opacity", 0.4));
	m.parameters.push_back(wash);
	ASSERT_TRUE(m.validate().ok()) << m.validate().describe();

	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/rgbalpha.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.width = 16;
	project.height = 8;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	instance->setParam("tintAlpha", {0.0}, 0, true);
	instance->setParam("tintAlpha", {0.8}, 10, true);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	RenderInfo info;
	info.time = 5.0;
	const RenderSnapshot snapshot = effect->buildSnapshot(info);
	EXPECT_DOUBLE_EQ(snapshot.rgba(kTint).a, 0.4) << "the source's value at the render time";
	EXPECT_DOUBLE_EQ(snapshot.rgba(kTint).g, 0.2);
	EXPECT_DOUBLE_EQ(snapshot.rgba(kWash).a, 0.3);
	EXPECT_DOUBLE_EQ(snapshot.rgb(kWash).b, 0.6);
	EXPECT_DOUBLE_EQ(snapshot.rgba(kColor).a, 1.0);
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST_F(Fixture, SnapshotCarriesTimedValuesAndExtras)
{
	start();
	instance_->setParam("gain", {0.0}, 0, true);
	instance_->setParam("gain", {4.0}, 10, true);
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	RenderInfo info;
	info.time = 5.0;
	const RenderSnapshot snapshot = effect->buildSnapshot(info);
	EXPECT_DOUBLE_EQ(snapshot.number(kGain), 2.0);
	EXPECT_TRUE(snapshot.boolean(kEnabled));
	EXPECT_EQ(snapshot.integer(kMode), 1);
	EXPECT_EQ(snapshot.string(kLabel), "hello");
	EXPECT_EQ(snapshot.point(kCenter).y, 4.0);
	EXPECT_EQ(snapshot.rgba(kColor).b, 0.25);
	EXPECT_EQ(snapshot.integer(kInner), 5);
	EXPECT_FALSE(snapshot.has(kButton));
	EXPECT_FALSE(snapshot.has(kNoState));
	EXPECT_FALSE(snapshot.has(kParameterIdInstanceState));
	ASSERT_NE(snapshot.extra("effect"), nullptr);
	ASSERT_NE(snapshot.extra("recorder"), nullptr);
	EXPECT_EQ((*snapshot.extra("recorder"))[0], 42);
	EXPECT_EQ(trace().snapshots.load(), 1);
}

TEST_F(Fixture, RenderMultipliesTheSourceAndTilesAgree)
{
	start();
	instance_->setInput("Source", makeRampImage(16, 8, BitDepth::Float));
	instance_->setParam("gain", {2.0});
	RenderRequest whole;
	whole.depth = BitDepth::Float;
	RenderResult a = instance_->render(whole);
	ASSERT_TRUE(a.ok());
	EXPECT_FALSE(a.wasIdentity);
	EXPECT_EQ(a.tileCount, 1);
	RenderRequest tiled = whole;
	tiled.tileSize = 5;
	tiled.threads = 4;
	RenderResult b = instance_->render(tiled);
	ASSERT_TRUE(b.ok());
	EXPECT_EQ(b.tileCount, 8);
	EXPECT_EQ(a.image.bytes(), b.image.bytes());
	const ImageView v = a.image.view();
	EXPECT_NEAR(readComponent(v.pixel(15, 0), BitDepth::Float, 0), 2.0f, 1e-6f);
	EXPECT_NEAR(readComponent(v.pixel(0, 7), BitDepth::Float, 1), 2.0f, 1e-6f);
	EXPECT_NEAR(readComponent(v.pixel(0, 0), BitDepth::Float, 2), 1.0f, 1e-6f);
	EXPECT_DOUBLE_EQ(trace().lastGainAtRender, 2.0);
	EXPECT_GE(trace().renders.load(), 9);
}

TEST_F(Fixture, RenderHandlesEveryDepth)
{
	start();
	for (BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		instance_->setInput("Source", makeRampImage(16, 8, depth));
		RenderRequest request;
		request.depth = depth;
		RenderResult result = instance_->render(request);
		ASSERT_TRUE(result.ok()) << toString(depth);
		const ImageView v = result.image.view();
		EXPECT_NEAR(readComponent(v.pixel(15, 7), depth, 0), 1.0f, 0.01f) << toString(depth);
		EXPECT_NEAR(readComponent(v.pixel(8, 0), depth, 2), 0.5f, 0.01f) << toString(depth);
	}
}

TEST_F(Fixture, IdentityIsReportedFromTheSnapshot)
{
	start();
	instance_->setInput("Source", makeRampImage(16, 8, BitDepth::Float));
	instance_->setParam("enabled", {0.0});
	RenderRequest request;
	RenderResult result = instance_->render(request);
	ASSERT_TRUE(result.ok());
	EXPECT_TRUE(result.wasIdentity);
	EXPECT_EQ(result.identityClip, "Source");
	EXPECT_EQ(trace().renders.load(), 0);
}

TEST_F(Fixture, DisconnectedSourceIsSeenAsDisconnected)
{
	start();
	instance_->disconnect("Source");
	RenderRequest request;
	RenderResult result = instance_->render(request);
	ASSERT_TRUE(result.ok());
	EXPECT_TRUE(trace().sawDisconnectedSource);
	EXPECT_NEAR(readComponent(result.image.view().pixel(0, 0), BitDepth::Float, 0), 0.25f, 1e-6f);
}

TEST_F(Fixture, ResolveProfileStillRendersThroughTheOwnThreadPool)
{
	start(HostOptions::resolve21());
	// Q-RESOLVE-002: the clip claims connected but returns no image.
	instance_->disconnect("Source");
	RenderRequest request;
	request.depth = BitDepth::Float;
	RenderResult result = instance_->render(request);
	ASSERT_TRUE(result.ok());
	EXPECT_TRUE(trace().sawDisconnectedSource);
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_TRUE(effect->services().profile().has(Quirk::ThreadSuiteDummy));
	EXPECT_TRUE(effect->services().profile().has(Quirk::MaskAlwaysConnected));
	EXPECT_EQ(effect->services().profile().edition, HostEdition::Free);
	// Q-RESOLVE-007: the broken V2 suite falls back to a plain message.
	EXPECT_TRUE(effect->services().feedback().setPersistentMessage(MessageKind::Warning, "w", "warn").ok());
	EXPECT_TRUE(instance_->persistentMessage().empty());
	EXPECT_FALSE(instance_->messages().empty());
	// Q-RESOLVE-003: parallel work runs on the plug-in's pool, so every band is covered.
	instance_->setInput("Source", makeRampImage(16, 8, BitDepth::Float));
	instance_->setParam("gain", {1.0});
	RenderResult full = instance_->render(request);
	ASSERT_TRUE(full.ok());
	EXPECT_NEAR(readComponent(full.image.view().pixel(15, 7), BitDepth::Float, 1), 1.0f, 1e-6f);
	EXPECT_NEAR(readComponent(full.image.view().pixel(0, 0), BitDepth::Float, 1), 0.0f, 1e-6f);
}

TEST_F(Fixture, SpecHostUsesPersistentMessages)
{
	start();
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_TRUE(effect->services().feedback().setPersistentMessage(MessageKind::Error, "e", "persist").ok());
	EXPECT_NE(instance_->persistentMessage().find("persist"), std::string::npos);
	EXPECT_TRUE(effect->services().feedback().clearPersistentMessage().ok());
	EXPECT_TRUE(instance_->persistentMessage().empty());
	EXPECT_TRUE(effect->services().feedback().progressStart("work").ok());
	EXPECT_TRUE(effect->services().feedback().progressUpdate(0.5).ok());
	EXPECT_TRUE(effect->services().feedback().progressEnd().ok());
	EXPECT_EQ(instance_->progressUpdates().size(), 3u);
	EXPECT_EQ(effect->services().time().frameRate(), 24.0);
	EXPECT_EQ(effect->services().time().projectSize().x, 16.0);
	EXPECT_EQ(effect->services().threading().cpuCount() >= 1u, true);
}

TEST_F(Fixture, ParameterServiceWritesOnlyInWritablePhases)
{
	start();
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	ParameterService& params = effect->services().parameters();
	EXPECT_FALSE(params.canWrite());
	EXPECT_EQ(params.setCurrent(kGain, Value(3.0)).code(), ErrorCode::WrongPhase);
	{
		EditScope scope(effect->services(), "test edit");
		EXPECT_TRUE(params.canWrite());
		EXPECT_TRUE(params.setCurrent(kGain, Value(3.0)).ok());
		EXPECT_TRUE(params.set(kInner, 2.0, Value(9)).ok());
		EXPECT_TRUE(params.setCurrent(kCenter, Value(Point2D{7, 8})).ok());
		EXPECT_TRUE(params.setCurrent(kColor, Value(RGBA{0, 0, 1, 1})).ok());
		EXPECT_TRUE(params.setCurrent(kEnabled, Value(false)).ok());
		EXPECT_EQ(params.setCurrent(kLabel, Value("veto")).code(), ErrorCode::Value);
		EXPECT_TRUE(params.setCurrent(kLabel, Value("fine")).ok());
		EXPECT_EQ(params.setCurrent(kButton, Value(1)).code(), ErrorCode::Unsupported);
		EXPECT_EQ(params.setCurrent(9999, Value(1)).code(), ErrorCode::NotFound);
	}
	EXPECT_FALSE(params.canWrite());
	EXPECT_EQ(numericValue(*instance_, "gain")[0], 3.0);
	EXPECT_EQ(numericValue(*instance_, "inner", 2.0)[0], 9.0);
	EXPECT_EQ(numericValue(*instance_, "center")[1], 8.0);
	EXPECT_EQ(numericValue(*instance_, "color")[2], 1.0);
	EXPECT_EQ(numericValue(*instance_, "enabled")[0], 0.0);
	EXPECT_EQ(stringValue(*instance_, "label"), "fine");
	Value v;
	EXPECT_TRUE(params.getCurrent(kLabel, v).ok());
	EXPECT_EQ(v.as<std::string>(), "fine");
	EXPECT_EQ(params.idForKey("gain"), kGain);
	EXPECT_EQ(params.idForKey("nope"), kParameterIdNone);
	EXPECT_NE(params.spec(kGain), nullptr);
	int keys = -1;
	EXPECT_TRUE(params.keyframeCount(kInner, keys).ok());
	EXPECT_EQ(keys, 1);
	Time t = -1;
	EXPECT_TRUE(params.keyframeTime(kInner, 0, t).ok());
	EXPECT_EQ(t, 2.0);
}

TEST_F(Fixture, AKeyframedPresetRoundTripsThroughTheHostKeys)
{
	start();
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	ParameterService& params = effect->services().parameters();
	PresetManager presets(*effect, nullptr);
	PresetCaptureOptions options;
	options.keyframes = true;
	Preset captured;
	{
		EditScope scope(effect->services(), "keys");
		ASSERT_TRUE(params.set(kInner, 2.0, Value(9)).ok());
		ASSERT_TRUE(params.set(kInner, 6.0, Value(3)).ok());
		captured = presets.capture("Keys", "", options);
		ASSERT_TRUE(params.deleteAllKeyframes(kInner).ok());
		ASSERT_TRUE(params.set(kInner, 4.0, Value(1)).ok());
	}
	const Time start = effect->services().time().timeBounds().first;
	ASSERT_EQ(captured.keyframes.at(kInner), (std::vector<PresetKeyframe>{{2.0 - start, Value(9)}, {6.0 - start, Value(3)}}));
	{
		EditScope scope(effect->services(), "apply");
		Error e = presets.apply(captured);
		ASSERT_TRUE(e.ok()) << e.describe();
	}
	int keys = 0;
	ASSERT_TRUE(params.keyframeCount(kInner, keys).ok());
	ASSERT_EQ(keys, 2);
	Time t = -1;
	EXPECT_TRUE(params.keyframeTime(kInner, 0, t).ok());
	EXPECT_EQ(t, 2.0);
	EXPECT_TRUE(params.keyframeTime(kInner, 1, t).ok());
	EXPECT_EQ(t, 6.0);
	EXPECT_EQ(numericValue(*instance_, "inner", 6.0)[0], 3.0);
}

TEST_F(Fixture, FlagsLabelsAndOptionsReachTheHost)
{
	start();
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	ParameterService& params = effect->services().parameters();
	HostFlags flags;
	ASSERT_TRUE(params.getFlags(kGroup, flags).ok());
	EXPECT_FALSE(flags.has(HostFlag::Hidden));
	flags.set(HostFlag::Hidden).set(HostFlag::Disabled);
	ASSERT_TRUE(params.setFlags(kGroup, flags).ok());
	EXPECT_EQ(instance_->param("group")->props().getInt(kOfxParamPropSecret, -1), 1);
	EXPECT_EQ(instance_->param("group")->props().getInt(kOfxParamPropEnabled, -1), 0);
	ASSERT_TRUE(params.getFlags(kGroup, flags).ok());
	EXPECT_TRUE(flags.has(HostFlag::Hidden));
	EXPECT_TRUE(params.setLabel(kGain, "Loudness").ok());
	std::string label;
	EXPECT_TRUE(params.getLabel(kGain, label).ok());
	EXPECT_EQ(label, "Loudness");
	EXPECT_TRUE(params.setHint(kGain, "hint").ok());
	EXPECT_TRUE(params.setOptions(kMode, {{"x", "X"}, {"y", "Y"}, {"z", "Z"}}).ok());
	EXPECT_EQ(instance_->param("mode")->props().getStrings(kOfxParamPropChoiceOption).size(), 3u);
	EXPECT_TRUE(params.setRange(kGain, {-5}, {5}).ok());
	EXPECT_EQ(instance_->param("gain")->props().getDouble(kOfxParamPropMin), -5.0);
	EXPECT_TRUE(params.setDisplayRange(kGain, {-1}, {1}).ok());
	EXPECT_EQ(instance_->param("gain")->props().getDouble(kOfxParamPropDisplayMax), 1.0);
}

TEST_F(Fixture, OptionsAreRefusedOnHostsWithoutDynamicChoices)
{
	start(HostOptions::resolve21());
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_EQ(effect->services().parameters().setOptions(kMode, {{"x", "X"}}).code(), ErrorCode::Unsupported);
}

TEST_F(Fixture, UnknownActionsReplyDefault)
{
	start();
	minihost::PropSet in;
	EXPECT_EQ(plugin_->mainEntry("OfxActionFromTheFuture", instance_->effectHandle(), in.handle(), nullptr), kOfxStatReplyDefault);
	EXPECT_EQ(plugin_->mainEntry(kOfxImageEffectActionGetTimeDomain, instance_->effectHandle(), in.handle(), nullptr), kOfxStatReplyDefault);
	EXPECT_EQ(plugin_->mainEntry(kOfxImageEffectActionGetFramesNeeded, instance_->effectHandle(), in.handle(), nullptr), kOfxStatReplyDefault);
	EXPECT_EQ(plugin_->mainEntry(kOfxImageEffectActionRender, nullptr, in.handle(), nullptr), kOfxStatErrBadHandle);
	EXPECT_EQ(instance_->purgeCaches(), kOfxStatOK);
	EXPECT_EQ(instance_->beginInstanceEdit(), kOfxStatOK);
	EXPECT_EQ(instance_->endInstanceEdit(), kOfxStatOK);
}

TEST_F(Fixture, DestroyInstanceUnloadsExtensions)
{
	start();
	instance_.reset();
	std::lock_guard<std::mutex> lock(trace().mutex);
	EXPECT_EQ(trace().events.back(), EventId::DestroyInstance);
	EXPECT_EQ(host_->unload(), kOfxStatOK);
}

TEST_F(Fixture, RegionOfDefinitionDefaultsWhenUnhandled)
{
	start();
	instance_->setInput("Source", makeRampImage(16, 8, BitDepth::Float));
	RectD rod;
	ASSERT_EQ(instance_->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod.x2, 16.0);
	EXPECT_EQ(rod.y2, 8.0);
}

// ---- an effect that answers every optional action, so the handled paths run -------------------

namespace {

class AnsweringEffect final : public Effect {
public:
	Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot&, RectD& rod, bool& handled) override
	{
		rod = RectD{0, 0, 100 * args.renderScale.x, 50 * args.renderScale.y};
		handled = true;
		return Error::none();
	}
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot&, std::map<std::string, RectD>& regions, bool& handled) override
	{
		regions["Source"] = RectD{args.regionOfInterest.x1 - 1, args.regionOfInterest.y1 - 1, args.regionOfInterest.x2 + 1, args.regionOfInterest.y2 + 1};
		handled = true;
		return Error::none();
	}
	Error onClipPreferences(ClipPreferences& prefs, bool& handled) override
	{
		prefs.components["Output"] = Components::RGBA;
		prefs.depths["Output"] = BitDepth::Float;
		prefs.pixelAspects["Output"] = 1.0;
		prefs.frameRate = 25.0;
		prefs.fieldOrder = Field::None;
		prefs.premultiplication = Premultiplication::Premultiplied;
		prefs.continuousSamples = true;
		prefs.frameVarying = true;
		handled = true;
		return Error::none();
	}
	Error onBeginSequenceRender(const SequenceRenderArgs& args) override
	{
		sequenceFrames = static_cast<int>(args.lastFrame - args.firstFrame + 1);
		return Error::none();
	}
	Error onEndSequenceRender(const SequenceRenderArgs&) override
	{
		sequenceEnded = true;
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		if (context.snapshot.integer(kMode) == 0) {
			return Error::make(ErrorCode::Render, "mode zero fails on purpose");
		}
		if (context.snapshot.integer(kInner) == 7) {
			return Error::cancelled();
		}
		context.output.clear();
		return Error::none();
	}
	int sequenceFrames{0};
	bool sequenceEnded{false};
};

}  // namespace

TEST(AnsweringEffect, HandledGeometryClipPreferencesAndRenderOutcomes)
{
	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<AnsweringEffect>>(testManifest()));
	ASSERT_GE(index, 0);
	OfxPlugin* plugin = PluginRegistry::instance().plugin(index);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(plugin), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.width = 10;
	project.height = 5;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(10, 5, BitDepth::Float));

	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {0.5, 0.5}, rod), kOfxStatOK);
	EXPECT_EQ(rod.x2, 50.0);
	EXPECT_EQ(rod.y2, 25.0);

	std::map<std::string, RectD> regions;
	EXPECT_EQ(instance->regionsOfInterest(0, {1, 1}, {2, 2, 4, 4}, regions), kOfxStatOK);
	EXPECT_EQ(regions, (std::map<std::string, RectD>{{"Source", {1, 1, 5, 5}}}));

	minihost::PropSet prefs;
	EXPECT_EQ(plugin->mainEntry(kOfxImageEffectActionGetClipPreferences, instance->effectHandle(), nullptr, prefs.handle()), kOfxStatOK);
	EXPECT_EQ(prefs.getString("OfxImageClipPropComponents_Output"), kOfxImageComponentRGBA);
	EXPECT_EQ(prefs.getString("OfxImageClipPropDepth_Output"), kOfxBitDepthFloat);
	EXPECT_EQ(prefs.getDouble(kOfxImageEffectPropFrameRate), 25.0);
	EXPECT_EQ(prefs.getString(kOfxImageEffectPropPreMultiplication), kOfxImagePreMultiplied);
	EXPECT_EQ(prefs.getInt(kOfxImageClipPropContinuousSamples), 1);
	EXPECT_EQ(prefs.getInt(kOfxImageEffectFrameVarying), 1);

	RenderRequest request;
	request.depth = BitDepth::Float;
	instance->setParam("mode", {0.0});
	RenderResult failed = instance->render(request);
	EXPECT_FALSE(failed.ok());
	EXPECT_EQ(failed.tileStatuses[0], kOfxStatFailed);
	instance->setParam("mode", {1.0});
	instance->setParam("inner", {7.0});
	RenderResult cancelled = instance->render(request);
	EXPECT_TRUE(cancelled.ok());
	instance->setParam("inner", {1.0});
	RenderResult fine = instance->render(request);
	EXPECT_TRUE(fine.ok());
	auto* effect = static_cast<AnsweringEffect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_EQ(effect->sequenceFrames, 1);
	EXPECT_TRUE(effect->sequenceEnded);
	request.depth = BitDepth::Half;
	EXPECT_TRUE(instance->render(request).ok());
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

namespace {

/*! Throws from its creation hook, and counts the instance events. */
class ThrowingEffect final : public Effect {
public:
	~ThrowingEffect() override { ++deleted; }
	Error onCreate() override
	{
		tokens_.push_back(bus().subscribe(EventId::DestroyInstance, kPriorityDefault, [](Event&) { ++destroyed; return Error::none(); }));
		throw std::runtime_error("no");
	}
	Error render(RenderContext&) override { return Error::none(); }
	static inline int destroyed{0};
	static inline int deleted{0};

private:
	std::vector<Subscription> tokens_;
};

}  // namespace

TEST_F(Fixture, ACreationThatThrowsLeavesNoInstance)
{
	instance_.reset();
	host_.reset();
	PluginRegistry::instance().clear();
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ThrowingEffect>>(testManifest()));
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index)), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	EXPECT_EQ(host.createInstance(kOfxImageEffectContextFilter, Project{}), nullptr);
	EXPECT_EQ(ThrowingEffect::destroyed, 1);
	EXPECT_EQ(ThrowingEffect::deleted, 1);
	host.unload();
	PluginRegistry::instance().clear();
}

TEST_F(Fixture, UnsupportedDepthIsRefusedAtRender)
{
	// A manifest that declares only float, rendered at 8 bits: the adapter refuses before the
	// effect runs (Q-OFX-ANY-003). The fixture's own slot is released first, because clearing the
	// registry frees the plug-in the fixture's instance would otherwise destroy through.
	instance_.reset();
	host_.reset();
	PluginRegistry::instance().clear();
	EffectManifest narrow = testManifest();
	narrow.capabilities.depths = {BitDepth::Float};
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TestEffect>>(narrow));
	ASSERT_GE(index, 0);
	OfxPlugin* plugin = PluginRegistry::instance().plugin(index);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(plugin), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(64, 64, BitDepth::UInt8));
	RenderRequest request;
	request.depth = BitDepth::UInt8;
	RenderResult result = instance->render(request);
	EXPECT_FALSE(result.ok());
	EXPECT_EQ(result.tileStatuses[0], kOfxStatErrFormat);
	instance.reset();
	host.unload();
}

TEST_F(Fixture, ServicesEdgeCases)
{
	start();
	Effect* effect = static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	HostServices& s = effect->services();
	EXPECT_EQ(s.identity().pluginId, "com.belisoful.ofxgrip.test");
	EXPECT_EQ(s.identity().pluginUuid, "TEST-UUID");
	EXPECT_NE(s.identity().instanceId.find("#"), std::string::npos);
	EXPECT_EQ(s.identity().bundlePath.string(), "/tmp/test.ofx.bundle");
	EXPECT_EQ(s.phase(), Phase::None);
	EXPECT_TRUE(s.feedback().message(MessageKind::Question, "q", "yes?").ok());
	EXPECT_TRUE(s.feedback().message(MessageKind::Log, "l", "log").ok());
	EXPECT_TRUE(s.feedback().message(MessageKind::Warning, "w", "warn").ok());
	EXPECT_FALSE(s.feedback().abortRequested());
	instance_->abortFlag = true;
	EXPECT_TRUE(s.feedback().abortRequested());
	instance_->abortFlag = false;
	EXPECT_EQ(s.time().currentTime(), 0.0);
	instance_->setCurrentTime(3.0);
	EXPECT_EQ(s.time().currentTime(), 3.0);
	EXPECT_EQ(s.time().timeBounds().second, 0.0);
	EXPECT_EQ(s.time().projectOffset().x, 0.0);
	EXPECT_EQ(s.time().projectPixelAspect(), 1.0);
	EXPECT_FALSE(s.paths().cacheDirectory().empty());
	EXPECT_FALSE(s.paths().userSupportDirectory().empty());
	EXPECT_FALSE(s.paths().logDirectory().empty());
	EXPECT_FALSE(s.threading().isSpawnedThread());
	int count = 0;
	std::mutex m;
	EXPECT_TRUE(s.threading().parallelFor(5, [&](unsigned, unsigned total) {
		std::lock_guard<std::mutex> lock(m);
		count += static_cast<int>(total);
	}).ok());
	EXPECT_EQ(count, 25);
	EXPECT_TRUE(s.threading().parallelFor(0, [](unsigned, unsigned) {}).ok());
	Bytes none;
	EXPECT_EQ(s.persistence().load("missing", none).code(), ErrorCode::NotFound);
	EXPECT_TRUE(s.persistence().store("k", Bytes{1}).ok());
	EXPECT_TRUE(s.persistence().remove("k").ok());
	const std::vector<std::string> keys = s.persistence().keys();
	EXPECT_EQ(std::find(keys.begin(), keys.end(), "k"), keys.end());
	s.log().debug("debug line");
	s.log().warning("warning line");
	s.log().error("error line");
	EXPECT_EQ(s.profile().family, HostFamily::OfxGripMiniHost);
	EXPECT_EQ(toString(Phase::Render), "Render");
	EXPECT_TRUE(phaseAllowsParameterWrites(Phase::EditScope));
	EXPECT_FALSE(phaseAllowsParameterWrites(Phase::Render));
	class Detached final : public Effect {
	public:
		Error render(RenderContext&) override { return Error::none(); }
	};
	Detached detached;
	EXPECT_FALSE(detached.attached());
	EXPECT_THROW(detached.services(), OfxGripException);
	EXPECT_TRUE(detached.manifest().parameters.empty());
}

TEST_F(Fixture, StateParameterIsRestoredOnANewInstance)
{
	start();
	instance_->instanceChanged("button");
	ASSERT_EQ(instance_->syncPrivateData(), kOfxStatOK);
	const std::string stored = stringValue(*instance_, kInstanceStateParameterKey);
	// A second instance whose host store already holds the blob reads it at creation.
	Project project;
	std::unique_ptr<Instance> second = host_->createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(second, nullptr);
	second->setStringParam(kInstanceStateParameterKey, stored);
	// Re-create so bind() runs against the stored value: destroy and create again.
	second.reset();
	std::unique_ptr<Instance> third = host_->createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(third, nullptr);
	third->setStringParam(kInstanceStateParameterKey, "OGST1:not base64!!");
	Effect* effect = static_cast<Effect*>(third->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	// The unreadable blob was discarded: only the framework's fresh records remain.
	const std::vector<std::string> keys = effect->services().persistence().keys();
	EXPECT_EQ(std::find(keys.begin(), keys.end(), "clicks"), keys.end());
	EXPECT_NE(std::find(keys.begin(), keys.end(), std::string(VersioningExtension::kPersistenceKey)), keys.end());
}

// ---- phase 1: the parameter model and the framework extensions through the adapter -----------

namespace {

enum : ParameterId { kRigMode = 400, kRigSoftness = 401, kRigEdge = 402, kRigBypass = 403, kRigOld = 404, kRigNew = 405 };

EffectManifest riggedManifest()
{
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.rigged";
	m.version = Version{3, 0, 0};
	m.deprecatedMajors = {1, 2};
	m.schemaVersion = 2;
	TargetPreset soft;
	soft.values["rigSoftness"] = Value(0.75);
	soft.labels["rigSoftness"] = "Feather";
	soft.tags["rigEdge"] = {"soft-only"};
	TargetPreset hard;
	hard.labels["rigSoftness"] = "Softness";
	m.parameters.push_back(ParameterSpec::menuParam(kRigMode, "rigMode", "Rig Mode", {{"soft", "Soft"}, {"hard", "Hard"}}, 1).withTargetPreset("soft", soft).withTargetPreset("hard", hard));
	m.parameters.push_back(ParameterSpec::floatParam(kRigSoftness, "rigSoftness", "Softness", 0.5, 0, 1).withVisibleWhen("rigMode == 'soft'").withTags({"rig"}).withMeta("unit", Value("px")));
	m.parameters.push_back(ParameterSpec::floatParam(kRigEdge, "rigEdge", "Edge", 0.5, 0, 1).withEnabledWhen("!rigBypass"));
	m.parameters.push_back(ParameterSpec::boolParam(kRigBypass, "rigBypass", "Bypass", false));
	m.parameters.push_back(ParameterSpec::floatParam(kRigOld, "rigOld", "Old", 0.25, 0, 1).withFlags(HostFlags(HostFlag::Hidden), AppFlags(AppFlag::NoState)));
	m.parameters.push_back(ParameterSpec::floatParam(kRigNew, "rigNew", "New", 0.0, 0, 1));
	Migration rename;
	rename.fromSchemaVersion = 1;
	rename.renames["rigOld"] = "rigNew";
	m.migrations.push_back(rename);
	return m;
}

class RiggedEffect final : public Effect {
public:
	static inline std::vector<std::string> migrations;
	Error onMigrate(unsigned from, unsigned to, Version fromVersion) override
	{
		migrations.push_back(std::to_string(from) + "->" + std::to_string(to) + "@" + fromVersion.toString());
		return Error::none();
	}
	Error render(RenderContext&) override { return Error::none(); }
};

class Rigged : public ::testing::Test {
protected:
	void SetUp() override
	{
		RiggedEffect::migrations.clear();
		PluginRegistry::instance().clear();
		index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<RiggedEffect>>(riggedManifest()));
		ASSERT_GE(index_, 0);
	}
	void TearDown() override
	{
		instance_.reset();
		host_.reset();
		PluginRegistry::instance().clear();
	}
	void start(int slot, HostOptions options = HostOptions::spec())
	{
		host_ = std::make_unique<MiniHost>(options);
		ASSERT_EQ(host_->load(PluginRegistry::instance().plugin(slot), "/tmp/rigged.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host_->describe(), kOfxStatOK);
		Project project;
		instance_ = host_->createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance_, nullptr);
	}
	Effect* effect() { return static_cast<Effect*>(instance_->props().getPointer(kOfxPropInstanceData)); }
	int index_{-1};
	std::unique_ptr<MiniHost> host_;
	std::unique_ptr<Instance> instance_;
};

}  // namespace

TEST_F(Rigged, DeprecatedMajorsTakeTheirOwnSlots)
{
	EXPECT_EQ(PluginRegistry::instance().count(), 3);
	EXPECT_EQ(PluginRegistry::instance().plugin(0)->pluginVersionMajor, 3u);
	EXPECT_EQ(PluginRegistry::instance().plugin(1)->pluginVersionMajor, 1u);
	EXPECT_EQ(PluginRegistry::instance().plugin(2)->pluginVersionMajor, 2u);
	EXPECT_STREQ(PluginRegistry::instance().plugin(2)->pluginIdentifier, "com.belisoful.ofxgrip.rigged");
	// The same identifier cannot register twice, whatever its majors.
	EXPECT_EQ(PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<RiggedEffect>>(riggedManifest())), -1);
	start(2);
	EXPECT_EQ(effect()->services().identity().pluginVersion.major, 2u);
	EXPECT_TRUE(effect()->manifest().deprecatedMajors.empty());
}

TEST_F(Rigged, ParameterObjectsReadAndWriteThroughTheHost)
{
	start(0);
	Effect& e = *effect();
	ASSERT_NE(e.param("gain"), nullptr);
	EXPECT_EQ(e[kGain], e.param("gain"));
	EXPECT_EQ(e["gain"], e.param(kGain));
	EXPECT_EQ(e.param("nonesuch"), nullptr);
	EXPECT_DOUBLE_EQ(e["gain"]->number(0), 1.0);
	EXPECT_EQ(e["mode"]->currentOptionKey(), "b");
	EXPECT_EQ(e["group"]->children().size(), 1u);
	EXPECT_EQ(e["inner"]->parent(), e["group"]);
	EXPECT_EQ(e.parameters().size(), e.services().parameters().ids().size());
	EXPECT_NE(e.parameters().find(kParameterIdInstanceState), nullptr);
	EXPECT_TRUE(e["rigSoftness"]->hasTag("rig"));
	EXPECT_EQ(e["rigSoftness"]->meta("unit")->as<std::string>(), "px");
	ASSERT_NE(e.meta(), nullptr);
	EXPECT_EQ(e.meta()->parametersWithTag("rig"), std::vector<ParameterId>{kRigSoftness});
	// Writes outside a callback need an edit scope.
	EXPECT_EQ(e["gain"]->setCurrent(Value(2.0)).code(), ErrorCode::WrongPhase);
	{
		EditScope scope = e.edit("test");
		EXPECT_TRUE(scope.open());
		EXPECT_TRUE(e["gain"]->setCurrent(Value(2.0)).ok());
		EXPECT_TRUE(e["rigSoftness"]->addTag("user").ok());
	}
	EXPECT_EQ(numericValue(*instance_, "gain")[0], 2.0);
	EXPECT_TRUE(e.meta()->hasTag(kRigSoftness, "user"));
	EXPECT_FALSE(e.meta()->dirty());  // the scope's flush saved it
	EXPECT_NE(e.metaExtension(), nullptr);
	EXPECT_NE(e.visibilityExtension(), nullptr);
	EXPECT_NE(e.versioningExtension(), nullptr);
}

TEST_F(Rigged, TargetPresetsAndRulesApplyThroughInstanceChanged)
{
	start(0);
	Effect& e = *effect();
	// On creation: mode is hard, so softness is hidden; bypass is off, so edge is enabled.
	EXPECT_EQ(instance_->param("rigSoftness")->props().getInt(kOfxParamPropSecret, -1), 1);
	EXPECT_EQ(instance_->param("rigEdge")->props().getInt(kOfxParamPropEnabled, -1), 1);
	instance_->setParam("rigMode", {0.0});
	ASSERT_EQ(instance_->instanceChanged("rigMode"), kOfxStatOK);
	EXPECT_EQ(instance_->param("rigSoftness")->props().getInt(kOfxParamPropSecret, -1), 0);
	EXPECT_EQ(numericValue(*instance_, "rigSoftness")[0], 0.75);
	EXPECT_EQ(instance_->param("rigSoftness")->props().getString(kOfxPropLabel), "Feather");
	EXPECT_TRUE(e.meta()->hasTag(kRigEdge, "soft-only"));
	instance_->setParam("rigBypass", {1.0});
	ASSERT_EQ(instance_->instanceChanged("rigBypass"), kOfxStatOK);
	EXPECT_EQ(instance_->param("rigEdge")->props().getInt(kOfxParamPropEnabled, -1), 0);
	instance_->setParam("rigMode", {1.0});
	ASSERT_EQ(instance_->instanceChanged("rigMode"), kOfxStatOK);
	EXPECT_EQ(instance_->param("rigSoftness")->props().getInt(kOfxParamPropSecret, -1), 1);
	EXPECT_EQ(instance_->param("rigSoftness")->props().getString(kOfxPropLabel), "Softness");
	// Sync re-applies the rules after the host restores values behind the plug-in's back.
	instance_->setParam("rigBypass", {0.0});
	ASSERT_EQ(instance_->syncPrivateData(), kOfxStatOK);
	EXPECT_EQ(instance_->param("rigEdge")->props().getInt(kOfxParamPropEnabled, -1), 1);
	// The meta store travels in the state parameter.
	const std::string stored = stringValue(*instance_, kInstanceStateParameterKey);
	EXPECT_EQ(stored.rfind("OGST1:", 0), 0u);
	Bytes blob;
	ASSERT_TRUE(e.services().persistence().load(MetaExtension::kPersistenceKey, blob).ok());
	MetaManager decoded;
	ASSERT_TRUE(MetaManager::decode(blob, decoded).ok());
	EXPECT_TRUE(decoded.hasTag(kRigEdge, "soft-only"));
}

TEST_F(Rigged, VersionIsRecordedAndMigrationsRunOnOlderDocuments)
{
	start(0);
	Effect& e = *effect();
	ASSERT_NE(e.versioningExtension(), nullptr);
	EXPECT_FALSE(e.versioningExtension()->stored().has_value());
	EXPECT_TRUE(RiggedEffect::migrations.empty());
	ASSERT_EQ(instance_->syncPrivateData(), kOfxStatOK);
	Bytes bytes;
	ASSERT_TRUE(e.services().persistence().load(VersioningExtension::kPersistenceKey, bytes).ok());
	StoredVersion v;
	ASSERT_TRUE(VersioningExtension::decode(bytes, v).ok());
	EXPECT_EQ(v.schemaVersion, 2u);
	EXPECT_EQ(v.pluginVersion, (Version{3, 0, 0}));

	// A document from schema 1 (plug-in 1.0.0): the rename copies rigOld into rigNew.
	instance_.reset();
	Project project;
	std::unique_ptr<Instance> older = host_->createInstance(kOfxImageEffectContextFilter, project);
	Effect* olderEffect = static_cast<Effect*>(older->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(olderEffect, nullptr);
	ASSERT_TRUE(olderEffect->services().persistence().store(VersioningExtension::kPersistenceKey, VersioningExtension::encode(StoredVersion{1, Version{1, 0, 0}})).ok());
	ASSERT_EQ(older->syncPrivateData(), kOfxStatOK);
	const std::string legacyState = stringValue(*older, kInstanceStateParameterKey);
	older.reset();
	// The host restores the saved parameters before it creates the instance.
	instance_ = host_->createInstance(kOfxImageEffectContextFilter, project, {}, [&legacyState](minihost::ParamSet& params) {
		params.find(kInstanceStateParameterKey)->setStringValue(legacyState);
		params.find("rigOld")->setNumericValue({0.25});
	});
	ASSERT_NE(instance_, nullptr);
	Effect& migrated = *effect();
	ASSERT_TRUE(migrated.versioningExtension()->stored().has_value());
	EXPECT_EQ(migrated.versioningExtension()->stored()->schemaVersion, 1u);
	EXPECT_TRUE(migrated.versioningExtension()->migrated());
	EXPECT_EQ(RiggedEffect::migrations, std::vector<std::string>{"1->2@1.0.0"});
	EXPECT_EQ(numericValue(*instance_, "rigNew")[0], 0.25);
}

TEST_F(Rigged, ManifestPropertiesDisableTheFrameworkExtensions)
{
	PluginRegistry::instance().clear();
	EffectManifest m = riggedManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.plain";
	m.deprecatedMajors.clear();
	m.properties["manageMeta"] = Value(false);
	m.properties["manageVisibility"] = Value(false);
	index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<RiggedEffect>>(m));
	ASSERT_GE(index_, 0);
	start(0);
	Effect& e = *effect();
	EXPECT_EQ(e.meta(), nullptr);
	EXPECT_EQ(e.metaExtension(), nullptr);
	EXPECT_EQ(e.visibilityExtension(), nullptr);
	EXPECT_NE(e.versioningExtension(), nullptr);
	EXPECT_EQ(e["rigSoftness"]->tags(), std::vector<std::string>{"rig"});
	EXPECT_EQ(e["rigSoftness"]->addTag("x").code(), ErrorCode::Unsupported);
	// Without the extensions, neither rules nor presets run.
	EXPECT_EQ(instance_->param("rigSoftness")->props().getInt(kOfxParamPropSecret, -1), 0);
	instance_->setParam("rigMode", {0.0});
	ASSERT_EQ(instance_->instanceChanged("rigMode"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "rigSoftness")[0], 0.5);
}

TEST_F(Rigged, TheChannelPropertyLinksTheInstanceToACompanion)
{
	PluginRegistry::instance().clear();
	EffectManifest m = riggedManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.channel";
	m.deprecatedMajors.clear();
	m.properties["channel"] = Value(true);
	m.properties["channelHeartbeat"] = Value(0.0);
	index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<RiggedEffect>>(m));
	ASSERT_GE(index_, 0);
	start(0);
	ChannelRelayExtension* relay = effect()->channelRelay();
	ASSERT_NE(relay, nullptr);
	ASSERT_NE(relay->mailbox(), nullptr);
	EXPECT_EQ(relay->mailbox()->root(), effect()->services().paths().userSupportDirectory().parent_path() / "Channel");
	EXPECT_EQ(relay->status(), ChannelLinkStatus::Idle);
	const ChannelInstanceRecord self = relay->record();
	auto registered = [&self](const ChannelMailbox& mailbox) {
		const std::vector<ChannelInstanceRecord> records = mailbox.instanceRecords(self.pluginUuid);
		return std::any_of(records.begin(), records.end(), [&self](const ChannelInstanceRecord& r) { return r.instanceId == self.instanceId && r.processId == self.processId; });
	};
	EXPECT_TRUE(registered(*relay->mailbox()));

	Preset preset;
	preset.values[effect()->services().parameters().idForKey("rigSoftness")] = Value(0.125);
	ASSERT_TRUE(relay->mailbox()->enqueue(preset.toPlist(), self.pluginUuid, self.instanceId, self.processId, "test", "Soft").ok());
	instance_->setParam("rigMode", {0.0});
	ASSERT_EQ(instance_->instanceChanged("rigMode"), kOfxStatOK);
	EXPECT_EQ(numericValue(*instance_, "rigSoftness")[0], 0.125);
	EXPECT_TRUE(relay->mailbox()->inbox(self.pluginUuid, self.instanceId, self.processId).empty());

	const ChannelMailbox mailbox(relay->mailbox()->root());
	instance_.reset();
	EXPECT_FALSE(registered(mailbox));
}

#if defined(__APPLE__) || defined(_WIN32)

TEST_F(Rigged, TheChannelPickupAppliesAPresetBetweenActions)
{
	PluginRegistry::instance().clear();
	EffectManifest m = riggedManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.pickup";
	m.identity.uuid = "5F0E6E0B-6D2C-4B63-8E43-0C1C8E6B7A11";
	m.deprecatedMajors.clear();
	m.properties["channel"] = Value(true);
	m.properties["channelHeartbeat"] = Value(0.0);
	m.properties["channelPickup"] = Value(true);
	index_ = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<RiggedEffect>>(m));
	ASSERT_GE(index_, 0);
	start(0);
	ChannelRelayExtension* relay = effect()->channelRelay();
	ASSERT_NE(relay, nullptr);
	const ChannelInstanceRecord self = relay->record();
	Preset preset;
	preset.values[effect()->services().parameters().idForKey("rigSoftness")] = Value(0.125);
	ASSERT_TRUE(relay->mailbox()->enqueue(preset.toPlist(), self.pluginUuid, self.instanceId, self.processId, "test", "Soft").ok());
	EXPECT_TRUE(ofxgrip::testing::pumpWindowThreadUntil([&] { return numericValue(*instance_, "rigSoftness")[0] == 0.125; }));
	EXPECT_TRUE(relay->mailbox()->inbox(self.pluginUuid, self.instanceId, self.processId).empty());
}

#endif

namespace {

/*! A stand-in CUDA backend: absent runtime, a driver that loads the build, or one that refuses it. */
class StandInBackend final : public KernelBackend {
public:
	StandInBackend(bool available, bool accepts) : available_(available), accepts_(accepts) {}
	GpuApi api() const noexcept override { return GpuApi::Cuda; }
	bool available() const noexcept override { return available_; }
	bool accepts(const KernelImplementation&) const noexcept override { return accepts_; }
	Error dispatch(const KernelDispatch&) override { return Error::none(); }

private:
	bool available_;
	bool accepts_;
};

class LineLog final : public LogService {
public:
	void log(LogLevel, std::string_view message) override { lines.emplace_back(message); }
	bool contains(std::string_view text) const
	{
		return std::any_of(lines.begin(), lines.end(), [text](const std::string& line) { return line.find(text) != std::string::npos; });
	}
	std::vector<std::string> lines;
};

}  // namespace

TEST(KernelEffectFactory, DeclaresAGpuPathOnlyWhereItRuns)
{
	KernelRecord record;
	record.name = "Probe";
	record.slangSource = "/* FxGripShader { parameters: [ { id: 21, type: 'float', name: 'Amount', key: 'amount' } ] } */";
	KernelImplementation cuda;
	cuda.api = GpuApi::Cuda;
	cuda.source = "// Cuda compilation tools, release 13.5, V13.5.37";
	cuda.entryPoint = "fxGripKernel";
	record.implementations = {cuda};
	EffectManifest base = testManifest();
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kernelprobe";
	base.identity.uuid = "77777777-7777-4777-8777-777777777777";
	const HostProfile profile;
	struct Case {
		bool available;
		bool accepts;
		bool declared;
		const char* line;
	};
	// A machine without the runtime, a driver that refuses the build, and a driver that loads it.
	const Case cases[] = {
	    {false, true, false, "No cuda backend runs on this machine, so the effect declares no cuda render"},
	    {true, false, false, "Kernel Probe: this machine does not load its cuda build, so the effect declares no cuda render"},
	    {true, true, true, nullptr},
	};
	for (const Case& each : cases) {
		// The constructor registers this build's own backends, so the stand-in goes in after it.
		KernelEffectFactoryFor<KernelEffect> factory(base, {record});
		ASSERT_TRUE(factory.manifest().capabilities.cudaRender);
		KernelEngine::shared().registerBackend(std::make_unique<StandInBackend>(each.available, each.accepts));
		LineLog log;
		factory.onLoad(profile, log);
		EXPECT_EQ(factory.manifest().capabilities.cudaRender, each.declared);
		EXPECT_FALSE(factory.manifest().capabilities.cudaStream);
		EXPECT_EQ(log.contains("declares no cuda render"), !each.declared);
		if (each.line != nullptr) {
			EXPECT_TRUE(log.contains(each.line));
		}
		// A second load action changes nothing.
		factory.onLoad(profile, log);
		EXPECT_EQ(factory.manifest().capabilities.cudaRender, each.declared);
	}
	// A colour-managed effect converts around its kernels, so the path also needs the
	// conversion kernel's build, which exists for CUDA once its PTX is checked in.
	base.capabilities.colorManagement = true;
	KernelEffectFactoryFor<KernelEffect> managed(base, {record});
	ASSERT_TRUE(managed.manifest().capabilities.colorManagement);
	KernelEngine::shared().registerBackend(std::make_unique<StandInBackend>(true, true));
	const bool converts = KernelEngine::shared().convertsColorOn(GpuApi::Cuda);
	LineLog managedLog;
	managed.onLoad(profile, managedLog);
	EXPECT_EQ(managed.manifest().capabilities.cudaRender, converts);
	EXPECT_EQ(managedLog.contains("No colourspace conversion runs on cuda on this machine, so the effect declares no cuda render"), !converts);
	KernelEngine::shared().registerBackend(std::make_unique<StandInBackend>(false, false));
}

TEST(KernelEffectFactory, TheHostSeesTheWithdrawnPathAtDescribe)
{
	KernelRecord record;
	record.name = "Probe";
	record.slangSource = "/* FxGripShader { parameters: [ { id: 21, type: 'float', name: 'Amount', key: 'amount' } ] } */";
	KernelImplementation cpu;
	cpu.api = GpuApi::None;
	cpu.entryPoint = "fxGripKernel";
	KernelImplementation cuda;
	cuda.api = GpuApi::Cuda;
	cuda.source = "// Cuda compilation tools, release 13.5, V13.5.37";
	cuda.entryPoint = "fxGripKernel";
	record.implementations = {cpu, cuda};
	EffectManifest base = testManifest();
	base.identity.ofxId = "com.belisoful.ofxgrip.test.kerneldescribe";
	base.identity.uuid = "66666666-6666-4666-8666-666666666666";
	for (const bool accepts : {true, false}) {
		auto factory = std::make_unique<KernelEffectFactoryFor<KernelEffect>>(base, std::vector<KernelRecord>{record});
		ASSERT_TRUE(factory->error().ok()) << factory->error().describe();
		ASSERT_TRUE(factory->manifest().capabilities.cudaRender);
		KernelEngine::shared().registerBackend(std::make_unique<StandInBackend>(true, accepts));
		const int index = PluginRegistry::instance().registerFactory(std::move(factory));
		ASSERT_GE(index, 0);
		MiniHost host(HostOptions::spec());
		ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host.describe(), kOfxStatOK);
		// The slot copies the manifest at registration, before the load action withdraws the path.
		EXPECT_EQ(host.descriptorProps()->getString(kOfxImageEffectPropCudaRenderSupported), accepts ? "true" : "false");
		EXPECT_EQ(host.descriptorProps()->getString(kOfxImageEffectPropCPURenderSupported), "true");
		host.unload();
		PluginRegistry::instance().clear();
	}
	KernelEngine::shared().registerBackend(std::make_unique<StandInBackend>(false, false));
}

namespace {

struct ColorTrace {
	std::string colourspace;
	std::optional<ColorSpace> space;
	bool hasChoice{false};
};

ColorTrace& colorTrace()
{
	static ColorTrace t;
	return t;
}

class ColorEffect final : public Effect {
public:
	Error render(RenderContext& context) override
	{
		colorTrace().colourspace = context.snapshot.info().colourspace;
		colorTrace().space = context.snapshot.colorSpace();
		colorTrace().hasChoice = context.snapshot.has(kParameterIdColorSpace);
		context.output.clear();
		return Error::none();
	}
};

/*! One plug-in on one host, rendered once per call. */
struct ColorRun {
	std::unique_ptr<MiniHost> host;
	std::unique_ptr<Instance> instance;

	ColorRun(bool managedEffect, const HostOptions& options)
	{
		EffectManifest m = testManifest();
		m.identity.ofxId = "com.belisoful.ofxgrip.test.color";
		m.identity.uuid = "55555555-5555-4555-8555-555555555555";
		m.capabilities.colorManagement = managedEffect;
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ColorEffect>>(m));
		EXPECT_GE(index, 0);
		host = std::make_unique<MiniHost>(options);
		EXPECT_EQ(host->load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host->describe(), kOfxStatOK);
		instance = host->createInstance(kOfxImageEffectContextFilter, Project{});
		if (instance) {
			instance->setInput("Source", makeRampImage(64, 64, BitDepth::Float));
		}
	}
	~ColorRun()
	{
		instance.reset();
		host->unload();
		PluginRegistry::instance().clear();
	}
	const ColorTrace& render()
	{
		colorTrace() = ColorTrace{};
		EXPECT_TRUE(instance->render(RenderRequest{}).ok());
		return colorTrace();
	}
};

HostOptions colourManagedHost()
{
	HostOptions options = HostOptions::spec();
	options.colourManagementStyle = "OfxImageEffectColourManagementCore";
	options.colourspace = "ACEScg";
	return options;
}

}  // namespace

TEST(ColorManagement, AManagedEffectReadsTheHostsColourspace)
{
	ColorRun run(true, colourManagedHost());
	ASSERT_NE(run.instance, nullptr);
	// The plug-in declares the full style and the config it reads names from.
	EXPECT_EQ(run.host->descriptorProps()->getString("OfxImageEffectPropColourManagementStyle"), "OfxImageEffectColourManagementFull");
	EXPECT_EQ(run.host->descriptorProps()->getString("OfxImageEffectPropColourManagementAvailableConfigs"), "ofx-native-v1.5_aces-v1.3_ocio-v2.3");
	ASSERT_NE(run.instance->param(kColorSpaceParameterKey), nullptr);

	EXPECT_EQ(run.render().colourspace, "ACEScg");
	EXPECT_EQ(colorTrace().space, (ColorSpace{ColorPrimaries::AcesAp1, ColorTransfer::Linear}));
	EXPECT_TRUE(colorTrace().hasChoice);

	// A name ColorGamut does not implement is carried and resolves to nothing.
	run.instance->setColourspace("arri_logc4");
	EXPECT_EQ(run.render().colourspace, "arri_logc4");
	EXPECT_FALSE(colorTrace().space.has_value());

	// An output that refers to the source clip takes the source's name.
	run.instance->setColourspace("rec1886_rec709_display");
	run.instance->clipProps("Output")->setString("OfxImageClipPropColourspace", "OfxColourspace_Source");
	EXPECT_EQ(run.render().colourspace, "rec1886_rec709_display");
	// An output that states none falls back to the first input that does.
	run.instance->clipProps("Output")->setString("OfxImageClipPropColourspace", "");
	EXPECT_EQ(run.render().colourspace, "rec1886_rec709_display");

	// A choice other than Automatic names the colourspace itself.
	run.instance->setParam(kColorSpaceParameterKey, {1});
	EXPECT_EQ(run.render().colourspace, "srgb_display");
	EXPECT_EQ(colorTrace().space, (ColorSpace{ColorPrimaries::Rec709, ColorTransfer::Srgb}));
	run.instance->setParam(kColorSpaceParameterKey, {static_cast<double>(colorSpaceChoices().size())});
	EXPECT_EQ(run.render().colourspace, "ACES2065-1");
	run.instance->setParam(kColorSpaceParameterKey, {0});
	EXPECT_EQ(run.render().colourspace, "rec1886_rec709_display");
}

TEST(ColorManagement, AHostThatNamesNoColourspaceLeavesTheChoice)
{
	// Q-RESOLVE-028: the host offers no colour management.
	ColorRun run(true, HostOptions::spec());
	ASSERT_NE(run.instance, nullptr);
	EXPECT_FALSE(run.host->descriptorProps()->has("OfxImageEffectPropColourManagementStyle"));
	run.instance->setColourspace("ACEScg");
	EXPECT_EQ(run.render().colourspace, "");
	EXPECT_FALSE(colorTrace().space.has_value());
	run.instance->setParam(kColorSpaceParameterKey, {2});
	EXPECT_EQ(run.render().colourspace, "rec1886_rec709_display");
	EXPECT_EQ(colorTrace().space, (ColorSpace{ColorPrimaries::Rec709, ColorTransfer::Gamma24}));
}

TEST(ColorManagement, AnEffectThatDeclaresNoneReadsNoColourspace)
{
	ColorRun run(false, colourManagedHost());
	ASSERT_NE(run.instance, nullptr);
	EXPECT_FALSE(run.host->descriptorProps()->has("OfxImageEffectPropColourManagementStyle"));
	EXPECT_EQ(run.instance->param(kColorSpaceParameterKey), nullptr);
	EXPECT_EQ(run.render().colourspace, "");
	EXPECT_FALSE(colorTrace().hasChoice);
}

namespace {

std::size_t occurrences(const std::filesystem::path& file, std::string_view text)
{
	std::ifstream in(file);
	std::size_t count = 0;
	for (std::string line; std::getline(in, line);) {
		count += line.find(text) != std::string::npos ? 1u : 0u;
	}
	return count;
}

RenderInfo& timingTrace()
{
	static RenderInfo info;
	return info;
}

class TimingEffect final : public Effect {
public:
	Error render(RenderContext& context) override
	{
		timingTrace() = context.snapshot.info();
		context.output.clear();
		return Error::none();
	}
};

}  // namespace

TEST(ClipTiming, ARenderReadsTheEffectDurationAndEachClipsTiming)
{
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.timing";
	m.identity.uuid = "66666666-6666-4666-8666-666666666666";
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TimingEffect>>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	Project project;
	project.frameRate = 25;
	project.firstFrame = 10;
	project.lastFrame = 109;
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(32, 32, BitDepth::Float));
	PropSet* source = instance->clipProps("Source");
	ASSERT_NE(source, nullptr);
	source->setDoubles(kOfxImageEffectPropFrameRange, {20, 69});
	source->setDoubles(kOfxImageEffectPropUnmappedFrameRange, {40, 139});
	source->setDouble(kOfxImageEffectPropUnmappedFrameRate, 50);
	source->setString(kOfxImageClipPropFieldOrder, kOfxImageFieldLower);

	const std::filesystem::path log = defaultLogDirectory() / "com.belisoful.ofxgrip.test.timing.log";
	const std::size_t firstRenderLines = occurrences(log, "First render on the CPU");
	timingTrace() = RenderInfo{};
	RenderRequest request;
	request.time = 30;
	ASSERT_TRUE(instance->render(request).ok());
	const RenderInfo& info = timingTrace();
	EXPECT_DOUBLE_EQ(info.effectDuration, 100);
	ASSERT_EQ(info.clips.size(), 2u);
	EXPECT_EQ(info.clips[0].name, "Source");
	EXPECT_EQ(info.clips[1].name, kOfxImageEffectOutputClipName);
	const ClipTiming* timing = info.clip("Source");
	ASSERT_NE(timing, nullptr);
	EXPECT_TRUE(timing->connected);
	EXPECT_DOUBLE_EQ(timing->first, 20);
	EXPECT_DOUBLE_EQ(timing->last, 69);
	EXPECT_DOUBLE_EQ(timing->duration(), 50);
	EXPECT_DOUBLE_EQ(timing->frameRate, 25);
	EXPECT_DOUBLE_EQ(timing->unmappedFirst, 40);
	EXPECT_DOUBLE_EQ(timing->unmappedLast, 139);
	EXPECT_DOUBLE_EQ(timing->unmappedFrameRate, 50);
	EXPECT_EQ(timing->fieldOrder, Field::Lower);
	const ClipTiming* output = info.clip(kOfxImageEffectOutputClipName);
	ASSERT_NE(output, nullptr);
	EXPECT_DOUBLE_EQ(output->first, 10);
	EXPECT_DOUBLE_EQ(output->last, 109);

	// A host that states no unmapped values reports the mapped ones in their place.
	source->reset(kOfxImageEffectPropUnmappedFrameRange);
	source->reset(kOfxImageEffectPropUnmappedFrameRate);
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_DOUBLE_EQ(timingTrace().clip("Source")->unmappedFirst, 20);
	EXPECT_DOUBLE_EQ(timingTrace().clip("Source")->unmappedFrameRate, 25);

	// A host that states no effect duration reports the span of the time bounds.
	instance->props().reset(kOfxImageEffectInstancePropEffectDuration);
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_DOUBLE_EQ(timingTrace().effectDuration, 100);
	// The instance names the API of its first render on each API once.
	EXPECT_EQ(occurrences(log, "First render on the CPU"), firstRenderLines + 1);

	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

TEST(ClipTiming, OnResolveAnUnmappedRangeOfZeroReadsAsTheMappedRange)
{
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.timing";
	m.identity.uuid = "66666666-6666-4666-8666-666666666666";
	for (const bool resolve : {true, false}) {
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TimingEffect>>(m));
		ASSERT_GE(index, 0);
		MiniHost host(resolve ? HostOptions::resolve21() : HostOptions::spec());
		ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host.describe(), kOfxStatOK);
		Project project;
		project.lastFrame = 119;
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, project);
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(32, 32, BitDepth::Float));
		instance->clipProps("Source")->setDoubles(kOfxImageEffectPropUnmappedFrameRange, {0, 0});
		ASSERT_TRUE(instance->render(RenderRequest{}).ok());
		const ClipTiming* timing = timingTrace().clip("Source");
		ASSERT_NE(timing, nullptr);
		EXPECT_DOUBLE_EQ(timing->unmappedLast, resolve ? 119 : 0) << "resolve=" << resolve;

		// The Fusion page states no rate and a range of 0..0. The timeline's range stands in there.
		instance->clipProps("Source")->setDoubles(kOfxImageEffectPropFrameRange, {0, 0});
		instance->clipProps("Source")->setDouble(kOfxImageEffectPropFrameRate, 0);
		ASSERT_TRUE(instance->render(RenderRequest{}).ok());
		timing = timingTrace().clip("Source");
		ASSERT_NE(timing, nullptr);
		EXPECT_DOUBLE_EQ(timing->last, resolve ? 119 : 0) << "resolve=" << resolve;
		EXPECT_DOUBLE_EQ(timing->frameRate, 0) << "resolve=" << resolve;
		instance.reset();
		host.unload();
		PluginRegistry::instance().clear();
	}
}

namespace {

class ProjectEffect final : public Effect {
public:
	Error onRegionOfDefinition(const RegionArgs&, const RenderSnapshot& snapshot, RectD& rod, bool& handled) override
	{
		const RenderInfo& info = snapshot.info();
		rod = {info.projectOffset.x, info.projectOffset.y, info.projectOffset.x + info.projectSize.x, info.projectOffset.y + info.projectSize.y};
		handled = true;
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		timingTrace() = context.snapshot.info();
		context.output.clear();
		return Error::none();
	}
};

struct ProjectRun {
	EffectManifest manifest = [] {
		EffectManifest m = testManifest();
		m.identity.ofxId = "com.belisoful.ofxgrip.test.project";
		m.identity.uuid = "77777777-7777-4777-8777-777777777777";
		return m;
	}();
	std::unique_ptr<MiniHost> host;
	explicit ProjectRun(const HostOptions& options)
	{
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<ProjectEffect>>(manifest));
		EXPECT_GE(index, 0);
		host = std::make_unique<MiniHost>(options);
		EXPECT_EQ(host->load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host->describe(), kOfxStatOK);
	}
	~ProjectRun()
	{
		host->unload();
		PluginRegistry::instance().clear();
	}
	static void shrink(Instance& instance)
	{
		instance.props().setDoubles(kOfxImageEffectPropProjectSize, {100, 50});
		instance.props().setDoubles(kOfxImageEffectPropProjectExtent, {100, 50});
	}
};

Project projectOfSize(int width, int height)
{
	Project project;
	project.width = width;
	project.height = height;
	return project;
}

}  // namespace

TEST(ReducedPlayback, AShrunkResolveProjectReadsAsTheFullProjectAtAReducedScale)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod.x2, 200);

	ProjectRun::shrink(*instance);
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	// The effect answers the full project; the host receives its own half-size units.
	EXPECT_EQ(rod.x2, 100);
	EXPECT_EQ(rod.y2, 50);
	RenderRequest request;
	request.window = RectI{0, 0, 100, 50};
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100}));
	EXPECT_EQ(timingTrace().renderScale, (Point2D{0.5, 0.5}));

	// The reference lives in the instance state, so a reopened instance keeps it.
	ASSERT_EQ(instance->syncPrivateData(), kOfxStatOK);
	const std::string state = stringValue(*instance, kInstanceStateParameterKey);
	instance.reset();
	Project half = projectOfSize(100, 50);
	instance = run.host->createInstance(kOfxImageEffectContextFilter, half, "Edit", [&state](minihost::ParamSet& params) {
		params.find(kInstanceStateParameterKey)->setStringValue(state);
	});
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100}));
	EXPECT_EQ(timingTrace().renderScale, (Point2D{0.5, 0.5}));
}

namespace {

/*! Saves an instance as a host does and returns the state a reopened project holds. */
std::string savedState(Instance& instance)
{
	instance.prepareToSave();
	return stringValue(instance, kInstanceStateParameterKey);
}

/*! Renders one frame at the size the instance was created at. Resolve is asked to sync only after
    that (Q-RESOLVE-045). */
void showOneFrame(Instance& instance)
{
	const Project& project = instance.project();
	instance.setInput("Source", makeRampImage(project.width, project.height, BitDepth::Float));
	RenderRequest request;
	request.window = RectI{0, 0, project.width, project.height};
	EXPECT_TRUE(instance.render(request).ok());
}

/*! Reopens a saved state at Half and returns what a render reads. */
RenderInfo reopenedAtHalf(ProjectRun& run, const std::string& state)
{
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit", [&state](minihost::ParamSet& params) {
		params.find(kInstanceStateParameterKey)->setStringValue(state);
	});
	EXPECT_NE(instance, nullptr);
	if (instance == nullptr) {
		return {};
	}
	instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
	RenderRequest request;
	request.window = RectI{0, 0, 100, 50};
	EXPECT_TRUE(instance->render(request).ok());
	return timingTrace();
}

}  // namespace

TEST(ReducedPlayback, ASizeFirstSeenInARenderSurvivesASaveAndReopen)
{
	for (const bool stated : {true, false}) {
		HostOptions options = HostOptions::resolve21();
		options.noNeedsSyncing = !stated;
		ProjectRun run(options);
		// Added at Half, then played at Full: only region and render actions see the full size.
		std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit");
		ASSERT_NE(instance, nullptr);
		savedState(*instance);
		instance->setInput("Source", makeRampImage(200, 100, BitDepth::Float));
		instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
		instance->props().setDoubles(kOfxImageEffectPropProjectExtent, {200, 100});
		RenderRequest request;
		request.window = RectI{0, 0, 200, 100};
		ASSERT_TRUE(instance->render(request).ok());
		ProjectRun::shrink(*instance);
		const std::string state = savedState(*instance);
		instance.reset();
		const RenderInfo info = reopenedAtHalf(run, state);
		EXPECT_EQ(info.projectSize, (Point2D{200, 100})) << "stated=" << stated;
		EXPECT_EQ(info.renderScale, (Point2D{0.5, 0.5})) << "stated=" << stated;
	}
}

TEST(ReducedPlayback, TheSizeAtCreationIsInTheStateWithoutASync)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100), "Edit");
	ASSERT_NE(instance, nullptr);
	// A host that saves without `syncPrivateData` still writes the size.
	const std::string state = stringValue(*instance, kInstanceStateParameterKey);
	instance.reset();
	EXPECT_EQ(reopenedAtHalf(run, state).projectSize, (Point2D{200, 100}));
}

TEST(ReducedPlayback, TheSizeAtCreationSurvivesOnTheColorPage)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(200, 100), "Color");
	ASSERT_NE(instance, nullptr);
	EXPECT_EQ(stringValue(*instance, kInstanceStateParameterKey), "");
	showOneFrame(*instance);
	const std::string state = savedState(*instance);
	EXPECT_NE(state, "");
	instance.reset();
	EXPECT_EQ(reopenedAtHalf(run, state).projectSize, (Point2D{200, 100}));
}

namespace {

/*! An instance on Resolve's Edit page, with the calls a plug-in window makes. */
struct WindowRun {
	ProjectRun run;
	std::unique_ptr<Instance> instance;
	explicit WindowRun(const HostOptions& options = HostOptions::resolve21()) : run(options)
	{
		instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit");
	}
	OfxHostServices& services() const { return static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData))->ofxServices(); }
	/*! Sets the gain on this thread, outside every action. */
	void setGain(double value) const
	{
		const EditScope scope(services(), "Edit in the window");
		EXPECT_TRUE(services().parameters().setCurrent(kGain, Value(value)).ok());
	}
	bool wantsSync() const { return services().paramSetProperties().getInt(kOfxPropParamSetNeedsSyncing, 0, 0) != 0; }
	/*! Opens the project the host saved, as a second instance. */
	std::unique_ptr<Instance> reopened() const
	{
		return run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit", [this](minihost::ParamSet& params) { instance->copySavedTo(params); });
	}
	double savedGain() const
	{
		const std::unique_ptr<Instance> other = reopened();
		return other != nullptr ? numericValue(*other, "gain")[0] : -1;
	}
};

}  // namespace

TEST(OutsideWrites, AValueSetFromAWindowIsInTheSavedProject)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	w.instance->prepareToSave();
	w.setGain(3);
	EXPECT_DOUBLE_EQ(numericValue(*w.instance, "gain")[0], 3);
	// The host shows the value and does not save it (Q-RESOLVE-047).
	EXPECT_DOUBLE_EQ(w.savedGain(), 1);
	EXPECT_TRUE(w.instance->prepareToSave());
	EXPECT_DOUBLE_EQ(w.savedGain(), 3);
	// The value is written again once.
	EXPECT_FALSE(w.instance->prepareToSave());
}

TEST(OutsideWrites, OnlyTheLastValueIsSaved)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	for (const double value : {2.0, 4.0, 6.0}) {
		w.setGain(value);
	}
	w.instance->prepareToSave();
	EXPECT_DOUBLE_EQ(w.savedGain(), 6);
}

TEST(OutsideWrites, TheWritesAreRepeatedInTheirOrder)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	{
		const EditScope scope(w.services(), "Edit in the window");
		ASSERT_TRUE(w.services().parameters().set(kGain, 2, Value(4.0)).ok());
		ASSERT_TRUE(w.services().parameters().setCurrent(kGain, Value(6.0)).ok());
	}
	const Param* gain = w.instance->param("gain");
	const std::vector<Time> keys = gain->keyTimes();
	const std::vector<double> value = gain->numericValueAt(2);
	w.instance->prepareToSave();
	EXPECT_EQ(gain->keyTimes(), keys);
	EXPECT_EQ(gain->numericValueAt(2), value);
	const std::unique_ptr<Instance> other = w.reopened();
	ASSERT_NE(other, nullptr);
	EXPECT_EQ(other->param("gain")->numericValueAt(2), value);
}

TEST(OutsideWrites, AChangeTheHostReportsLaterStands)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	w.setGain(3);
	w.instance->setParam("gain", {5});
	ASSERT_EQ(w.instance->instanceChanged("gain"), kOfxStatOK);
	w.instance->prepareToSave();
	EXPECT_DOUBLE_EQ(numericValue(*w.instance, "gain")[0], 5);
	EXPECT_DOUBLE_EQ(w.savedGain(), 5);
	// A move of the playhead reports the parameter too, and is no change of its value.
	w.setGain(7);
	ASSERT_EQ(w.instance->instanceChanged("gain", 1, kOfxChangeTime), kOfxStatOK);
	w.instance->prepareToSave();
	EXPECT_DOUBLE_EQ(w.savedGain(), 7);
}

TEST(OutsideWrites, AWriteInsideAnActionReplacesTheEarlierOne)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	w.setGain(3);
	{
		OfxHostServices::PhaseScope scope(w.services(), Phase::InstanceChanged);
		ASSERT_TRUE(w.services().parameters().setCurrent(kGain, Value(8.0)).ok());
	}
	w.instance->prepareToSave();
	EXPECT_DOUBLE_EQ(numericValue(*w.instance, "gain")[0], 8);
}

TEST(OutsideWrites, TheSyncWaitsForTheFirstRender)
{
	// Q-RESOLVE-045: a request before the first render ends the host.
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	w.setGain(3);
	EXPECT_FALSE(w.wantsSync());
	showOneFrame(*w.instance);
	EXPECT_TRUE(w.instance->prepareToSave());
	EXPECT_DOUBLE_EQ(w.savedGain(), 3);
}

TEST(OutsideWrites, TheInstanceStateIsSavedToo)
{
	const WindowRun w;
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	w.instance->prepareToSave();
	{
		const EditScope scope(w.services(), "Store in the window");
		ASSERT_TRUE(w.services().persistence().store("window", Bytes{4, 2}).ok());
	}
	EXPECT_TRUE(w.instance->prepareToSave());
	const std::unique_ptr<Instance> other = w.reopened();
	ASSERT_NE(other, nullptr);
	Bytes stored;
	ASSERT_TRUE(static_cast<Effect*>(other->props().getPointer(kOfxPropInstanceData))->services().persistence().load("window", stored).ok());
	EXPECT_EQ(stored, (Bytes{4, 2}));
}

TEST(OutsideWrites, AHostThatSavesThemIsNotAskedToSync)
{
	const WindowRun w(HostOptions::spec());
	ASSERT_NE(w.instance, nullptr);
	showOneFrame(*w.instance);
	w.instance->prepareToSave();
	w.setGain(3);
	EXPECT_FALSE(w.wantsSync());
	EXPECT_DOUBLE_EQ(w.savedGain(), 3);
}

TEST(ReducedPlayback, AStateTheHostEmptiedIsWrittenAgainOnTheColorPage)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(200, 100), "Color");
	ASSERT_NE(instance, nullptr);
	RectD rod;
	showOneFrame(*instance);
	const std::string state = savedState(*instance);
	EXPECT_NE(state, "");
	// An undo on another node does this on the Color page.
	instance->setStringParam(kInstanceStateParameterKey, "");
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(savedState(*instance), state);
}

TEST(ReducedPlayback, EverySyncOnTheColorPageWritesTheStateUpToALimit)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(100, 50), "Color");
	ASSERT_NE(instance, nullptr);
	RectD rod;
	showOneFrame(*instance);
	const auto syncs = [&] {
		int count = 0;
		while (count < 100 && instance->regionOfDefinition(0, {1, 1}, rod) == kOfxStatOK && instance->prepareToSave()) {
			++count;
		}
		return count;
	};
	// The first sync writes twice, because the host delivers another inside it (Q-RESOLVE-059).
	EXPECT_EQ(syncs(), 7);
	// Resolve syncs at the switch to Full and can leave that write out of the project it saves later.
	const std::string reduced = savedState(*instance);
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
	EXPECT_EQ(syncs(), 9);
	const std::string full = savedState(*instance);
	EXPECT_NE(full, reduced);
	// The host goes back to the older state in sight of the instance.
	instance->setStringParam(kInstanceStateParameterKey, reduced);
	EXPECT_GE(syncs(), 1);
	EXPECT_EQ(savedState(*instance), full);
	// A state from elsewhere, such as a pasted grade, stays.
	const std::string other = full + " ";
	instance->setStringParam(kInstanceStateParameterKey, other);
	EXPECT_EQ(syncs(), 0);
	EXPECT_EQ(instance->param(kInstanceStateParameterKey)->stringValueAt(0), other);
}

TEST(ReducedPlayback, AReturnToTheLoadedStateOnTheColorPageIsUndone)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(100, 50), "Color");
	showOneFrame(*instance);
	const std::string loaded = savedState(*instance);
	instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(100, 50), "Color", [&loaded](minihost::ParamSet& params) { params.find(kInstanceStateParameterKey)->setStringValue(loaded); });
	showOneFrame(*instance);
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	const std::string full = savedState(*instance);
	ASSERT_NE(full, loaded);
	instance->setStringParam(kInstanceStateParameterKey, loaded);
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(savedState(*instance), full);
}

TEST(ReducedPlayback, AnEditOnTheColorPageWritesNoUnchangedState)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(200, 100), "Color");
	ASSERT_NE(instance, nullptr);
	EXPECT_EQ(instance->param(kInstanceStateParameterKey)->stringValueAt(0), "");
	EXPECT_EQ(instance->clipChanged("Source"), kOfxStatOK);
	EXPECT_EQ(instance->param(kInstanceStateParameterKey)->stringValueAt(0), "");
	showOneFrame(*instance);
	EXPECT_TRUE(instance->prepareToSave());
	EXPECT_NE(instance->param(kInstanceStateParameterKey)->stringValueAt(0), "");
}

TEST(ReducedPlayback, TheHostIsAskedToSyncOnlyAfterTheFirstRender)
{
	for (const char* page : {"Edit", "Color"}) {
		ProjectRun run(HostOptions::resolve21());
		std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextGeneral, projectOfSize(100, 50), page);
		ASSERT_NE(instance, nullptr);
		// Every question before a render, with a larger project that has to reach the state. The
		// mini host fails each action after a request that came too early, as Resolve aborts.
		instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
		RectD rod;
		std::map<std::string, std::vector<FrameRange>> frames;
		EXPECT_EQ(instance->clipPreferences(), kOfxStatOK);
		EXPECT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
		EXPECT_NE(instance->framesNeeded(0, frames), kOfxStatErrFatal);
		EXPECT_EQ(instance->clipChanged("Source"), kOfxStatOK);
		EXPECT_FALSE(instance->prepareToSave()) << page;
		instance->props().setDoubles(kOfxImageEffectPropProjectSize, {400, 200});
		EXPECT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
		showOneFrame(*instance);
		EXPECT_TRUE(instance->prepareToSave()) << page;
	}
}

TEST(ReducedPlayback, TheHostIsAskedToSyncOnlyWhileStateWaits)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit");
	ASSERT_NE(instance, nullptr);
	showOneFrame(*instance);
	EXPECT_FALSE(instance->prepareToSave());
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_TRUE(instance->prepareToSave());
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_FALSE(instance->prepareToSave());
}

TEST(ReducedPlayback, TheFusionPageAndOtherHostsReadTheProjectAsStated)
{
	for (const bool resolve : {true, false}) {
		ProjectRun run(resolve ? HostOptions::resolve21() : HostOptions::spec());
		std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100), resolve ? "Fusion" : "");
		ASSERT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
		RectD rod;
		ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
		ProjectRun::shrink(*instance);
		ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
		EXPECT_EQ(rod.x2, 100) << "resolve=" << resolve;
		RenderRequest request;
		request.window = RectI{0, 0, 100, 50};
		ASSERT_TRUE(instance->render(request).ok());
		EXPECT_EQ(timingTrace().projectSize, (Point2D{100, 50})) << "resolve=" << resolve;
		EXPECT_EQ(timingTrace().renderScale, (Point2D{1, 1})) << "resolve=" << resolve;
	}
}

TEST(ReducedPlayback, ANewShapeReplacesTheReference)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(100, 100, BitDepth::Float));
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	// A square timeline is a new shape, not a reduced playback resolution.
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {100, 100});
	instance->props().setDoubles(kOfxImageEffectPropProjectExtent, {100, 100});
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod.x2, 100);
	EXPECT_EQ(rod.y2, 100);
}

namespace {

/*! States a timeline size for this process in the plug-ins' channel folder, as the Resolve
    script does, and removes it when the test ends. */
struct StatedTimeline {
	ChannelMailbox mailbox{defaultChannelDirectory()};
	void state(int width, int height) { ASSERT_TRUE(mailbox.writeTimelineSize(ChannelTimelineSize{currentProcessId(), width, height}).ok()); }
	~StatedTimeline()
	{
		std::error_code ec;
		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(mailbox.timelineDirectory(), ec)) {
			ChannelTimelineSize size;
			if (ChannelTimelineSize::fromStem(entry.path().stem().string(), size) && size.processId == currentProcessId()) {
				std::filesystem::remove(entry.path(), ec);
			}
		}
	}
};

}  // namespace

TEST(ReducedPlayback, AStatedTimelineSizeCorrectsAnInstanceCreatedAtAReducedSize)
{
	StatedTimeline timeline;
	ProjectRun run(HostOptions::resolve21());
	// Created at Half, the instance has never seen the full size.
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
	RenderRequest request;
	request.window = RectI{0, 0, 100, 50};
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{100, 50}));
	// The script states the timeline's size; the next action reads the full project.
	timeline.state(200, 100);
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100}));
	EXPECT_EQ(timingTrace().renderScale, (Point2D{0.5, 0.5}));
}

TEST(ReducedPlayback, AStatedTimelineSizeCorrectsATimelineMadeSmaller)
{
	StatedTimeline timeline;
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(400, 200), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(200, 100, BitDepth::Float));
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	// The timeline becomes 200x100 at Full. The kept reference reads it as a reduced size.
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
	instance->props().setDoubles(kOfxImageEffectPropProjectExtent, {200, 100});
	RenderRequest request;
	request.window = RectI{0, 0, 200, 100};
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{400, 200}));
	timeline.state(200, 100);
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100}));
	EXPECT_EQ(timingTrace().renderScale, (Point2D{1, 1}));
}

TEST(ReducedPlayback, AStatementOfAnotherShapeOrASmallerSizeIsIgnored)
{
	StatedTimeline timeline;
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
	RenderRequest request;
	request.window = RectI{0, 0, 200, 100};
	// A square timeline's statement, then one smaller than the stated project: both are left
	// over from another timeline.
	for (const Point2D stated : {Point2D{300, 300}, Point2D{100, 50}}) {
		timeline.state(static_cast<int>(stated.x), static_cast<int>(stated.y));
		ASSERT_TRUE(instance->render(request).ok());
		EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100})) << stated.x;
		EXPECT_EQ(timingTrace().renderScale, (Point2D{1, 1})) << stated.x;
	}
}

TEST(ReducedPlayback, TheDebugResetForgetsTheReference)
{
	ProjectRun run(HostOptions::resolve21());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(400, 200), "Edit");
	ASSERT_NE(instance, nullptr);
	instance->setInput("Source", makeRampImage(200, 100, BitDepth::Float));
	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	instance->props().setDoubles(kOfxImageEffectPropProjectSize, {200, 100});
	instance->props().setDoubles(kOfxImageEffectPropProjectExtent, {200, 100});
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_TRUE(effect->services().time().resetProjectReference());
	RenderRequest request;
	request.window = RectI{0, 0, 200, 100};
	ASSERT_TRUE(instance->render(request).ok());
	EXPECT_EQ(timingTrace().projectSize, (Point2D{200, 100}));
	EXPECT_EQ(timingTrace().renderScale, (Point2D{1, 1}));
}

TEST(ReducedPlayback, TheResetDoesNothingWhereTheHostStatesTheProjectFaithfully)
{
	ProjectRun run(HostOptions::spec());
	std::unique_ptr<Instance> instance = run.host->createInstance(kOfxImageEffectContextFilter, projectOfSize(200, 100));
	ASSERT_NE(instance, nullptr);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	EXPECT_FALSE(effect->services().time().resetProjectReference());
}

namespace {

struct TemporalTrace {
	int earlierWidth{0};
	bool sameAtRenderTime{false};
	bool heldAcrossCalls{false};
	bool matteEarlier{false};
	int laterWidth{0};
};

TemporalTrace& temporalTrace()
{
	static TemporalTrace trace;
	return trace;
}

class TemporalEffect final : public Effect {
public:
	Error onFramesNeeded(Time time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override
	{
		frames["Source"] = {{time + 1, time - 1}};
		frames["Matte"] = {{time, time}};
		handled = true;
		return Error::none();
	}
	Error render(RenderContext& context) override
	{
		TemporalTrace& trace = temporalTrace();
		trace = {};
		const Time t = context.args.time;
		const InputImage* earlier = context.inputAt("Source", t - 1);
		trace.earlierWidth = earlier != nullptr ? earlier->view.desc.bounds.width() : 0;
		trace.heldAcrossCalls = earlier != nullptr && context.inputAt("Source", t - 1) == earlier && earlier->time == t - 1;
		trace.sameAtRenderTime = context.inputAt("Source", t) == context.input("Source");
		trace.matteEarlier = context.inputAt("Matte", t - 1) != nullptr;
		const InputImage* later = context.inputAt("Source", t + 1);
		trace.laterWidth = later != nullptr ? later->view.desc.bounds.width() : 0;
		context.output.clear();
		return Error::none();
	}
};

struct TemporalRun {
	EffectManifest manifest;
	std::unique_ptr<MiniHost> host;
	std::unique_ptr<Instance> instance;
	TemporalRun(const HostOptions& options, bool temporal)
	{
		manifest = testManifest();
		manifest.identity.ofxId = "com.belisoful.ofxgrip.test.temporal";
		manifest.identity.uuid = "88888888-8888-4888-8888-888888888888";
		manifest.clips = {ClipSpec{"Source", "Source", false, false, temporal, {Components::RGBA}},
		                  ClipSpec{"Matte", "Matte", true, false, false, {Components::RGBA}}};
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<TemporalEffect>>(manifest));
		EXPECT_GE(index, 0);
		host = std::make_unique<MiniHost>(options);
		EXPECT_EQ(host->load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host->describe(), kOfxStatOK);
		instance = host->createInstance(kOfxImageEffectContextFilter, projectOfSize(100, 50));
		EXPECT_NE(instance, nullptr);
		instance->setInput("Source", makeRampImage(100, 50, BitDepth::Float));
		instance->setInputAt("Source", 9, makeRampImage(40, 20, BitDepth::Float));
		instance->setInput("Matte", makeRampImage(100, 50, BitDepth::Float));
		instance->setInputAt("Matte", 9, makeRampImage(30, 20, BitDepth::Float));
	}
	~TemporalRun()
	{
		instance.reset();
		host->unload();
		PluginRegistry::instance().clear();
	}
	void render()
	{
		RenderRequest request;
		request.time = 10;
		request.window = RectI{0, 0, 100, 50};
		ASSERT_TRUE(instance->render(request).ok());
	}
};

}  // namespace

TEST(TemporalAccess, ARenderReadsTheFramesItNamed)
{
	TemporalRun run(HostOptions::spec(), true);
	// A temporal clip makes the effect declare temporal access.
	EXPECT_EQ(run.host->descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 1);
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(run.instance->framesNeeded(10, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{9, 11}}));
	EXPECT_EQ(frames["Matte"], (std::vector<FrameRange>{{10, 10}}));
	run.render();
	EXPECT_EQ(temporalTrace().earlierWidth, 40);
	EXPECT_TRUE(temporalTrace().heldAcrossCalls);
	EXPECT_TRUE(temporalTrace().sameAtRenderTime);
	// The matte declares no temporal access.
	EXPECT_FALSE(temporalTrace().matteEarlier);
	EXPECT_EQ(temporalTrace().laterWidth, 100);
}

TEST(TemporalAccess, AnEffectWithoutTemporalAccessReadsTheRenderTimeOnly)
{
	TemporalRun run(HostOptions::spec(), false);
	EXPECT_EQ(run.host->descriptorProps()->getInt(kOfxImageEffectPropTemporalClipAccess), 0);
	run.render();
	EXPECT_EQ(temporalTrace().earlierWidth, 0);
	EXPECT_TRUE(temporalTrace().sameAtRenderTime);
	EXPECT_EQ(temporalTrace().laterWidth, 0);
}

TEST(TemporalAccess, AnUnconnectedClipGetsNoRangeOnResolve)
{
	for (const bool resolve : {true, false}) {
		TemporalRun run(resolve ? HostOptions::resolve21() : HostOptions::spec(), true);
		run.instance->disconnect("Matte");
		std::map<std::string, std::vector<FrameRange>> frames;
		ASSERT_EQ(run.instance->framesNeeded(10, frames), kOfxStatOK);
		EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{9, 11}}));
		// Q-RESOLVE-037: the adapter writes no range the host lacks.
		EXPECT_TRUE(run.instance->framesNeededRejectedWrites().empty()) << "resolve=" << resolve;
		EXPECT_EQ(frames.count("Matte"), resolve ? 0u : 1u);
	}
}

namespace {

constexpr ParameterId kShapeParameter = 40;

class InterpolatingEffect final : public Effect {
public:
	Error render(RenderContext& context) override
	{
		context.output.clear();
		return Error::none();
	}
	std::string interpolateCustom(const ParameterSpec& spec, std::string_view left, std::string_view right, double amount, Time time) const override
	{
		if (spec.meta.count("override") == 0) {
			return Effect::interpolateCustom(spec, left, right, amount, time);
		}
		return spec.key + "@" + std::to_string(static_cast<int>(time));
	}
};

std::string numberText(double number)
{
	ValueDictionary d;
	d.setNumber(number);
	return base64Encode(d.encode());
}

double numberIn(const std::string& text)
{
	Bytes bytes;
	ValueDictionary d;
	if (!base64Decode(text, bytes) || !ValueDictionary::decode(bytes, d).ok()) {
		return -1;
	}
	return d.numberAt().value_or(-1);
}

HostOptions animatingHost()
{
	HostOptions options = HostOptions::spec();
	options.supportsCustomAnimation = true;
	return options;
}

struct InterpolationRun {
	InterpolationRun(HostOptions options, bool override)
	: host(std::move(options))
	{
		EffectManifest m = testManifest();
		m.identity.ofxId = "com.belisoful.ofxgrip.test.interpolation";
		m.identity.uuid = "77777777-7777-4777-8777-777777777777";
		ParameterSpec shape;
		shape.id = kShapeParameter;
		shape.key = "shape";
		shape.type = ParameterType::Custom;
		shape.label = "Shape";
		shape.defaultValue = Value(numberText(0));
		if (override) {
			shape.meta["override"] = Value(true);
		}
		m.parameters.push_back(shape);
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<InterpolatingEffect>>(m));
		EXPECT_GE(index, 0);
		EXPECT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host.describe(), kOfxStatOK);
		instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
	}
	~InterpolationRun()
	{
		instance.reset();
		host.unload();
		PluginRegistry::instance().clear();
	}
	MiniHost host;
	std::unique_ptr<Instance> instance;
};

}  // namespace

TEST(CustomInterpolation, TheHostBlendsAnAnimatedDictionaryThroughTheCallback)
{
	InterpolationRun run(animatingHost(), false);
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* shape = run.instance->param("shape");
	ASSERT_NE(shape, nullptr);
	EXPECT_EQ(shape->props().getInt(kOfxParamPropAnimates), 1);
	EXPECT_NE(shape->props().getPointer(kOfxParamPropCustomInterpCallbackV1), nullptr);
	shape->setStringValueAt(0, numberText(0));
	shape->setStringValueAt(10, numberText(10));
	EXPECT_DOUBLE_EQ(numberIn(shape->stringValueAt(5)), 5.0);
	EXPECT_DOUBLE_EQ(numberIn(shape->stringValueAt(10)), 10.0);

	Effect* effect = static_cast<Effect*>(run.instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	Value read;
	ASSERT_TRUE(effect->services().parameters().get(kShapeParameter, 2.5, read).ok());
	EXPECT_DOUBLE_EQ(numberIn(read.as<std::string>()), 2.5);
}

TEST(CustomInterpolation, AnEffectOverrideAnswersTheHost)
{
	InterpolationRun run(animatingHost(), true);
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* shape = run.instance->param("shape");
	ASSERT_NE(shape, nullptr);
	shape->setStringValueAt(0, numberText(0));
	shape->setStringValueAt(10, numberText(10));
	EXPECT_EQ(shape->stringValueAt(4), "shape@4");
}

TEST(CustomInterpolation, AHostWithoutCustomAnimationGetsAStaticParameter)
{
	InterpolationRun run(HostOptions::resolve21(), false);
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* shape = run.instance->param("shape");
	ASSERT_NE(shape, nullptr);
	EXPECT_EQ(shape->props().getInt(kOfxParamPropAnimates), 0);
	EXPECT_EQ(shape->props().getPointer(kOfxParamPropCustomInterpCallbackV1), nullptr);
}

namespace {

constexpr ParameterId kFontParameter = 41;
constexpr ParameterId kPathParameter = 42;

std::vector<std::string> testFamilies()
{
	return {"Gamma", "Alpha", "Beta", "R&B"};
}

struct FontAndPathRun {
	explicit FontAndPathRun(HostOptions options, const std::function<void(minihost::ParamSet&)>& restore = {})
	: host(std::move(options))
	{
		setFontCatalogProvider(testFamilies);
		EffectManifest m = testManifest();
		m.identity.ofxId = "com.belisoful.ofxgrip.test.fontpath";
		m.identity.uuid = "88888888-8888-4888-8888-888888888888";
		m.parameters.push_back(ParameterSpec::fontParam(kFontParameter, "font", "Font", "Beta"));
		m.parameters.push_back(ParameterSpec::pathParam(kPathParameter, "outline", "Outline"));
		const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<InterpolatingEffect>>(m));
		EXPECT_GE(index, 0);
		EXPECT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		EXPECT_EQ(host.describe(), kOfxStatOK);
		instance = host.createInstance(kOfxImageEffectContextFilter, Project{}, {}, restore);
	}
	~FontAndPathRun()
	{
		instance.reset();
		host.unload();
		PluginRegistry::instance().clear();
		setFontCatalogProvider(nullptr);
	}
	Effect* effect() const { return static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData)); }
	MiniHost host;
	std::unique_ptr<Instance> instance;
};

}  // namespace

TEST(FontMenu, AChoiceListsTheFamiliesAndReadsAsTheFamilyName)
{
	FontAndPathRun run(HostOptions::spec());
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* font = run.instance->param("font");
	ASSERT_NE(font, nullptr);
	EXPECT_EQ(font->type(), kOfxParamTypeChoice);
	// The accented family is left out: the strict label sanitizer would change it.
	EXPECT_EQ(font->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Alpha", "Beta", "Gamma"}));
	EXPECT_EQ(font->props().getInt(kOfxParamPropAnimates), 0);
	EXPECT_EQ(font->numericValueAt(0), (std::vector<double>{1}));

	ParameterService& params = run.effect()->services().parameters();
	Value read;
	ASSERT_TRUE(params.getCurrent(kFontParameter, read).ok());
	EXPECT_EQ(read.as<std::string>(), "Beta");
	{
		EditScope scope(run.effect()->services(), "test edit");
		EXPECT_TRUE(params.setCurrent(kFontParameter, Value(std::string("Gamma"))).ok());
		EXPECT_EQ(params.setCurrent(kFontParameter, Value(std::string("Missing"))).code(), ErrorCode::Value);
	}
	EXPECT_EQ(font->numericValueAt(0), (std::vector<double>{2}));
	ASSERT_TRUE(params.getCurrent(kFontParameter, read).ok());
	EXPECT_EQ(read.as<std::string>(), "Gamma");
}

TEST(FontMenu, AChoiceKeepsTheFamilyNameInAHiddenString)
{
	FontAndPathRun run(HostOptions::spec());
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* family = run.instance->param(fontFamilyParameterName("font"));
	ASSERT_NE(family, nullptr);
	EXPECT_EQ(family->type(), kOfxParamTypeString);
	EXPECT_EQ(family->props().getInt(kOfxParamPropSecret), 1);
	EXPECT_EQ(family->props().getInt(kOfxParamPropAnimates), 0);
	EXPECT_EQ(family->stringValueAt(0), "Beta");

	ParameterService& params = run.effect()->services().parameters();
	{
		EditScope scope(run.effect()->services(), "test edit");
		EXPECT_TRUE(params.setCurrent(kFontParameter, Value(std::string("Alpha"))).ok());
	}
	EXPECT_EQ(family->stringValueAt(0), "Alpha") << "a write through the services records the family";

	run.instance->setParam("font", {2});
	EXPECT_EQ(run.instance->instanceChanged("font"), kOfxStatOK);
	EXPECT_EQ(family->stringValueAt(0), "Gamma") << "a user edit records the family";
}

TEST(FontMenu, ANewInstanceSelectsTheStoredFamilyByName)
{
	// The project was saved where the list put Gamma at index 0, so the index it kept is 0.
	FontAndPathRun run(HostOptions::spec(), [](minihost::ParamSet& set) {
		set.find("font")->setNumericValue({0});
		set.find(fontFamilyParameterName("font"))->setStringValue("Gamma");
	});
	ASSERT_NE(run.instance, nullptr);
	EXPECT_EQ(run.instance->param("font")->numericValueAt(0), (std::vector<double>{2}));
	Value read;
	ASSERT_TRUE(run.effect()->services().parameters().getCurrent(kFontParameter, read).ok());
	EXPECT_EQ(read.as<std::string>(), "Gamma");
}

TEST(FontMenu, AHostThatStatesNoEntriesOnTheInstanceUsesTheDeclaredOnes)
{
	// Q-RESOLVE-049: the Fusion page states the entries only after it created the instance.
	FontAndPathRun run(HostOptions::spec(), [](minihost::ParamSet& set) {
		set.find("font")->setNumericValue({0});
		set.find("font")->props().setStrings(kOfxParamPropChoiceOption, {});
		set.find(fontFamilyParameterName("font"))->setStringValue("Gamma");
	});
	ASSERT_NE(run.instance, nullptr);
	EXPECT_EQ(run.instance->param("font")->numericValueAt(0), (std::vector<double>{2}));
	Value read;
	ASSERT_TRUE(run.effect()->services().parameters().getCurrent(kFontParameter, read).ok());
	EXPECT_EQ(read.toText(), "Gamma");
	run.instance->setParam("font", {1});
	EXPECT_EQ(run.instance->instanceChanged("font"), kOfxStatOK);
	EXPECT_EQ(run.instance->param(fontFamilyParameterName("font"))->stringValueAt(0), "Beta");
}

TEST(FontMenu, AMissingFamilyKeepsTheMenuAndTheStoredName)
{
	FontAndPathRun run(HostOptions::spec(), [](minihost::ParamSet& set) {
		set.find("font")->setNumericValue({0});
		set.find(fontFamilyParameterName("font"))->setStringValue("Delta");
	});
	ASSERT_NE(run.instance, nullptr);
	EXPECT_EQ(run.instance->param("font")->numericValueAt(0), (std::vector<double>{0}));
	EXPECT_EQ(run.instance->param(fontFamilyParameterName("font"))->stringValueAt(0), "Delta");
}

TEST(FontMenu, AnEmptyStoredFamilyRecordsTheMenusFamily)
{
	FontAndPathRun run(HostOptions::spec(), [](minihost::ParamSet& set) {
		set.find("font")->setNumericValue({2});
		set.find(fontFamilyParameterName("font"))->setStringValue("");
	});
	ASSERT_NE(run.instance, nullptr);
	EXPECT_EQ(run.instance->param(fontFamilyParameterName("font"))->stringValueAt(0), "Gamma");
}

TEST(FontMenu, AStringChoiceHostKeepsTheFamilyName)
{
	HostOptions options = HostOptions::spec();
	options.supportsStrChoice = true;
	FontAndPathRun run(options);
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* font = run.instance->param("font");
	ASSERT_NE(font, nullptr);
	EXPECT_EQ(font->type(), kOfxParamTypeStrChoice);
	EXPECT_EQ(font->props().getStrings(kOfxParamPropChoiceEnum), (std::vector<std::string>{"Alpha", "Beta", "Gamma"}));
	EXPECT_EQ(font->stringValueAt(0), "Beta");
	EXPECT_EQ(run.instance->param(fontFamilyParameterName("font")), nullptr) << "the host keeps the name itself";

	ParameterService& params = run.effect()->services().parameters();
	{
		EditScope scope(run.effect()->services(), "test edit");
		EXPECT_TRUE(params.setCurrent(kFontParameter, Value(std::string("Alpha"))).ok());
	}
	EXPECT_EQ(font->stringValueAt(0), "Alpha");
	Value read;
	ASSERT_TRUE(params.getCurrent(kFontParameter, read).ok());
	EXPECT_EQ(read.as<std::string>(), "Alpha");
}

TEST(PathParameter, LowersToACustomParameterThatHoldsTheEncodedPath)
{
	FontAndPathRun run(animatingHost());
	ASSERT_NE(run.instance, nullptr);
	minihost::Param* outline = run.instance->param("outline");
	ASSERT_NE(outline, nullptr);
	EXPECT_EQ(outline->type(), kOfxParamTypeCustom);
	EXPECT_EQ(outline->props().getInt(kOfxParamPropAnimates), 1);
	EXPECT_NE(outline->props().getPointer(kOfxParamPropCustomInterpCallbackV1), nullptr);

	const std::vector<Point2D> corners{{0, 0}, {10, 0}, {10, 10}};
	const PathData path = PathData::fromLocations(corners, true);
	const std::string text = base64Encode(path.encode());
	EXPECT_EQ(customValueKind(text), CustomValueKind::Path);
	ParameterService& params = run.effect()->services().parameters();
	{
		EditScope scope(run.effect()->services(), "test edit");
		ASSERT_TRUE(params.setCurrent(kPathParameter, Value(text)).ok());
	}
	Value read;
	ASSERT_TRUE(params.getCurrent(kPathParameter, read).ok());
	EXPECT_EQ(read.as<std::string>(), text);
}

namespace {

constexpr ParameterId kExtraParameter = 60;
constexpr ParameterId kSkippedParameter = 61;

class QuietEffect final : public Effect {
public:
	Error render(RenderContext& context) override
	{
		context.output.clear();
		return Error::none();
	}
};

}  // namespace

TEST(DescribeBus, PostsTheEventsBeforeAnyInstanceExists)
{
	PluginRegistry::instance().clear();
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.describebus";
	m.identity.uuid = "88888888-8888-4888-8888-888888888888";
	auto factory = std::make_unique<EffectFactoryFor<QuietEffect>>(m);
	std::vector<std::string> log;
	std::vector<std::string> added;
	std::vector<Subscription> subscriptions;
	for (EventId id : {EventId::Load, EventId::Describe, EventId::DescribeInContext, EventId::Unload}) {
		subscriptions.push_back(factory->describeBus().subscribe(id, kPriorityDefault, [&log](Event& event) { log.push_back(std::string(toString(event.id))); }));
	}
	subscriptions.push_back(factory->describeBus().subscribe(EventId::AddParameters, kPriorityDefault, [&log](Event& event) {
		log.emplace_back("AddParameters");
		auto& list = static_cast<ManifestEvent&>(event).parameters;
		list.push_back(ParameterSpec::floatParam(kExtraParameter, "extra", "Extra", 0.5, 0.0, 1.0));
		list.push_back(ParameterSpec::floatParam(kSkippedParameter, "skipped", "Skipped", 0.5, 0.0, 1.0));
	}));
	subscriptions.push_back(factory->describeBus().subscribe(EventId::ApiParameterAddPre, kPriorityDefault, [](Event& event) {
		if (static_cast<ApiEvent&>(event).spec->key == "skipped") {
			event.error = Error::make(ErrorCode::Unsupported, "Not on this host");
		}
	}));
	subscriptions.push_back(factory->describeBus().subscribe(EventId::ApiParameterAdd, kPriorityDefault, [&added](Event& event) { added.push_back(static_cast<ApiEvent&>(event).spec->key); }));
	const int index = PluginRegistry::instance().registerFactory(std::move(factory));
	ASSERT_GE(index, 0);
	{
		MiniHost host(HostOptions::spec());
		ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
		ASSERT_EQ(host.describe(), kOfxStatOK);
		std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
		ASSERT_NE(instance, nullptr);
		EXPECT_NE(instance->param("extra"), nullptr);
		EXPECT_EQ(instance->param("skipped"), nullptr);
		EXPECT_NE(std::find(added.begin(), added.end(), "extra"), added.end());
		EXPECT_NE(std::find(added.begin(), added.end(), "gain"), added.end());
		EXPECT_EQ(std::find(added.begin(), added.end(), "skipped"), added.end());
		Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
		ASSERT_NE(effect, nullptr);
		EXPECT_NE(effect->services().parameters().spec(kExtraParameter), nullptr);
		instance.reset();
		host.unload();
	}
	ASSERT_GE(log.size(), 5u);
	EXPECT_EQ(log[0], "Load");
	EXPECT_EQ(log[1], "AddParameters");
	EXPECT_EQ(log[2], "Describe");
	EXPECT_EQ(log[3], "DescribeInContext");
	EXPECT_EQ(log.back(), "Unload");
	EXPECT_EQ(std::count(log.begin(), log.end(), "AddParameters"), 1);
	subscriptions.clear();
	PluginRegistry::instance().clear();
}

TEST(InstanceEvents, ObserversAnswerTheGeometryActionsAndRewriteARange)
{
	PluginRegistry::instance().clear();
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.geometryevents";
	m.identity.uuid = "99999999-9999-4999-8999-999999999999";
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<EffectFactoryFor<QuietEffect>>(m));
	ASSERT_GE(index, 0);
	OfxPlugin* plugin = PluginRegistry::instance().plugin(index);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(plugin, "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(instance, nullptr);
	Effect* effect = static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData));
	ASSERT_NE(effect, nullptr);
	std::vector<Subscription> subscriptions;
	subscriptions.push_back(effect->bus().subscribe(EventId::RegionOfDefinition, kPriorityDefault, [](Event& event) {
		auto& region = static_cast<RegionEvent&>(event);
		region.regionOfDefinition = {0, 0, 7, 8};
		region.handled = true;
	}));
	subscriptions.push_back(effect->bus().subscribe(EventId::FramesNeeded, kPriorityDefault, [](Event& event) {
		auto& frames = static_cast<FramesEvent&>(event);
		frames.frames["Source"] = {{frames.time - 1, frames.time + 1}};
		frames.handled = true;
	}));
	subscriptions.push_back(effect->bus().subscribe(EventId::IsIdentity, kPriorityDefault, [](Event& event) {
		auto& identity = static_cast<IdentityEvent&>(event);
		identity.identity = true;
		identity.sourceTime = identity.time + 2;
	}));
	subscriptions.push_back(effect->bus().subscribe(EventId::ClipPreferences, kPriorityDefault, [](Event& event) {
		auto& prefs = static_cast<ClipPreferencesEvent&>(event);
		prefs.preferences.frameRate = 50.0;
		prefs.handled = true;
	}));
	subscriptions.push_back(effect->bus().subscribe(EventId::ApiSetRangePre, kPriorityDefault, [](Event& event) {
		auto& range = static_cast<ApiEvent&>(event);
		if (!range.display) {
			range.maximum = {4.0};
		}
	}));
	int rangePosts = 0;
	subscriptions.push_back(effect->bus().subscribe(EventId::ApiSetRange, kPriorityDefault, [&rangePosts](Event&) { ++rangePosts; }));

	RectD rod;
	ASSERT_EQ(instance->regionOfDefinition(0, {1, 1}, rod), kOfxStatOK);
	EXPECT_EQ(rod, (RectD{0, 0, 7, 8}));
	std::map<std::string, std::vector<FrameRange>> frames;
	ASSERT_EQ(instance->framesNeeded(5, frames), kOfxStatOK);
	EXPECT_EQ(frames["Source"], (std::vector<FrameRange>{{4, 6}}));
	minihost::PropSet in;
	in.setDouble(kOfxPropTime, 3.0);
	in.setDoubles(kOfxImageEffectPropRenderScale, {1.0, 1.0});
	in.setInts(kOfxImageEffectPropRenderWindow, {0, 0, 10, 10});
	in.setString(kOfxImageEffectPropFieldToRender, kOfxImageFieldNone);
	minihost::PropSet out;
	ASSERT_EQ(plugin->mainEntry(kOfxImageEffectActionIsIdentity, instance->effectHandle(), in.handle(), out.handle()), kOfxStatOK);
	EXPECT_EQ(out.getString(kOfxPropName), kOfxImageEffectSimpleSourceClipName);
	EXPECT_EQ(out.getDouble(kOfxPropTime), 5.0);
	minihost::PropSet prefs;
	ASSERT_EQ(plugin->mainEntry(kOfxImageEffectActionGetClipPreferences, instance->effectHandle(), nullptr, prefs.handle()), kOfxStatOK);
	EXPECT_EQ(prefs.getDouble(kOfxImageEffectPropFrameRate), 50.0);
	{
		EditScope scope(effect->services(), "range");
		ASSERT_TRUE(effect->services().parameters().setRange(kGain, {0.0}, {9.0}).ok());
	}
	EXPECT_EQ(instance->param("gain")->props().getDouble(kOfxParamPropMax), 4.0);
	EXPECT_EQ(rangePosts, 1);

	subscriptions.clear();
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}

namespace {

constexpr ParameterId kBypassParameter = 70;

std::unique_ptr<ToggleExtension> bypassExtension()
{
	return std::make_unique<ToggleExtension>(kBypassParameter, "bypass", "Bypass", false);
}

class ExtendedEffect final : public Effect {
public:
	void loadExtensions(ExtensionSystem& system) override { bypass = static_cast<ToggleExtension*>(system.load(bypassExtension())); }
	Error render(RenderContext& context) override
	{
		context.output.clear();
		return Error::none();
	}
	ToggleExtension* bypass{nullptr};
};

class ExtendedFactory final : public EffectFactory {
public:
	explicit ExtendedFactory(EffectManifest m) : manifest_(std::move(m)) {}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() override { return std::make_unique<ExtendedEffect>(); }
	void augmentManifest(EffectManifest& manifest) override { manifest.parameters.push_back(bypassExtension()->declaration()); }

private:
	EffectManifest manifest_;
};

}  // namespace

TEST(ParameterExtension, TheFactoryDeclaresItAndTheInstanceBindsIt)
{
	PluginRegistry::instance().clear();
	EffectManifest m = testManifest();
	m.identity.ofxId = "com.belisoful.ofxgrip.test.paramext";
	m.identity.uuid = "AAAAAAAA-AAAA-4AAA-8AAA-AAAAAAAAAAAA";
	const int index = PluginRegistry::instance().registerFactory(std::make_unique<ExtendedFactory>(m));
	ASSERT_GE(index, 0);
	MiniHost host(HostOptions::spec());
	ASSERT_EQ(host.load(PluginRegistry::instance().plugin(index), "/tmp/test.ofx.bundle"), kOfxStatOK);
	ASSERT_EQ(host.describe(), kOfxStatOK);
	std::unique_ptr<Instance> instance = host.createInstance(kOfxImageEffectContextFilter, Project{});
	ASSERT_NE(instance, nullptr);
	ASSERT_NE(instance->param("bypass"), nullptr);
	auto* effect = static_cast<ExtendedEffect*>(static_cast<Effect*>(instance->props().getPointer(kOfxPropInstanceData)));
	ASSERT_NE(effect, nullptr);
	ASSERT_NE(effect->bypass, nullptr);
	EXPECT_TRUE(effect->bypass->bound());
	EXPECT_FALSE(effect->bypass->isOn());
	instance->setParam("bypass", {1.0});
	EXPECT_TRUE(effect->bypass->isOn(0));
	const ParameterSpec* declared = effect->manifest().find(kBypassParameter);
	ASSERT_NE(declared, nullptr);
	EXPECT_NE(std::find(declared->tags.begin(), declared->tags.end(), "extension:ToggleExtension"), declared->tags.end());
	instance.reset();
	host.unload();
	PluginRegistry::instance().clear();
}
