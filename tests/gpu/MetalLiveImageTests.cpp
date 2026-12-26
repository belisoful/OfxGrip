// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The Metal live image publisher against the CPU's. Every test skips on a machine without Metal.
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalLiveImage.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

using namespace ofxgrip;
using namespace ofxgrip::metal;

namespace {

ImageBuffer pattern(int width, int height, BitDepth depth, Components components, Premultiplication alpha)
{
	ImageDesc desc;
	desc.bounds = {-5, 7, -5 + width, 7 + height};
	desc.depth = depth;
	desc.components = components;
	desc.premultiplication = alpha;
	ImageBuffer buffer(desc);
	const ImageView view = buffer.view();
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			for (std::size_t c = 0; c < componentCount(components); ++c) {
				// Past 1 for the float formats, which must clamp.
				const float value = static_cast<float>((x * 7 + y * 13 + static_cast<int>(c) * 31) % 120) / 100.0f;
				writeComponent(view.pixel(desc.bounds.x1 + x, desc.bounds.y1 + y), depth, c, value);
			}
		}
	}
	return buffer;
}

class MetalLiveImageTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		context = MetalContext::systemDefault();
		if (!context) {
			GTEST_SKIP() << "No Metal device";
		}
		view->movedToWindow(true);
	}
	GpuImage upload(const ImageBuffer& image, MetalBuffer& holder) const
	{
		holder = context->newBuffer(image.bytes().size(), image.bytes().data());
		GpuImage out;
		out.api = GpuApi::Metal;
		out.device = context->device();
		out.queue = context->queue();
		out.handle = holder.handle();
		out.desc = image.desc();
		out.rowBytes = static_cast<std::ptrdiff_t>(image.rowBytes());
		return out;
	}

	std::shared_ptr<MetalContext> context;
	std::shared_ptr<LiveImageFeed> feed{std::make_shared<LiveImageFeed>(2, 64)};
	std::shared_ptr<LiveImageView> view{std::make_shared<LiveImageView>(feed)};
};

}  // namespace

TEST_F(MetalLiveImageTest, ACopyMatchesTheCpusInEveryLayout)
{
	MetalLivePublisher publisher(feed);
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		for (const Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
			for (const Premultiplication alpha : {Premultiplication::Opaque, Premultiplication::Premultiplied, Premultiplication::Unpremultiplied}) {
				for (const Point2D size : {Point2D{301, 173}, Point2D{33, 20}, Point2D{500, 1}}) {
					const std::string name = std::string(toString(depth)) + " " + std::string(toString(components)) + " " + std::to_string(static_cast<int>(alpha)) + " " + std::to_string(static_cast<int>(size.x));
					const ImageBuffer image = pattern(static_cast<int>(size.x), static_cast<int>(size.y), depth, components, alpha);
					MetalBuffer holder;
					ASSERT_TRUE(publisher.publish(0, upload(image, holder))) << name;
					ASSERT_TRUE(feed->publish(1, image.view())) << name;
					publisher.waitIdle();
					const std::shared_ptr<const LiveFrame> gpu = feed->frame(0);
					const std::shared_ptr<const LiveFrame> cpu = feed->frame(1);
					ASSERT_NE(gpu, nullptr) << name;
					ASSERT_EQ(gpu->pixels.desc(), cpu->pixels.desc()) << name;
					EXPECT_EQ(gpu->source, cpu->source) << name;
					int worst = 0;
					for (std::size_t i = 0; i < cpu->pixels.bytes().size(); ++i) {
						worst = std::max(worst, std::abs(gpu->pixels.bytes()[i] - cpu->pixels.bytes()[i]));
					}
					EXPECT_LE(worst, 1) << name;
				}
			}
		}
	}
}

TEST_F(MetalLiveImageTest, AFrameIsCopiedAsTheCommandsBeforeItLeftIt)
{
	MetalLivePublisher publisher(feed);
	const ImageBuffer image = pattern(16, 16, BitDepth::UInt8, Components::RGBA, Premultiplication::Premultiplied);
	MetalBuffer holder;
	const GpuImage frame = upload(image, holder);
	MetalCommandBuffer draw = context->commandBuffer();
	ASSERT_FALSE(draw.fill(holder.handle(), 0, holder.length(), 200));
	ASSERT_FALSE(draw.commit());
	ASSERT_TRUE(publisher.publish(0, frame));
	publisher.waitIdle();
	EXPECT_EQ(feed->frame(0)->pixels.view().pixel(3, 3)[1], 200);
}

TEST_F(MetalLiveImageTest, NothingStartsForAnUnwatchedFeedOrAnUnusableFrame)
{
	MetalLivePublisher publisher(feed);
	const ImageBuffer image = pattern(8, 8, BitDepth::Float, Components::RGBA, Premultiplication::Premultiplied);
	MetalBuffer holder;
	const GpuImage frame = upload(image, holder);
	EXPECT_FALSE(publisher.publish(2, frame));
	GpuImage bad = frame;
	bad.api = GpuApi::Cuda;
	EXPECT_FALSE(publisher.publish(0, bad));
	bad = frame;
	bad.handle = nullptr;
	EXPECT_FALSE(publisher.publish(0, bad));
	bad = frame;
	bad.queue = nullptr;
	EXPECT_FALSE(publisher.publish(0, bad));
	bad = frame;
	bad.rowBytes = 4;
	EXPECT_FALSE(publisher.publish(0, bad));
	view->movedToWindow(false);
	EXPECT_FALSE(publisher.publish(0, frame));
	view->movedToWindow(true);
	// A refused frame leaves its slot free.
	EXPECT_TRUE(publisher.publish(0, frame));
	EXPECT_FALSE(MetalLivePublisher(nullptr).publish(0, frame));
}

TEST_F(MetalLiveImageTest, RenderThreadsPublishWhileThePublisherGoesAway)
{
	const ImageBuffer image = pattern(640, 360, BitDepth::Half, Components::RGBA, Premultiplication::Premultiplied);
	MetalBuffer holder;
	const GpuImage frame = upload(image, holder);
	for (int round = 0; round < 20; ++round) {
		MetalLivePublisher publisher(feed);
		std::atomic<int> started{0};
		std::vector<std::thread> threads;
		for (std::size_t slot = 0; slot < 2; ++slot) {
			threads.emplace_back([&, slot] {
				for (int i = 0; i < 10; ++i) {
					started += publisher.publish(slot, frame) ? 1 : 0;
				}
			});
		}
		for (std::thread& thread : threads) {
			thread.join();
		}
		EXPECT_GE(started.load(), 2);
	}
	EXPECT_NE(feed->frame(0), nullptr);
	EXPECT_NE(feed->frame(1), nullptr);
}

TEST_F(MetalLiveImageTest, WaitingNeedsACommit)
{
	MetalCommandBuffer command = context->commandBuffer();
	EXPECT_TRUE(command.wait());
	ASSERT_FALSE(command.commit());
	EXPECT_FALSE(command.wait());
}
