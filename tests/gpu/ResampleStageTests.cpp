// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The resampling stage on CPU frames, on Metal frames where a device exists, and on CUDA frames where
// an NVIDIA device and the stage's PTX exist.
#include <ofxgrip/gpu/ResampleStage.hpp>

#include <ofxgrip/gpu/CudaDriver.hpp>
#include <ofxgrip/gpu/CudaKernelBackend.hpp>

#include "CudaDeviceContext.hpp"
#include "ResampleStageCases.hpp"

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif

#include <cstring>

using namespace ofxgrip;
using ofxgrip::testing::expectResamplesMatchTheCpu;
using ofxgrip::testing::stageImage;
using ofxgrip::testing::stagePattern;

namespace {

float value(const ImageBuffer& buffer, int x, int y, std::size_t channel = 0)
{
	return readComponent(buffer.view().pixel(x, y), buffer.desc().depth, channel);
}

/*! One lit pixel of 1 in every channel. */
ImageBuffer dot(const RectI& bounds, int x, int y, Components components = Components::RGBA)
{
	ImageBuffer buffer = stagePattern(bounds, BitDepth::Float, components, 0);
	for (int row = bounds.y1; row < bounds.y2; ++row) {
		for (int column = bounds.x1; column < bounds.x2; ++column) {
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				writeComponent(buffer.view().pixel(column, row), BitDepth::Float, c, column == x && row == y ? 1.0f : 0.0f);
			}
		}
	}
	return buffer;
}

ImageBuffer resampled(ImageBuffer& source, const RectI& bounds, const Transform2D& matrix, ResampleFilter filter)
{
	ImageBuffer out = stagePattern(bounds, source.desc().depth, source.desc().components, 9);
	ResampleStage stage;
	stage.image = stageImage(source);
	stage.destination = stageImage(out);
	stage.sourceFromDestination = matrix;
	stage.filter = filter;
	const Error e = runResampleStage(stage);
	EXPECT_TRUE(e.ok()) << e.describe();
	return out;
}

}  // namespace

TEST(ResampleStage, AWholePixelMoveKeepsEveryPixel)
{
	for (const ResampleFilter filter : {ResampleFilter::Nearest, ResampleFilter::Bilinear, ResampleFilter::Cubic}) {
		for (const Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
			ImageBuffer source = stagePattern({0, 0, 8, 6}, BitDepth::UInt16, components, 5);
			const ImageBuffer out = resampled(source, {3, 2, 13, 9}, Transform2D::translation({-3, -2}), filter);
			for (int y = 2; y < 9; ++y) {
				for (int x = 3; x < 13; ++x) {
					for (std::size_t c = 0; c < componentCount(components); ++c) {
						const bool inside = x - 3 < 8 && y - 2 < 6;
						ASSERT_EQ(value(out, x, y, c), inside ? value(source, x - 3, y - 2, c) : 0.0f) << x << "," << y;
					}
				}
			}
		}
	}
}

TEST(ResampleStage, TheFiltersWeighTheNeighbors)
{
	ImageBuffer source = dot({0, 0, 8, 1}, 4, 0, Components::Alpha);
	const Transform2D half = Transform2D::translation({0.5, 0});
	const ImageBuffer linear = resampled(source, {0, 0, 8, 1}, half, ResampleFilter::Bilinear);
	EXPECT_EQ(value(linear, 3, 0), 0.5f);
	EXPECT_EQ(value(linear, 4, 0), 0.5f);
	EXPECT_EQ(value(linear, 5, 0), 0.0f);
	const ImageBuffer cubic = resampled(source, {0, 0, 8, 1}, half, ResampleFilter::Cubic);
	EXPECT_EQ(value(cubic, 3, 0), 0.5625f);
	EXPECT_EQ(value(cubic, 2, 0), -0.0625f);
	const ImageBuffer nearest = resampled(source, {0, 0, 8, 1}, Transform2D::translation({0.25, 0}), ResampleFilter::Nearest);
	EXPECT_EQ(value(nearest, 4, 0), 1.0f);
}

TEST(ResampleStage, AShrunkImageKeepsItsLight)
{
	ImageBuffer source = dot({0, 0, 8, 8}, 2, 3);
	const ImageBuffer out = resampled(source, {0, 0, 2, 2}, Transform2D::scaling({4, 4}), ResampleFilter::Bilinear);
	EXPECT_NEAR(value(out, 0, 0) + value(out, 1, 0) + value(out, 0, 1) + value(out, 1, 1), 1.0f / 16.0f, 1e-6f);
}

TEST(ResampleStage, TheGridFollowsTheStep)
{
	ResampleStage stage;
	const RectI window{0, 0, 10, 10};
	EXPECT_EQ(resampleGrid(stage, window), 1);
	stage.sourceFromDestination = Transform2D::rotation(45);
	EXPECT_EQ(resampleGrid(stage, window), 1);
	stage.sourceFromDestination = Transform2D::scaling({1, 2.5});
	EXPECT_EQ(resampleGrid(stage, window), 3);
	stage.sourceFromDestination = Transform2D::scaling({100, 1});
	EXPECT_EQ(resampleGrid(stage, window), 8);
	stage.filter = ResampleFilter::Nearest;
	EXPECT_EQ(resampleGrid(stage, window), 1);
}

TEST(ResampleStage, RefusesAMixOfPlacesAndObeysTheAbort)
{
	ImageBuffer source = dot({0, 0, 4, 4}, 1, 1);
	ImageBuffer out = dot({0, 0, 4, 4}, 1, 1);
	ResampleStage stage;
	stage.image = stageImage(source);
	stage.destination = stageImage(out);
	stage.abort = [] { return true; };
	EXPECT_EQ(runResampleStage(stage).code(), ErrorCode::Cancelled);
	stage.image.gpu.api = GpuApi::Metal;
	EXPECT_EQ(runResampleStage(stage).code(), ErrorCode::InvalidParameter);
	stage.image = {};
	stage.destination.gpu.api = GpuApi::D3D12;
	stage.destination.gpu.desc = out.desc();
	EXPECT_EQ(runResampleStage(stage).code(), ErrorCode::Unsupported);
	EXPECT_TRUE(resampleStageRunsOn(GpuApi::None));
	EXPECT_FALSE(resampleStageRunsOn(GpuApi::D3D12));
}

#if defined(OFXGRIP_HAS_METAL)
TEST(ResampleStage, MetalMatchesTheCpu)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	ASSERT_TRUE(resampleStageRunsOn(GpuApi::Metal));
	const auto upload = [&](ImageBuffer& buffer, metal::MetalBuffer& held) {
		held = context->newBuffer(buffer.bytes().size(), buffer.bytes().data());
		KernelImage image;
		image.connected = true;
		image.gpu.api = GpuApi::Metal;
		image.gpu.queue = context->queue();
		image.gpu.handle = held.handle();
		image.gpu.desc = buffer.desc();
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(buffer.rowBytes());
		return image;
	};
	expectResamplesMatchTheCpu({BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}, {Components::RGBA, Components::Alpha}, 0.01f, [&](ResampleStage stage, ImageBuffer* source, ImageBuffer& out) {
		metal::MetalBuffer from;
		metal::MetalBuffer to;
		if (source != nullptr) {
			stage.image = upload(*source, from);
		}
		stage.destination = upload(out, to);
		if (Error e = runResampleStage(stage)) {
			return e;
		}
		const Error e = context->waitIdle();
		std::memcpy(out.bytes().data(), to.contents(), out.bytes().size());
		return e;
	});
}
#endif

TEST(ResampleStage, CudaMatchesTheCpuOnADevice)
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
	if (!resampleStageRunsOn(GpuApi::Cuda)) {
		GTEST_SKIP() << "The resampling stage has no PTX build this driver loads";
	}
	expectResamplesMatchTheCpu({BitDepth::Float}, {Components::RGBA}, 0.01f, [&](ResampleStage stage, ImageBuffer* source, ImageBuffer& out) {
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
		stage.destination = upload(out);
		if (source != nullptr) {
			stage.image = upload(*source);
		}
		const Error e = runResampleStage(stage);
		cuda::CudaMemcpy2D copy;
		copy.sourceType = cuda::kCudaMemoryDevice;
		copy.sourceDevice = held.front();
		copy.sourcePitch = out.rowBytes();
		copy.destinationType = cuda::kCudaMemoryHost;
		copy.destinationHost = out.bytes().data();
		copy.destinationPitch = out.rowBytes();
		copy.widthBytes = out.rowBytes();
		copy.height = static_cast<std::size_t>(out.desc().bounds.height());
		EXPECT_EQ(driver->memcpy2D(&copy), cuda::kCudaSuccess);
		for (const cuda::CudaDevicePointer pointer : held) {
			driver->memFree(pointer);
		}
		return e;
	});
	KernelEngine::shared().releaseDeviceState();
}
