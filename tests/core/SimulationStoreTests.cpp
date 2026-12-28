// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleInteraction.hpp>
#include <ofxgrip/core/SimulationStore.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

BodyTransforms pose(float x)
{
	BodyTransforms out;
	out["box"] = Float4x4::translation({x, 2, 3});
	Float4x4 turned = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, x));
	turned.columns[3] = {-x, 0, 0.5f, 1};
	out["ball ✓"] = turned;
	return out;
}

}  // namespace

TEST(ParticleInteraction, KindsCombineAndTiersMapToOrderAndTheta)
{
	const InteractionKind lorentz = InteractionKind::Electric | InteractionKind::Magnetic;
	EXPECT_TRUE(has(lorentz, InteractionKind::Electric));
	EXPECT_TRUE(has(lorentz, InteractionKind::Magnetic));
	EXPECT_FALSE(has(lorentz, InteractionKind::Gravity));

	ParticleInteraction p;
	EXPECT_FALSE(p.enabled);
	EXPECT_EQ(p.kind, InteractionKind::None);
	EXPECT_EQ(p.softening, 0.01);
	EXPECT_EQ(p.expansionOrder(), 4u);
	EXPECT_EQ(p.theta(), 0.5f);
	p.accuracy = InteractionAccuracy::Draft;
	EXPECT_EQ(p.expansionOrder(), 2u);
	EXPECT_EQ(p.theta(), 0.7f);
	p.accuracy = InteractionAccuracy::Fine;
	EXPECT_EQ(p.expansionOrder(), 6u);
	EXPECT_EQ(p.theta(), 0.4f);

	const ParticleInteraction g = ParticleInteraction::gravity(2.5);
	EXPECT_TRUE(g.enabled);
	EXPECT_EQ(g.kind, InteractionKind::Gravity);
	EXPECT_EQ(g.gravityStrength, 2.5);
}

TEST(ParticleInteraction, RoundTripsAndRefusesOtherBytes)
{
	ParticleInteraction p = ParticleInteraction::gravity(3);
	p.kind = p.kind | InteractionKind::Magnetic;
	p.electricStrength = -2;
	p.magneticStrength = 0.25;
	p.softening = 0.5;
	p.accuracy = InteractionAccuracy::Fine;
	ParticleInteraction back;
	ASSERT_TRUE(ParticleInteraction::decode(p.encode(), back).ok());
	EXPECT_EQ(back, p);

	Bytes bytes = p.encode();
	bytes.pop_back();
	EXPECT_FALSE(ParticleInteraction::decode(bytes, back).ok());
	EXPECT_EQ(back, ParticleInteraction{});
	Bytes newer = p.encode();
	newer[4] = 9;
	EXPECT_FALSE(ParticleInteraction::decode(newer, back).ok());
	Bytes badKind = p.encode();
	badKind[9] = 0x40;
	EXPECT_FALSE(ParticleInteraction::decode(badKind, back).ok());
}

TEST(SimulationStore, BodyTransformsRoundTripBitForBit)
{
	const BodyTransforms original = pose(0.75f);
	BodyTransforms back;
	ASSERT_TRUE(decodeBodyTransforms(encodeBodyTransforms(original), back).ok());
	EXPECT_EQ(back, original);
	Bytes bytes = encodeBodyTransforms(original);
	bytes.resize(bytes.size() - 1);
	EXPECT_FALSE(decodeBodyTransforms(bytes, back).ok());
	EXPECT_TRUE(back.empty());
	Bytes wrong = encodeBodyTransforms(original);
	wrong[0] = 'X';
	EXPECT_FALSE(decodeBodyTransforms(wrong, back).ok());
	Bytes newer = encodeBodyTransforms(original);
	newer[4] = 2;
	EXPECT_FALSE(decodeBodyTransforms(newer, back).ok());
}

TEST(SimulationStore, MemoryStoreRoundTripsAndInvalidatesOnANewSignature)
{
	MemorySimulationStore store;
	EXPECT_FALSE(store.transformsAt(3, "a").has_value());
	store.setTransforms(3, pose(1), "a");
	store.setTransforms(4, {}, "a");
	EXPECT_EQ(store.transformsAt(3, "a"), pose(1));
	EXPECT_FALSE(store.transformsAt(4, "a").has_value());
	store.invalidate();
	EXPECT_FALSE(store.transformsAt(3, "a").has_value());

	store.setTransforms(1, pose(2), "a");
	store.invalidateIfSignatureChanged("a");
	EXPECT_TRUE(store.transformsAt(1, "a").has_value());
	store.invalidateIfSignatureChanged("b");
	EXPECT_FALSE(store.transformsAt(1, "b").has_value());
}

TEST(SimulationStore, AStepBelongsToTheSimulationItWasMadeFor)
{
	MemorySimulationStore memory;
	FrameData data;
	FrameDataSimulationStore framed(data);
	for (SimulationStore* store : {static_cast<SimulationStore*>(&memory), static_cast<SimulationStore*>(&framed)}) {
		store->invalidateIfSignatureChanged("gravity 9.8");
		store->setTransforms(0, pose(0), "gravity 9.8");
		store->invalidateIfSignatureChanged("gravity 1.6");
		// A render from before the change is still at work.
		store->setTransforms(1, pose(1), "gravity 9.8");
		EXPECT_FALSE(store->transformsAt(1, "gravity 1.6").has_value());
		store->setTransforms(1, pose(2), "gravity 1.6");
		EXPECT_EQ(store->transformsAt(1, "gravity 1.6"), pose(2));
		EXPECT_FALSE(store->transformsAt(1, "gravity 9.8").has_value());
	}
}

TEST(SimulationStore, RemovingStepsIsAChangeToSave)
{
	FrameData data;
	FrameDataSimulationStore store(data);
	data.set(4, Bytes{1});
	data.clearDirty();
	store.invalidate();
	EXPECT_TRUE(data.dirty());
	EXPECT_EQ(data.size(), 0u);
	data.clearDirty();
	store.invalidate();
	EXPECT_FALSE(data.dirty()) << "nothing to remove";
}

TEST(SimulationStore, DroppedStepsLeaveTheFilesASavedProjectNames)
{
	const std::filesystem::path spill = std::filesystem::path(OFXGRIP_TEST_ROOT) / "test-tmp" / ofxgrip::testing::currentTestTag();
	std::filesystem::remove_all(spill);
	FrameData data;
	data.instanceUuid = "BAKE";
	data.setSpillDirectory(spill);
	data.setSpillThreshold(8);
	FrameDataSimulationStore store(data);
	store.invalidateIfSignatureChanged("a");
	store.setTransforms(1, pose(1), "a");
	const Bytes project = data.encode();

	store.invalidateIfSignatureChanged("b");
	store.setTransforms(1, pose(2), "b");
	(void)data.encode();
	FrameData duplicate;
	ASSERT_TRUE(FrameData::decode(project, spill, duplicate).ok());
	EXPECT_EQ(FrameDataSimulationStore(duplicate).transformsAt(1, "a"), pose(1));
	EXPECT_EQ(store.transformsAt(1, "b"), pose(2));
}

TEST(SimulationStore, FrameDataStorePersistsStepsAndKeepsTheSignatureApart)
{
	FrameData data;
	FrameDataSimulationStore store(data);
	store.invalidateIfSignatureChanged("gravity 9.8");
	store.setTransforms(0, pose(0), "gravity 9.8");
	store.setTransforms(5, pose(5), "gravity 9.8");
	store.setTransforms(FrameDataSimulationStore::kSignatureRecord, pose(9), "gravity 9.8");
	EXPECT_EQ(store.signature(), "gravity 9.8");
	EXPECT_EQ(store.transformsAt(5, "gravity 9.8"), pose(5));
	EXPECT_FALSE(store.transformsAt(FrameDataSimulationStore::kSignatureRecord, "gravity 9.8").has_value());

	// The bake survives an encode and decode of the frame data.
	FrameData reopened;
	ASSERT_TRUE(FrameData::decode(data.encode(), {}, reopened).ok());
	FrameDataSimulationStore again(reopened);
	EXPECT_EQ(again.signature(), "gravity 9.8");
	EXPECT_EQ(again.transformsAt(0, "gravity 9.8"), pose(0));
	again.invalidateIfSignatureChanged("gravity 9.8");
	EXPECT_TRUE(again.transformsAt(0, "gravity 9.8").has_value());

	again.invalidate();
	EXPECT_FALSE(again.transformsAt(0, "gravity 9.8").has_value());
	EXPECT_EQ(again.signature(), "gravity 9.8");
	again.setTransforms(2, pose(2), "gravity 9.8");
	again.invalidateIfSignatureChanged("gravity 1.6");
	EXPECT_FALSE(again.transformsAt(2, "gravity 1.6").has_value());
	EXPECT_EQ(again.signature(), "gravity 1.6");
	EXPECT_EQ(reopened.frames(), (std::vector<long>{FrameDataSimulationStore::kSignatureRecord}));

	data.set(7, Bytes{1, 2, 3});
	EXPECT_FALSE(store.transformsAt(7, "gravity 9.8").has_value());
	FrameData empty;
	EXPECT_FALSE(FrameDataSimulationStore(empty).signature().has_value());
}

TEST(SimulationStore, StoresAreSafeAcrossRenderThreads)
{
	MemorySimulationStore memory;
	FrameData data;
	FrameDataSimulationStore framed(data);
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&, t]() {
			for (long step = 0; step < 50; ++step) {
				memory.setTransforms(step * 4 + t, pose(static_cast<float>(step)), "");
				framed.setTransforms(step * 4 + t, pose(static_cast<float>(step)), "");
				(void)memory.transformsAt(step, "");
				(void)framed.transformsAt(step, "");
			}
		});
	}
	for (std::thread& t : threads) {
		t.join();
	}
	EXPECT_EQ(memory.transformsAt(199, ""), pose(49));
	EXPECT_EQ(framed.transformsAt(199, ""), pose(49));
}
