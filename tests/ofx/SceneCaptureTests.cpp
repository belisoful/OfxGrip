// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The camera and the lights on a native effect and on a manifest-based one, through the mini host.
#include <ofxgrip/core/SceneExtension.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>

#include "FeatureRig.hpp"

#include "../../src/ofx/effect/InstanceActions.hpp"

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

EffectManifest sceneManifest(unsigned lights)
{
	EffectManifest m;
	m.identity.ofxId = "com.test.scene";
	m.identity.name = "Scene";
	m.parameters.push_back(ParameterSpec::floatParam(1, "amount", "Amount", 1, 0, 1));
	addSceneParameters(m, 10, lights);
	return m;
}

void lit(ContextDescriptor& context)
{
	context.add<SceneCapture>(3u);
}

/*! The scene an effect's features put in a snapshot. */
std::optional<SceneSnapshot> captured(ImageEffect& effect, Time time, double frameRate)
{
	RenderSnapshotBuilder builder;
	RenderInfo info;
	info.time = time;
	info.frameRate = frameRate;
	builder.setInfo(info);
	InstanceActions::addToSnapshot(effect, builder);
	return sceneFrom(builder.build());
}

/*! Moves the camera, and lights a spot and an ambient light. */
void stage(FeatureRig& rig)
{
	rig.instance->setParam("cameraPosition", {-1, 0, 5}, 9, true);
	rig.instance->setParam("cameraPosition", {0, 0, 5}, 10, true);
	rig.instance->setParam("cameraPosition", {2, 0, 5}, 11, true);
	rig.instance->setParam("cameraFocalLength", {35});
	rig.instance->setParam("light1Kind", {4});
	rig.instance->setParam("light1Position", {0, 4, 0});
	rig.instance->setParam("light1Target", {0, 0, 0});
	rig.instance->setParam("light1Cone", {20});
	rig.instance->setParam("light3Kind", {1});
	rig.instance->setParam("light3Color", {0.2, 0.3, 0.4});
}

void expectStaged(const SceneSnapshot& scene)
{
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

}  // namespace

TEST(SceneCaptureFeature, CapturesTheAnimatedCameraAndTheLitLights)
{
	NativeRig rig(lit);
	const std::optional<SceneSnapshot> fresh = captured(rig.effect(), 3, 50);
	ASSERT_TRUE(fresh.has_value());
	EXPECT_FLOAT_EQ(fresh->frameDuration, 0.02f);
	EXPECT_NEAR(fresh->camera.cameraToWorld.translationPart().z, 50.0 / 24.0, 1e-6);
	EXPECT_TRUE(fresh->lights.empty());
	stage(rig);
	const std::optional<SceneSnapshot> scene = captured(rig.effect(), 10, 25);
	ASSERT_TRUE(scene.has_value());
	expectStaged(*scene);
}

TEST(SceneCaptureFeature, ALightShowsTheControlsItsKindUses)
{
	NativeRig rig(lit);
	const auto shown = [&rig](unsigned light) {
		std::vector<bool> flags;
		for (const char* field : {"color", "intensity", "position", "target", "cone", "falloff"}) {
			flags.push_back(!rig.secret(sceneParameterKey(field, light)));
		}
		return flags;
	};
	EXPECT_EQ(shown(1), (std::vector<bool>{false, false, false, false, false, false}));
	EXPECT_EQ(rig.edit("light1Kind", 1), kOfxStatOK);
	EXPECT_EQ(shown(1), (std::vector<bool>{true, true, false, false, false, false}));
	EXPECT_EQ(rig.edit("light1Kind", 3), kOfxStatOK);
	EXPECT_EQ(shown(1), (std::vector<bool>{true, true, true, true, false, false}));
	EXPECT_EQ(rig.edit("light1Kind", 4), kOfxStatOK);
	EXPECT_EQ(shown(1), std::vector<bool>(6, true));
	EXPECT_EQ(shown(2), std::vector<bool>(6, false));
}

TEST(SceneCaptureFeature, HasTheParametersOfTheManifestForm)
{
	std::map<std::string, std::pair<std::string, std::vector<double>>> native;
	const EffectManifest manifest = sceneManifest(3);
	const auto declared = [&manifest](FeatureRig& rig) {
		std::map<std::string, std::pair<std::string, std::vector<double>>> found;
		for (const ParameterSpec& spec : manifest.flattenedParameters()) {
			if (spec.key == "amount" || spec.type == ParameterType::Group) {
				continue;
			}
			const minihost::Param* param = rig.instance->param(spec.key);
			EXPECT_NE(param, nullptr) << spec.key;
			if (param != nullptr) {
				found[spec.key] = {param->type(), minihost::numericValue(*rig.instance, spec.key)};
			}
		}
		return found;
	};
	{
		NativeRig rig(lit);
		native = declared(rig);
	}
	ManifestRig rig(manifest);
	EXPECT_EQ(native, declared(rig));
	EXPECT_EQ(native.size(), 6u + 3u * 7u);
}

TEST(SceneCaptureFeature, HasNoMoreThanTheMostLights)
{
	NativeRig rig([](ContextDescriptor& context) { context.add<SceneCapture>(20u); });
	EXPECT_NE(rig.instance->param("light8Kind"), nullptr);
	EXPECT_EQ(rig.instance->param("light9Kind"), nullptr);
}

TEST(SceneCaptureFeature, AManifestDeclaresTheCameraAndLightGroups)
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

TEST(SceneCaptureFeature, AManifestEffectPutsTheSceneIntoItsSnapshot)
{
	std::vector<bool> before;
	ManifestRig rig(sceneManifest(3), [&before](ExtensionSystem& system) {
		const auto look = [&before](Event& event) { before.push_back(static_cast<SnapshotEvent&>(event).builder.build().extra(SceneCapture::kSnapshotKey) != nullptr); };
		system.load(std::make_unique<EventProbe>("early", EventId::BuildSnapshot, kPriorityDefault - 1, look));
		system.load(std::make_unique<EventProbe>("same", EventId::BuildSnapshot, kPriorityDefault, look));
	});
	stage(rig);
	RenderInfo info;
	info.time = 10;
	info.frameRate = 25;
	const std::optional<SceneSnapshot> scene = sceneFrom(rig.effect().buildSnapshot(info));
	EXPECT_EQ(before, (std::vector<bool>{false, true}));
	ASSERT_TRUE(scene.has_value());
	expectStaged(*scene);
	SceneSnapshot read;
	ASSERT_TRUE(captureScene(rig.effect().services().parameters(), 10, 25, read).ok());
	expectStaged(read);
}

TEST(SceneCaptureFeature, AnEffectWithoutTheParametersGetsTheDefaults)
{
	EffectManifest bare;
	bare.parameters.push_back(ParameterSpec::floatParam(1, "amount", "Amount", 1, 0, 1));
	ManifestRig rig(bare);
	SceneSnapshot defaults;
	ASSERT_TRUE(captureScene(rig.effect().services().parameters(), 0, 24, defaults).ok());
	EXPECT_FALSE(defaults.previousCamera.has_value());
	EXPECT_EQ(defaults.camera.cameraToWorld, SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0));

	EXPECT_FALSE(sceneFrom(RenderSnapshot{}).has_value());
	RenderSnapshotBuilder broken;
	broken.setExtra(std::string(SceneExtension::kSnapshotKey), Bytes{1, 2, 3});
	EXPECT_FALSE(sceneFrom(broken.build()).has_value());
}
