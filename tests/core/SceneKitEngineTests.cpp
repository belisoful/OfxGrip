// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The SceneKit engine against the reference engine on macOS. SceneKit rasterizes edges without
// the reference's four samples, so a comparison allows the pixels along an edge to differ.
#include <ofxgrip/core/SceneEngine.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cmath>

using namespace ofxgrip;

#if defined(__APPLE__)

namespace {

ImageBuffer makeImage(int width, int height, BitDepth depth = BitDepth::Float)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = depth;
	return ImageBuffer(desc);
}

void fillRamp(ImageBuffer& image, float alpha)
{
	const ImageView v = image.view();
	const RectI b = v.desc.bounds;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			auto* p = reinterpret_cast<float*>(v.pixel(x, y));
			p[0] = static_cast<float>(x) / static_cast<float>(b.width()) * alpha;
			p[1] = static_cast<float>(y) / static_cast<float>(b.height()) * alpha;
			p[2] = 0.5f * alpha;
			p[3] = alpha;
		}
	}
}

float channel(const ImageBuffer& image, int x, int y, std::size_t c)
{
	return readComponent(image.view().pixel(x, y), image.desc().depth, c);
}

/*! The pixels whose channels differ by more than `tolerance`. */
int differing(const ImageBuffer& a, const ImageBuffer& b, float tolerance)
{
	int n = 0;
	const RectI bounds = a.desc().bounds;
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				if (std::fabs(channel(a, x, y, c) - channel(b, x, y, c)) > tolerance) {
					++n;
					break;
				}
			}
		}
	}
	return n;
}

SceneSnapshot defaultScene()
{
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0);
	return scene;
}

/*! Whether the engine finds a Metal device: a CI virtual machine may have none. */
bool hasDevice(SceneEngine& engine)
{
	ImageBuffer probe = makeImage(1, 1);
	return engine.render({defaultScene(), {}, true, {}, probe.view()}).code() != ErrorCode::MissingHostFeature;
}

}  // namespace

TEST(SceneKitEngine, TheDefaultCameraReproducesTheSourceLayer)
{
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine();
	ASSERT_NE(engine, nullptr);
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	EXPECT_EQ(engine->name(), "SceneKit");
	for (float alpha : {1.0f, 0.5f}) {
		ImageBuffer source = makeImage(48, 27);
		fillRamp(source, alpha);
		ImageBuffer out = makeImage(48, 27);
		const Error e = engine->render({defaultScene(), source.view(), true, {}, out.view()});
		ASSERT_TRUE(e.ok()) << e.describe();
		EXPECT_EQ(differing(out, source, 2e-3f), 0) << "alpha " << alpha;
	}
}

TEST(SceneKitEngine, MatchesTheReferenceForATurnedLayerAndParticles)
{
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine();
	ASSERT_NE(engine, nullptr);
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	SceneSnapshot scene = defaultScene();
	scene.camera.cameraToWorld = SceneCamera::lookAt({0.4f, 0.3f, 2.2f}, {0, 0, 0}, 0.1f);
	scene.layerTransform = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, 0.35f));
	ImageBuffer source = makeImage(96, 54);
	fillRamp(source, 1.0f);
	std::vector<ParticleSprite> sprites;
	for (int i = 0; i < 12; ++i) {
		const float t = static_cast<float>(i) / 12.0f;
		sprites.push_back({{t * 1.4f - 0.7f, 0.25f * std::sin(t * 6.0f), i % 2 == 0 ? 0.4f : -0.4f}, 0.15f, t, {t, 1 - t, 0.5f, 1}});
	}
	CpuSceneEngine reference;
	ImageBuffer want = makeImage(120, 80);
	ImageBuffer got = makeImage(120, 80);
	ASSERT_TRUE(reference.render({scene, source.view(), true, sprites, want.view()}).ok());
	const Error e = engine->render({scene, source.view(), true, sprites, got.view()});
	ASSERT_TRUE(e.ok()) << e.describe();
	int drawn = 0;
	for (int y = 0; y < 80; ++y) {
		for (int x = 0; x < 120; ++x) {
			drawn += channel(got, x, y, 3) > 0.5f ? 1 : 0;
		}
	}
	EXPECT_GT(drawn, 120 * 80 / 3);
	// Edges along the layer and the sprites, and the plane's texture filter, differ slightly.
	EXPECT_LE(differing(want, got, 0.02f), 120 * 80 / 25);
	EXPECT_LE(differing(want, got, 0.5f), 120 * 80 / 200);
}

TEST(SceneKitEngine, ShapesMatchTheReference)
{
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine();
	ASSERT_NE(engine, nullptr);
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	// Three shapes side by side, and a disc over a soft one that is over a square, half opaque.
	std::vector<ParticleSprite> sprites;
	const std::array shapes{ParticleShape::Square, ParticleShape::Disc, ParticleShape::Soft};
	for (std::size_t i = 0; i < shapes.size(); ++i) {
		const float step = static_cast<float>(i);
		sprites.push_back({{step * 0.45f - 0.45f, 0.2f, 0}, 0.35f, 0.4f * step, {1, 0.5f, 0.25f, 1}, shapes[i]});
		sprites.push_back({{step * 0.08f, -0.25f, 0.1f * step}, 0.3f, 0, {step / 2, 1 - step / 2, 0.5f, 0.5f}, shapes[2 - i]});
	}
	CpuSceneEngine reference;
	ImageBuffer want = makeImage(160, 100);
	ImageBuffer got = makeImage(160, 100);
	ASSERT_TRUE(reference.render({defaultScene(), {}, false, sprites, want.view()}).ok());
	const Error e = engine->render({defaultScene(), {}, false, sprites, got.view()});
	ASSERT_TRUE(e.ok()) << e.describe();
	EXPECT_GT(channel(want, 125, 70, 3), 0.9f) << "the center of the soft sprite";
	// The edges of the square and the disc smooth in other steps.
	EXPECT_LE(differing(want, got, 0.03f), 160 * 100 / 25);
	EXPECT_LE(differing(want, got, 0.5f), 160 * 100 / 200);
}

TEST(SceneKitEngine, AHalfOpaqueParticleCompositesLikeTheReference)
{
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine();
	ASSERT_NE(engine, nullptr);
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	for (const ParticleShape shape : {ParticleShape::Square, ParticleShape::Disc}) {
		const std::vector<ParticleSprite> sprites{{{0, 0, 0}, 0.6f, 0, {1, 0.5f, 0.25f, 0.5f}, shape}, {{0, 0, 0.1f}, 0.3f, 0, {0, 1, 0, 0.25f}, shape}};
		CpuSceneEngine reference;
		ImageBuffer want = makeImage(32, 32);
		ImageBuffer got = makeImage(32, 32);
		ASSERT_TRUE(reference.render({defaultScene(), {}, false, sprites, want.view()}).ok());
		ASSERT_TRUE(engine->render({defaultScene(), {}, false, sprites, got.view()}).ok());
		for (std::size_t c = 0; c < 4; ++c) {
			EXPECT_NEAR(channel(got, 16, 16, c), channel(want, 16, 16, c), 5e-3f) << "channel " << c << " of shape " << static_cast<int>(shape);
		}
	}
}

TEST(SceneKitEngine, TheContentHookReceivesTheSceneAndTheCamera)
{
	int calls = 0;
	std::unique_ptr<SceneEngine> engine = makeSceneKitEngine([&](void* scene, void* camera, const SceneRenderRequest& request) {
		EXPECT_NE(scene, nullptr);
		EXPECT_NE(camera, nullptr);
		EXPECT_TRUE(request.destination.valid());
		calls += 1;
	});
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	calls = 0;
	ImageBuffer out = makeImage(16, 9);
	ASSERT_TRUE(engine->render({defaultScene(), {}, true, {}, out.view()}).ok());
	EXPECT_EQ(calls, 1);
	SceneSnapshot blind = defaultScene();
	blind.camera.focalLength = 0;
	EXPECT_EQ(engine->render({blind, {}, true, {}, out.view()}).code(), ErrorCode::Value);
	EXPECT_EQ(calls, 1);
}
TEST(SceneKitEngine, AFrameWiderThanATextureGivesAnError)
{
	const std::unique_ptr<SceneEngine> engine = makeSceneKitEngine();
	if (!hasDevice(*engine)) {
		GTEST_SKIP() << "No Metal device";
	}
	const ImageBuffer wide = makeImage(17000, 1);
	const ImageBuffer small = makeImage(16, 9);
	EXPECT_EQ(engine->render({defaultScene(), {}, true, {}, wide.view()}).code(), ErrorCode::Unsupported);
	EXPECT_EQ(engine->render({defaultScene(), wide.view(), true, {}, small.view()}).code(), ErrorCode::Unsupported);
}

#else

TEST(SceneKitEngine, IsAbsentOffTheMac)
{
	EXPECT_EQ(makeSceneKitEngine(), nullptr);
}

#endif
