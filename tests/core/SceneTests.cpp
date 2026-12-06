// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/RenderSnapshot.hpp>
#include <ofxgrip/core/Scene.hpp>
#include <ofxgrip/core/SceneExtension.hpp>

#include "FakeServices.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

using namespace ofxgrip;
using namespace ofxgrip::testing;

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

EffectManifest sceneManifest(unsigned lights)
{
	EffectManifest m;
	m.identity.ofxId = "com.test.scene";
	m.identity.name = "Scene";
	m.parameters.push_back(ParameterSpec::floatParam(1, "amount", "Amount", 1, 0, 1));
	addSceneParameters(m, 10, lights);
	return m;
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

TEST(SceneExtension, DeclaresTheCameraAndLightGroups)
{
	EffectManifest m = sceneManifest(2);
	EXPECT_TRUE(m.validate().ok()) << m.validate().describe();
	EXPECT_TRUE(m.property("scene", false));
	EXPECT_EQ(m.flattenedParameters().size(), 1u + sceneParameterCount(2));
	EXPECT_EQ(sceneParameterKey("focalLength"), "cameraFocalLength");
	EXPECT_EQ(sceneParameterKey("kind", 2), "light2Kind");
	const ParameterSpec* kind = m.find("light2Kind");
	ASSERT_NE(kind, nullptr);
	EXPECT_EQ(kind->optionKey(kind->defaultValue.toInt(-1)), "off");
	EXPECT_EQ(m.find("light2Cone")->visibleWhen, "light2Kind == 'spot'");
	const ParameterSpec* position = m.find("cameraPosition");
	ASSERT_NE(position, nullptr);
	EXPECT_EQ(position->type, ParameterType::Point3D);
	EXPECT_EQ(position->defaultValue, Value(Point3D{0, 0, 50.0 / 24.0}));

	EffectManifest capped;
	capped.identity = m.identity;
	EXPECT_EQ(addSceneParameters(capped, 100, 20), 100 + sceneParameterCount(kMaximumSceneLightParameters));
	EXPECT_TRUE(capped.validate().ok());
	EXPECT_EQ(capped.find("light9Kind"), nullptr);
}

TEST(SceneExtension, CapturesTheAnimatedCameraAndTheLitLights)
{
	FakeEffectHost host(sceneManifest(3));
	FakeParameterService& params = host.params();
	const ParameterId position = params.idForKey("cameraPosition");
	params.keys[position][9] = Value(Point3D{-1, 0, 5});
	params.keys[position][10] = Value(Point3D{0, 0, 5});
	params.keys[position][11] = Value(Point3D{2, 0, 5});
	params.valueRef(params.idForKey("cameraFocalLength")) = Value(35.0);
	params.valueRef(params.idForKey("light1Kind")) = Value(4);
	params.valueRef(params.idForKey("light1Position")) = Value(Point3D{0, 4, 0});
	params.valueRef(params.idForKey("light1Target")) = Value(Point3D{0, 0, 0});
	params.valueRef(params.idForKey("light1Cone")) = Value(20.0);
	params.valueRef(params.idForKey("light3Kind")) = Value(1);
	params.valueRef(params.idForKey("light3Color")) = Value(RGB{0.2, 0.3, 0.4});

	SceneSnapshot scene;
	ASSERT_TRUE(captureScene(params, 10, 25, scene).ok());
	EXPECT_EQ(scene.camera.cameraToWorld.translationPart(), (Float3{0, 0, 5}));
	ASSERT_TRUE(scene.previousCamera && scene.nextCamera);
	EXPECT_EQ(scene.previousCamera->translationPart(), (Float3{-1, 0, 5}));
	EXPECT_EQ(scene.nextCamera->translationPart(), (Float3{2, 0, 5}));
	EXPECT_FLOAT_EQ(scene.frameDuration, 0.04f);
	EXPECT_NEAR(scene.cameraMotion().linearVelocity.x, 37.5, 1e-3);
	EXPECT_EQ(scene.camera.focalLength, 35.0f);
	EXPECT_EQ(scene.camera.nearPlane, 0.01f);
	ASSERT_EQ(scene.lights.size(), 2u);
	EXPECT_EQ(scene.lights[0].kind, LightKind::Spot);
	EXPECT_EQ(scene.lights[0].direction, (Float3{0, -1, 0}));
	EXPECT_EQ(scene.lights[0].coneAngle, 20.0f);
	EXPECT_EQ(scene.lights[1].kind, LightKind::Ambient);
	EXPECT_EQ(scene.lights[1].color, (RGB{0.2, 0.3, 0.4}));
}

TEST(SceneExtension, PlacesTheSceneInTheRenderSnapshot)
{
	FakeEffectHost host(sceneManifest(1));
	ExtensionSystem system(host);
	ASSERT_NE(system.load(std::make_unique<SceneExtension>()), nullptr);
	RenderSnapshotBuilder builder;
	RenderInfo info;
	info.time = 3;
	info.frameRate = 50;
	builder.setInfo(info);
	SnapshotEvent event(builder);
	host.bus().post(event);
	const std::optional<SceneSnapshot> scene = SceneSnapshot::from(builder.build());
	ASSERT_TRUE(scene.has_value());
	EXPECT_FLOAT_EQ(scene->frameDuration, 0.02f);
	EXPECT_NEAR(scene->camera.cameraToWorld.translationPart().z, 50.0 / 24.0, 1e-6);
	EXPECT_TRUE(scene->lights.empty());

	// A manifest without the parameters gives the defaults: an identity camera and no samples.
	EffectManifest bare;
	FakeEffectHost plain(bare);
	SceneSnapshot defaults;
	ASSERT_TRUE(captureScene(plain.params(), 0, 24, defaults).ok());
	EXPECT_FALSE(defaults.previousCamera.has_value());
	EXPECT_EQ(defaults.camera.cameraToWorld, SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0));

	EXPECT_FALSE(SceneSnapshot::from(RenderSnapshot{}).has_value());
	RenderSnapshotBuilder broken;
	broken.setExtra(std::string(SceneSnapshot::kSnapshotKey), Bytes{1, 2, 3});
	EXPECT_FALSE(SceneSnapshot::from(broken.build()).has_value());
}
