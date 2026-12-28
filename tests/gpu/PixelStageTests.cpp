// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The pixel stage on CPU frames, on Metal frames where a device exists, and on CUDA frames where an
// NVIDIA device and the stage's PTX exist.
#include <ofxgrip/gpu/PixelStage.hpp>

#include <ofxgrip/gpu/CudaDriver.hpp>
#include <ofxgrip/gpu/CudaKernelBackend.hpp>

#include "CudaDeviceContext.hpp"
#include "PixelStageCases.hpp"

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif

#include <array>
#include <cstring>
#include <limits>
#include <tuple>

using namespace ofxgrip;
using ofxgrip::testing::expectStagesMatchTheCpu;
using ofxgrip::testing::stageImage;
using ofxgrip::testing::stagePattern;

namespace {

ImageBuffer flat(const RectI& bounds, Components components, std::vector<float> values, BitDepth depth = BitDepth::Float)
{
	ImageBuffer buffer = stagePattern(bounds, depth, components, 0);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			for (std::size_t c = 0; c < values.size(); ++c) {
				writeComponent(buffer.view().pixel(x, y), depth, c, values[c]);
			}
		}
	}
	return buffer;
}

std::vector<float> at(const ImageBuffer& buffer, int x, int y)
{
	std::vector<float> out;
	for (std::size_t c = 0; c < componentCount(buffer.desc().components); ++c) {
		out.push_back(readComponent(buffer.view().pixel(x, y), buffer.desc().depth, c));
	}
	return out;
}

const RectI kBounds{0, 0, 4, 2};

}  // namespace

TEST(PixelStage, PremultipliesAndDividesInPlace)
{
	ImageBuffer frame = flat(kBounds, Components::RGBA, {0.5f, 1.0f, 0.25f, 0.5f});
	PixelStage stage;
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	stage.operation = PixelOperation::Premultiply;
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(frame, 1, 1), (std::vector<float>{0.25f, 0.5f, 0.125f, 0.5f}));
	stage.operation = PixelOperation::Unpremultiply;
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(frame, 1, 1), (std::vector<float>{0.5f, 1.0f, 0.25f, 0.5f}));

	ImageBuffer clear = flat(kBounds, Components::RGBA, {0.5f, 1.0f, 0.25f, 0});
	stage.image = stageImage(clear);
	stage.destination = stage.image;
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(clear, 0, 0), (std::vector<float>{0.5f, 1.0f, 0.25f, 0}));
}

TEST(PixelStage, BlendsByTheMixTheMaskAndTheChannels)
{
	ImageBuffer original = flat(kBounds, Components::RGBA, {0, 0, 0, 1});
	ImageBuffer mask = flat({0, 0, 2, 2}, Components::Alpha, {0.5f});
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.original = stageImage(original);
	stage.mask = stageImage(mask);
	stage.masked = true;
	stage.mix = 0.5f;
	stage.channels = {1, 1, 0, 1};
	ImageBuffer frame = flat(kBounds, Components::RGBA, {1, 0.5f, 1, 0});
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(frame, 1, 0), (std::vector<float>{0.25f, 0.125f, 0, 0.75f}));
	EXPECT_EQ(at(frame, 3, 0), (std::vector<float>{0, 0, 0, 1}));  // outside the mask

	stage.invertMask = true;
	frame = flat(kBounds, Components::RGBA, {1, 0.5f, 1, 0});
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	stage.window = {3, 0, 4, 2};
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(frame, 3, 0), (std::vector<float>{0.5f, 0.25f, 0, 0.5f}));
	EXPECT_EQ(at(frame, 1, 0), (std::vector<float>{1, 0.5f, 1, 0}));  // outside the window
}

TEST(PixelStage, ABlendIsExactAtBothEndsForInfinitePixels)
{
	constexpr float kInfinity = std::numeric_limits<float>::infinity();
	ImageBuffer original = flat(kBounds, Components::RGBA, {0.25f, kInfinity, 0.5f, 1});
	const std::vector<float> made{kInfinity, 0.5f, 0.75f, 1};
	const std::vector<float> wanted{0.25f, 0.5f, 0.75f, 1};
	ImageBuffer frame = flat(kBounds, Components::RGBA, made);
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.channels = {0, 1, 1, 1};
	stage.original = stageImage(original);
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	ASSERT_TRUE(runPixelStage(stage).ok());
	EXPECT_EQ(at(frame, 1, 1), wanted);
#if defined(OFXGRIP_HAS_METAL)
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		return;
	}
	MetalKernelBackend::registerWithEngine();
	const ImageBuffer source = flat(kBounds, Components::RGBA, made);
	const auto image = [&](const metal::MetalBuffer& buffer) {
		KernelImage out;
		out.connected = true;
		out.gpu.api = GpuApi::Metal;
		out.gpu.device = context->device();
		out.gpu.queue = context->queue();
		out.gpu.handle = buffer.handle();
		out.gpu.desc = source.desc();
		out.gpu.rowBytes = static_cast<std::ptrdiff_t>(source.rowBytes());
		return out;
	};
	const metal::MetalBuffer before = context->newBuffer(original.bytes().size(), original.bytes().data());
	const metal::MetalBuffer after = context->newBuffer(source.bytes().size(), source.bytes().data());
	const metal::MetalBuffer to = context->newBuffer(source.bytes().size());
	stage.original = image(before);
	stage.image = image(after);
	stage.destination = image(to);
	ASSERT_TRUE(runPixelStage(stage).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	const auto* p = static_cast<const float*>(to.contents());
	EXPECT_EQ(std::vector<float>(p, p + 4), wanted);
#endif
}

TEST(PixelStage, AMaskReadsItsAlphaInEveryLayout)
{
	for (const auto& [components, values, cover] : std::vector<std::tuple<Components, std::vector<float>, float>>{{Components::Alpha, {0.25f}, 0.25f}, {Components::RGBA, {1, 1, 1, 0.25f}, 0.25f}, {Components::RGB, {0, 0, 0}, 1}, {Components::Alpha, {7}, 1}}) {
		ImageBuffer original = flat(kBounds, Components::Alpha, {0});
		ImageBuffer frame = flat(kBounds, Components::Alpha, {1});
		ImageBuffer mask = flat(kBounds, components, values);
		PixelStage stage;
		stage.operation = PixelOperation::Blend;
		stage.image = stageImage(frame);
		stage.destination = stage.image;
		stage.original = stageImage(original);
		stage.mask = stageImage(mask);
		stage.masked = true;
		ASSERT_TRUE(runPixelStage(stage).ok());
		EXPECT_EQ(at(frame, 0, 0), std::vector<float>{cover}) << toString(components);
	}
}

TEST(PixelStage, RefusesAMixOfPlacesAndObeysTheAbort)
{
	ImageBuffer frame = flat(kBounds, Components::RGBA, {1, 1, 1, 1});
	PixelStage stage;
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	stage.abort = [] { return true; };
	EXPECT_EQ(runPixelStage(stage).code(), ErrorCode::Cancelled);
	stage.image.gpu.api = GpuApi::Metal;
	EXPECT_EQ(runPixelStage(stage).code(), ErrorCode::InvalidParameter);
	stage.destination.gpu.api = GpuApi::D3D12;
	stage.destination.gpu.desc = frame.desc();
	stage.image = {};
	EXPECT_EQ(runPixelStage(stage).code(), ErrorCode::Unsupported);
	EXPECT_TRUE(pixelStageRunsOn(GpuApi::None));
	EXPECT_FALSE(pixelStageRunsOn(GpuApi::D3D12));
}

TEST(PixelStage, ReportsTheHostsFailedLoop)
{
	/*! Runs the first band, as a host does whose loop stops at an error. */
	class Failing final : public ThreadingService {
	public:
		unsigned cpuCount() override { return 4; }
		Error parallelFor(unsigned count, const std::function<void(unsigned, unsigned)>& work) override
		{
			work(0, count);
			return Error::make(ErrorCode::HostCall, "The loop failed");
		}
		bool isSpawnedThread() override { return false; }
	};
	Failing threads;
	ImageBuffer frame = flat({0, 0, 8, 64}, Components::RGBA, {1, 1, 1, 0.5f});
	PixelStage stage;
	stage.image = stageImage(frame);
	stage.destination = stage.image;
	stage.threading = &threads;
	EXPECT_EQ(runPixelStage(stage).code(), ErrorCode::HostCall);
}

#if defined(OFXGRIP_HAS_METAL)
TEST(PixelStage, AnInfiniteChannelLeavesTheOthers)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	const std::array<float, 8> pixels{0.25f, 0.5f, std::numeric_limits<float>::infinity(), 1};
	const metal::MetalBuffer from = context->newBuffer(sizeof pixels, pixels.data());
	const metal::MetalBuffer to = context->newBuffer(sizeof pixels);
	const auto image = [&](const metal::MetalBuffer& buffer) {
		KernelImage out;
		out.connected = true;
		out.gpu.api = GpuApi::Metal;
		out.gpu.device = context->device();
		out.gpu.queue = context->queue();
		out.gpu.handle = buffer.handle();
		out.gpu.desc.bounds = out.gpu.desc.regionOfDefinition = {0, 0, 2, 1};
		out.gpu.desc.depth = BitDepth::Float;
		out.gpu.desc.components = Components::RGBA;
		out.gpu.rowBytes = sizeof pixels;
		return out;
	};
	PixelStage copy;
	copy.image = image(from);
	copy.destination = image(to);
	ASSERT_TRUE(runPixelStage(copy).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	const auto* p = static_cast<const float*>(to.contents());
	EXPECT_EQ(std::vector<float>(p, p + 4), std::vector<float>(pixels.begin(), pixels.begin() + 4));
}

TEST(PixelStage, MetalMatchesTheCpu)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	ASSERT_TRUE(pixelStageRunsOn(GpuApi::Metal));
	const auto upload = [&](ImageBuffer& buffer, std::vector<metal::MetalBuffer>& held) {
		held.push_back(context->newBuffer(buffer.bytes().size(), buffer.bytes().data()));
		KernelImage image;
		image.connected = true;
		image.gpu.api = GpuApi::Metal;
		image.gpu.queue = context->queue();
		image.gpu.handle = held.back().handle();
		image.gpu.desc = buffer.desc();
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return image;
	};
	expectStagesMatchTheCpu({BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}, {Components::RGBA, Components::Alpha}, 0.006f, [&](PixelStage stage, ImageBuffer& frame, ImageBuffer* original, ImageBuffer* mask) {
		std::vector<metal::MetalBuffer> held;
		stage.image = upload(frame, held);
		stage.destination = stage.image;
		stage.original = original != nullptr ? upload(*original, held) : KernelImage{};
		stage.mask = mask != nullptr ? upload(*mask, held) : KernelImage{};
		if (Error e = runPixelStage(stage)) {
			return e;
		}
		const Error e = context->waitIdle();
		std::memcpy(frame.bytes().data(), held.front().contents(), frame.bytes().size());
		return e;
	});
}
#endif

TEST(PixelStage, CudaMatchesTheCpuOnADevice)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend::registerWithEngine();
	if (!pixelStageRunsOn(GpuApi::Cuda)) {
		GTEST_SKIP() << "The pixel stage has no PTX build this driver loads";
	}
	expectStagesMatchTheCpu({BitDepth::Float}, {Components::RGBA}, 0.004f, [&](PixelStage stage, ImageBuffer& frame, ImageBuffer* original, ImageBuffer* mask) {
		std::vector<cuda::CudaDevicePointer> held;
		const auto upload = [&](const ImageBuffer& buffer) {
			cuda::CudaDevicePointer pointer = 0;
			EXPECT_EQ(driver->memAlloc(&pointer, buffer.bytes().size()), cuda::kCudaSuccess);
			EXPECT_EQ(driver->memcpyHtoD(pointer, buffer.bytes().data(), buffer.bytes().size()), cuda::kCudaSuccess);
			held.push_back(pointer);
			KernelImage image;
			image.connected = true;
			image.gpu.api = GpuApi::Cuda;
			image.gpu.handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
			image.gpu.desc = buffer.desc();
			image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
			return image;
		};
		stage.image = upload(frame);
		stage.destination = stage.image;
		stage.original = original != nullptr ? upload(*original) : KernelImage{};
		stage.mask = mask != nullptr ? upload(*mask) : KernelImage{};
		const Error e = runPixelStage(stage);
		cuda::CudaMemcpy2D copy;
		copy.sourceType = cuda::kCudaMemoryDevice;
		copy.sourceDevice = held.front();
		copy.sourcePitch = frame.rowBytes();
		copy.destinationType = cuda::kCudaMemoryHost;
		copy.destinationHost = frame.bytes().data();
		copy.destinationPitch = frame.rowBytes();
		copy.widthBytes = frame.rowBytes();
		copy.height = static_cast<std::size_t>(frame.desc().bounds.height());
		EXPECT_EQ(driver->memcpy2D(&copy), cuda::kCudaSuccess);
		for (const cuda::CudaDevicePointer pointer : held) {
			driver->memFree(pointer);
		}
		return e;
	});
	KernelEngine::shared().releaseDeviceState();
}

TEST(PixelStage, ABlendIsExactAtBothEndsForInfinitePixelsOnCuda)
{
	const cuda::CudaDriver* driver = cuda::CudaDriver::system();
	if (driver == nullptr) {
		GTEST_SKIP() << "No CUDA driver is installed";
	}
	ofxgrip::testing::CudaDeviceContext context;
	if (!context.current()) {
		GTEST_SKIP() << context.unavailableReason();
	}
	CudaKernelBackend::registerWithEngine();
	if (!pixelStageRunsOn(GpuApi::Cuda)) {
		GTEST_SKIP() << "The pixel stage has no PTX build this driver loads";
	}
	constexpr float kInfinity = std::numeric_limits<float>::infinity();
	const ImageBuffer original = flat(kBounds, Components::RGBA, {0.25f, kInfinity, 0.5f, 1});
	ImageBuffer frame = flat(kBounds, Components::RGBA, {kInfinity, 0.5f, 0.75f, 1});
	std::vector<cuda::CudaDevicePointer> held;
	const auto upload = [&](const ImageBuffer& buffer) {
		cuda::CudaDevicePointer pointer = 0;
		EXPECT_EQ(driver->memAlloc(&pointer, buffer.bytes().size()), cuda::kCudaSuccess);
		EXPECT_EQ(driver->memcpyHtoD(pointer, buffer.bytes().data(), buffer.bytes().size()), cuda::kCudaSuccess);
		held.push_back(pointer);
		KernelImage image;
		image.connected = true;
		image.gpu.api = GpuApi::Cuda;
		image.gpu.handle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(pointer));
		image.gpu.desc = buffer.desc();
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return image;
	};
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.channels = {0, 1, 1, 1};
	stage.image = upload(frame);
	stage.destination = stage.image;
	stage.original = upload(original);
	const Error e = runPixelStage(stage);
	EXPECT_TRUE(e.ok()) << e.describe();
	cuda::CudaMemcpy2D copy;
	copy.sourceType = cuda::kCudaMemoryDevice;
	copy.sourceDevice = held.front();
	copy.sourcePitch = frame.rowBytes();
	copy.destinationType = cuda::kCudaMemoryHost;
	copy.destinationHost = frame.bytes().data();
	copy.destinationPitch = frame.rowBytes();
	copy.widthBytes = frame.rowBytes();
	copy.height = static_cast<std::size_t>(frame.desc().bounds.height());
	EXPECT_EQ(driver->memcpy2D(&copy), cuda::kCudaSuccess);
	for (const cuda::CudaDevicePointer pointer : held) {
		driver->memFree(pointer);
	}
	EXPECT_EQ(at(frame, 1, 1), (std::vector<float>{0.25f, 0.5f, 0.75f, 1}));
	KernelEngine::shared().releaseDeviceState();
}
