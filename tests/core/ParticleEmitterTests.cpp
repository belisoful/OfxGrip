// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleEmitter.hpp>

#include <gtest/gtest.h>

#include <thread>

using namespace ofxgrip;

namespace {

ParticleSetup fountain()
{
	ParticleSetup setup;
	setup.configuration.birthRate = 120;
	setup.configuration.lifeSpan = 2;
	setup.configuration.lifeSpanVariation = 0.5f;
	setup.configuration.velocity = 1.5f;
	setup.configuration.spreadingAngle = 0.6f;
	setup.configuration.acceleration = {0, -1, 0};
	setup.configuration.seed = 7;
	setup.startTime = 1.0;
	return setup;
}

std::vector<ParticleSprite> straightRun(const ParticleSetup& setup, double seconds)
{
	ParticleSystem system;
	system.setConfiguration(setup.configuration);
	system.setTimeStep(setup.timeStep);
	system.setStartTime(setup.startTime);
	system.setInteraction(setup.interaction);
	system.advance(seconds);
	std::vector<ParticleSprite> out;
	appendSprites(system, Float4x4{}, out);
	return out;
}

}  // namespace

TEST(ParticleEmitter, AnyOrderOfFramesGivesTheStraightRunsParticles)
{
	const ParticleSetup setup = fountain();
	ParticleEmitter emitter(30, 8);
	for (double seconds : {3.0, 5.5, 2.25, 5.5, 1.0, 4.0, 3.0}) {
		std::vector<ParticleSprite> got;
		emitter.appendSpritesAt(setup, seconds, Float4x4{}, got);
		const std::vector<ParticleSprite> want = straightRun(setup, seconds);
		ASSERT_EQ(got.size(), want.size()) << seconds;
		EXPECT_TRUE(got == want) << seconds;
	}
	EXPECT_LE(emitter.checkpointCount(), 8u);
	EXPECT_GT(emitter.checkpointCount(), 0u);
}

TEST(ParticleEmitter, AScrubBackwardResumesFromACheckpoint)
{
	const ParticleSetup setup = fountain();
	ParticleEmitter emitter(30, 32);
	std::vector<ParticleSprite> sprites;
	emitter.appendSpritesAt(setup, 6.0, Float4x4{}, sprites);
	const long forward = emitter.simulatedSteps();
	EXPECT_EQ(forward, 300);
	sprites.clear();
	emitter.appendSpritesAt(setup, 5.9, Float4x4{}, sprites);
	EXPECT_LE(emitter.simulatedSteps() - forward, 30) << "at most one interval from the checkpoint at step 270";
	EXPECT_TRUE(sprites == straightRun(setup, 5.9));
	// A different setup starts over.
	ParticleSetup other = setup;
	other.configuration.seed = 8;
	sprites.clear();
	emitter.appendSpritesAt(other, 2.0, Float4x4{}, sprites);
	EXPECT_TRUE(sprites == straightRun(other, 2.0));
	EXPECT_EQ(emitter.checkpointCount(), 2u);
	// Before the start time the system is empty.
	sprites.clear();
	emitter.appendSpritesAt(other, 0.5, Float4x4{}, sprites);
	EXPECT_TRUE(sprites.empty());
}

TEST(ParticleEmitter, ConcurrentRendersAgreeWithTheStraightRun)
{
	const ParticleSetup setup = fountain();
	ParticleEmitter emitter(20, 6);
	const std::vector<double> times{4.0, 2.0, 3.5, 1.5, 4.0, 2.75, 3.0, 1.25};
	std::vector<std::vector<ParticleSprite>> results(times.size());
	std::vector<std::thread> threads;
	for (std::size_t i = 0; i < times.size(); ++i) {
		threads.emplace_back([&, i]() { emitter.appendSpritesAt(setup, times[i], Float4x4::translation({0, 0, -1}), results[i]); });
	}
	for (std::thread& t : threads) {
		t.join();
	}
	for (std::size_t i = 0; i < times.size(); ++i) {
		std::vector<ParticleSprite> want = straightRun(setup, times[i]);
		for (ParticleSprite& s : want) {
			s.position.z -= 1;
		}
		EXPECT_TRUE(results[i] == want) << times[i];
	}
	int visits = 0;
	emitter.withSystemAt(setup, 2.0, [&](const ParticleSystem& system) {
		visits += 1;
		EXPECT_EQ(system.currentStep(), 60);
	});
	EXPECT_EQ(visits, 1);
}
