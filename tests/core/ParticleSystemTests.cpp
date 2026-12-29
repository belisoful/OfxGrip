// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleSystem.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <numbers>
#include <vector>

using namespace ofxgrip;

namespace {

ParticleSystem makeSystem(const std::function<void(ParticleConfiguration&)>& configure = {})
{
	ParticleConfiguration c;
	c.birthRate = 60;
	c.lifeSpan = 1;
	c.velocity = 2;
	if (configure) {
		configure(c);
	}
	ParticleSystem system;
	system.setConfiguration(c);
	return system;
}

// Two still particles on the x axis, two units apart, under no emission.
ParticleSystem pairSystem(float charge = 0, std::vector<Float3> velocities = {{}, {}})
{
	ParticleSystem system = makeSystem([charge](ParticleConfiguration& c) {
		c.birthRate = 0;
		c.lifeSpan = 100;
		c.charge = charge;
	});
	EXPECT_TRUE(system.setParticles({.positions = {{-1, 0, 0}, {1, 0, 0}}, .velocities = std::move(velocities)}).ok());
	return system;
}

ParticleInteraction interaction(InteractionKind kind, bool enabled = true)
{
	ParticleInteraction i;
	i.enabled = enabled;
	i.kind = kind;
	return i;
}

void varied(ParticleConfiguration& c)
{
	c.velocityVariation = 1;
	c.emitterExtent = {1, 1, 1};
}

std::vector<Float3> copy(std::span<const Float3> s)
{
	return {s.begin(), s.end()};
}

std::uint64_t hashOf(const ParticleSystem& system)
{
	std::uint64_t h = 1469598103934665603ull;
	const auto mixIn = [&h](float v) {
		h ^= std::bit_cast<std::uint32_t>(v);
		h *= 1099511628211ull;
	};
	for (std::size_t i = 0; i < system.count(); ++i) {
		for (const Float3& v : {system.positions()[i], system.velocities()[i]}) {
			mixIn(v.x);
			mixIn(v.y);
			mixIn(v.z);
		}
		mixIn(system.angles()[i]);
	}
	return h;
}

}  // namespace

TEST(ParticleSystem, EmitsAtTheBirthRateAndDropsTheDead)
{
	ParticleSystem system = makeSystem();
	EXPECT_EQ(system.count(), 0u);
	system.advanceToStep(0);
	EXPECT_EQ(system.count(), 0u);
	system.advanceToStep(30);
	EXPECT_EQ(system.count(), 30u);
	std::vector<std::uint32_t> indices(30);
	for (std::uint32_t i = 0; i < 30; ++i) {
		indices[i] = i;
	}
	EXPECT_TRUE(std::ranges::equal(system.birthIndices(), indices));

	ParticleSystem short_ = makeSystem([](ParticleConfiguration& c) { c.lifeSpan = 0.5f; });
	short_.advanceToStep(60);
	EXPECT_GE(short_.count(), 29u);
	EXPECT_LE(short_.count(), 31u);
	EXPECT_TRUE(std::ranges::all_of(short_.ages(), [](float age) { return age < 0.5f; }));
}

TEST(ParticleSystem, EmissionFollowsTheDurationIdleAndLoop)
{
	ParticleSystem once = makeSystem([](ParticleConfiguration& c) {
		c.emissionDuration = 0.5f;
		c.loops = false;
		c.lifeSpan = 10;
	});
	once.advanceToStep(120);
	EXPECT_EQ(once.count(), 30u);
	ParticleSystem bursts = makeSystem([](ParticleConfiguration& c) {
		c.emissionDuration = 0.5f;
		c.idleDuration = 0.5f;
		c.lifeSpan = 10;
	});
	bursts.advanceToStep(120);
	EXPECT_EQ(bursts.count(), 60u);
	ParticleSystem never = makeSystem([](ParticleConfiguration& c) { c.emissionDuration = 0; });
	never.advanceToStep(30);
	EXPECT_EQ(never.count(), 0u);
}

TEST(ParticleSystem, CapacityBoundsTheLiveParticles)
{
	ParticleSystem bounded = makeSystem([](ParticleConfiguration& c) {
		c.birthRate = 6000;
		c.maximumCount = 10;
	});
	bounded.advanceToStep(10);
	EXPECT_EQ(bounded.count(), 10u);
	EXPECT_EQ(bounded.capacity(), 10u);
	ParticleSystem derived = makeSystem([](ParticleConfiguration& c) {
		c.birthRate = 100;
		c.lifeSpan = 2;
		c.lifeSpanVariation = 0.5f;
	});
	EXPECT_GE(derived.capacity(), 250u);
	EXPECT_EQ(makeSystem([](ParticleConfiguration& c) { c.birthRate = 0; }).capacity(), 16u);
}

TEST(ParticleSystem, ParticlesAreBornInTheEmitterExtent)
{
	ParticleSystem system = makeSystem([](ParticleConfiguration& c) { c.emitterExtent = {1, 2, 0}; });
	system.advanceToStep(1);
	ASSERT_EQ(system.count(), 1u);
	const Float3 p = system.positions()[0];
	EXPECT_LE(std::abs(p.x), 1.0f);
	EXPECT_LE(std::abs(p.y), 2.0f);
	EXPECT_EQ(p.z, 0.0f);
}

TEST(ParticleSystem, TheSeedDecidesTheState)
{
	ParticleSystem a = makeSystem([](ParticleConfiguration& c) { c.velocityVariation = 1; c.seed = 7; });
	ParticleSystem b = makeSystem([](ParticleConfiguration& c) { c.velocityVariation = 1; c.seed = 7; });
	ParticleSystem other = makeSystem([](ParticleConfiguration& c) { c.velocityVariation = 1; c.seed = 8; });
	a.advanceToStep(90);
	b.advanceToStep(90);
	other.advanceToStep(90);
	EXPECT_EQ(copy(a.positions()), copy(b.positions()));
	EXPECT_EQ(copy(a.velocities()), copy(b.velocities()));
	EXPECT_NE(copy(a.positions()), copy(other.positions()));
}

TEST(ParticleSystem, AResumeMatchesAFreshRunAndARewindRestarts)
{
	const auto falling = [](ParticleConfiguration& c) {
		c.velocityVariation = 1;
		c.acceleration = {0, -9.8f, 0};
	};
	ParticleSystem resumed = makeSystem(falling);
	ParticleSystem fresh = makeSystem(falling);
	resumed.advanceToStep(30);
	resumed.advanceToStep(90);
	fresh.advanceToStep(90);
	EXPECT_EQ(copy(resumed.positions()), copy(fresh.positions()));
	EXPECT_EQ(resumed.totalSimulationSteps(), 90);

	ParticleSystem rewound = makeSystem(falling);
	ParticleSystem short_ = makeSystem(falling);
	rewound.advanceToStep(90);
	rewound.advanceToStep(30);
	short_.advanceToStep(30);
	EXPECT_EQ(copy(rewound.positions()), copy(short_.positions()));
	EXPECT_EQ(rewound.currentStep(), 30);
	EXPECT_EQ(rewound.totalSimulationSteps(), 120);
}

TEST(ParticleSystem, OnlyAChangedSettingRestarts)
{
	ParticleSystem system = makeSystem();
	system.advanceToStep(50);
	system.setConfiguration(system.configuration());
	system.setTimeStep(system.timeStep());
	system.setStartTime(system.startTime());
	EXPECT_EQ(system.currentStep(), 50);
	ParticleConfiguration c = system.configuration();
	c.birthRate = 30;
	system.setConfiguration(c);
	EXPECT_EQ(system.currentStep(), 0);
	EXPECT_EQ(system.count(), 0u);
	system.advanceToStep(10);
	system.setTimeStep(0.02);
	EXPECT_EQ(system.currentStep(), 0);
	system.advanceToStep(10);
	system.setStartTime(1);
	EXPECT_EQ(system.count(), 0u);
}

TEST(ParticleSystem, TheTimeStepAndStartTimeShapeTheGrid)
{
	ParticleSystem system = makeSystem();
	system.setTimeStep(0.1);
	system.setStartTime(1);
	EXPECT_EQ(system.stepIndex(0.5), 0);
	EXPECT_EQ(system.stepIndex(1.0), 0);
	EXPECT_EQ(system.stepIndex(1.54), 5);
	EXPECT_EQ(system.stepIndex(1.56), 6);
	EXPECT_EQ(system.stepIndex(2.0), 10);
	EXPECT_EQ(system.stepIndex(1e300), std::numeric_limits<long>::max());
	system.setTimeStep(0);
	EXPECT_EQ(system.stepIndex(2.0), 60);
	system.advance(1.5);
	EXPECT_EQ(system.currentStep(), 30);
}

TEST(ParticleSystem, HandSetParticlesAreTheInitialCondition)
{
	ParticleSystem system = pairSystem();
	system.advanceToStep(10);
	system.advanceToStep(5);
	ASSERT_EQ(system.count(), 2u);
	EXPECT_EQ(system.positions()[0].x, -1.0f);
	EXPECT_EQ(system.lifeSpans()[0], 100.0f);
	EXPECT_EQ(system.sizes()[1], system.configuration().size);

	EXPECT_FALSE(system.setParticles({.positions = {{0, 0, 0}}, .velocities = {}}).ok());
	EXPECT_FALSE(system.setParticles({.positions = {{0, 0, 0}}, .velocities = {{}}, .ages = {0, 0}}).ok());
	EXPECT_EQ(system.count(), 2u);
	ASSERT_TRUE(system.setParticles({}).ok());
	EXPECT_EQ(system.count(), 0u);
}

TEST(ParticleSystem, GravityPullsThePairTogether)
{
	ParticleSystem system = pairSystem();
	system.setInteraction(interaction(InteractionKind::Gravity));
	system.advanceToStep(1);
	// a = G·m·d / (d² + ε²)^{3/2} with d = 2, m = 1, ε = 0.01; the step adds a·dt.
	const float expected = static_cast<float>(2.0 / std::pow(4.0 + 0.0001, 1.5) / 60.0);
	EXPECT_NEAR(system.velocities()[0].x, expected, expected * 1e-3f);
	EXPECT_NEAR(system.velocities()[1].x, -expected, expected * 1e-3f);
	EXPECT_EQ(system.velocities()[0].y, 0.0f);

	ParticleSystem weak = pairSystem();
	weak.setInteraction(ParticleInteraction::gravity(1));
	ParticleSystem strong = pairSystem();
	strong.setInteraction(ParticleInteraction::gravity(3));
	weak.advanceToStep(1);
	strong.advanceToStep(1);
	EXPECT_NEAR(strong.velocities()[0].x, 3 * weak.velocities()[0].x, 1e-6);
}

TEST(ParticleSystem, ElectricAndMagneticForcesFollowTheCharges)
{
	ParticleSystem like = pairSystem(1);
	like.setInteraction(interaction(InteractionKind::Electric));
	like.advanceToStep(1);
	EXPECT_LT(like.velocities()[0].x, 0.0f);
	EXPECT_GT(like.velocities()[1].x, 0.0f);

	ParticleSystem neutral = pairSystem(0);
	neutral.setInteraction(interaction(InteractionKind::Electric));
	neutral.advanceToStep(1);
	EXPECT_EQ(neutral.velocities()[0], Float3{});

	ParticleSystem currents = makeSystem([](ParticleConfiguration& c) {
		c.birthRate = 0;
		c.lifeSpan = 100;
		c.charge = 1;
	});
	ASSERT_TRUE(currents.setParticles({.positions = {{0, -1, 0}, {0, 1, 0}}, .velocities = {{1, 0, 0}, {1, 0, 0}}}).ok());
	currents.setInteraction(interaction(InteractionKind::Magnetic));
	currents.advanceToStep(1);
	EXPECT_GT(currents.velocities()[0].y, 0.0f);
	EXPECT_LT(currents.velocities()[1].y, 0.0f);

	ParticleSystem off = pairSystem();
	off.setInteraction(interaction(InteractionKind::Gravity, false));
	off.advanceToStep(1);
	EXPECT_EQ(off.velocities()[0], Float3{});
}

TEST(ParticleSystem, AForcedRunIsDeterministicAndPinned)
{
	ParticleSystem a = makeSystem(varied);
	ParticleSystem b = makeSystem(varied);
	ParticleSystem free = makeSystem(varied);
	a.setInteraction(ParticleInteraction::gravity(0.5));
	b.setInteraction(ParticleInteraction::gravity(0.5));
	a.advanceToStep(60);
	b.advanceToStep(60);
	free.advanceToStep(60);
	EXPECT_EQ(copy(a.positions()), copy(b.positions()));
	EXPECT_NE(copy(a.velocities()), copy(free.velocities()));
	ParticleField threaded(ParticleInteraction::gravity(0.5));
	ParticleSystem c = makeSystem(varied);
	threaded.members.push_back({&c, Float4x4{}});
	threaded.parallelFor = fmmThreadPoolParallelFor(4);
	threaded.advanceToStep(60);
	EXPECT_EQ(copy(c.positions()), copy(a.positions()));
	// The same bits on every platform: a change here changes every replayed simulation.
	EXPECT_EQ(hashOf(a), 0x5d64e76c49b8deadull) << std::hex << hashOf(a);
}

TEST(ParticleSystem, AFieldOverTwoSystemsEvaluatesInItsOwnSpace)
{
	const auto still = [](ParticleConfiguration& c) {
		c.birthRate = 0;
		c.lifeSpan = 100;
	};
	ParticleSystem left = makeSystem(still);
	ParticleSystem right = makeSystem(still);
	ASSERT_TRUE(left.setParticles({.positions = {{}}, .velocities = {{}}}).ok());
	ASSERT_TRUE(right.setParticles({.positions = {{}}, .velocities = {{}}}).ok());
	ParticleField field(interaction(InteractionKind::Gravity));
	field.members = {{&left, Float4x4::translation({-1, 0, 0})}, {&right, Float4x4::translation({1, 0, 0})}};
	field.advanceToStep(1);
	EXPECT_GT(left.velocities()[0].x, 0.0f);
	EXPECT_LT(right.velocities()[0].x, 0.0f);
	EXPECT_EQ(left.currentStep(), 1);
	EXPECT_EQ(right.currentStep(), 1);

	// The left emitter turns a quarter turn about Y, so the field's +X is its local +Z.
	ParticleSystem turned = makeSystem(still);
	ParticleSystem other = makeSystem(still);
	ASSERT_TRUE(turned.setParticles({.positions = {{}}, .velocities = {{}}}).ok());
	ASSERT_TRUE(other.setParticles({.positions = {{}}, .velocities = {{}}}).ok());
	Float4x4 transform = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, static_cast<float>(std::numbers::pi / 2)));
	transform.columns[3] = {-1, 0, 0, 1};
	ParticleField rotated(interaction(InteractionKind::Gravity));
	rotated.members = {{&turned, transform}, {&other, Float4x4::translation({1, 0, 0})}};
	rotated.advanceToStep(1);
	EXPECT_NEAR(turned.velocities()[0].x, 0.0, 1e-6);
	EXPECT_GT(turned.velocities()[0].z, 0.0f);
}

TEST(ParticleSystem, AFieldResumesOnlyAMatchingHistory)
{
	ParticleSystem a = makeSystem();
	ParticleSystem b = makeSystem();
	a.advanceToStep(30);
	ParticleField plain;
	plain.members = {{&a, Float4x4{}}, {&b, Float4x4{}}};
	plain.advanceToStep(40);
	EXPECT_EQ(a.totalSimulationSteps(), 70);
	EXPECT_EQ(b.totalSimulationSteps(), 40);
	EXPECT_EQ(a.count(), b.count());

	ParticleSystem c = makeSystem();
	ParticleSystem d = makeSystem();
	ParticleField forced(interaction(InteractionKind::Gravity));
	forced.members = {{&c, Float4x4{}}, {&d, Float4x4{}}};
	forced.advanceToStep(30);
	forced.advanceToStep(45);
	EXPECT_EQ(c.totalSimulationSteps(), 45);
	EXPECT_EQ(d.totalSimulationSteps(), 45);
	c.advanceToStep(50);
	EXPECT_EQ(c.totalSimulationSteps(), 95);

	ParticleField empty(interaction(InteractionKind::Gravity));
	empty.advanceToStep(10);
	empty.advance(1.0);
}

TEST(ParticleSystem, RenderedValuesBlendOverTheLife)
{
	ParticleSystem system = makeSystem([](ParticleConfiguration& c) {
		c.birthRate = 0;
		c.lifeSpan = 1;
		c.size = 2;
		c.sizeAtEnd = 0.0f;
		c.color = {1, 1, 1, 1};
		c.colorAtEnd = Float4{1, 0, 0, 0};
	});
	ASSERT_TRUE(system.setParticles({.positions = {{}}, .velocities = {{}}}).ok());
	system.advanceToStep(30);
	EXPECT_NEAR(system.renderedSizes()[0], 1.0, 0.05);
	EXPECT_NEAR(system.renderedColors()[0].w, 0.5, 0.05);
	EXPECT_NEAR(system.renderedColors()[0].x, 1.0, 1e-6);
	ParticleSystem plain = makeSystem();
	plain.advanceToStep(10);
	EXPECT_TRUE(std::ranges::equal(plain.renderedSizes(), plain.sizes()));
	EXPECT_EQ(plain.renderedColors().size(), plain.count());
}

TEST(ParticleSystem, ASpreadAtPiStaysFiniteAndDampingSlows)
{
	ParticleSystem system = makeSystem([](ParticleConfiguration& c) {
		c.spreadingAngle = static_cast<float>(std::numbers::pi);
		c.velocity = 1;
	});
	system.advanceToStep(30);
	EXPECT_EQ(system.count(), 30u);
	for (const Float3& v : system.velocities()) {
		EXPECT_TRUE(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z));
		EXPECT_LT(length(v), 200.0f);
	}

	ParticleSystem free = pairSystem(0, {{1, 0, 0}, {}});
	ParticleSystem damped = pairSystem(0, {{1, 0, 0}, {}});
	ParticleConfiguration c = damped.configuration();
	c.damping = 5;
	damped.setConfiguration(c);
	free.advanceToStep(30);
	damped.advanceToStep(30);
	EXPECT_LT(damped.positions()[0].x, free.positions()[0].x);
}
