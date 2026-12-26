// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Scene.hpp
	@brief The camera, the lights, and the layer placement a 3D Space render reads.

	Introduced in OfxGrip 0.5.0. This is the engine-neutral scene FxGrip's `FxGripSpaceEffect`
	captures from the FxPlug 3D and lighting APIs. OpenFX has no camera or light API, so
	`SceneCapture` reads the scene from the camera and light parameters and places it in the
	render snapshot under `SceneCapture::kSnapshotKey`.

	- Transforms follow the `SpaceMath` convention: column-major, right-handed, and a camera that
	  looks down its own −Z axis with +Y up.
	- The source layer is a plane of height 1 and the source's aspect, centered on the origin of
	  `layerTransform`.
	- The camera samples one frame before and after the render time give the camera's velocity
	  for motion blur, as FxGrip's view-matrix samples do.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/SpaceMath.hpp>
#include <ofxgrip/core/SpaceMotion.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN


/*! The kind of a light. Introduced in OfxGrip 0.5.0. */
enum class LightKind : std::uint8_t {
	/*! Lights every surface evenly. */
	Ambient = 0,
	/*! Parallel rays along `direction`, from infinitely far. */
	Directional = 1,
	/*! Rays in every direction from `position`. */
	Point = 2,
	/*! A cone of rays from `position` along `direction`. */
	Spot = 3,
};

/*! A light. Introduced in OfxGrip 0.5.0. */
struct SceneLight {
	LightKind kind{LightKind::Point};
	RGB color{1, 1, 1};
	float intensity{1};
	Float3 position{0, 0, 0};
	/*! The unit direction the light points. */
	Float3 direction{0, 0, -1};
	/*! The full angle of a spot's lit cone, in degrees. */
	float coneAngle{45};
	/*! The angle beyond the cone over which a spot fades out, in degrees. */
	float falloffAngle{0};
	bool operator==(const SceneLight&) const = default;
};

/*! A camera. Introduced in OfxGrip 0.5.0. */
struct SceneCamera {
	Float4x4 cameraToWorld;
	/*! The focal length in millimeters. */
	float focalLength{50};
	/*! The height of the sensor in millimeters. The vertical field of view follows from it and
	    the focal length. */
	float sensorHeight{24};
	float nearPlane{0.01f};
	float farPlane{1000};

	/*! The vertical field of view in radians. */
	float verticalFieldOfView() const noexcept;
	/*! The view matrix: world to camera. */
	Float4x4 worldToCamera() const noexcept { return cameraToWorld.inverse(); }
	/*! The perspective projection for a width-over-height aspect. Clip depth runs from 0 at the
	    near plane to 1 at the far plane, the Metal, Vulkan, and Direct3D convention. */
	Float4x4 projection(float aspect) const noexcept;
	/*! A camera-to-world transform at `position` that looks at `target`, turned by `roll` radians
	    about its view axis. A target at the position looks down −Z. A view straight up or down
	    takes −Z as the up direction in place of +Y. */
	static Float4x4 lookAt(Float3 position, Float3 target, float roll) noexcept;
	bool operator==(const SceneCamera&) const = default;
};

/*! The rays of a camera through a frame, in world space, for a kernel that draws geometry of its own.
    The ray of a pixel is `base + perX * x + perY * y`, where `x` and `y` run from −1 to 1 across the
    frame. `eye + ray * depth` is the point it meets at a distance along the view axis. Introduced in
    OfxGrip 0.5.0. */
struct CameraRays {
	Float3 eye;
	Float3 perX;
	Float3 perY;
	Float3 base;
	bool operator==(const CameraRays&) const = default;
};

/*! The rays for a width-over-height aspect, or nothing for a camera without a projection. Introduced
    in OfxGrip 0.5.0. */
std::optional<CameraRays> cameraRays(const SceneCamera& camera, float aspect) noexcept;

/*! The scene a render reads. Introduced in OfxGrip 0.5.0. */
struct SceneSnapshot {
	/*! The most lights a scene carries. */
	static constexpr std::uint32_t kMaximumLights = 64;

	SceneCamera camera;
	/*! The camera-to-world transform one frame before the render time. */
	std::optional<Float4x4> previousCamera;
	/*! The camera-to-world transform one frame after the render time. */
	std::optional<Float4x4> nextCamera;
	/*! The seconds between the camera samples. */
	float frameDuration{1.0f / 24.0f};
	/*! The placement of the source layer's plane in the world. */
	Float4x4 layerTransform;
	std::vector<SceneLight> lights;

	/*! The camera's velocity at the render time: central with both samples, forward or backward
	    with one, zero with none. */
	CameraMotion cameraMotion() const noexcept;
	/*! The distance from the camera to the layer's origin, for focus. */
	float focusDistance() const noexcept;

	/*! The binary form, magic `OGSC`. Floats are stored by their bits, so a scene round-trips
	    exactly. */
	Bytes encode() const;
	/*! Reads a scene `encode` wrote. A truncated, unknown, or newer stream is an error and leaves
	    `out` at its defaults. */
	static Error decode(std::span<const std::uint8_t> bytes, SceneSnapshot& out);
	bool operator==(const SceneSnapshot&) const = default;
};

OFXGRIP_NAMESPACE_END
