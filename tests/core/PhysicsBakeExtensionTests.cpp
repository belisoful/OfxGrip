// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PhysicsBakeExtension.hpp>

#include "FakeServices.hpp"

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <thread>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

EffectManifest bakeManifest()
{
	EffectManifest m;
	m.identity.ofxId = "com.test.physics";
	m.identity.name = "Physics";
	return m;
}

std::filesystem::path cacheFolder()
{
	return std::filesystem::temp_directory_path() / ("ofxgrip-physicsbake-" + currentTestTag());
}

BodyTransforms body(float x)
{
	return {{"box", Float4x4::translation({x, 0, 0})}};
}

}  // namespace

TEST(PhysicsBakeExtension, SavesStepsAndTheSignatureAndReloadsThem)
{
	const EffectManifest m = bakeManifest();
	FakeEffectHost host(m);
	host.fakes().pathService.cache = cacheFolder();
	ExtensionSystem system(host);
	auto* bake = static_cast<PhysicsBakeExtension*>(system.load(std::make_unique<PhysicsBakeExtension>()));
	ASSERT_NE(bake, nullptr);
	EXPECT_EQ(bake->priority(EventId::CreateInstance), kPriorityFrameworkCapture);
	EXPECT_EQ(bake->priority(EventId::Flush), kPriorityFrameworkFlush);
	EXPECT_EQ(bake->priority(EventId::Render), kPriorityDefault);
	host.post(EventId::CreateInstance);
	EXPECT_FALSE(bake->loadedFromDocument());
	EXPECT_TRUE(bake->steps().empty());
	host.post(EventId::Flush);
	const std::string key(PhysicsBakeExtension::kPersistenceKey);
	ASSERT_EQ(host.fakes().persist.blobs.count(key), 1u);

	bake->store().invalidateIfSignatureChanged("g=9.8");
	bake->store().setTransforms(0, body(0));
	bake->store().setTransforms(3, body(3));
	EXPECT_EQ(bake->steps(), (std::vector<long>{0, 3}));
	EXPECT_EQ(bake->priority(EventId::SyncPrivateData), kPriorityFrameworkFlush);
	const Bytes before = host.fakes().persist.blobs[key];
	host.post(EventId::SyncPrivateData);
	EXPECT_NE(host.fakes().persist.blobs[key], before);

	FakeEffectHost again(m);
	again.fakes().pathService.cache = cacheFolder();
	again.fakes().persist.blobs = host.fakes().persist.blobs;
	ExtensionSystem system2(again);
	auto* reopened = static_cast<PhysicsBakeExtension*>(system2.load(std::make_unique<PhysicsBakeExtension>()));
	again.post(EventId::CreateInstance);
	EXPECT_TRUE(reopened->loadedFromDocument());
	EXPECT_EQ(reopened->steps(), (std::vector<long>{0, 3}));
	EXPECT_EQ(reopened->store().transformsAt(3), body(3));
	reopened->store().invalidateIfSignatureChanged("g=9.8");
	EXPECT_EQ(reopened->steps().size(), 2u);
	reopened->store().invalidateIfSignatureChanged("g=1.6");
	EXPECT_TRUE(reopened->steps().empty());
}

TEST(PhysicsBakeExtension, DiscardsAnUnreadableBakeWithAWarning)
{
	FakeEffectHost host(bakeManifest());
	host.fakes().pathService.cache = cacheFolder();
	host.fakes().persist.blobs[std::string(PhysicsBakeExtension::kPersistenceKey)] = Bytes{1, 2};
	ExtensionSystem system(host);
	auto* bake = static_cast<PhysicsBakeExtension*>(system.load(std::make_unique<PhysicsBakeExtension>()));
	host.post(EventId::CreateInstance);
	EXPECT_FALSE(bake->loadedFromDocument());
	EXPECT_TRUE(host.fakes().logService.contains("unreadable"));
	EXPECT_EQ(bake->name(), "PhysicsBake");
}

TEST(PhysicsBakeExtension, SavesWhileRenderThreadsWriteSteps)
{
	FakeEffectHost host(bakeManifest());
	host.fakes().pathService.cache = cacheFolder();
	ExtensionSystem system(host);
	auto* bake = static_cast<PhysicsBakeExtension*>(system.load(std::make_unique<PhysicsBakeExtension>()));
	host.post(EventId::CreateInstance);
	std::vector<std::thread> renders;
	for (int t = 0; t < 3; ++t) {
		renders.emplace_back([bake, t]() {
			for (long step = 0; step < 40; ++step) {
				bake->store().setTransforms(step * 3 + t, body(static_cast<float>(step)));
			}
		});
	}
	for (int i = 0; i < 20; ++i) {
		host.post(EventId::Flush);
	}
	for (std::thread& r : renders) {
		r.join();
	}
	host.post(EventId::Flush);
	FrameData stored;
	ASSERT_TRUE(FrameData::decode(host.fakes().persist.blobs[std::string(PhysicsBakeExtension::kPersistenceKey)], {}, stored).ok());
	EXPECT_EQ(stored.size(), 120u);
	EXPECT_EQ(bake->steps().size(), 120u);
}
