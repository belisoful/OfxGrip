// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SceneEngine.hpp>

#include <gtest/gtest.h>

#include <array>
#include <numbers>
#include <vector>

using namespace ofxgrip;

namespace {

ImageBuffer makeImage(int width, int height, BitDepth depth = BitDepth::Float, Components components = Components::RGBA)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = depth;
	desc.components = components;
	return ImageBuffer(desc);
}

void fill(ImageBuffer& image, const std::function<RGBA(int, int)>& color)
{
	const ImageView v = image.view();
	for (int y = 0; y < v.desc.bounds.y2; ++y) {
		for (int x = 0; x < v.desc.bounds.x2; ++x) {
			const RGBA c = color(x, y);
			std::uint8_t* p = v.pixel(x, y);
			const float values[4] = {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b), static_cast<float>(c.a)};
			for (std::size_t k = 0; k < componentCount(v.desc.components); ++k) {
				writeComponent(p, v.desc.depth, k, values[k]);
			}
		}
	}
}

RGBA at(const ImageBuffer& image, int x, int y)
{
	const ImageView v = image.view();
	const std::uint8_t* p = v.pixel(x, y);
	const auto c = [&](std::size_t k) { return static_cast<double>(readComponent(p, v.desc.depth, k)); };
	return {c(0), c(1), c(2), c(3)};
}

SceneSnapshot defaultScene()
{
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0);
	return scene;
}

int covered(const ImageBuffer& image, double threshold = 0.5)
{
	int n = 0;
	const RectI b = image.desc().bounds;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			n += at(image, x, y).a > threshold ? 1 : 0;
		}
	}
	return n;
}

}  // namespace

TEST(CpuSceneEngine, TheDefaultCameraReproducesTheSourceLayer)
{
	ImageBuffer source = makeImage(32, 16);
	fill(source, [](int x, int y) { return RGBA{x / 31.0, y / 15.0, 0.5, 1.0}; });
	ImageBuffer out = makeImage(32, 16);
	CpuSceneEngine engine;
	EXPECT_EQ(engine.name(), "CPU");
	SceneRenderRequest request{defaultScene(), source.view(), true, {}, out.view()};
	ASSERT_TRUE(engine.render(request).ok());
	for (int y = 0; y < 16; ++y) {
		for (int x = 0; x < 32; ++x) {
			const RGBA got = at(out, x, y);
			const RGBA want = at(source, x, y);
			ASSERT_NEAR(got.r, want.r, 1e-3) << x << "," << y;
			ASSERT_NEAR(got.g, want.g, 1e-3) << x << "," << y;
			ASSERT_NEAR(got.a, 1.0, 1e-3) << x << "," << y;
		}
	}
	request.drawsLayer = false;
	ASSERT_TRUE(engine.render(request).ok());
	EXPECT_EQ(covered(out, 0.0), 0);
}

TEST(CpuSceneEngine, ATurnedLayerShrinksAndTheCameraCanMissIt)
{
	ImageBuffer source = makeImage(16, 16);
	fill(source, [](int, int) { return RGBA{1, 1, 1, 1}; });
	ImageBuffer out = makeImage(32, 32);
	CpuSceneEngine engine;
	SceneSnapshot scene = defaultScene();
	scene.layerTransform = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, static_cast<float>(std::numbers::pi / 3)));
	ASSERT_TRUE(engine.render({scene, source.view(), true, {}, out.view()}).ok());
	const int turned = covered(out);
	EXPECT_GT(turned, 32 * 32 / 4);
	EXPECT_LT(turned, 32 * 32 * 3 / 4);
	scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, -3}, {0, 0, -10}, 0);
	ASSERT_TRUE(engine.render({scene, source.view(), true, {}, out.view()}).ok());
	EXPECT_EQ(covered(out, 0.0), 0);
	scene = defaultScene();
	scene.camera.farPlane = 1;
	ASSERT_TRUE(engine.render({scene, source.view(), true, {}, out.view()}).ok());
	EXPECT_EQ(covered(out, 0.0), 0);
}

TEST(CpuSceneEngine, ParticlesCompositeInDepthOrderAroundTheLayer)
{
	ImageBuffer source = makeImage(16, 16);
	fill(source, [](int x, int) { return x < 8 ? RGBA{0, 0, 1, 1} : RGBA{0, 0, 0, 0}; });
	ImageBuffer out = makeImage(16, 16);
	CpuSceneEngine engine;
	const ParticleSprite front{{-0.25f, 0, 0.5f}, 0.2f, 0, {1, 0, 0, 1}};
	const ParticleSprite behindOpaque{{-0.25f, 0, -0.5f}, 0.2f, 0, {0, 1, 0, 1}};
	const ParticleSprite behindClear{{0.25f, 0, -0.5f}, 0.2f, 0, {0, 1, 0, 1}};
	ASSERT_TRUE(engine.render({defaultScene(), source.view(), true, {behindOpaque, front, behindClear}, out.view()}).ok());
	// From a camera 50/24 away, the front sprite centers near pixel 2.7 and the rear ones near 4.8
	// and 11.2. The front one covers the left; the right one shows through the clear half.
	const RGBA left = at(out, 2, 8);
	EXPECT_NEAR(left.r, 1.0, 1e-6);
	EXPECT_NEAR(left.g, 0.0, 1e-6);
	const RGBA right = at(out, 11, 8);
	EXPECT_NEAR(right.g, 1.0, 1e-6);
	ASSERT_TRUE(engine.render({defaultScene(), source.view(), true, {behindOpaque}, out.view()}).ok());
	EXPECT_NEAR(at(out, 4, 8).b, 1.0, 1e-6);
	EXPECT_NEAR(at(out, 4, 8).g, 0.0, 1e-6);
}

TEST(CpuSceneEngine, ASpriteKeepsItsWorldSizeAndTurns)
{
	ImageBuffer out = makeImage(64, 64);
	CpuSceneEngine engine;
	// On the layer plane the frame is one unit tall, so a 0.5 sprite spans half its height.
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 0.5f, 0, {1, 1, 1, 1}}}, out.view()}).ok());
	EXPECT_EQ(covered(out), 32 * 32);
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 0.5f, static_cast<float>(std::numbers::pi / 4), {1, 1, 1, 1}}}, out.view()}).ok());
	EXPECT_NEAR(covered(out), 32 * 32, 32 * 2);
	EXPECT_GT(at(out, 32, 32 + 20).a, 0.5) << "a turned square reaches past the axis-aligned one";
	// A half-opaque sprite composites at half strength, and one behind the camera is clipped.
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 0.5f, 0, {1, 0, 0, 0.5f}}, {{0, 0, 3}, 1, 0, {1, 1, 1, 1}}}, out.view()}).ok());
	EXPECT_NEAR(at(out, 32, 32).r, 0.5, 1e-6);
	EXPECT_NEAR(at(out, 32, 32).a, 0.5, 1e-6);

	// Pixels twice as wide halve a sprite's width in pixels.
	ImageBuffer wide = makeImage(32, 64);
	ImageView view = wide.view();
	view.desc.pixelAspect = 2;
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 0.5f, 0, {1, 1, 1, 1}}}, view}).ok());
	EXPECT_EQ(covered(wide), 16 * 32);
}

TEST(CpuSceneEngine, AShapeFillsTheSquareOrTheCircleInsideIt)
{
	CpuSceneEngine engine;
	const auto drawn = [&](ParticleShape shape, float angle) {
		ImageBuffer out = makeImage(64, 64);
		EXPECT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 0.5f, angle, {1, 1, 1, 1}, shape}}, out.view()}).ok());
		return out;
	};
	const auto total = [](const ImageBuffer& image) {
		double sum = 0;
		for (int y = 0; y < 64; ++y) {
			for (int x = 0; x < 64; ++x) {
				sum += at(image, x, y).a;
			}
		}
		return sum;
	};
	// The square is 32 pixels wide, so the circle's radius is 16.
	const double circle = std::numbers::pi * 16 * 16;
	EXPECT_NEAR(total(drawn(ParticleShape::Square, 0)), 32 * 32, 1e-6);
	EXPECT_NEAR(total(drawn(ParticleShape::Disc, 0)), circle, circle * 0.01);
	EXPECT_NEAR(total(drawn(ParticleShape::Soft, 0)), circle / 3, circle * 0.01) << "the mean of (1 - r^2)^2 over a disc is a third";
	EXPECT_NEAR(total(drawn(ParticleShape::Disc, 0.7f)), circle, circle * 0.01) << "a turn changes nothing";

	const ImageBuffer disc = drawn(ParticleShape::Disc, 0);
	EXPECT_EQ(at(disc, 32, 32).a, 1);
	EXPECT_EQ(at(disc, 32, 46).a, 1);
	EXPECT_EQ(at(disc, 17, 17).a, 0) << "the corner of the square";
	const ImageBuffer soft = drawn(ParticleShape::Soft, 0);
	EXPECT_GT(at(soft, 32, 32).a, 0.98);
	EXPECT_NEAR(at(soft, 40, 32).a, 0.52, 0.05) << "half way out";
	EXPECT_LT(at(soft, 47, 32).a, 0.02);
	EXPECT_EQ(at(soft, 17, 17).a, 0);
}

TEST(CpuSceneEngine, WritesEveryLayoutAndRefusesABadFrame)
{
	ImageBuffer source = makeImage(8, 8);
	fill(source, [](int, int) { return RGBA{0.5, 0.25, 1, 0.5}; });
	CpuSceneEngine engine;
	ImageBuffer straight = makeImage(8, 8, BitDepth::UInt8);
	ImageView view = straight.view();
	view.desc.premultiplication = Premultiplication::Unpremultiplied;
	ASSERT_TRUE(engine.render({defaultScene(), source.view(), true, {}, view}).ok());
	EXPECT_NEAR(at(straight, 4, 4).r, 1.0, 1.0 / 255);
	EXPECT_NEAR(at(straight, 4, 4).a, 0.5, 1.0 / 255);
	ImageBuffer alpha = makeImage(8, 8, BitDepth::UInt16, Components::Alpha);
	ASSERT_TRUE(engine.render({defaultScene(), source.view(), true, {}, alpha.view()}).ok());
	EXPECT_NEAR(readComponent(alpha.view().pixel(4, 4), BitDepth::UInt16, 0), 0.5, 1e-3);
	ImageBuffer rgb = makeImage(8, 8, BitDepth::Half, Components::RGB);
	ASSERT_TRUE(engine.render({defaultScene(), source.view(), true, {}, rgb.view()}).ok());
	EXPECT_NEAR(readComponent(rgb.view().pixel(4, 4), BitDepth::Half, 1), 0.25, 1e-3) << "RGB holds the premultiplied color";

	EXPECT_FALSE(engine.render({defaultScene(), source.view(), true, {}, ImageView{}}).ok());
	SceneSnapshot blind = defaultScene();
	blind.camera.focalLength = 0;
	ImageBuffer out = makeImage(8, 8);
	fill(out, [](int, int) { return RGBA{1, 1, 1, 1}; });
	EXPECT_FALSE(engine.render({blind, source.view(), true, {}, out.view()}).ok());
	EXPECT_EQ(covered(out, 0.0), 0);
	MemorySimulationStore store;
	EXPECT_FALSE(engine.installSimulationStore(store));
}

TEST(CpuSceneEngine, AParticlePastEveryPixelStaysInTheFrame)
{
	ImageBuffer out = makeImage(16, 16);
	CpuSceneEngine engine;
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{1e30f, -1e30f, 0}, 0.5f, 0, {1, 1, 1, 1}}}, out.view()}).ok());
	EXPECT_EQ(covered(out, 0.0), 0);
	ASSERT_TRUE(engine.render({defaultScene(), {}, true, {{{0, 0, 0}, 1e10f, 0, {1, 1, 1, 1}}}, out.view()}).ok());
	EXPECT_EQ(covered(out), 16 * 16) << "a particle larger than an integer counts covers the frame";
}

TEST(CpuSceneEngine, SpritesComeFromAParticleSystemInTheWorld)
{
	ParticleSystem system;
	ParticleConfiguration c;
	c.birthRate = 0;
	c.lifeSpan = 10;
	c.size = 0.25f;
	c.sizeAtEnd = 0.0f;
	c.shape = ParticleShape::Soft;
	system.setConfiguration(c);
	ASSERT_TRUE(system.setParticles({.positions = {{1, 0, 0}}, .velocities = {{}}}).ok());
	system.advanceToStep(300);
	std::vector<ParticleSprite> sprites;
	appendSprites(system, Float4x4::translation({0, 2, 0}), sprites);
	ASSERT_EQ(sprites.size(), 1u);
	EXPECT_EQ(sprites[0].position, (Float3{1, 2, 0}));
	EXPECT_NEAR(sprites[0].size, 0.125, 1e-3);
	EXPECT_EQ(sprites[0].color, c.color);
	EXPECT_EQ(sprites[0].shape, ParticleShape::Soft);
}
