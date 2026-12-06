// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InteractionField.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace ofxgrip;

namespace {

struct Cloud {
	std::vector<Float3> positions;
	std::vector<Float3> velocities;
	float mass{1};
	float charge{0};
};

Cloud cloud(std::size_t n, float offset, float mass, float charge)
{
	Cloud c;
	c.mass = mass;
	c.charge = charge;
	for (std::size_t i = 0; i < n; ++i) {
		const float t = static_cast<float>(i);
		c.positions.push_back({offset + 0.3f * std::sin(t * 1.7f), 0.4f * std::cos(t * 2.3f), 0.2f * std::sin(t * 0.9f + offset)});
		c.velocities.push_back({0.5f * std::cos(t), 0.3f * std::sin(t * 1.3f), 0.1f * t / static_cast<float>(n)});
	}
	return c;
}

ParticleInteraction everyForce()
{
	ParticleInteraction interaction;
	interaction.enabled = true;
	interaction.kind = InteractionKind::Gravity | InteractionKind::Electric | InteractionKind::Magnetic;
	interaction.gravityStrength = 0.7;
	interaction.electricStrength = 1.3;
	interaction.magneticStrength = 0.9;
	interaction.softening = 0.05;
	return interaction;
}

// The force at every source of the concatenated clouds, from the direct sums.
std::vector<Float3> directAccelerations(const ParticleInteraction& interaction, const std::vector<Cloud>& clouds)
{
	std::vector<float> x, y, z, vx, vy, vz, mass, charge;
	for (const Cloud& c : clouds) {
		for (std::size_t i = 0; i < c.positions.size(); ++i) {
			x.push_back(c.positions[i].x);
			y.push_back(c.positions[i].y);
			z.push_back(c.positions[i].z);
			vx.push_back(c.velocities[i].x);
			vy.push_back(c.velocities[i].y);
			vz.push_back(c.velocities[i].z);
			mass.push_back(c.mass);
			charge.push_back(c.charge);
		}
	}
	const std::size_t n = x.size();
	const float softening = static_cast<float>(interaction.softening);
	std::vector<float> gx(n), gy(n), gz(n), ex(n), ey(n), ez(n), bx(n), by(n), bz(n);
	fmmEvaluateFieldDirect(softening, x, y, z, mass, gx, gy, gz);
	fmmEvaluateFieldDirect(softening, x, y, z, charge, ex, ey, ez);
	fmmEvaluateBiotSavartDirect(softening, x, y, z, charge, vx, vy, vz, bx, by, bz);
	std::vector<Float3> out(n);
	for (std::size_t i = 0; i < n; ++i) {
		const float g = static_cast<float>(interaction.gravityStrength);
		const float e = -static_cast<float>(interaction.electricStrength) * charge[i] / mass[i];
		const float b = static_cast<float>(interaction.magneticStrength) * charge[i] / mass[i];
		out[i] = Float3{gx[i], gy[i], gz[i]} * g + Float3{ex[i], ey[i], ez[i]} * e +
		         cross(Float3{vx[i], vy[i], vz[i]}, Float3{bx[i], by[i], bz[i]}) * b;
	}
	return out;
}

float magnitude(Float3 v)
{
	return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

void expectNear(Float3 actual, Float3 expected, float scale)
{
	EXPECT_LE(magnitude(actual - expected), 2e-3f * scale) << actual.x << " " << actual.y << " " << actual.z << " vs "
	                                                       << expected.x << " " << expected.y << " " << expected.z;
}

}  // namespace

TEST(InteractionField, MatchesTheDirectSumsAtEverySource)
{
	const ParticleInteraction interaction = everyForce();
	const std::vector<Cloud> clouds{cloud(40, 0, 1.5f, 0.8f), cloud(30, 0.6f, 0.5f, -1.2f)};
	InteractionField field(interaction);
	int key[2];
	for (std::size_t c = 0; c < clouds.size(); ++c) {
		field.setSources(&key[c], clouds[c].positions, clouds[c].velocities, clouds[c].mass, clouds[c].charge);
	}
	const std::vector<Float3> expected = directAccelerations(interaction, clouds);
	float scale = 0;
	for (const Float3& a : expected) {
		scale = std::max(scale, magnitude(a));
	}
	ASSERT_GT(scale, 0.0f);
	std::size_t index = 0;
	for (const Cloud& c : clouds) {
		for (std::size_t i = 0; i < c.positions.size(); ++i, ++index) {
			expectNear(field.accelerationAt(c.positions[i], c.velocities[i], c.mass, c.charge), expected[index], scale);
		}
	}
}

TEST(InteractionField, SlotsKeepTheOrderTheyWereAddedInAndRemovalRebuilds)
{
	ParticleInteraction interaction = ParticleInteraction::gravity(1.0);
	interaction.softening = 0.05;
	const Cloud a = cloud(20, 0, 1, 0);
	const Cloud b = cloud(25, 0.5f, 2, 0);
	InteractionField both(interaction);
	int keyA = 0;
	int keyB = 0;
	both.addSource(&keyA);
	both.setSources(&keyB, b.positions, b.velocities, b.mass, b.charge);
	both.setSources(&keyA, a.positions, a.velocities, a.mass, a.charge);
	EXPECT_EQ(both.sourceCount(), 2u);
	const Float3 probe{0.2f, 0.1f, 0.05f};
	InteractionField ordered(interaction);
	ordered.setSources(&keyA, a.positions, a.velocities, a.mass, a.charge);
	ordered.setSources(&keyB, b.positions, b.velocities, b.mass, b.charge);
	const Float3 together = both.accelerationAt(probe, {}, 1, 0);
	const Float3 expected = ordered.accelerationAt(probe, {}, 1, 0);
	EXPECT_EQ(together.x, expected.x);
	EXPECT_EQ(together.y, expected.y);
	EXPECT_EQ(together.z, expected.z);

	both.removeSource(&keyA);
	EXPECT_EQ(both.sourceCount(), 1u);
	InteractionField onlyB(interaction);
	onlyB.setSources(&keyB, b.positions, b.velocities, b.mass, b.charge);
	const Float3 afterRemoval = both.accelerationAt(probe, {}, 1, 0);
	const Float3 single = onlyB.accelerationAt(probe, {}, 1, 0);
	EXPECT_EQ(afterRemoval.x, single.x);
	EXPECT_EQ(afterRemoval.y, single.y);
	EXPECT_EQ(afterRemoval.z, single.z);
}

TEST(InteractionField, AnInactiveFieldOrOneWithoutSourcesIsZero)
{
	ParticleInteraction disabled = everyForce();
	disabled.enabled = false;
	const Cloud c = cloud(10, 0, 1, 1);
	int key = 0;
	InteractionField off(disabled);
	off.setSources(&key, c.positions, c.velocities, c.mass, c.charge);
	const Float3 a = off.accelerationAt({0.1f, 0, 0}, {1, 0, 0}, 1, 1);
	EXPECT_EQ(magnitude(a), 0.0f);
	InteractionField empty(everyForce());
	empty.addSource(&key);
	EXPECT_EQ(magnitude(empty.accelerationAt({0.1f, 0, 0}, {1, 0, 0}, 1, 1)), 0.0f);
}

TEST(ParticleInteractionStep, AddsTheForceOfOneSystemToItsVelocities)
{
	const ParticleInteraction interaction = everyForce();
	Cloud c = cloud(50, 0, 1.5f, 0.8f);
	const std::vector<Float3> expected = directAccelerations(interaction, {c});
	const float dt = 1.0f / 60.0f;
	const std::vector<Float3> before = c.velocities;
	ParticleInteractionStep step;
	step.apply(interaction, c.mass, c.charge, dt, c.positions, c.velocities);
	float scale = 0;
	for (const Float3& a : expected) {
		scale = std::max(scale, magnitude(a) * dt);
	}
	ASSERT_GT(scale, 0.0f);
	for (std::size_t i = 0; i < c.positions.size(); ++i) {
		expectNear(c.velocities[i] - before[i], expected[i] * dt, scale);
	}
}

TEST(ParticleInteractionStep, LeavesAnInactiveOrSingleParticleSystemAlone)
{
	ParticleInteraction disabled = everyForce();
	disabled.enabled = false;
	Cloud c = cloud(8, 0, 1, 1);
	const std::vector<Float3> before = c.velocities;
	ParticleInteractionStep step;
	step.apply(disabled, c.mass, c.charge, 0.1f, c.positions, c.velocities);
	std::vector<Float3> one{c.velocities[0]};
	step.apply(everyForce(), c.mass, c.charge, 0.1f, std::span<const Float3>(c.positions.data(), 1), one);
	for (std::size_t i = 0; i < c.positions.size(); ++i) {
		EXPECT_EQ(c.velocities[i].x, before[i].x);
	}
	EXPECT_EQ(one[0].x, before[0].x);
	EXPECT_EQ(one[0].y, before[0].y);
}
