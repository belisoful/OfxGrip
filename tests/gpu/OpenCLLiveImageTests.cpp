// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The OpenCL live image against the CPU's. Every test skips on a machine without OpenCL.
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLLiveImage.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>

using namespace ofxgrip;
using namespace ofxgrip::opencl;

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

class OpenCLLiveImageTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		context = OpenCLContext::systemDefault();
		if (!context) {
			GTEST_SKIP() << "No OpenCL device";
		}
		strip->movedToWindow(true);
	}
	GpuImage upload(const ImageBuffer& image, OpenCLBuffer& holder) const
	{
		holder = context->newBuffer(image.bytes().size(), image.bytes().data());
		GpuImage out;
		out.api = GpuApi::OpenCL;
		out.queue = context->queue();
		out.handle = holder.handle();
		out.desc = image.desc();
		out.rowBytes = static_cast<std::ptrdiff_t>(image.rowBytes());
		return out;
	}

	std::shared_ptr<OpenCLContext> context;
	std::shared_ptr<LiveImageFeed> shared{std::make_shared<LiveImageFeed>(2, 64)};
	LiveImageFeed& feed{*shared};
	std::shared_ptr<LiveImageView> strip{std::make_shared<LiveImageView>(shared)};
};

}  // namespace

TEST_F(OpenCLLiveImageTest, ACopyMatchesTheCpusInEveryLayout)
{
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		for (const Components components : {Components::RGBA, Components::RGB, Components::Alpha}) {
			for (const Premultiplication alpha : {Premultiplication::Opaque, Premultiplication::Premultiplied, Premultiplication::Unpremultiplied}) {
				for (const Point2D extent : {Point2D{301, 173}, Point2D{33, 20}, Point2D{500, 1}}) {
					const std::string name = std::string(toString(depth)) + " " + std::string(toString(components)) + " " + std::to_string(static_cast<int>(alpha)) + " " + std::to_string(static_cast<int>(extent.x));
					const ImageBuffer image = pattern(static_cast<int>(extent.x), static_cast<int>(extent.y), depth, components, alpha);
					OpenCLBuffer holder;
					const Error e = openCLLiveImage(feed, 0, upload(image, holder));
					ASSERT_TRUE(e.ok()) << name << " " << e.describe();
					ASSERT_TRUE(feed.publish(1, image.view())) << name;
					const std::shared_ptr<const LiveFrame> gpu = feed.frame(0);
					const std::shared_ptr<const LiveFrame> cpu = feed.frame(1);
					ASSERT_NE(gpu, nullptr) << name;
					ASSERT_EQ(gpu->pixels.desc(), cpu->pixels.desc()) << name;
					EXPECT_EQ(gpu->source, cpu->source) << name;
					int worst = 0;
					const RectI r = cpu->pixels.desc().bounds;
					for (int y = r.y1; y < r.y2; ++y) {
						for (int i = 0; i < r.width() * 4; ++i) {
							worst = std::max(worst, std::abs(gpu->pixels.view().pixel(0, y)[i] - cpu->pixels.view().pixel(0, y)[i]));
						}
					}
					EXPECT_LE(worst, 1) << name;
				}
			}
		}
	}
}

TEST_F(OpenCLLiveImageTest, AnUnusableFrameIsRefused)
{
	const ImageBuffer image = pattern(8, 8, BitDepth::Float, Components::RGBA, Premultiplication::Premultiplied);
	OpenCLBuffer holder;
	const GpuImage frame = upload(image, holder);
	EXPECT_EQ(openCLLiveImage(feed, 2, frame).code(), ErrorCode::BadIndex);
	GpuImage bad = frame;
	bad.api = GpuApi::Metal;
	EXPECT_EQ(openCLLiveImage(feed, 0, bad).code(), ErrorCode::Format);
	bad = frame;
	bad.rowBytes = 4;
	EXPECT_EQ(openCLLiveImage(feed, 0, bad).code(), ErrorCode::Format);
	bad = frame;
	bad.queue = nullptr;
	EXPECT_EQ(openCLLiveImage(feed, 0, bad).code(), ErrorCode::MissingHostFeature);
	EXPECT_EQ(feed.frame(0), nullptr);
	strip->movedToWindow(false);
	EXPECT_TRUE(openCLLiveImage(feed, 0, frame).ok());
	EXPECT_EQ(feed.frame(0), nullptr);
}
