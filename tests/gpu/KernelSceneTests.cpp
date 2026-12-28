// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The scene kernel against the reference engine: the CPU backend on every platform, Metal on
// macOS, Vulkan and OpenCL where a device opens, and CUDA where an NVIDIA device opens. A sample
// that lands exactly on a sprite's edge can fall either way under a different rounding, so a
// comparison allows a few pixels to differ.
#include <ofxgrip/gpu/CpuKernelBackend.hpp>
#include <ofxgrip/gpu/CudaDriver.hpp>
#include <ofxgrip/gpu/CudaKernelBackend.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>
#include <ofxgrip/gpu/KernelScene.hpp>

#include "CudaDeviceContext.hpp"

#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLKernelBackend.hpp>
#endif

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_VULKAN)
#include <ofxgrip/gpu/VulkanBackend.hpp>
#include <ofxgrip/gpu/VulkanKernelBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <numbers>

using namespace ofxgrip;

namespace {

ImageBuffer makeImage(const RectI& bounds, BitDepth depth = BitDepth::Float, Components components = Components::RGBA)
{
	ImageDesc desc;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.depth = depth;
	desc.components = components;
	return ImageBuffer(desc);
}

float component(const ImageBuffer& image, int x, int y, std::size_t c)
{
	return readComponent(image.view().pixel(x, y), image.desc().depth, c);
}

/*! A deterministic generator, so every platform draws the same scene. */
struct Lcg {
	std::uint32_t state{12345u};
	float next()
	{
		state = state * 1664525u + 1013904223u;
		return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
	}
};

SceneSnapshot turnedScene()
{
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({0.4f, 0.3f, 2.2f}, {0, 0, 0}, 0.1f);
	scene.layerTransform = Float4x4::rotation(Quat::fromAxisAngle({0, 1, 0}, 0.35f));
	return scene;
}

/*! Sprites of every shape in turn. */
std::vector<ParticleSprite> randomSprites(int count, float size)
{
	Lcg lcg;
	std::vector<ParticleSprite> out;
	for (int i = 0; i < count; ++i) {
		ParticleSprite s;
		s.position = {lcg.next() * 1.6f - 0.8f, lcg.next() * 1.0f - 0.5f, lcg.next() * 1.2f - 0.6f};
		s.size = size * (0.5f + lcg.next());
		s.angle = lcg.next() * static_cast<float>(std::numbers::pi);
		s.color = {lcg.next(), lcg.next(), lcg.next(), 0.3f + 0.7f * lcg.next()};
		s.shape = static_cast<ParticleShape>(i % 3);
		out.push_back(s);
	}
	return out;
}

ImageBuffer gradientSource(const RectI& bounds)
{
	ImageBuffer source = makeImage(bounds);
	const ImageView v = source.view();
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			auto* p = reinterpret_cast<float*>(v.pixel(x, y));
			const float a = (x + y) % 7 == 0 ? 0.25f : 1.0f;
			p[0] = static_cast<float>(x - bounds.x1) / static_cast<float>(bounds.width()) * a;
			p[1] = static_cast<float>(y - bounds.y1) / static_cast<float>(bounds.height()) * a;
			p[2] = 0.5f * a;
			p[3] = a;
		}
	}
	return source;
}

/*! The pixels whose channels differ by more than `tolerance`. */
int differing(const ImageBuffer& a, const ImageBuffer& b, float tolerance)
{
	int n = 0;
	const RectI bounds = a.desc().bounds;
	const std::size_t channels = componentCount(a.desc().components);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < channels; ++c) {
				if (std::fabs(component(a, x, y, c) - component(b, x, y, c)) > tolerance) {
					++n;
					break;
				}
			}
		}
	}
	return n;
}

int pixelCount(const ImageBuffer& image)
{
	return image.desc().bounds.width() * image.desc().bounds.height();
}

/*! The pixels with any coverage, so a comparison is known to cover drawn pixels. */
int drawn(const ImageBuffer& image)
{
	int n = 0;
	const RectI bounds = image.desc().bounds;
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			n += component(image, x, y, 3) > 0 ? 1 : 0;
		}
	}
	return n;
}

}  // namespace

TEST(KernelScene, TheSceneKernelHasABuildPerBackend)
{
	EXPECT_TRUE(hasSceneKernelBuild(GpuApi::None));
	EXPECT_TRUE(hasSceneKernelBuild(GpuApi::Metal));
	EXPECT_TRUE(hasSceneKernelBuild(GpuApi::Vulkan));
	EXPECT_TRUE(hasSceneKernelBuild(GpuApi::Cuda));
	EXPECT_TRUE(hasSceneKernelBuild(GpuApi::OpenCL));
	KernelSceneEngine engine;
	EXPECT_EQ(engine.name(), "Kernel");
}

TEST(KernelScene, TheCpuKernelMatchesTheReferenceEngine)
{
	const RectI bounds{-10, 5, 70, 50};
	ImageBuffer source = gradientSource({0, 0, 96, 54});
	const std::vector<ParticleSprite> sprites = randomSprites(300, 0.08f);
	CpuSceneEngine reference;
	KernelSceneEngine kernel;
	for (double aspect : {1.0, 2.0}) {
		for (Premultiplication sourceForm : {Premultiplication::Premultiplied, Premultiplication::Unpremultiplied}) {
			ImageView sourceView = source.view();
			sourceView.desc.premultiplication = sourceForm;
			ImageBuffer want = makeImage(bounds);
			ImageBuffer got = makeImage(bounds);
			ImageView wantView = want.view();
			ImageView gotView = got.view();
			wantView.desc.pixelAspect = aspect;
			gotView.desc.pixelAspect = aspect;
			ASSERT_TRUE(reference.render({turnedScene(), sourceView, true, sprites, wantView}).ok());
			const Error e = kernel.render({turnedScene(), sourceView, true, sprites, gotView});
			ASSERT_TRUE(e.ok()) << e.describe();
			EXPECT_GT(drawn(want), pixelCount(want) / 3);
			EXPECT_LE(differing(want, got, 1e-4f), pixelCount(want) / 200) << "aspect " << aspect;
		}
	}
}

TEST(KernelScene, TheCpuKernelWritesEveryLayoutLikeTheReference)
{
	ImageBuffer source = makeImage({0, 0, 8, 8});
	for (int y = 0; y < 8; ++y) {
		for (int x = 0; x < 8; ++x) {
			auto* p = reinterpret_cast<float*>(source.view().pixel(x, y));
			p[0] = 0.5f;
			p[1] = 0.25f;
			p[2] = 1.0f;
			p[3] = 0.5f;
		}
	}
	SceneSnapshot scene;
	scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0);
	CpuSceneEngine reference;
	KernelSceneEngine kernel;
	struct Layout {
		BitDepth depth;
		Components components;
		Premultiplication form;
	};
	for (const Layout& layout : {Layout{BitDepth::UInt8, Components::RGBA, Premultiplication::Unpremultiplied},
	                             Layout{BitDepth::UInt16, Components::Alpha, Premultiplication::Premultiplied},
	                             Layout{BitDepth::Half, Components::RGBA, Premultiplication::Premultiplied}}) {
		ImageBuffer want = makeImage({0, 0, 8, 8}, layout.depth, layout.components);
		ImageBuffer got = makeImage({0, 0, 8, 8}, layout.depth, layout.components);
		ImageView wantView = want.view();
		ImageView gotView = got.view();
		wantView.desc.premultiplication = layout.form;
		gotView.desc.premultiplication = layout.form;
		ASSERT_TRUE(reference.render({scene, source.view(), true, {}, wantView}).ok());
		ASSERT_TRUE(kernel.render({scene, source.view(), true, {}, gotView}).ok());
		EXPECT_EQ(differing(want, got, 2e-3f), 0) << toString(layout.depth);
	}
	// An alpha-only source reads as gray.
	ImageBuffer matte = makeImage({0, 0, 8, 8}, BitDepth::Float, Components::Alpha);
	for (int y = 0; y < 8; ++y) {
		for (int x = 0; x < 8; ++x) {
			*reinterpret_cast<float*>(matte.view().pixel(x, y)) = static_cast<float>(x) / 7.0f;
		}
	}
	ImageBuffer want = makeImage({0, 0, 8, 8});
	ImageBuffer got = makeImage({0, 0, 8, 8});
	ASSERT_TRUE(reference.render({scene, matte.view(), true, {}, want.view()}).ok());
	ASSERT_TRUE(kernel.render({scene, matte.view(), true, {}, got.view()}).ok());
	EXPECT_EQ(differing(want, got, 1e-4f), 0);
}

TEST(KernelScene, EachShapeMatchesTheReferenceAlone)
{
	const RectI bounds{0, 0, 96, 64};
	CpuSceneEngine reference;
	KernelSceneEngine kernel;
	std::vector<ImageBuffer> frames;
	for (const ParticleShape shape : {ParticleShape::Square, ParticleShape::Disc, ParticleShape::Soft}) {
		std::vector<ParticleSprite> sprites = randomSprites(12, 0.3f);
		for (ParticleSprite& sprite : sprites) {
			sprite.shape = shape;
		}
		ImageBuffer want = makeImage(bounds);
		ImageBuffer got = makeImage(bounds);
		// Pixels twice as wide as they are high squeeze a circle too.
		ImageView wantView = want.view();
		ImageView gotView = got.view();
		wantView.desc.pixelAspect = 2;
		gotView.desc.pixelAspect = 2;
		ASSERT_TRUE(reference.render({turnedScene(), {}, false, sprites, wantView}).ok());
		ASSERT_TRUE(kernel.render({turnedScene(), {}, false, sprites, gotView}).ok());
		EXPECT_GT(drawn(want), pixelCount(want) / 20);
		EXPECT_LE(differing(want, got, 1e-4f), pixelCount(want) / 200) << static_cast<int>(shape);
		for (const ImageBuffer& other : frames) {
			EXPECT_GT(differing(other, got, 0.05f), pixelCount(want) / 100);
		}
		frames.push_back(std::move(got));
	}
}

TEST(KernelScene, ManySpritesFillSeveralColumnsOfTheSpriteTexture)
{
	const RectI bounds{0, 0, 32, 24};
	const std::vector<ParticleSprite> sprites = randomSprites(kSceneSpriteRows + 900, 0.02f);
	CpuSceneEngine reference;
	KernelSceneEngine kernel;
	ImageBuffer want = makeImage(bounds);
	ImageBuffer got = makeImage(bounds);
	ASSERT_TRUE(reference.render({turnedScene(), {}, false, sprites, want.view()}).ok());
	ASSERT_TRUE(kernel.render({turnedScene(), {}, false, sprites, got.view()}).ok());
	EXPECT_GT(drawn(want), pixelCount(want) / 2);
	EXPECT_LE(differing(want, got, 1e-4f), pixelCount(want) / 100);
	// The last sprite, in the second column, draws: dropping it changes the frame.
	std::vector<ParticleSprite> fewer = sprites;
	fewer.back().size = 0.5f;
	fewer.back().position = {0, 0, 0.5f};
	fewer.back().color = {1, 0, 1, 1};
	ASSERT_TRUE(kernel.render({turnedScene(), {}, false, fewer, got.view()}).ok());
	EXPECT_GT(differing(want, got, 0.1f), pixelCount(want) / 10);
}

TEST(KernelScene, RefusesAMissingBuildAndABlindCamera)
{
	ImageBuffer out = makeImage({0, 0, 8, 8});
	KernelSceneRequest request;
	request.scene.camera.cameraToWorld = SceneCamera::lookAt({0, 0, 2}, {0, 0, 0}, 0);
	request.destination.connected = true;
	request.destination.cpu = out.view();
	request.accelerator = GpuApi::D3D12;
	EXPECT_EQ(renderSceneKernel(request).code(), ErrorCode::MissingHostFeature);
	request.accelerator = GpuApi::None;
	ASSERT_TRUE(renderSceneKernel(request).ok());
	request.scene.camera.focalLength = 0;
	EXPECT_EQ(renderSceneKernel(request).code(), ErrorCode::Value);
	KernelSceneEngine engine;
	EXPECT_FALSE(engine.render({request.scene, {}, true, {}, out.view()}).ok());
	EXPECT_FALSE(engine.render({request.scene, {}, true, {}, ImageView{}}).ok());
}

// Runs on a real device. It skips on a machine without an NVIDIA driver, and on a driver older
// than the toolkit that built the scene kernel's PTX.
TEST(KernelScene, CudaMatchesTheCpuKernelOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	const KernelImplementation* implementation = sceneKernelImplementation(GpuApi::Cuda);
	ASSERT_NE(implementation, nullptr);
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend::registerWithEngine();
	auto& backend = *static_cast<CudaKernelBackend*>(KernelEngine::shared().backend(GpuApi::Cuda));
	if (!backend.accepts(*implementation)) {
		GTEST_SKIP() << "The driver (CUDA " << driver->version() << ") is older than the toolkit that built the PTX (CUDA " << cudaToolkitVersionOf(implementation->source) << ")";
	}
	const RectI bounds{0, 0, 120, 80};
	ImageBuffer source = gradientSource({0, 0, 96, 54});
	const std::vector<ParticleSprite> sprites = randomSprites(300, 0.08f);
	ImageBuffer want = makeImage(bounds);
	KernelSceneEngine cpu;
	ASSERT_TRUE(cpu.render({turnedScene(), source.view(), true, sprites, want.view()}).ok());

	std::vector<cuda::CudaDevicePointer> allocations;
	// ImageBuffer rows are 16-byte multiples, so a float RGBA buffer has no row padding.
	auto upload = [&](const ImageBuffer& buffer) {
		cuda::CudaDevicePointer pointer = 0;
		EXPECT_EQ(driver->memAlloc(&pointer, buffer.bytes().size()), cuda::kCudaSuccess);
		EXPECT_EQ(driver->memcpyHtoD(pointer, buffer.bytes().data(), buffer.bytes().size()), cuda::kCudaSuccess);
		allocations.push_back(pointer);
		KernelImage k;
		k.connected = true;
		k.gpu.api = GpuApi::Cuda;
		k.gpu.handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
		k.gpu.desc = buffer.desc();
		k.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return k;
	};
	ImageBuffer got = makeImage(bounds);
	KernelSceneRequest request;
	request.scene = turnedScene();
	request.source = upload(source);
	request.particles = sprites;
	request.destination = upload(got);
	const Error e = renderSceneKernel(request);
	ASSERT_TRUE(e.ok()) << e.describe();
	ASSERT_EQ(driver->streamSynchronize(nullptr), cuda::kCudaSuccess);
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryDevice;
	copy.sourceDevice = allocations.back();
	copy.sourcePitch = got.rowBytes();
	copy.destinationType = cuda::kCudaMemoryHost;
	copy.destinationHost = got.bytes().data();
	copy.destinationPitch = got.rowBytes();
	copy.widthBytes = got.rowBytes();
	copy.height = static_cast<std::size_t>(bounds.height());
	ASSERT_EQ(driver->memcpy2D(&copy), cuda::kCudaSuccess);
	for (cuda::CudaDevicePointer pointer : allocations) {
		driver->memFree(pointer);
	}
	EXPECT_GT(drawn(want), pixelCount(want) / 2);
	EXPECT_LE(differing(want, got, 1e-3f), pixelCount(want) / 200);
	KernelEngine::shared().releaseDeviceState();
}

#if defined(OFXGRIP_HAS_METAL)
TEST(KernelScene, MetalMatchesTheCpuKernel)
{
	std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	const RectI bounds{0, 0, 120, 80};
	ImageBuffer source = gradientSource({0, 0, 96, 54});
	const std::vector<ParticleSprite> sprites = randomSprites(300, 0.08f);
	auto upload = [&](ImageBuffer& buffer) {
		metal::MetalBuffer b = context->newBuffer(buffer.bytes().size(), buffer.bytes().data());
		KernelImage k;
		k.connected = true;
		k.gpu.api = GpuApi::Metal;
		k.gpu.queue = context->queue();
		k.gpu.handle = b.handle();
		k.gpu.desc = buffer.desc();
		k.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return std::make_pair(k, b);
	};
	ImageBuffer want = makeImage(bounds);
	KernelSceneEngine cpu;
	ASSERT_TRUE(cpu.render({turnedScene(), source.view(), true, sprites, want.view()}).ok());

	ImageBuffer got = makeImage(bounds);
	auto [outImage, outBuffer] = upload(got);
	auto [sourceImage, sourceBuffer] = upload(source);
	KernelSceneRequest request;
	request.scene = turnedScene();
	request.source = sourceImage;
	request.particles = sprites;
	request.destination = outImage;
	const Error e = renderSceneKernel(request);
	ASSERT_TRUE(e.ok()) << e.describe();
	ASSERT_TRUE(context->waitIdle().ok());
	std::memcpy(got.bytes().data(), outBuffer.contents(), got.bytes().size());
	EXPECT_GT(drawn(want), pixelCount(want) / 2);
	EXPECT_LE(differing(want, got, 1e-3f), pixelCount(want) / 200);
}
#endif

#if defined(OFXGRIP_HAS_OPENCL)
TEST(KernelScene, OpenCLMatchesTheCpuKernel)
{
	const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	OpenCLKernelBackend::registerWithEngine();
	const auto upload = [&](const ImageBuffer& buffer, Premultiplication form) {
		opencl::OpenCLBuffer memory = context->newBuffer(buffer.bytes().size(), buffer.bytes().data());
		KernelImage k;
		k.connected = true;
		k.gpu.api = GpuApi::OpenCL;
		k.gpu.queue = context->queue();
		k.gpu.handle = memory.handle();
		k.gpu.desc = buffer.desc();
		k.gpu.desc.premultiplication = form;
		k.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return std::pair{k, std::move(memory)};
	};
	struct Case {
		Components source;
		Components output;
		Premultiplication form;
		RectI bounds;
		int sprites;
	};
	// The last case fills a second column of the sprites texture.
	for (const Case& layout : {Case{Components::RGBA, Components::RGBA, Premultiplication::Premultiplied, {-10, 5, 70, 45}, 200},
	                           Case{Components::RGBA, Components::RGBA, Premultiplication::Unpremultiplied, {-10, 5, 70, 45}, 200},
	                           Case{Components::Alpha, Components::RGBA, Premultiplication::Premultiplied, {-10, 5, 70, 45}, 200},
	                           Case{Components::RGBA, Components::Alpha, Premultiplication::Premultiplied, {-10, 5, 70, 45}, 200},
	                           Case{Components::RGBA, Components::RGBA, Premultiplication::Premultiplied, {0, 0, 24, 16}, kSceneSpriteRows + 100}}) {
		const RectI& bounds = layout.bounds;
		const std::vector<ParticleSprite> sprites = randomSprites(layout.sprites, layout.sprites > 1000 ? 0.02f : 0.08f);
		ImageBuffer source = gradientSource({0, 0, 96, 54});
		if (layout.source == Components::Alpha) {
			ImageBuffer matte = makeImage(source.desc().bounds, BitDepth::Float, Components::Alpha);
			for (int y = 0; y < 54; ++y) {
				for (int x = 0; x < 96; ++x) {
					writeComponent(matte.view().pixel(x, y), BitDepth::Float, 0, component(source, x, y, 0));
				}
			}
			source = std::move(matte);
		}
		ImageBuffer want = makeImage(bounds, BitDepth::Float, layout.output);
		ImageBuffer got = makeImage(bounds, BitDepth::Float, layout.output);
		ImageView sourceView = source.view();
		ImageView wantView = want.view();
		sourceView.desc.premultiplication = layout.form;
		wantView.desc.premultiplication = layout.form;
		KernelSceneEngine cpu;
		ASSERT_TRUE(cpu.render({turnedScene(), sourceView, true, sprites, wantView}).ok());

		auto [sourceImage, sourceMemory] = upload(source, layout.form);
		auto [outImage, outMemory] = upload(got, layout.form);
		KernelSceneRequest request;
		request.scene = turnedScene();
		request.source = sourceImage;
		request.particles = sprites;
		request.destination = outImage;
		const Error e = renderSceneKernel(request);
		ASSERT_TRUE(e.ok()) << e.describe();
		ASSERT_TRUE(context->read(outMemory.handle(), 0, got.bytes().size(), got.bytes().data()).ok());
		EXPECT_LE(differing(want, got, 1e-3f), pixelCount(want) / 200) << toString(layout.source) << " to " << toString(layout.output) << (layout.form == Premultiplication::Premultiplied ? "" : ", straight");
	}
}
#endif

#if defined(OFXGRIP_HAS_VULKAN)
TEST(KernelScene, VulkanMatchesTheCpuKernel)
{
	VulkanKernelBackend::registerWithEngine();
	KernelBackend* backend = KernelEngine::shared().backend(GpuApi::Vulkan);
	if (backend == nullptr || !backend->available()) {
		GTEST_SKIP() << "No Vulkan device";
	}
	const RectI bounds{0, 0, 120, 80};
	ImageBuffer source = gradientSource({0, 0, 96, 54});
	const std::vector<ParticleSprite> sprites = randomSprites(300, 0.08f);
	ImageBuffer want = makeImage(bounds);
	ImageBuffer got = makeImage(bounds);
	KernelSceneEngine cpu;
	KernelSceneEngine vulkan(nullptr, GpuApi::Vulkan);
	ASSERT_TRUE(cpu.render({turnedScene(), source.view(), true, sprites, want.view()}).ok());
	const Error e = vulkan.render({turnedScene(), source.view(), true, sprites, got.view()});
	ASSERT_TRUE(e.ok()) << e.describe();
	EXPECT_LE(differing(want, got, 1e-3f), pixelCount(want) / 200);
}
#endif
