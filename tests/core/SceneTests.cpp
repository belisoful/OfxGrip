// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Scene.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

using namespace ofxgrip;

namespace {

Float3 project(const Float4x4& projection, const Float4x4& view, Float3 p)
{
	const Float4 clip = projection * (view * Float4{p.x, p.y, p.z, 1});
	return {clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
}

SceneSnapshot sampleScene()
{
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({1, 2, 5}, {0, 0, 0}, 0.25f);
	scene.camera.focalLength = 35;
	scene.camera.nearPlane = 0.5f;
	scene.camera.farPlane = 250;
	scene.previousCamera = Float4x4::translation({0.9f, 2, 5});
	scene.nextCamera = Float4x4::translation({1.1f, 2, 5});
	scene.frameDuration = 1.0f / 30.0f;
	scene.layerTransform = Float4x4::translation({0, 0, -1});
	SceneLight spot;
	spot.kind = LightKind::Spot;
	spot.color = {1, 0.5, 0.25};
	spot.intensity = 2.5f;
	spot.position = {0, 3, 0};
	spot.direction = {0, -1, 0};
	spot.coneAngle = 30;
	spot.falloffAngle = 5;
	scene.lights = {spot, SceneLight{.kind = LightKind::Ambient}};
	return scene;
}

}  // namespace

TEST(Scene, TheDefaultCameraFramesTheUnitLayerPlane)
{
	SceneCamera camera;
	camera.cameraToWorld = SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0);
	EXPECT_NEAR(camera.verticalFieldOfView(), 2 * std::atan(12.0 / 50.0), 1e-6);
	const Float4x4 projection = camera.projection(16.0f / 9.0f);
	const Float3 top = project(projection, camera.worldToCamera(), {0, 0.5f, 0});
	EXPECT_NEAR(top.y, 1.0, 1e-5);
	EXPECT_NEAR(top.x, 0.0, 1e-6);
	const Float3 corner = project(projection, camera.worldToCamera(), {8.0f / 9.0f, -0.5f, 0});
	EXPECT_NEAR(corner.x, 1.0, 1e-5);
	EXPECT_NEAR(corner.y, -1.0, 1e-5);
}

TEST(Scene, ProjectionMapsTheNearAndFarPlanesToZeroAndOne)
{
	SceneCamera camera;
	camera.nearPlane = 0.5f;
	camera.farPlane = 100;
	const Float4x4 projection = camera.projection(1);
	EXPECT_NEAR(project(projection, {}, {0, 0, -0.5f}).z, 0.0, 1e-6);
	EXPECT_NEAR(project(projection, {}, {0, 0, -100}).z, 1.0, 1e-5);
	camera.farPlane = 0.25f;
	EXPECT_EQ(camera.projection(1), Float4x4{});
	camera.focalLength = 0;
	EXPECT_EQ(camera.verticalFieldOfView(), 0);
}

TEST(Scene, LookAtBuildsAnOrthonormalCameraThatFacesTheTarget)
{
	const Float4x4 m = SceneCamera::lookAt({3, 1, 4}, {0, 1, 0}, 0);
	const Float3 right = m.columns[0].xyz();
	const Float3 up = m.columns[1].xyz();
	const Float3 back = m.columns[2].xyz();
	EXPECT_NEAR(length(right), 1, 1e-6);
	EXPECT_NEAR(dot(right, up), 0, 1e-6);
	EXPECT_NEAR(dot(up, Float3{0, 1, 0}), 1, 1e-6);
	EXPECT_NEAR(dot(-back, normalize(Float3{-3, 0, -4})), 1, 1e-6);
	EXPECT_EQ(m.translationPart(), (Float3{3, 1, 4}));

	// A quarter roll turns the camera's right onto its former up.
	const Float4x4 rolled = SceneCamera::lookAt({3, 1, 4}, {0, 1, 0}, static_cast<float>(std::numbers::pi / 2));
	EXPECT_NEAR(dot(rolled.columns[0].xyz(), up), 1, 1e-6);
	EXPECT_EQ(rolled.columns[2], m.columns[2]);

	const Float4x4 down = SceneCamera::lookAt({0, 5, 0}, {0, 0, 0}, 0);
	EXPECT_NEAR(length(down.columns[0].xyz()), 1, 1e-6);
	EXPECT_NEAR(dot(down.columns[2].xyz(), Float3{0, 1, 0}), 1, 1e-6);
	const Float4x4 still = SceneCamera::lookAt({1, 1, 1}, {1, 1, 1}, 0);
	EXPECT_NEAR(dot(still.columns[2].xyz(), Float3{0, 0, 1}), 1, 1e-6);
}

TEST(Scene, ARayMeetsThePointThatProjectsToItsPixel)
{
	SceneCamera camera;
	camera.cameraToWorld = SceneCamera::lookAt({1, 2, 3}, {0.5f, 0, -1}, 0.3f);
	const float aspect = 1.5f;
	const std::optional<CameraRays> rays = cameraRays(camera, aspect);
	ASSERT_TRUE(rays.has_value());
	const Float3 point{0.25f, 0.5f, -0.75f};
	const Float4x4 toClip = camera.projection(aspect) * camera.worldToCamera();
	const Float4 clip = toClip * Float4{point.x, point.y, point.z, 1};
	const Float3 ray = rays->base + rays->perX * (clip.x / clip.w) + rays->perY * (clip.y / clip.w);
	EXPECT_LT(distance(rays->eye + ray * clip.w, point), 1e-5f);
	EXPECT_LT(distance(rays->eye, {1, 2, 3}), 1e-6f);
	camera.farPlane = camera.nearPlane;
	EXPECT_FALSE(cameraRays(camera, aspect).has_value());
}

TEST(Scene, MotionAndFocusComeFromTheSamples)
{
	SceneSnapshot scene = sampleScene();
	EXPECT_EQ(scene.cameraMotion(), cameraMotionCentral(*scene.previousCamera, *scene.nextCamera, scene.frameDuration));
	EXPECT_NEAR(scene.cameraMotion().linearVelocity.x, 3.0, 1e-4);
	scene.previousCamera.reset();
	EXPECT_EQ(scene.cameraMotion(), cameraMotionForward(scene.camera.cameraToWorld, *scene.nextCamera, scene.frameDuration));
	scene.previousCamera = scene.nextCamera;
	scene.nextCamera.reset();
	EXPECT_EQ(scene.cameraMotion(), cameraMotionBackward(*scene.previousCamera, scene.camera.cameraToWorld, scene.frameDuration));
	scene.previousCamera.reset();
	EXPECT_EQ(scene.cameraMotion(), CameraMotion{});
	EXPECT_NEAR(scene.focusDistance(), length(Float3{1, 2, 6}), 1e-5);
}

TEST(Scene, SnapshotRoundTripsAndRefusesOtherBytes)
{
	const SceneSnapshot scene = sampleScene();
	SceneSnapshot back;
	ASSERT_TRUE(SceneSnapshot::decode(scene.encode(), back).ok());
	EXPECT_EQ(back, scene);
	ASSERT_TRUE(SceneSnapshot::decode(SceneSnapshot{}.encode(), back).ok());
	EXPECT_EQ(back, SceneSnapshot{});

	Bytes truncated = scene.encode();
	truncated.pop_back();
	EXPECT_FALSE(SceneSnapshot::decode(truncated, back).ok());
	EXPECT_EQ(back, SceneSnapshot{});
	Bytes trailing = scene.encode();
	trailing.push_back(0);
	EXPECT_FALSE(SceneSnapshot::decode(trailing, back).ok());
	Bytes newer = scene.encode();
	newer[4] = 2;
	EXPECT_FALSE(SceneSnapshot::decode(newer, back).ok());
	Bytes samples = scene.encode();
	samples[4 + 4 + 64 + 16] = 4;
	EXPECT_FALSE(SceneSnapshot::decode(samples, back).ok());
	SceneSnapshot oneLight;
	oneLight.lights.resize(1);
	Bytes kind = oneLight.encode();
	kind[4 + 4 + 64 + 16 + 1 + 4 + 64 + 4] = 9;
	EXPECT_FALSE(SceneSnapshot::decode(kind, back).ok());
	SceneSnapshot many;
	many.lights.resize(SceneSnapshot::kMaximumLights + 1);
	EXPECT_FALSE(SceneSnapshot::decode(many.encode(), back).ok());
}
