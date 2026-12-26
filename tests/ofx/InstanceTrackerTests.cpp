// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The instance tracker on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/InstanceTracker.hpp>
#include <ofxgrip/ofx/features/InstanceTracker.hpp>

#include "FeatureRig.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

InstanceTracker* gTracker = nullptr;
bool gFailCreation = false;

class Failing final : public Component {
public:
	int priority() const noexcept override { return 20; }
	Error created(ImageEffect&) override { return gFailCreation ? Error::make(ErrorCode::Failed, "refused") : Error::none(); }
};

void tracked(ContextDescriptor& context)
{
	gTracker = &context.add<InstanceTracker>();
	context.add<Failing>();
}

EffectManifest trackedManifest(const char* uuid)
{
	EffectManifest m;
	m.identity.uuid = uuid;
	m.properties["trackInstances"] = Value(true);
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2));
	return m;
}

constexpr const char* kUuid = "11111111-2222-4333-8444-555555555555";

}  // namespace

TEST(InstanceTrackerFeature, ListsTheLiveInstancesOfANativeEffect)
{
	NativeRig rig(tracked);
	const InstanceTracker& first = *gTracker;
	EXPECT_EQ(first.key(), "com.belisoful.ofxgrip.test.feature.native");
	EXPECT_EQ(first.siblingCount(), 1u);
	std::unique_ptr<minihost::Instance> second = rig.make();
	ASSERT_NE(second, nullptr);
	auto* other = static_cast<ImageEffect*>(second->props().getPointer(kOfxPropInstanceData));
	EXPECT_EQ(first.siblings(), (std::vector<ImageEffect*>{&rig.effect(), other}));
	EXPECT_EQ(Effect::from(rig.effect()), nullptr);
	second.reset();
	EXPECT_EQ(first.siblings(), std::vector<ImageEffect*>{&rig.effect()});
	rig.instance.reset();
	EXPECT_EQ(InstanceRegistry::shared().count("com.belisoful.ofxgrip.test.feature.native"), 0u);
}

TEST(InstanceTrackerFeature, AFailedCreationLeavesNoEntry)
{
	NativeRig rig(tracked);
	gFailCreation = true;
	EXPECT_EQ(rig.make(), nullptr);
	gFailCreation = false;
	EXPECT_EQ(InstanceRegistry::shared().count("com.belisoful.ofxgrip.test.feature.native"), 1u);
}

TEST(InstanceTrackerFeature, AManifestEffectIsGroupedByItsUuid)
{
	ManifestRig rig(trackedManifest(kUuid));
	InstanceTrackerExtension* tracker = rig.effect().instanceTracker();
	ASSERT_NE(tracker, nullptr);
	EXPECT_EQ(tracker->uuid(), kUuid);
	std::unique_ptr<minihost::Instance> second = rig.make();
	ASSERT_NE(second, nullptr);
	const std::vector<ImageEffect*> siblings = tracker->siblings();
	ASSERT_EQ(siblings.size(), 2u);
	EXPECT_EQ(Effect::from(*siblings[0]), &rig.effect());
	EXPECT_EQ(Effect::from(*siblings[1]), &ManifestRig::of(*second));
	second.reset();
	EXPECT_EQ(tracker->siblingCount(), 1u);
}

TEST(InstanceTrackerFeature, AManifestWithoutAUuidUsesTheIdentifier)
{
	ManifestRig rig(trackedManifest(""));
	EXPECT_EQ(rig.effect().instanceTracker()->key(), "com.belisoful.ofxgrip.test.feature.manifest");
}

TEST(InstanceTrackerFeature, AManifestInstanceIsListedForItsWholeLife)
{
	std::vector<std::size_t> counts;
	ManifestRig rig(trackedManifest(kUuid), [&](ExtensionSystem& system) {
		const auto count = [&](Event&) { counts.push_back(InstanceRegistry::shared().count(kUuid)); };
		system.load(std::make_unique<EventProbe>("first", EventId::CreateInstance, kPriorityFirst, count));
		system.load(std::make_unique<EventProbe>("last", EventId::DestroyInstance, kPriorityLast, count));
		system.load(std::make_unique<EventProbe>("early", EventId::DestroyInstance, kPriorityFirst, count));
	});
	rig.instance.reset();
	EXPECT_EQ(counts, (std::vector<std::size_t>{1, 1, 0}));
}

TEST(InstanceRegistry, IgnoresWhatItCannotList)
{
	NativeRig rig([](ContextDescriptor&) {});
	InstanceRegistry& registry = InstanceRegistry::shared();
	const std::size_t before = registry.keyCount();
	registry.add("", &rig.effect());
	registry.add("x", nullptr);
	EXPECT_EQ(registry.keyCount(), before);
	registry.add("x", &rig.effect());
	registry.add("x", &rig.effect());
	EXPECT_EQ(registry.count("x"), 1u);
	registry.remove("nonesuch", &rig.effect());
	EXPECT_TRUE(registry.instances("nonesuch").empty());
	registry.remove("x", &rig.effect());
	EXPECT_EQ(registry.keyCount(), before);
}
