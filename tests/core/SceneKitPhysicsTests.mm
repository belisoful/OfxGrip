// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The SceneKit engine's physics: a box falls under gravity, a frame reproduces its pose in any
// order, and a store replays the stored steps.
#include <ofxgrip/core/SceneEngine.hpp>

#import <SceneKit/SceneKit.h>

#include <gtest/gtest.h>

#include <cmath>
#include <utility>
#include <vector>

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

/*! The number of rows that hold a white pixel. */
int whiteRows(const ImageBuffer& image)
{
	const RectI b = image.desc().bounds;
	int rows = 0;
	for (int y = b.y1; y < b.y2; ++y) {
		bool white = false;
		for (int x = b.x1; x < b.x2; ++x) {
			white = white || readComponent(image.view().pixel(x, y), BitDepth::Float, 3) > 0.5f;
		}
		rows += white ? 1 : 0;
	}
	return rows;
}

bool samePixels(const ImageBuffer& a, const ImageBuffer& b)
{
	return a.bytes() == b.bytes();
}

/*! A falling white box at `x`; an empty name leaves the node without one. */
void addFallingBox(void* sceneHandle, double x, const char* name)
{
	SCNScene* scene = (__bridge SCNScene*)sceneHandle;
	SCNBox* geometry = [SCNBox boxWithWidth:0.2 height:0.2 length:0.2 chamferRadius:0];
	geometry.firstMaterial.lightingModelName = SCNLightingModelConstant;
	geometry.firstMaterial.diffuse.contents = NSColor.whiteColor;
	SCNNode* box = [SCNNode nodeWithGeometry:geometry];
	box.name = *name == 0 ? nil : @(name);
	box.position = SCNVector3Make(x, 0.35, 0);
	box.physicsBody = [SCNPhysicsBody dynamicBody];
	[scene.rootNode addChildNode:box];
}

/*! Renders 0.2 s twice with a session cache. Empty without a Metal device. */
std::vector<ImageBuffer> renderedTwice(SceneKitContent content)
{
	SceneKitPhysics physics;
	physics.enabled = true;
	physics.sessionCache = true;
	const std::unique_ptr<SceneEngine> engine = makeSceneKitEngine(std::move(content), physics);
	std::vector<ImageBuffer> out;
	for (int i = 0; i < 2; ++i) {
		out.push_back(makeImage(64, 64));
		const Error e = engine->render({defaultScene(), {}, true, {}, out.back().view(), 0.2});
		if (e.code() == ErrorCode::MissingHostFeature) {
			return {};
		}
		EXPECT_TRUE(e.ok()) << e.describe();
	}
	return out;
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

TEST(SceneKitPhysics, AFrameStatesWhereItsSimulationStarts)
{
	SceneKitPhysics physics;
	physics.enabled = true;
	physics.sessionCache = true;
	const std::unique_ptr<SceneEngine> engine = makeSceneKitEngine(addBox, physics);
	const auto rowAt = [&](double time, std::optional<double> start) {
		ImageBuffer out = makeImage(256, 256);
		SceneRenderRequest request{defaultScene(), {}, true, {}, out.view(), time};
		request.simulationStart = start;
		const Error error = engine->render(request);
		return error ? -2 : lowestWhiteRow(out);
	};
	const int fallen = rowAt(0.2, std::nullopt);
	if (fallen == -2) {
		GTEST_SKIP() << "No Metal device";
	}
	EXPECT_EQ(rowAt(36000.2, 36000.0), fallen) << "a clip ten hours in takes as many steps as one at zero";
	EXPECT_GT(rowAt(36000.2, 36000.2), fallen + 2) << "the steps of the other start do not show";
	// SceneKit loses a step after a baseline of zero, and takes one too many at any other.
	for (const int steps : {0, 1, 3, 12}) {
		const double after = steps / 60.0;
		const int row = rowAt(after, 0.0);
		for (const double start : {-4.0, 0.7, 1000.3, 35999.8}) {
			EXPECT_EQ(rowAt(start + after, start), row) << steps << " steps from " << start;
		}
	}
}

TEST(SceneKitPhysics, ABodyFallsExactlyTheStepsSinceTheStart)
{
	SceneKitPhysics physics;
	physics.enabled = true;
	const auto fallFreely = [](void* sceneHandle, void* context, const SceneRenderRequest& request) {
		addBox(sceneHandle, context, request);
		SCNScene* scene = (__bridge SCNScene*)sceneHandle;
		SCNPhysicsBody* body = [scene.rootNode childNodeWithName:@"box" recursively:YES].physicsBody;
		body.damping = 0;
		body.allowsResting = NO;
	};
	const std::unique_ptr<SceneEngine> engine = makeSceneKitEngine(fallFreely, physics);
	MemorySimulationStore store;
	ASSERT_TRUE(engine->installSimulationStore(store));
	// The same renderer simulates every start, as it does for a host that jumps through a project.
	for (const double start : {0.0, 0.7, -4.0, 1000.3, 36000.0}) {
		store.invalidate();
		ImageBuffer out = makeImage(32, 32);
		SceneRenderRequest request{defaultScene(), {}, true, {}, out.view(), start + 10 / 60.0};
		request.simulation = "fall";
		request.simulationStart = start;
		const Error e = engine->render(request);
		if (e.code() == ErrorCode::MissingHostFeature) {
			GTEST_SKIP() << "No Metal device";
		}
		ASSERT_TRUE(e.ok()) << e.describe();
		for (const long n : {0L, 1L, 2L, 10L}) {
			const std::optional<BodyTransforms> bodies = store.transformsAt(n);
			ASSERT_TRUE(bodies.has_value()) << "step " << n << " from " << start;
			const double fallen = 9.8 / 3600.0 * static_cast<double>(n * (n + 1)) / 2;
			EXPECT_NEAR(bodies->at("box").columns[3].y, 0.35 - fallen, 2e-5) << "step " << n << " from " << start;
		}
	}
}

TEST(SceneKitPhysics, BodiesWithoutANameOfTheirOwnRepeat)
{
	for (const char* name : {"", "box"}) {
		SCOPED_TRACE(name);
		const std::vector<ImageBuffer> frames = renderedTwice([name](void* scene, void*, const SceneRenderRequest&) {
			addFallingBox(scene, -0.25, "box");
			addFallingBox(scene, 0.25, name);
		});
		if (frames.empty()) {
			GTEST_SKIP() << "No Metal device";
		}
		ASSERT_GE(lowestWhiteRow(frames[0]), 0);
		EXPECT_TRUE(samePixels(frames[0], frames[1]));
	}
}

TEST(SceneKitPhysics, ABodyThatEmitsParticlesLeavesTheSameTrail)
{
	const std::vector<ImageBuffer> frames = renderedTwice([](void* sceneHandle, void* camera, const SceneRenderRequest& request) {
		addBox(sceneHandle, camera, request);
		SCNParticleSystem* system = [SCNParticleSystem particleSystem];
		system.birthRate = 1000;
		system.particleLifeSpan = 100;
		system.particleVelocity = 0;
		system.particleSize = 0.2;
		system.affectedByGravity = NO;
		SCNNode* box = [((__bridge SCNScene*)sceneHandle).rootNode childNodeWithName:@"box" recursively:NO];
		box.geometry = nil;
		box.physicsBody.physicsShape = [SCNPhysicsShape shapeWithGeometry:[SCNBox boxWithWidth:0.2 height:0.2 length:0.2 chamferRadius:0] options:nil];
		[box addParticleSystem:system];
	});
	if (frames.empty()) {
		GTEST_SKIP() << "No Metal device";
	}
	const int length = whiteRows(frames[0]);
	ASSERT_GT(length, 14) << "the trail spans the fall";
	EXPECT_NEAR(whiteRows(frames[1]), length, 1);
}

TEST(SceneKitPhysics, StepsThatLackABodyAreSimulatedAgain)
{
	bool second = false;
	const std::vector<ImageBuffer> alone = renderedTwice([](void* scene, void*, const SceneRenderRequest&) {
		addFallingBox(scene, 0.25, "late");
	});
	const std::vector<ImageBuffer> frames = renderedTwice([&second](void* scene, void*, const SceneRenderRequest&) {
		addFallingBox(scene, 0.25, second ? "late" : "early");
		second = true;
	});
	if (frames.empty()) {
		GTEST_SKIP() << "No Metal device";
	}
	EXPECT_TRUE(samePixels(frames[1], alone[0]));
}
