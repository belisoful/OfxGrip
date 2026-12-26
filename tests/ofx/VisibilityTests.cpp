// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The visibility rules on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/VisibilityExtension.hpp>
#include <ofxgrip/ofx/features/Visibility.hpp>

#include "FeatureRig.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;
using ofxgrip::minihost::HostOptions;

namespace {

Visibility* gRules = nullptr;

NativeRig::Describe effectWith(std::vector<VisibilityRule> rules)
{
	return [rules = std::move(rules)](ContextDescriptor& context) {
		context.params().addChoice("mode").option("Soft").option("Hard").defaultIndex(1);
		context.params().addDouble("softness").defaultValue(0.5).range(0, 1);
		context.params().addDouble("edge").defaultValue(0.5).range(0, 1);
		context.params().addBoolean("bypass").defaultValue(false);
		context.params().addDouble("amount").defaultValue(1).range(0, 1);
		gRules = &context.add<Visibility>(rules);
	};
}

const std::vector<VisibilityRule>& usualRules()
{
	static const std::vector<VisibilityRule> rules{
		{"softness", "mode == 'Soft'", ""},
		{"edge", "", "!bypass && amount > 0"},
		{"amount", "mode in ('Soft', 'Hard')", "!bypass"},
		{"mode", "", ""},
	};
	return rules;
}

EffectManifest ruledManifest()
{
	EffectManifest m;
	TargetPreset zero;
	zero.values["amount"] = Value(0.0);
	m.parameters.push_back(ParameterSpec::menuParam(1, "mode", "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}, 1).withTargetPreset("soft", zero));
	m.parameters.push_back(ParameterSpec::floatParam(2, "softness", "Softness", 0.5, 0, 1).withVisibleWhen("mode == 'soft'").withEnabledWhen("amount == 0"));
	m.parameters.push_back(ParameterSpec::floatParam(3, "amount", "Amount", 1, 0, 1));
	return m;
}

}  // namespace

TEST(VisibilityFeature, AppliesTheRulesOnCreationAChangeAndASync)
{
	NativeRig rig(effectWith(usualRules()));
	EXPECT_EQ(gRules->ruled(), (std::vector<std::string>{"softness", "edge", "amount"}));
	EXPECT_TRUE(gRules->parseFailures().empty());
	EXPECT_TRUE(rig.secret("softness"));
	EXPECT_TRUE(rig.enabled("edge"));
	EXPECT_FALSE(rig.secret("amount"));
	EXPECT_TRUE(rig.enabled("amount"));

	ASSERT_EQ(rig.edit("mode", 0), kOfxStatOK);
	EXPECT_FALSE(rig.secret("softness"));
	ASSERT_EQ(rig.edit("bypass", 1), kOfxStatOK);
	EXPECT_FALSE(rig.enabled("edge"));
	EXPECT_FALSE(rig.enabled("amount"));
	EXPECT_FALSE(rig.secret("amount"));

	// A change that no rule names leaves the controls alone, and a sync runs every rule.
	rig.instance->setParam("bypass", {0});
	rig.instance->setParam("amount", {0});
	ASSERT_EQ(rig.instance->instanceChanged("softness"), kOfxStatOK);
	ASSERT_EQ(rig.instance->clipChanged("Source"), kOfxStatOK);
	EXPECT_FALSE(rig.enabled("amount"));
	ASSERT_EQ(rig.instance->syncPrivateData(), kOfxStatOK);
	EXPECT_TRUE(rig.enabled("amount"));
	EXPECT_FALSE(rig.enabled("edge"));
	EXPECT_TRUE(gRules->applyDependents("nothing").ok());
	EXPECT_TRUE(gRules->applyAll().ok());
}

TEST(VisibilityFeature, AnInstanceOpensWithTheControlsOfItsValues)
{
	NativeRig rig(effectWith(usualRules()));
	rig.open([](minihost::ParamSet& set) {
		set.find("mode")->setNumericValue({0});
		set.find("bypass")->setNumericValue({1});
	});
	EXPECT_FALSE(rig.secret("softness"));
	EXPECT_FALSE(rig.enabled("amount"));
}

TEST(VisibilityFeature, DisablesWhatNukeCannotHide)
{
	NativeRig rig(effectWith(usualRules()), HostOptions::nuke());
	ASSERT_TRUE(rig.effect().host().profile().has(Quirk::SecretIsPermanent));
	EXPECT_FALSE(rig.secret("softness"));
	EXPECT_FALSE(rig.enabled("softness"));
	ASSERT_EQ(rig.edit("mode", 0), kOfxStatOK);
	EXPECT_TRUE(rig.enabled("softness"));
}

TEST(VisibilityFeature, ReportsTheRulesThatDoNotParseOrApply)
{
	NativeRig rig(effectWith({{"edge", "mode ==", "edge >"}, {"amount", "", "!bypass"}, {"softness", "edge == 'text'", ""}, {"ghost", "bypass", ""}}));
	EXPECT_EQ(gRules->ruled(), (std::vector<std::string>{"amount", "softness", "ghost"}));
	EXPECT_EQ(gRules->parseFailures().count("edge"), 1u);
	EXPECT_EQ(gRules->applyAll().code(), ErrorCode::Value);
	EXPECT_EQ(gRules->applyDependents("edge").code(), ErrorCode::Value);
	EXPECT_EQ(gRules->applyDependents("bypass").code(), ErrorCode::NotFound);
	// The rules that do apply still run.
	ASSERT_EQ(rig.edit("bypass", 1), kOfxStatOK);
	EXPECT_FALSE(rig.enabled("amount"));
	EXPECT_EQ(Visibility(usualRules()).applyAll().code(), ErrorCode::WrongPhase);
}

TEST(ManifestVisibility, RunsAfterTheTargetPresetsAndBeforeTheObserversBesideIt)
{
	std::vector<bool> hidden;
	std::vector<std::string> writes;
	ManifestRig* open = nullptr;
	const auto look = [&](Event&) {
		if (open != nullptr) {
			hidden.push_back(open->secret("softness"));
		}
	};
	ManifestRig rig(ruledManifest(), [&](ExtensionSystem& system) {
		system.load(std::make_unique<EventProbe>("before", EventId::InstanceChanged, -1, look));
		system.load(std::make_unique<EventProbe>("beside", EventId::InstanceChanged, 0, look));
		system.load(std::make_unique<EventProbe>("flags", EventId::ApiSetFlags, 0, [&](Event& event) { writes.push_back(static_cast<ApiEvent&>(event).spec->key); }));
	});
	open = &rig;
	EXPECT_EQ(rig.effect().visibilityExtension(), rig.effect().visibility());
	EXPECT_TRUE(rig.secret("softness"));
	EXPECT_FALSE(rig.enabled("softness"));
	writes.clear();
	ASSERT_EQ(rig.edit("mode", 0), kOfxStatOK);
	EXPECT_EQ(hidden, (std::vector<bool>{true, false}));
	EXPECT_EQ(rig.value("amount"), 0);
	EXPECT_TRUE(rig.enabled("softness"));
	EXPECT_EQ(writes, std::vector<std::string>{"softness"});
	open = nullptr;
}

TEST(ManifestVisibility, AVetoStopsTheLaterObserversAndNotTheRules)
{
	int late = 0;
	ManifestRig rig(ruledManifest(), [&](ExtensionSystem& system) {
		system.load(std::make_unique<EventProbe>("veto", EventId::InstanceChanged, -1, [](Event& event) { event.error = Error::make(ErrorCode::Failed, "vetoed"); }));
		system.load(std::make_unique<EventProbe>("late", EventId::InstanceChanged, 0, [&](Event&) { ++late; }));
	});
	EXPECT_NE(rig.edit("mode", 0), kOfxStatOK);
	EXPECT_FALSE(rig.secret("softness"));
	EXPECT_EQ(late, 0);
}

TEST(ManifestVisibility, AManifestCanTurnItOff)
{
	EffectManifest manifest = ruledManifest();
	manifest.properties["manageVisibility"] = Value(false);
	ManifestRig rig(manifest);
	EXPECT_EQ(rig.effect().visibility(), nullptr);
	EXPECT_FALSE(rig.secret("softness"));
}
