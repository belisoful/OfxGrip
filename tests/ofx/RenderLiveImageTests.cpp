// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The live image publisher an effect calls from its render. Each GPU path skips without its device.
#include "../core/FakeServices.hpp"

#include <ofxgrip/ofx/RenderLiveImage.hpp>
#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

class RenderLiveImageTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		ImageDesc desc;
		desc.bounds = {0, 0, 16, 8};
		desc.regionOfDefinition = desc.bounds;
		desc.depth = BitDepth::UInt8;
		desc.components = Components::RGBA;
		image = ImageBuffer(desc);
		std::fill(image.bytes().begin(), image.bytes().end(), std::uint8_t{90});
		args.renderWindow = desc.bounds;
		frame.output = image.view();
		strip->movedToWindow(true);
	}
	GpuImage gpu(GpuApi api, void* queue, void* handle) const
	{
		GpuImage out;
		out.api = api;
		out.queue = queue;
		out.handle = handle;
		out.desc = image.desc();
		out.rowBytes = static_cast<std::ptrdiff_t>(image.rowBytes());
		return out;
	}
	/*! A Metal copy arrives after the call. */
	bool arrives(std::size_t slot) const
	{
		for (int i = 0; i < 5000 && feed->frame(slot) == nullptr; ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return feed->frame(slot) != nullptr && feed->frame(slot)->pixels.view().pixel(3, 3)[1] == 90;
	}

	std::shared_ptr<LiveImageFeed> feed{std::make_shared<LiveImageFeed>(2)};
	std::shared_ptr<LiveImageView> strip{std::make_shared<LiveImageView>(feed)};
	LiveImagePublisher publisher{feed};
	ImageBuffer image;
	RenderSnapshot snapshot;
	RenderArgs args;
	FakeThreading threading;
	FakeFeedback feedback;
	RenderFrame frame{snapshot, args, threading, feedback};
};

}  // namespace

TEST_F(RenderLiveImageTest, TheOutputAndAnInputArePublished)
{
	EXPECT_TRUE(publisher.publishOutput(1, frame));
	EXPECT_TRUE(arrives(1));
	InputImage input;
	input.view = image.view();
	EXPECT_FALSE(publisher.publish(0, input));
	input.connected = true;
	EXPECT_TRUE(publisher.publish(0, input));
	EXPECT_TRUE(arrives(0));
}

TEST_F(RenderLiveImageTest, ATileOrAPlanarFrameIsNotPublished)
{
	args.renderWindow = {0, 0, 16, 4};
	EXPECT_FALSE(publisher.publishOutput(0, frame));
	// A window larger than the frame still covers it.
	args.renderWindow = {-4, -4, 20, 12};
	EXPECT_TRUE(publisher.publishOutput(0, frame));
	args.resolvePlanar = true;
	EXPECT_FALSE(publisher.publishOutput(0, frame));
	args.resolvePlanar = false;
	frame.output = {};
	EXPECT_FALSE(publisher.publishOutput(0, frame));
}

TEST_F(RenderLiveImageTest, AFrameInUnknownMemoryIsRefused)
{
	int block = 0;
	EXPECT_FALSE(publisher.publish(0, gpu(GpuApi::OpenGL, nullptr, &block)));
	EXPECT_FALSE(publisher.publish(9, image.view()));
	strip->movedToWindow(false);
	EXPECT_FALSE(publisher.publish(0, image.view()));
	EXPECT_FALSE(LiveImagePublisher(nullptr).publish(0, image.view()));
}

#if defined(OFXGRIP_HAS_METAL)
TEST_F(RenderLiveImageTest, AMetalOutputIsPublished)
{
	const auto context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	const metal::MetalBuffer buffer = context->newBuffer(image.bytes().size(), image.bytes().data());
	frame.outputGpu = gpu(GpuApi::Metal, context->queue(), buffer.handle());
	EXPECT_TRUE(publisher.publishOutput(0, frame));
	EXPECT_TRUE(arrives(0));
}
#endif

#if defined(OFXGRIP_HAS_OPENCL)
TEST_F(RenderLiveImageTest, AnOpenCLOutputIsPublished)
{
	const auto context = opencl::OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	const opencl::OpenCLBuffer buffer = context->newBuffer(image.bytes().size(), image.bytes().data());
	frame.outputGpu = gpu(GpuApi::OpenCL, context->queue(), buffer.handle());
	EXPECT_TRUE(publisher.publishOutput(0, frame));
	EXPECT_TRUE(arrives(0));
}
#endif
