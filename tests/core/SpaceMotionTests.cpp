// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SpaceMotion.hpp>

#include <gtest/gtest.h>

#include <numbers>

using namespace ofxgrip;

namespace {

Float4x4 withBasis(Float3 c0, Float3 c1, Float3 c2, Float3 t)
{
	Float4x4 m;
	m.columns[0] = {c0.x, c0.y, c0.z, 0};
	m.columns[1] = {c1.x, c1.y, c1.z, 0};
	m.columns[2] = {c2.x, c2.y, c2.z, 0};
	m.columns[3] = {t.x, t.y, t.z, 1};
	return m;
}

}  // namespace

TEST(SpaceMath, InvertsATransformAndComposesRotations)
{
	const Quat q = Quat::fromAxisAngle(normalize({1, 2, 3}), 0.7f);
	const Float4x4 m = Float4x4::translation({3, -2, 5}) * Float4x4::rotation(q);
	const Float4x4 product = m * m.inverse();
	for (int r = 0; r < 4; ++r) {
		for (int c = 0; c < 4; ++c) {
			EXPECT_NEAR(product.at(r, c), r == c ? 1.0f : 0.0f, 1e-5f);
		}
	}
	const Float3 p = m.transformPoint({1, 0, 0});
	const Float3 expected = q.act({1, 0, 0}) + Float3{3, -2, 5};
	EXPECT_NEAR(p.x, expected.x, 1e-5f);
	EXPECT_NEAR(p.y, expected.y, 1e-5f);
	EXPECT_NEAR(p.z, expected.z, 1e-5f);
	EXPECT_EQ(Float4x4{}.transposed(), Float4x4::identity());
	EXPECT_EQ(m.transposed().at(0, 3), m.at(3, 0));
	Float4x4 singular;
	singular.columns[0] = {};
	EXPECT_EQ(singular.inverse(), Float4x4::identity());

	const Quat twice = q * q;
	EXPECT_NEAR(twice.angle(), 1.4f, 1e-5f);
	EXPECT_NEAR(dot(twice.axis(), q.axis()), 1.0f, 1e-5f);
	EXPECT_EQ(Quat{}.axis(), (Float3{1, 0, 0}));
	EXPECT_EQ((Quat{0, 0, 0, 0}.inverse()), Quat{});
	EXPECT_EQ((Quat{0, 0, 0, 0}.normalized()), Quat{});
	EXPECT_EQ(normalize(Float3{}), Float3{});
}

TEST(SpaceMotion, PositionIsTheTranslationAndFocusIsEuclidean)
{
	EXPECT_EQ(transformPosition(Float4x4::translation({3, 4, 5})), (Float3{3, 4, 5}));
	EXPECT_NEAR(focusDistance({0, 0, 0}, {0, 0, 10}), 10.0f, 1e-5f);
	EXPECT_NEAR(focusDistance({3, 4, 0}, {0, 0, 0}), 5.0f, 1e-5f);
}

TEST(SpaceMotion, LinearVelocityFromEachEstimator)
{
	const CameraMotion central = cameraMotionCentral(Float4x4::translation({-1, 0, 0}), Float4x4::translation({1, 0, 0}), 1.0f);
	EXPECT_NEAR(central.linearVelocity.x, 1.0f, 1e-5f);
	EXPECT_NEAR(central.linearVelocity.y, 0.0f, 1e-5f);
	EXPECT_NEAR(cameraMotionForward(Float4x4::translation({0, 0, 0}), Float4x4::translation({3, 0, 0}), 1.5f).linearVelocity.x, 2.0f, 1e-5f);
	EXPECT_NEAR(cameraMotionBackward(Float4x4::translation({1, 0, 0}), Float4x4::translation({4, 0, 0}), 1.0f).linearVelocity.x, 3.0f, 1e-5f);

	const Float4x4 a = Float4x4::translation({0, 0, 0});
	const Float4x4 b = Float4x4::translation({2, 0, 0});
	const Float4x4 c = Float4x4::translation({4, 0, 0});
	EXPECT_NEAR(cameraMotionForward(a, b, 1).linearVelocity.x, 2.0f, 1e-5f);
	EXPECT_NEAR(cameraMotionBackward(b, c, 1).linearVelocity.x, 2.0f, 1e-5f);
	EXPECT_NEAR(cameraMotionCentral(a, c, 1).linearVelocity.x, 2.0f, 1e-5f);
}

TEST(SpaceMotion, AngularVelocityAboutY)
{
	const Float4x4 next = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, 0.2f));
	const CameraMotion motion = cameraMotionCentral(Float4x4::identity(), next, 0.1f);
	EXPECT_NEAR(motion.angularVelocity.x, 0.0f, 1e-4f);
	EXPECT_NEAR(motion.angularVelocity.y, 1.0f, 1e-4f);
	EXPECT_NEAR(motion.angularVelocity.z, 0.0f, 1e-4f);
	EXPECT_NEAR(length(angularVelocity(Quat{}, Quat{}, 0.5f)), 0.0f, 1e-5f);
	// The shortest arc: −q is the same orientation as q.
	const Quat q = Quat::fromAxisAngle({0, 0, 1}, 0.3f);
	const Float3 w = angularVelocity(Quat{}, {-q.x, -q.y, -q.z, -q.w}, 1.0f);
	EXPECT_NEAR(w.z, 0.3f, 1e-5f);
}

TEST(SpaceMotion, OrientationIgnoresNonUniformScale)
{
	const Quat rotation = Quat::fromAxisAngle(normalize({1, 2, 3}), 0.5f);
	const Float4x4 r = Float4x4::rotation(rotation);
	const Float4x4 transform = withBasis(r.columns[0].xyz() * 2, r.columns[1].xyz() * 3, r.columns[2].xyz() * 4, {7, 8, 9});
	EXPECT_NEAR(std::abs(dot(transformOrientation(transform), rotation)), 1.0f, 1e-4f);
	// Each branch of the matrix-to-quaternion conversion.
	for (Float3 axis : {Float3{1, 0, 0}, Float3{0, 1, 0}, Float3{0, 0, 1}}) {
		const Quat half = Quat::fromAxisAngle(axis, 3.0f);
		EXPECT_NEAR(std::abs(dot(transformOrientation(Float4x4::rotation(half)), half)), 1.0f, 1e-4f);
	}
	Float4x4 flat;
	flat.columns[1] = {};
	EXPECT_EQ(transformOrientation(flat), Quat{});
}

TEST(SpaceMotion, RotationFromToCarriesOneDirectionOntoTheOther)
{
	const Float3 from{0, 0, -1};
	const Float3 to = normalize({1, 1, 0});
	const Float3 rotated = rotationFromTo(from, to).act(from);
	EXPECT_NEAR(rotated.x, to.x, 1e-5f);
	EXPECT_NEAR(rotated.y, to.y, 1e-5f);
	EXPECT_NEAR(rotated.z, to.z, 1e-5f);
	EXPECT_NEAR(rotationFromTo(from, from).angle(), 0.0f, 1e-5f);
	EXPECT_NEAR(rotationFromTo({0, 0, 0}, from).angle(), 0.0f, 1e-5f);
	EXPECT_NEAR(rotationFromTo(from, {0, 0, 1}).act(from).z, 1.0f, 1e-5f);
	EXPECT_NEAR(rotationFromTo({1, 0, 0}, {-1, 0, 0}).act({1, 0, 0}).x, -1.0f, 1e-5f);
}

TEST(SpaceMotion, NonPositiveDtYieldsZeroMotion)
{
	const Float4x4 a = Float4x4::translation({0, 0, 0});
	const Float4x4 b = Float4x4::translation({5, 5, 5});
	EXPECT_EQ(cameraMotionCentral(a, b, 0), CameraMotion{});
	EXPECT_EQ(cameraMotionForward(a, b, -1), CameraMotion{});
	EXPECT_EQ(cameraMotionBackward(a, b, 0), CameraMotion{});
	EXPECT_EQ(angularVelocity(Quat{}, Quat::fromAxisAngle({0, 1, 0}, 1), 0), Float3{});
}

TEST(ParticleRand, MatchesFxGripsPinnedValues)
{
	EXPECT_NEAR(particleRand(0, 0, 0), 0.5027732f, 1e-6f);
	EXPECT_NEAR(particleRand(1, 1, 1), 0.0343297f, 1e-6f);
	EXPECT_NEAR(particleRand(1000, 42, 7), -0.0325373f, 1e-6f);
}

TEST(ParticleRand, IsSeededBoundedAndIndependentPerChannel)
{
	double dotSum = 0;
	for (std::uint32_t i = 0; i < 4000; ++i) {
		const float a = particleRand(i, 9, 0);
		const float b = particleRand(i, 9, 1);
		EXPECT_GE(a, -1.0f);
		EXPECT_LE(a, 1.0f);
		dotSum += static_cast<double>(a) * static_cast<double>(b);
	}
	EXPECT_LT(std::abs(dotSum / 4000.0), 0.05);
	EXPECT_EQ(particleRand(12, 3, 0), particleRand(12, 3, 0));
	EXPECT_NE(particleRand(12, 3, 0), particleRand(12, 4, 0));
	EXPECT_NE(particleRand(12, 3, 0), particleRand(13, 3, 0));
	const Float3 v = particleRand3(5, 2, 10);
	EXPECT_EQ(v.x, particleRand(5, 2, 10));
	EXPECT_EQ(v.y, particleRand(5, 2, 11));
	EXPECT_EQ(v.z, particleRand(5, 2, 12));
}

TEST(ParticleRand, SpreadTangentCapsShortOfPi)
{
	EXPECT_EQ(particleSpreadTangent(0.0), 0.0f);
	EXPECT_EQ(particleSpreadTangent(-1.0), 0.0f);
	EXPECT_NEAR(particleSpreadTangent(std::numbers::pi / 2), 1.0f, 1e-6f);
	const float capped = particleSpreadTangent(kParticleMaxSpreadAngle);
	EXPECT_EQ(particleSpreadTangent(std::numbers::pi), capped);
	EXPECT_EQ(particleSpreadTangent(10.0), capped);
	EXPECT_TRUE(std::isfinite(capped));
	EXPECT_LT(kParticleMaxSpreadAngle, std::numbers::pi);
}
