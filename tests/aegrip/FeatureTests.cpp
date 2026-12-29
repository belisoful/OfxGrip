// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The features: the menus, the rules, the language, the versions, and the license.
#include "Panel.hpp"
#include "Rig.hpp"

#include <ofxgrip/adapters/aegrip/features/About.hpp>
#include <ofxgrip/adapters/aegrip/features/Debug.hpp>
#include <ofxgrip/adapters/aegrip/features/InstanceObjects.hpp>
#include <ofxgrip/adapters/aegrip/features/InstanceTracker.hpp>
#include <ofxgrip/adapters/aegrip/features/Licensing.hpp>
#include <ofxgrip/adapters/aegrip/features/Localization.hpp>
#include <ofxgrip/adapters/aegrip/features/Versioning.hpp>
#include <ofxgrip/adapters/aegrip/features/Visibility.hpp>
#include <ofxgrip/core/LicensingProviders.hpp>
#include <ofxgrip/minihost/ParamImpl.hpp>

#include <thread>

using namespace sample;
using ofxgrip::StaticLicensingProvider;

namespace {

double valueOf(const EffectRig& rig, const char* name, double time = 0)
{
	return ofxgrip::minihost::numericValue(*rig.instance, name, time).at(0);
}

/*! Picks a row of a menu by its place in the host's menu, from 0. */
void pickRow(EffectRig& rig, const std::string& menu, int row)
{
	rig.instance->setParam(menu, {static_cast<double>(row)});
	ASSERT_EQ(rig.instance->instanceChanged(menu), kOfxStatOK);
	EXPECT_EQ(valueOf(rig, menu.c_str()), 0) << "the menu returns to its title";
}

/*! Remembers the links it was asked to open. */
class Links final : public PathService {
public:
	std::filesystem::path cacheDirectory() override { return {}; }
	std::filesystem::path userSupportDirectory() override { return {}; }
	std::filesystem::path logDirectory() override { return {}; }
	bool openUrl(std::string_view url) override
	{
		asked.emplace_back(url);
		return url == works;
	}
	std::vector<std::string> asked;
	std::string works;
};

}  // namespace

// ---- a failed change --------------------------------------------------------------------------------

TEST(FailedChange, TheUserSeesWhyAButtonDidNothing)
{
	struct Refusing final : Effect {
		ButtonParam fail;
		ButtonParam cancel;
		void setup(EffectDescriptor& descriptor) override
		{
			descriptor.name = "Refusing";
			descriptor.matchName = "com.example.refusing";
			descriptor.category = "Samples";
		}
		void declareParams(ParamDeclarations& params) override
		{
			fail = params.button(1, "Fail");
			cancel = params.button(2, "Cancel");
		}
		Error paramChanged(ParamChange& change) const override
		{
			return change.is(fail) ? Error::make(ErrorCode::Unsupported, "No engine here.") : Error::cancelled();
		}
		Error render(const RenderFrame& frame) const override
		{
			return frame.forEachPixel([](int, int) { return PixelF{}; });
		}
	};
	EffectRig rig([] { return std::make_unique<Refusing>(); });
	EXPECT_EQ(rig.instance->instanceChanged("p2"), kOfxStatOK);
	EXPECT_TRUE(rig.instance->messages().empty()) << "The user cancelled, and knows it";
	EXPECT_EQ(rig.instance->instanceChanged("p1"), kOfxStatErrUnsupported);
	ASSERT_EQ(rig.instance->messages().size(), 1U);
	EXPECT_NE(rig.instance->messages().back().find("Refusing: No engine here."), std::string::npos);
}

// ---- menus ------------------------------------------------------------------------------------------

TEST(AboutFeature, OpensTheFirstLinkThatWorksAndReturnsToItsTitle)
{
	auto links = std::make_shared<Links>();
	links->works = "https://b.example";
	AboutMenu menu;
	menu.mainText = "Plain 1.0";
	menu.entries.push_back({AboutEntry::Kind::Link, "Help", "https://a.example", {"https://b.example", "https://c.example"}, {}});
	menu.entries.push_back({AboutEntry::Kind::Separator, {}, {}, {}, {}});
	menu.entries.push_back({AboutEntry::Kind::Dialog, "Credits", {}, {}, "Written here."});
	EffectRig rig(plainMaker([&](EffectDescriptor& descriptor) { descriptor.add<About>(menu, links); }));
	pickRow(rig, "ofxgrip_about", 1);
	EXPECT_EQ(links->asked, (std::vector<std::string>{"https://a.example", "https://b.example"}));
	EXPECT_TRUE(rig.instance->messages().empty());
	pickRow(rig, "ofxgrip_about", 3);
	ASSERT_EQ(rig.instance->messages().size(), 1U);
	EXPECT_NE(rig.instance->messages().back().find("Written here."), std::string::npos);
	links->works.clear();
	pickRow(rig, "ofxgrip_about", 1);
	EXPECT_NE(rig.instance->messages().back().find("Help: https://a.example"), std::string::npos);
}

TEST(MenuFeature, RunsARowAndHoldsNoValue)
{
	struct Actions final : MenuFeature {
		explicit Actions(std::vector<std::string>& log) : MenuFeature(9001, "Actions"), done(log) {}
		std::vector<PopupEntry> rows() const override { return {{"title", "Actions"}, {"one", "One"}, PopupEntry::separator(), {"bad", "Bad"}}; }
		Error picked(const std::string& key, ParamChange&) const override
		{
			done.push_back(key);
			return key == "bad" ? Error::make(ErrorCode::Failed, "It failed.") : Error::none();
		}
		std::vector<std::string>& done;
	};
	std::vector<std::string> done;
	EffectRig rig(plainMaker([&](EffectDescriptor& descriptor) { descriptor.add<Actions>(done); }));
	EXPECT_FALSE(rig.flag("p9001", kOfxParamPropPersistant, 1));
	EXPECT_FALSE(rig.flag("p9001", kOfxParamPropCanUndo, 1));
	EXPECT_FALSE(rig.flag("p9001", kOfxParamPropEvaluateOnChange, 1));
	pickRow(rig, "p9001", 1);
	rig.instance->setParam("p9001", {2});
	rig.instance->instanceChanged("p9001");
	EXPECT_EQ(valueOf(rig, "p9001"), 0) << "after a failure too";
	EXPECT_EQ(done, (std::vector<std::string>{"one", "bad"}));
}

// ---- visibility and debug ---------------------------------------------------------------------------

namespace {

EffectMaker ruled(std::vector<VisibilityRule> rules, std::vector<Error>* problems = nullptr)
{
	return plainMaker(
		[=](EffectDescriptor& descriptor) {
			const Visibility& feature = descriptor.add<Visibility>(rules);
			if (problems != nullptr) {
				*problems = feature.problems();
			}
			descriptor.add<Debug>();
		},
		[](ParamDeclarations& params) {
			params.popup(1, "Mode", {{"soft", "Soft"}, PopupEntry::separator(), {"hard", "Hard"}}).key("mode");
			params.floatSlider(2, "Amount").key("amount").range(0, 10);
			params.checkbox(3, "Edge").key("edge");
			params.floatSlider(4, "Secret").key("secret").hidden();
		});
}

std::shared_ptr<const EffectDeclaration> declared(const EffectMaker& maker)
{
	std::vector<Error> problems;
	auto declaration = EffectDeclaration::make(maker, problems);
	EXPECT_TRUE(problems.empty());
	return declaration;
}

}  // namespace

TEST(VisibilityFeature, AppliesItsRulesToTheCurrentValues)
{
	const auto effect = declared(ruled({{2, "mode == 'hard'", ""}, {3, "", "amount > 5"}}));
	EXPECT_TRUE(effect->descriptor().updatesParameterUI);
	EXPECT_TRUE(effect->params().find(1)->notifies);
	EXPECT_TRUE(effect->params().find(2)->notifies);
	EXPECT_FALSE(effect->params().find(3)->notifies);

	EffectRig rig(ruled({{2, "mode == 'hard'", ""}, {3, "", "amount > 5"}}));
	EXPECT_TRUE(rig.flag("p2", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p3", kOfxParamPropEnabled, 1));
	rig.instance->setParam("p1", {1});
	rig.instance->setParam("p2", {7});
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	EXPECT_FALSE(rig.flag("p2", kOfxParamPropSecret, 0));
	EXPECT_TRUE(rig.flag("p3", kOfxParamPropEnabled, 1));
}

TEST(VisibilityFeature, AppliesItsRulesWhereTheHostKeepsAMenusEntries)
{
	// Resolve keeps the rows of a menu (Q-RESOLVE-021), so the effect's own update of the look fails there.
	struct Renamer final : Effect {
		void setup(EffectDescriptor& descriptor) override
		{
			descriptor.name = "Renamer";
			descriptor.matchName = "TEST Renamer";
			descriptor.category = "Test";
			descriptor.updatesParameterUI = true;
			descriptor.add<Visibility>(std::vector<VisibilityRule>{{2, "mode == 'hard'", ""}});
		}
		void declareParams(ParamDeclarations& params) override
		{
			mode = params.popup(1, "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}).key("mode");
			params.floatSlider(2, "Amount").range(0, 10);
		}
		Error updateParamsUI(ParamAppearance& appearance, const Instance&) const override
		{
			const Error error = appearance.setEntries(mode, {{"soft", "Mild"}, {"hard", "Strong"}});
			EXPECT_TRUE(error);
			return error;
		}
		Error render(const RenderFrame& frame) const override { return frame.copy(kInput); }
		PopupParam mode;
	};
	EffectRig rig([] { return std::make_unique<Renamer>(); }, mini::HostOptions::resolve21());
	EXPECT_TRUE(rig.flag("p2", kOfxParamPropSecret, 0));
	rig.instance->setParam("p1", {1});
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	EXPECT_FALSE(rig.flag("p2", kOfxParamPropSecret, 0));
}

TEST(VisibilityFeature, IgnoresARuleThatDoesNotParse)
{
	std::vector<Error> problems;
	EffectRig rig(ruled({{2, "mode ==", ""}, {3, "mode == 'hard'", ""}}, &problems));
	EXPECT_EQ(problems.size(), 1U);
	EXPECT_FALSE(rig.flag("p2", kOfxParamPropSecret, 0));
	EXPECT_TRUE(rig.flag("p3", kOfxParamPropSecret, 0));
}

TEST(VisibilityFeature, DisablesWhereTheSecretFlagIsFixed)
{
	EffectRig rig(ruled({{3, "mode == 'hard'", "amount > 5"}}), mini::HostOptions::nuke());
	EXPECT_FALSE(rig.flag("p3", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p3", kOfxParamPropEnabled, 1));
	rig.instance->setParam("p2", {7});
	ASSERT_EQ(rig.instance->instanceChanged("p2"), kOfxStatOK);
	EXPECT_FALSE(rig.flag("p3", kOfxParamPropEnabled, 1)) << "the rule still hides it";
	rig.instance->setParam("p1", {1});
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	EXPECT_TRUE(rig.flag("p3", kOfxParamPropEnabled, 1));
}

TEST(DebugFeature, RevealsWhatRulesAndDeclarationsHideAndHidesItAgain)
{
	EffectRig rig(ruled({{2, "mode == 'hard'", ""}}));
	EXPECT_TRUE(rig.flag("p2", kOfxParamPropSecret, 0));
	pickRow(rig, "p9994", 1);
	EXPECT_FALSE(rig.flag("p2", kOfxParamPropSecret, 0));
	EXPECT_FALSE(rig.flag("p4", kOfxParamPropSecret, 0));
	ASSERT_EQ(rig.instance->instanceChanged("p1"), kOfxStatOK);
	EXPECT_FALSE(rig.flag("p2", kOfxParamPropSecret, 0)) << "a rule does not hide it meanwhile";
	pickRow(rig, "p9994", 2);
	EXPECT_TRUE(rig.flag("p2", kOfxParamPropSecret, 0));
	EXPECT_TRUE(rig.flag("p4", kOfxParamPropSecret, 0));
}

TEST(DebugFeature, RevealsInOneEffectOnly)
{
	const auto effect = declared(ruled({{2, "mode == 'hard'", ""}}));
	PanelHost host;
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(pick(*effect, host, kParameterIdDebugMenu, "reveal", instance));
	refresh(*effect, host, instance);
	EXPECT_FALSE(host.hiddenStates.at(2));
	EXPECT_EQ(host.hiddenStates.count(kParameterIdDebugMenu), 0U);
	PanelHost otherHost;
	refresh(*effect, otherHost, Instance::create(nullptr));
	EXPECT_TRUE(otherHost.hiddenStates.at(2));
}

// ---- localization -----------------------------------------------------------------------------------

TEST(LocalizationFeature, TheHostGetsTheTranslationsAndTheDeclarationKeepsTheKeys)
{
	StringTable table;
	table.set("Mode", "Modus");
	table.set("Soft", "Weich | Zart");
	table.set("Hard/Sharp", "Hart");
	table.set("Preserve Luminosity of Highlights", "Lichter erhalten");
	table.set("Preserve Luminosity of the Shadows", "Schatten erhalten");
	table.set("Preserve Luminosity of the Shadow Side", "Schattenseite erhalten");
	EffectRig rig(plainMaker([&](EffectDescriptor& descriptor) { descriptor.add<Localization>(table); },
		[](ParamDeclarations& params) {
			params.popup(1, "Mode", {{"soft", "Soft"}, {"hard", "Hard/Sharp"}, {"off", "Off"}});
			params.floatSlider(2, "Preserve Luminosity of Highligh");
			params.floatSlider(3, "Preserve Luminosity of the Shad");
			params.floatSlider(4, "Plain");
		}));
	const auto label = [&](const char* name) { return rig.instance->param(name)->props().getString(kOfxPropLabel); };
	EXPECT_EQ(label("p1"), "Modus");
	EXPECT_EQ(label("p2"), "Lichter erhalten");
	EXPECT_EQ(label("p3"), "Preserve Luminosity of the Shad") << "two texts start like this";
	EXPECT_EQ(label("p4"), "Plain");
	EXPECT_EQ(rig.instance->param("p1")->props().getStrings(kOfxParamPropChoiceOption), (std::vector<std::string>{"Weich | Zart", "Hart", "Off"}));
}

TEST(LocalizationFeature, ASwitchOfAControlHasTheTranslatedName)
{
	StringTable table;
	table.set("Outline", "Umriss");
	table.set("Mask", "Maske");
	table.set("Edit Mask", "Maske bearbeiten");
	EffectRig rig(plainMaker([&](EffectDescriptor& descriptor) { descriptor.add<Localization>(table); },
		[](ParamDeclarations& params) {
			params.path(1, "Outline");
			params.path(2, "Mask");
			params.path(3, "Plain");
		}));
	const auto label = [&](const char* name) { return rig.instance->param(name)->props().getString(kOfxPropLabel); };
	EXPECT_EQ(label("p1control"), "Edit Umriss");
	EXPECT_EQ(label("p2control"), "Maske bearbeiten") << "the whole label has a translation";
	EXPECT_EQ(label("p3control"), "Edit Plain");
	EXPECT_EQ(Localization().completed(table).localize("Show Outline Control"), "Show Outline Control") << "only declared names count";
}

// ---- instances --------------------------------------------------------------------------------------

TEST(InstanceObjectsFeature, KeepsOneObjectPerTypeThroughTheEffectsLife)
{
	struct Counter {
		std::atomic<int> renders{0};
	};
	auto objects = std::make_shared<InstanceObjects*>(nullptr);
	auto counter = std::make_shared<std::weak_ptr<Counter>>();
	Rig rig([=](Probe& probe) {
		probe.describe = [=](EffectDescriptor& descriptor) { *objects = &descriptor.add<InstanceObjects>(); };
		probe.work = [=](const Probe&, const RenderFrame& frame) {
			const std::shared_ptr<Counter> mine = (*objects)->of<Counter>(frame.snapshot().instanceId());
			++mine->renders;
			*counter = mine;
			return frame.copy(Effect::kInput);
		};
	});
	ASSERT_TRUE(rig.instance->render({}).ok());
	ASSERT_TRUE(rig.instance->render({}).ok());
	ASSERT_FALSE(counter->expired());
	EXPECT_EQ(counter->lock()->renders, 2);
	rig.instance.reset();
	EXPECT_TRUE(counter->expired());
}

TEST(InstanceTrackerFeature, CountsAnIdentifierOnce)
{
	auto tracker = std::make_shared<InstanceTracker*>(nullptr);
	Rig rig([=](Probe& probe) {
		probe.describe = [=](EffectDescriptor& descriptor) { *tracker = &descriptor.add<InstanceTracker>(); };
	});
	const std::vector<std::string> first = (*tracker)->instances();
	ASSERT_EQ(first.size(), 1U);
	rig.instance->prepareToSave();
	const std::unique_ptr<mini::Instance> original = std::move(rig.instance);
	rig.open([&](mini::ParamSet& params) { original->copySavedTo(params); });
	EXPECT_EQ((*tracker)->instances(), first) << "a duplicate shares the identifier";
	ASSERT_EQ(rig.instance->instanceChanged("p12"), kOfxStatOK);
	EXPECT_EQ((*tracker)->instances().size(), 2U);
	rig.instance.reset();
	EXPECT_EQ((*tracker)->instances(), first);
}

// ---- versioning -------------------------------------------------------------------------------------

namespace {

void versionedParams(ParamDeclarations& params)
{
	params.floatSlider(1, "Old").defaultValue(5.0).hidden();
	params.floatSlider(2, "New").defaultValue(5.0);
	params.floatSlider(3, "Gain").defaultValue(1.0);
	params.checkbox(4, "Flag").notAnimated();
}

/*! Schema 2 moved "Old" to "New". */
EffectMaker versioned(Versioning::Migrate migrate, StoredVersion version = {2, {2, 0, 0}})
{
	return plainMaker([=](EffectDescriptor& descriptor) { descriptor.add<Versioning>(version, std::vector<SchemaMoves>{{0, {{1, 2}}}}, migrate); }, versionedParams);
}

Error doubleGain(const StoredVersion&, const StoredVersion&, MigrationValues& values)
{
	if (Error error = values.write(4, {Value(true), nullptr})) {
		return error;
	}
	return values.write(3, number(values.read(3).value.toDouble() * 2));
}

/*! What a project holds of an effect. */
class Project {
public:
	explicit Project(EffectRig& rig)
	{
		rig.instance->prepareToSave();
		for (const std::string& name : rig.instance->paramNames()) {
			const mini::Param& live = *rig.instance->param(name);
			values_.push_back(live.instantiate());
			values_.back()->copyValueFrom(live);
		}
	}
	void openIn(EffectRig& rig) const
	{
		rig.open([this](mini::ParamSet& params) {
			for (const auto& value : values_) {
				if (mini::Param* param = params.find(value->name())) {
					param->copyValueFrom(*value);
				}
			}
		});
	}

private:
	std::vector<std::unique_ptr<mini::Param>> values_;
};

/*! A project of a release without the feature. */
std::unique_ptr<Project> oldProject(const std::function<void(mini::Instance&)>& edit)
{
	EffectRig rig(plainMaker([](EffectDescriptor&) {}, versionedParams));
	edit(*rig.instance);
	return std::make_unique<Project>(rig);
}

}  // namespace

TEST(VersioningFeature, AnOldProjectMovesAndMigratesOnceWhenItOpens)
{
	const auto old = oldProject([](mini::Instance& instance) {
		instance.setParam("p1", {40});
		instance.setParam("p3", {3});
	});
	std::vector<StoredVersion> from;
	EffectRig rig(versioned([&](const StoredVersion& stored, const StoredVersion& to, MigrationValues& values) {
		from.push_back(stored);
		EXPECT_EQ(to, (StoredVersion{2, {2, 0, 0}}));
		EXPECT_EQ(values.read(2).value.toDouble(), 40) << "the moves come first";
		EXPECT_EQ(values.layerSize(), (Point2D{kWide, kHigh}));
		return doubleGain(stored, to, values);
	}));
	EXPECT_TRUE(from.empty()) << "a new effect is current";
	EXPECT_EQ(valueOf(rig, "p2"), 5);
	old->openIn(rig);
	EXPECT_EQ(from, std::vector<StoredVersion>{StoredVersion{}});
	EXPECT_EQ(valueOf(rig, "p2"), 40);
	EXPECT_EQ(valueOf(rig, "p3"), 6);
	EXPECT_EQ(valueOf(rig, "p4"), 1);
	rig.reopen();
	EXPECT_EQ(from.size(), 1U);
	EXPECT_EQ(valueOf(rig, "p3"), 6);
}

TEST(VersioningFeature, KeyframesMoveAndMigrateEach)
{
	const auto old = oldProject([](mini::Instance& instance) {
		instance.setParam("p1", {10}, 0, true);
		instance.setParam("p1", {20}, 24, true);
		instance.setParam("p3", {3}, 0, true);
		instance.setParam("p3", {4}, 12, true);
	});
	EffectRig rig(versioned(&doubleGain));
	old->openIn(rig);
	EXPECT_EQ(rig.instance->param("p2")->keyTimes(), (std::vector<ofxgrip::Time>{0, 24}));
	EXPECT_EQ(valueOf(rig, "p2", 24), 20);
	EXPECT_EQ(rig.instance->param("p3")->keyTimes(), (std::vector<ofxgrip::Time>{0, 12}));
	EXPECT_EQ(valueOf(rig, "p3", 0), 6);
	EXPECT_EQ(valueOf(rig, "p3", 12), 8);
	EXPECT_EQ(valueOf(rig, "p4"), 1);
}

TEST(VersioningFeature, AFailedMigrationWritesNothingAndRunsAgain)
{
	const auto old = oldProject([](mini::Instance& instance) { instance.setParam("p3", {3}); });
	int runs = 0;
	EffectRig rig(versioned([&](const StoredVersion& from, const StoredVersion& to, MigrationValues& values) {
		++runs;
		(void)doubleGain(from, to, values);
		return Error::make(ErrorCode::Unsupported, "no");
	}));
	old->openIn(rig);
	EXPECT_EQ(valueOf(rig, "p3"), 3);
	rig.reopen();
	EXPECT_EQ(runs, 2);
}

TEST(VersioningFeature, ANewerProjectIsLeftAlone)
{
	std::unique_ptr<Project> newer;
	{
		EffectRig rig(versioned({}, {3, {3, 0, 0}}));
		rig.instance->setParam("p1", {40});
		rig.instance->setParam("p3", {3});
		newer = std::make_unique<Project>(rig);
	}
	EffectRig rig(versioned(&doubleGain));
	newer->openIn(rig);
	EXPECT_EQ(valueOf(rig, "p2"), 5);
	EXPECT_EQ(valueOf(rig, "p3"), 3);
}

// ---- licensing --------------------------------------------------------------------------------------

namespace {

/*! An effect with a license, whose render notes the status. */
struct Licensed {
	std::shared_ptr<StaticLicensingProvider> provider = std::make_shared<StaticLicensingProvider>();
	Licensing* feature{nullptr};
	LicenseStatus rendered{LicenseStatus::Unknown};
	std::unique_ptr<Rig> rig;

	explicit Licensed(LicensingSpec spec = {})
	{
		spec.provider = "static";
		rig = std::make_unique<Rig>([this, spec](Probe& probe) {
			probe.describe = [this, spec](EffectDescriptor& descriptor) {
				feature = &descriptor.add<Licensing>(spec, LicensedProduct{"com.example.plain", "Plain", {3, 1, 0}}, provider);
				descriptor.add<Debug>(std::set<ParameterId>{}, feature);
			};
			probe.work = [this](const Probe&, const RenderFrame& frame) {
				rendered = Licensing::statusOf(frame.snapshot());
				return frame.copy(Effect::kInput);
			};
		});
	}
};

}  // namespace

TEST(LicensingFeature, ARenderKnowsTheStatusItRunsUnder)
{
	Licensed sample;
	ASSERT_TRUE(sample.rig->instance->render({}).ok());
	EXPECT_EQ(sample.rendered, LicenseStatus::Licensed);
	EXPECT_TRUE(sample.feature->isLicensed());
	sample.provider->setStatus(LicenseStatus::Trial);
	ASSERT_TRUE(sample.rig->instance->render({}).ok());
	EXPECT_EQ(sample.rendered, LicenseStatus::Trial);
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Trial);
	sample.rig->instance.reset();
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unknown) << "no applied effect";
	sample.provider->setStatus(LicenseStatus::Unlicensed);
}

TEST(LicensingFeature, TheDebugMenuForcesAStatusOnEveryEffect)
{
	Licensed sample;
	pickRow(*sample.rig, "p9994", 5);
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unlicensed);
	ASSERT_TRUE(sample.rig->instance->render({}).ok());
	EXPECT_EQ(sample.rendered, LicenseStatus::Unlicensed);
	sample.rig->open();
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unlicensed) << "a new effect follows";
	pickRow(*sample.rig, "p9994", 6);
	EXPECT_TRUE(sample.feature->isLicensed());
}

TEST(LicensingFeature, TheMenuReachesTheStoreAndTheSpecDecidesTheMark)
{
	LicensingSpec spec;
	spec.watermarkUnlicensed = false;
	spec.watermarkTrial = true;
	Licensed sample(spec);
	pickRow(*sample.rig, "ofxgrip_licensing", 1);
	EXPECT_EQ(sample.provider->buys, 1);
	EXPECT_FALSE(sample.feature->watermarkFor(LicenseStatus::Unlicensed));
	ASSERT_TRUE(sample.feature->watermarkFor(LicenseStatus::Trial));
	EXPECT_EQ(sample.feature->watermarkFor(LicenseStatus::Trial)->text, "Plain Trial");
}

TEST(LicensingFeature, AReleaseAfterThePerpetualUpdateWindowReadsExpired)
{
	LicensingSpec spec;
	spec.releaseDate = "2026-06-01";
	Licensed sample(spec);
	LicenseEntitlement entitlement;
	entitlement.kind = ofxgrip::LicenseKind::Perpetual;
	ASSERT_TRUE(ofxgrip::parseIso8601("2026-01-01", entitlement.updatesUntil));
	sample.provider->setEntitlement(entitlement);
	sample.feature->refresh();
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Expired);
	EXPECT_TRUE(sample.feature->upgradeAvailable());
	ASSERT_TRUE(sample.feature->entitlement());
	EXPECT_EQ(sample.feature->entitlement()->updatesUntil, entitlement.updatesUntil);
}
