// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SpaceMotion.hpp>

#include <algorithm>
#include <numbers>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr float kEpsilon = 1e-6f;

/*! The quaternion of a rotation matrix given by its columns. */
Quat quaternionOfBasis(Float3 c0, Float3 c1, Float3 c2) noexcept
{
	const float m00 = c0.x;
	const float m10 = c0.y;
	const float m20 = c0.z;
	const float m01 = c1.x;
	const float m11 = c1.y;
	const float m21 = c1.z;
	const float m02 = c2.x;
	const float m12 = c2.y;
	const float m22 = c2.z;
	const float trace = m00 + m11 + m22;
	if (trace > 0) {
		const float s = std::sqrt(trace + 1) * 2;
		return {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
	}
	if (m00 > m11 && m00 > m22) {
		const float s = std::sqrt(1 + m00 - m11 - m22) * 2;
		return {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
	}
	if (m11 > m22) {
		const float s = std::sqrt(1 + m11 - m00 - m22) * 2;
		return {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
	}
	const float s = std::sqrt(1 + m22 - m00 - m11) * 2;
	return {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
}

CameraMotion motionBetween(const Float4x4& from, const Float4x4& to, float seconds) noexcept
{
	return {(transformPosition(to) - transformPosition(from)) / seconds, angularVelocity(transformOrientation(from), transformOrientation(to), seconds)};
}

}  // namespace

Float3 transformPosition(const Float4x4& transform) noexcept
{
	return transform.translationPart();
}

Quat transformOrientation(const Float4x4& transform) noexcept
{
	const Float3 x = transform.columns[0].xyz();
	const Float3 y = transform.columns[1].xyz();
	const Float3 z = transform.columns[2].xyz();
	if (length(x) < kEpsilon || length(y) < kEpsilon || length(z) < kEpsilon) {
		return {};
	}
	return quaternionOfBasis(normalize(x), normalize(y), normalize(z)).normalized();
}

Quat rotationFromTo(Float3 from, Float3 to) noexcept
{
	if (length(from) < kEpsilon || length(to) < kEpsilon) {
		return {};
	}
	const Float3 f = normalize(from);
	const Float3 t = normalize(to);
	const float d = dot(f, t);
	if (d >= 1.0f - kEpsilon) {
		return {};
	}
	if (d <= -1.0f + kEpsilon) {
		Float3 axis = cross({1, 0, 0}, f);
		if (length(axis) < kEpsilon) {
			axis = cross({0, 1, 0}, f);
		}
		return Quat::fromAxisAngle(normalize(axis), std::numbers::pi_v<float>);
	}
	return Quat::fromAxisAngle(normalize(cross(f, t)), std::acos(d));
}

Float3 angularVelocity(const Quat& from, const Quat& to, float seconds) noexcept
{
	if (seconds <= 0) {
		return {};
	}
	Quat relative = to * from.inverse();
	// q and −q are the same rotation; the shortest arc has a non-negative real part.
	if (relative.w < 0) {
		relative = {-relative.x, -relative.y, -relative.z, -relative.w};
	}
	const float angle = relative.angle();
	if (angle < kEpsilon) {
		return {};
	}
	return relative.axis() * (angle / seconds);
}

CameraMotion cameraMotionCentral(const Float4x4& previous, const Float4x4& next, float dt) noexcept
{
	if (dt <= 0) {
		return {};
	}
	return motionBetween(previous, next, 2.0f * dt);
}

CameraMotion cameraMotionForward(const Float4x4& current, const Float4x4& next, float dt) noexcept
{
	if (dt <= 0) {
		return {};
	}
	return motionBetween(current, next, dt);
}

CameraMotion cameraMotionBackward(const Float4x4& previous, const Float4x4& current, float dt) noexcept
{
	if (dt <= 0) {
		return {};
	}
	return motionBetween(previous, current, dt);
}

float focusDistance(Float3 camera, Float3 target) noexcept
{
	return distance(camera, target);
}

float particleRand(std::uint32_t index, std::uint32_t seed, std::uint32_t channel) noexcept
{
	std::uint32_t h = index * 747796405u + seed * 2891336453u + (channel + 1u) * 2246822519u;
	h ^= h >> 16;
	h *= 2246822519u;
	h ^= h >> 13;
	h *= 3266489917u;
	h ^= h >> 16;
	return (static_cast<float>(h) / 2147483647.5f) - 1.0f;
}

Float3 particleRand3(std::uint32_t index, std::uint32_t seed, std::uint32_t channel) noexcept
{
	return {particleRand(index, seed, channel), particleRand(index, seed, channel + 1), particleRand(index, seed, channel + 2)};
}

float particleSpreadTangent(double spreadAngle) noexcept
{
	if (spreadAngle <= 0.0) {
		return 0.0f;
	}
	// The tangent in double, rounded once to float, so every libm gives the same float.
	return static_cast<float>(std::tan(std::min(spreadAngle, kParticleMaxSpreadAngle) * 0.5));
}

OFXGRIP_NAMESPACE_END
