// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The physics bake on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/PhysicsBakeExtension.hpp>
#include <ofxgrip/ofx/features/PhysicsBake.hpp>

#include "../ofx/FeatureRig.hpp"

#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

PhysicsBake* gBake = nullptr;

void baked(ContextDescriptor& context)
{
	context.params().addDouble("gravity").defaultValue(9.8).range(0, 100);
	gBake = &context.add<PhysicsBake>();
}

BodyTransforms body(float x)
{
	return {{"box", Float4x4::translation({x, 0, 0})}};
}

const std::string kKey(PhysicsBake::kPersistenceKey);

}  // namespace

TEST(PhysicsBakeFeature, SavesStepsAndTheSignatureAndReloadsThem)
{
	NativeRig rig(baked);
	EXPECT_FALSE(gBake->loadedFromDocument());
	EXPECT_TRUE(gBake->steps().empty());
	const std::map<std::string, Bytes> fresh = rig.saved();
	ASSERT_EQ(fresh.count(kKey), 1u);
	gBake->store().invalidateIfSignatureChanged("g=9.8");
	gBake->store().setTransforms(0, body(0));
	gBake->store().setTransforms(3, body(3));
	EXPECT_EQ(gBake->steps(), (std::vector<long>{0, 3}));
	ASSERT_EQ(rig.instance->syncPrivateData(), kOfxStatOK);
	const std::map<std::string, Bytes> blobs = rig.saved();
	EXPECT_NE(blobs.at(kKey), fresh.at(kKey));

	rig.openWith(blobs);
	EXPECT_TRUE(gBake->loadedFromDocument());
	EXPECT_EQ(gBake->steps(), (std::vector<long>{0, 3}));
	EXPECT_EQ(gBake->store().transformsAt(3), body(3));
	gBake->store().invalidateIfSignatureChanged("g=9.8");
	EXPECT_EQ(gBake->steps().size(), 2u);
	gBake->store().invalidateIfSignatureChanged("g=1.6");
	EXPECT_TRUE(gBake->steps().empty());
}

TEST(PhysicsBakeFeature, StepsOfARenderReachTheProject)
{
	NativeRig rig(baked);
	rig.instance->prepareToSave();
	gBake->store().setTransforms(5, body(5));
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_TRUE(rig.instance->prepareToSave()) << "the render asks for a sync";
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_FALSE(rig.instance->prepareToSave()) << "a render without a new step asks for none";
	rig.openWith(rig.saved());
	EXPECT_EQ(gBake->steps(), std::vector<long>{5});
}

TEST(PhysicsBakeFeature, DiscardsAnUnreadableBake)
{
	NativeRig rig(baked);
	rig.openWith({{kKey, Bytes{1, 2}}});
	EXPECT_FALSE(gBake->loadedFromDocument());
	EXPECT_TRUE(gBake->steps().empty());
	EXPECT_NE(rig.saved().at(kKey), (Bytes{1, 2}));
}

TEST(PhysicsBakeFeature, SavesWhileRenderThreadsWriteSteps)
{
	NativeRig rig(baked);
	std::vector<std::thread> renders;
	for (int t = 0; t < 3; ++t) {
		renders.emplace_back([t]() {
			for (long step = 0; step < 40; ++step) {
				gBake->store().setTransforms(step * 3 + t, body(static_cast<float>(step)));
			}
		});
	}
	for (int i = 0; i < 20; ++i) {
		rig.edit("gravity", i);
	}
	for (std::thread& r : renders) {
		r.join();
	}
	rig.edit("gravity", 1);
	FrameData stored;
	ASSERT_TRUE(FrameData::decode(rig.saved().at(kKey), {}, stored).ok());
	EXPECT_EQ(stored.size(), 120u);
	EXPECT_EQ(gBake->steps().size(), 120u);
}

// Q-RESOLVE-059: the store asks for a sync, and the host delivers it inside the save.
TEST(PhysicsBakeFeature, SavesWhenTheHostSyncsInsideTheRequest)
{
	minihost::HostOptions options = minihost::HostOptions::spec();
	options.syncInsideSyncRequest = true;
	NativeRig rig(baked, options);
	gBake->store().setTransforms(5, body(5));
	ASSERT_TRUE(rig.instance->render({}).ok());
	EXPECT_TRUE(rig.instance->prepareToSave());
	rig.openWith(rig.saved());
	EXPECT_EQ(gBake->steps(), std::vector<long>{5});
}

TEST(PhysicsBakeFeature, AManifestEffectHasItByAProperty)
{
	EffectManifest m;
	m.parameters.push_back(ParameterSpec::floatParam(1, "gain", "Gain", 1, 0, 2));
	{
		ManifestRig rig(m);
		EXPECT_EQ(rig.effect().physicsBake(), nullptr);
	}
	m.properties["physicsBake"] = Value(true);
	ManifestRig rig(m);
	PhysicsBake* bake = rig.effect().physicsBake();
	ASSERT_NE(bake, nullptr);
	EXPECT_EQ(rig.effect().physicsBakeExtension(), bake);
	bake->store().setTransforms(5, body(5));
	ASSERT_EQ(rig.instance->syncPrivateData(), kOfxStatOK);
	rig.openWith(rig.saved());
	EXPECT_EQ(rig.effect().physicsBake()->steps(), std::vector<long>{5});
}
