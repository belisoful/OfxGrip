// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceMotion.hpp
	@brief Camera and object motion from sampled transforms, and particle variation.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripSpaceMotion` and `FxGripParticleRand`.

	- The motion functions turn transforms sampled at t−dt, t, and t+dt into linear and angular
	  velocity for motion blur, and give the camera-to-layer distance for focus. A transform is a
	  camera-to-world or model-to-world matrix in the `SpaceMath` convention.
	- `particleRand` is the seeded variation every deterministic particle system draws from. Its
	  output is a contract: the same seed, index, and channel give the same value on every
	  platform, and FxGrip's value.
*/
#pragma once

#include <ofxgrip/core/SpaceMath.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>

OFXGRIP_NAMESPACE_BEGIN

/*! Velocity in world units and radians per second. Introduced in OfxGrip 0.5.0. */
struct CameraMotion {
	Float3 linearVelocity;
	/*! The rotation axis scaled by the rate. */
	Float3 angularVelocity;
	constexpr bool operator==(const CameraMotion&) const noexcept = default;
};

/*! The transform's translation. Introduced in OfxGrip 0.5.0. */
Float3 transformPosition(const Float4x4& transform) noexcept;
/*! The transform's rotation with scale removed. A degenerate basis gives the identity.
    Introduced in OfxGrip 0.5.0. */
Quat transformOrientation(const Float4x4& transform) noexcept;
/*! The shortest-arc rotation from one direction onto another. A degenerate or parallel pair gives
    the identity. An antiparallel pair turns a half circle about a perpendicular axis.
    Introduced in OfxGrip 0.5.0. */
Quat rotationFromTo(Float3 from, Float3 to) noexcept;
/*! The rate that carries `from` to `to` over `seconds`, along the shortest arc. Zero when
    `seconds` is not positive or the rotation is negligible. Introduced in OfxGrip 0.5.0. */
Float3 angularVelocity(const Quat& from, const Quat& to, float seconds) noexcept;
/*! The motion at t from samples at t−dt and t+dt. Zero when `dt` is not positive.
    Introduced in OfxGrip 0.5.0. */
CameraMotion cameraMotionCentral(const Float4x4& previous, const Float4x4& next, float dt) noexcept;
/*! The motion at t from samples at t and t+dt, for the first frame. Introduced in OfxGrip 0.5.0. */
CameraMotion cameraMotionForward(const Float4x4& current, const Float4x4& next, float dt) noexcept;
/*! The motion at t from samples at t−dt and t, for the last frame. Introduced in OfxGrip 0.5.0. */
CameraMotion cameraMotionBackward(const Float4x4& previous, const Float4x4& current, float dt) noexcept;
/*! The distance from the camera to a point, for focus. Introduced in OfxGrip 0.5.0. */
float focusDistance(Float3 camera, Float3 target) noexcept;

/*! One value in [−1, 1] from a birth index, a seed, and a channel. An integer hash, so the
    value depends on the arguments alone. Introduced in OfxGrip 0.5.0. */
float particleRand(std::uint32_t index, std::uint32_t seed, std::uint32_t channel) noexcept;
/*! Values from `channel`, `channel + 1`, and `channel + 2`. Introduced in OfxGrip 0.5.0. */
Float3 particleRand3(std::uint32_t index, std::uint32_t seed, std::uint32_t channel) noexcept;
/*! The largest full-cone spreading angle, just short of π. Introduced in OfxGrip 0.5.0. */
inline constexpr double kParticleMaxSpreadAngle = 0.99 * 3.14159265358979323846;
/*! The tangent of half the spreading angle, which scales a birth velocity's spread. Zero for an
    angle at or below zero. The angle caps at `kParticleMaxSpreadAngle`.
    Introduced in OfxGrip 0.5.0. */
float particleSpreadTangent(double spreadAngle) noexcept;

OFXGRIP_NAMESPACE_END
