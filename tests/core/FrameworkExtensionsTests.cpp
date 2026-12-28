// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The meta extension over the fake services: seeding, loading, target presets, momentary resets,
// flush.
#include <ofxgrip/core/MetaExtension.hpp>

#include "FakeServices.hpp"

#include <gtest/gtest.h>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

enum : ParameterId { kMode = 1, kSoftness = 2, kEdge = 3, kBypass = 4, kAmount = 5, kMomentary = 6, kSwitch = 7, kOld = 8, kNew = 9, kBad = 10 };

EffectManifest manifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.test.ext";
	m.identity.name = "Ext";
	m.version = Version{2, 1, 0};
	TargetPreset soft;
	soft.values["softness"] = Value(0.75);
	soft.flags["edge"] = {"+hidden", "-disabled"};
	soft.tags["edge"] = {"soft-only"};
	soft.meta["edge"] = {{"mode", Value("soft")}};
	soft.labels["softness"] = "Feather";
	soft.values["nonesuch"] = Value(1);
	soft.flags["nonesuch"] = {"+hidden"};
	soft.tags["nonesuch"] = {"x"};
	soft.meta["nonesuch"] = {{"a", Value(1)}};
	soft.labels["nonesuch"] = "x";
	TargetPreset hard;
	hard.flags["edge"] = {"-hidden"};
	hard.labels["softness"] = "Softness";
	m.parameters.push_back(ParameterSpec::menuParam(kMode, "mode", "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}, 1).withTargetPreset("soft", soft).withTargetPreset("hard", hard));
	m.parameters.push_back(ParameterSpec::floatParam(kSoftness, "softness", "Softness", 0.5, 0, 1).withVisibleWhen("mode == 'soft'").withTags({"seeded"}).withMeta("unit", Value("px")));
	m.parameters.push_back(ParameterSpec::floatParam(kEdge, "edge", "Edge", 0.5, 0, 1).withEnabledWhen("!bypass && amount > 0"));
	m.parameters.push_back(ParameterSpec::boolParam(kBypass, "bypass", "Bypass", false));
	m.parameters.push_back(ParameterSpec::floatParam(kAmount, "amount", "Amount", 1, 0, 1).withVisibleWhen("mode in ('soft', 'hard')").withEnabledWhen("!bypass"));
	m.parameters.push_back(ParameterSpec::menuParam(kMomentary, "momentary", "Momentary", {{"main", "Main"}, {"go", "Go"}}, 0).withResetValue(Value(0)));
	TargetPreset on;
	on.values["amount"] = Value(0.25);
	m.parameters.push_back(ParameterSpec::boolParam(kSwitch, "switch", "Switch", false).withTargetPreset("true", on));
	m.parameters.push_back(ParameterSpec::floatParam(kOld, "old", "Old", 0.1, 0, 1).withFlags(HostFlags(HostFlag::Hidden), AppFlags(AppFlag::NoState)));
	m.parameters.push_back(ParameterSpec::floatParam(kNew, "new", "New", 0.0, 0, 1));
	m.parameters.push_back(ParameterSpec::floatParam(kBad, "bad", "Bad", 0.0, 0, 1).withVisibleWhen("mode == ").withEnabledWhen("edge >"));
	return m;
}

}  // namespace

// ---- MetaExtension ------------------------------------------------------------------------------

TEST(MetaExtension, SeedsFromTheManifestAndFlushesTheStore)
{
	FakeEffectHost host(manifest());
	ExtensionSystem system(host);
	auto* ext = static_cast<MetaExtension*>(system.load(std::make_unique<MetaExtension>()));
	ASSERT_NE(ext, nullptr);
	EXPECT_EQ(ext->key(), "Meta");
	EXPECT_EQ(ext->priority(EventId::CreateInstance), kPriorityFrameworkCapture);
	EXPECT_EQ(ext->priority(EventId::Flush), kPriorityFrameworkFlush);
	EXPECT_EQ(ext->priority(EventId::InstanceChanged), MetaExtension::kPriorityTargetPresets);
	EXPECT_EQ(ext->priority(EventId::Render), kPriorityDefault);
	EXPECT_TRUE(ext->manager().hasTag(kSoftness, "seeded"));
	EXPECT_EQ(ext->manager().meta(kSoftness, "unit")->as<std::string>(), "px");
	EXPECT_TRUE(ext->manager().has(kMode));
	EXPECT_TRUE(ext->manager().dirty());
	host.post(EventId::CreateInstance);
	EXPECT_FALSE(ext->loadedFromDocument());
	host.post(EventId::Flush);
	EXPECT_FALSE(ext->manager().dirty());
	ASSERT_EQ(host.fakes().persist.blobs.count(std::string(MetaExtension::kPersistenceKey)), 1u);
	host.post(EventId::Flush);
	EXPECT_EQ(host.fakes().persist.blobs.size(), 1u);
}

TEST(MetaExtension, LoadsAndMergesTheStoredManager)
{
	FakeEffectHost host(manifest());
	MetaManager stored;
	stored.setTags(kSoftness, {"user"});
	stored.setMeta(kSoftness, "unit", Value("cm"));
	host.fakes().persist.blobs[std::string(MetaExtension::kPersistenceKey)] = stored.encode();
	ExtensionSystem system(host);
	auto* ext = static_cast<MetaExtension*>(system.load(std::make_unique<MetaExtension>()));
	host.post(EventId::CreateInstance);
	EXPECT_TRUE(ext->loadedFromDocument());
	EXPECT_EQ(ext->manager().tags(kSoftness), (std::vector<std::string>{"user", "seeded"}));
	EXPECT_EQ(ext->manager().meta(kSoftness, "unit")->as<std::string>(), "cm");

	FakeEffectHost broken(manifest());
	broken.fakes().persist.blobs[std::string(MetaExtension::kPersistenceKey)] = Bytes{1, 2, 3};
	ExtensionSystem system2(broken);
	auto* ext2 = static_cast<MetaExtension*>(system2.load(std::make_unique<MetaExtension>()));
	broken.post(EventId::CreateInstance);
	EXPECT_FALSE(ext2->loadedFromDocument());
	EXPECT_TRUE(broken.fakes().logService.contains("unreadable"));
}

TEST(MetaExtension, ARemovedTagOfTheManifestStaysRemoved)
{
	std::map<std::string, Bytes, std::less<>> project;
	{
		FakeEffectHost host(manifest());
		ExtensionSystem system(host);
		auto* ext = static_cast<MetaExtension*>(system.load(std::make_unique<MetaExtension>()));
		host.post(EventId::CreateInstance);
		ext->manager().removeTag(kSoftness, "seeded");
		ext->manager().removeMeta(kSoftness, "unit");
		host.post(EventId::Flush);
		project.insert(host.fakes().persist.blobs.begin(), host.fakes().persist.blobs.end());
	}
	EXPECT_EQ(project.count(std::string(MetaExtension::kSeedKey)), 1u);
	// A later version of the plug-in brings another tag.
	EffectManifest later = manifest();
	for (ParameterSpec& spec : later.parameters) {
		if (spec.id == kSoftness) {
			spec.tags.push_back("later");
		}
	}
	FakeEffectHost host(later);
	host.fakes().persist.blobs.insert(project.begin(), project.end());
	ExtensionSystem system(host);
	auto* ext = static_cast<MetaExtension*>(system.load(std::make_unique<MetaExtension>()));
	host.post(EventId::CreateInstance);
	EXPECT_EQ(ext->manager().tags(kSoftness), std::vector<std::string>{"later"});
	EXPECT_FALSE(ext->manager().meta(kSoftness, "unit").has_value());
}

TEST(MetaExtension, AppliesTargetPresetsInSectionOrder)
{
	FakeEffectHost host(manifest());
	ExtensionSystem system(host);
	auto* ext = static_cast<MetaExtension*>(system.load(std::make_unique<MetaExtension>()));
	FakeParameterService& params = host.params();
	params.valueRef(kMode) = Value(0);
	ASSERT_TRUE(host.change("mode").ok());
	EXPECT_DOUBLE_EQ(params.valueRef(kSoftness).toDouble(), 0.75);
	EXPECT_TRUE(params.flagsOf(kEdge).has(HostFlag::Hidden));
	EXPECT_FALSE(params.flagsOf(kEdge).has(HostFlag::Disabled));
	EXPECT_EQ(ext->manager().tags(kEdge), std::vector<std::string>{"soft-only"});
	EXPECT_EQ(ext->manager().meta(kEdge, "mode")->as<std::string>(), "soft");
	EXPECT_EQ(params.labelOf(kSoftness), "Feather");
	// Values before labels: the write log shows the value landed before the label.
	ASSERT_FALSE(params.writes.empty());
	EXPECT_EQ(params.writes.front(), "softness");
	EXPECT_EQ(params.labelWrites.back(), "softness");

	params.valueRef(kMode) = Value(1);
	ASSERT_TRUE(host.change("mode").ok());
	EXPECT_FALSE(params.flagsOf(kEdge).has(HostFlag::Hidden));
	EXPECT_EQ(params.labelOf(kSoftness), "Softness");

	// A plug-in edit applies nothing; a clip change applies nothing.
	params.valueRef(kMode) = Value(0);
	params.labelWrites.clear();
	ASSERT_TRUE(host.change("mode", ChangeReason::PluginEdited).ok());
	EXPECT_TRUE(params.labelWrites.empty());
	ChangeEvent clip(EventId::InstanceChanged, kParameterIdNone, "Source", 0, ChangeReason::UserEdited);
	host.bus().post(clip);
	EXPECT_TRUE(params.labelWrites.empty());
	// A change of a parameter without presets and a change of an unknown key are ignored.
	ASSERT_TRUE(host.change("softness").ok());
	ChangeEvent unknown(EventId::InstanceChanged, 999, "zzz", 0, ChangeReason::UserEdited);
	host.bus().post(unknown);

	// A toggle keys its presets by "true" and "false".
	params.valueRef(kSwitch) = Value(true);
	ASSERT_TRUE(host.change("switch").ok());
	EXPECT_DOUBLE_EQ(params.valueRef(kAmount).toDouble(), 0.25);

	// A failing write is reported, and the rest still applies.
	params.writable = false;
	TargetPreset preset;
	preset.values["amount"] = Value(0.5);
	preset.labels["amount"] = "Changed";
	EXPECT_EQ(ext->applyTargetPreset(preset).code(), ErrorCode::WrongPhase);
	EXPECT_EQ(params.labelOf(kAmount), "Changed");
	params.writable = true;
	params.valueRef(kMode) = Value(0);
	ASSERT_TRUE(host.change("mode").ok());
	params.writable = false;
	ASSERT_TRUE(host.change("mode").ok());
	EXPECT_TRUE(host.fakes().logService.contains("Target preset failed"));
}

TEST(MetaExtension, MomentaryControlsSnapBackToTheResetValue)
{
	FakeEffectHost host(manifest());
	ExtensionSystem system(host);
	system.load(std::make_unique<MetaExtension>());
	FakeParameterService& params = host.params();
	params.valueRef(kMomentary) = Value(1);
	ASSERT_TRUE(host.change("momentary").ok());
	EXPECT_EQ(params.valueRef(kMomentary).toInt(), 0);
	EXPECT_EQ(params.writes.back(), "momentary");
	params.writes.clear();
	ASSERT_TRUE(host.change("momentary").ok());
	EXPECT_TRUE(params.writes.empty());
}
