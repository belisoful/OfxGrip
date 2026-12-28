// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The SceneKit engine's physics: a box falls under gravity, a frame reproduces its pose in any
// order, and a store replays the stored steps.
#include <ofxgrip/core/SceneEngine.hpp>

#import <SceneKit/SceneKit.h>

#include <gtest/gtest.h>

#include <cmath>

using namespace ofxgrip;

namespace {

ImageBuffer makeImage(int width, int height)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	return ImageBuffer(desc);
}

/*! A white box that falls from the top of the frame, and a static floor body. */
void addBox(void* sceneHandle, void*, const SceneRenderRequest&)
{
	SCNScene* scene = (__bridge SCNScene*)sceneHandle;
	SCNBox* geometry = [SCNBox boxWithWidth:0.2 height:0.2 length:0.2 chamferRadius:0];
	geometry.firstMaterial.lightingModelName = SCNLightingModelConstant;
	geometry.firstMaterial.diffuse.contents = NSColor.whiteColor;
	SCNNode* box = [SCNNode nodeWithGeometry:geometry];
	box.name = @"box";
	box.position = SCNVector3Make(0, 0.35, 0);
	box.physicsBody = [SCNPhysicsBody dynamicBody];
	[scene.rootNode addChildNode:box];
	SCNNode* floor = [SCNNode nodeWithGeometry:[SCNBox boxWithWidth:2 height:0.05 length:2 chamferRadius:0]];
	floor.name = @"floor";
	floor.position = SCNVector3Make(0, -0.45, 0);
	floor.physicsBody = [SCNPhysicsBody staticBody];
	floor.hidden = YES;
	[scene.rootNode addChildNode:floor];
}

SceneSnapshot defaultScene()
{
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0);
	return scene;
}

/*! The lowest row, counted from the bottom, that holds a white pixel; -1 for none. */
int lowestWhiteRow(const ImageBuffer& image)
{
	const RectI b = image.desc().bounds;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			if (readComponent(image.view().pixel(x, y), BitDepth::Float, 3) > 0.5f) {
				return y;
			}
		}
	}
	return -1;
}

bool samePixels(const ImageBuffer& a, const ImageBuffer& b)
{
	return a.bytes() == b.bytes();
}

}  // namespace

TEST(SceneKitPhysics, ABoxFallsAndAFrameRepeatsInAnyOrder)
{
	SceneKitPhysics physics;
	physics.enabled = true;
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine(addBox, physics);
	ImageBuffer start = makeImage(64, 64);
	SceneRenderRequest request{defaultScene(), {}, true, {}, start.view(), 0.0};
	const Error e = engine->render(request);
	if (e.code() == ErrorCode::MissingHostFeature) {
		GTEST_SKIP() << "No Metal device";
	}
	ASSERT_TRUE(e.ok()) << e.describe();
	const int top = lowestWhiteRow(start);
	ASSERT_GT(top, 32);

	ImageBuffer later = makeImage(64, 64);
	request.destination = later.view();
	request.time = 0.4;
	ASSERT_TRUE(engine->render(request).ok());
	EXPECT_LT(lowestWhiteRow(later), top - 4) << "the box falls";

	ImageBuffer other = makeImage(64, 64);
	request.destination = other.view();
	request.time = 0.2;
	ASSERT_TRUE(engine->render(request).ok());
	ImageBuffer again = makeImage(64, 64);
	request.destination = again.view();
	request.time = 0.4;
	ASSERT_TRUE(engine->render(request).ok());
	EXPECT_TRUE(samePixels(later, again));
}

TEST(SceneKitPhysics, AnInstalledStoreReplaysTheSteps)
{
	SceneKitPhysics physics;
	physics.enabled = true;
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine(addBox, physics);
	EXPECT_FALSE(makeSceneKitEngine()->installSimulationStore(*std::make_unique<MemorySimulationStore>()));
	MemorySimulationStore store;
	ASSERT_TRUE(engine->installSimulationStore(store));
	ImageBuffer simulated = makeImage(64, 64);
	const Error e = engine->render({defaultScene(), {}, true, {}, simulated.view(), 0.5});
	if (e.code() == ErrorCode::MissingHostFeature) {
		GTEST_SKIP() << "No Metal device";
	}
	ASSERT_TRUE(e.ok()) << e.describe();
	ASSERT_TRUE(store.transformsAt(0, {}).has_value());
	const std::optional<BodyTransforms> last = store.transformsAt(30, {});
	ASSERT_TRUE(last.has_value());
	ASSERT_EQ(last->count("box"), 1u);
	EXPECT_LT(last->at("box").columns[3].y, 0.3f);
	EXPECT_FALSE(store.transformsAt(31, {}).has_value());

	// A stored step replays: the frame is the simulated one.
	ImageBuffer replayed = makeImage(64, 64);
	ASSERT_TRUE(engine->render({defaultScene(), {}, true, {}, replayed.view(), 0.5}).ok());
	EXPECT_TRUE(samePixels(simulated, replayed));
}

TEST(SceneKitPhysics, AnotherSimulationDropsTheKeptSteps)
{
	double gravity = -10;
	SceneKitPhysics physics;
	physics.enabled = true;
	physics.sessionCache = true;
	const std::unique_ptr<SceneEngine> engine = makeSceneKitEngine([&gravity](void* scene, void* renderer, const SceneRenderRequest& request) {
		addBox(scene, renderer, request);
		((__bridge SCNScene*)scene).physicsWorld.gravity = SCNVector3Make(0, gravity, 0);
	}, physics);
	const auto rowAt = [&](const char* simulation) {
		ImageBuffer out = makeImage(64, 64);
		SceneRenderRequest request{defaultScene(), {}, true, {}, out.view(), 0.2};
		request.simulation = simulation;
		const Error error = engine->render(request);
		return error ? -2 : lowestWhiteRow(out);
	};
	const int heavy = rowAt("gravity 10");
	if (heavy == -2) {
		GTEST_SKIP() << "No Metal device";
	}
	gravity = 0;
	EXPECT_EQ(rowAt("gravity 10"), heavy) << "kept steps replay";
	EXPECT_GT(rowAt("no gravity"), heavy + 2);
}
