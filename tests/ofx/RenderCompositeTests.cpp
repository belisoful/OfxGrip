// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Images and text over a render's output. Each GPU path skips without its device.
#include "../core/FakeServices.hpp"
#include "../gpu/PixelStageCases.hpp"

#include <ofxgrip/ofx/effect/RenderComposite.hpp>
#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#include <ofxgrip/gpu/MetalKernelBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <cstring>
#include <memory>

using namespace ofxgrip;
using namespace ofxgrip::testing;

namespace {

const RectI kFrame{-2, 1, 30, 17};
const RectI kWindow{0, 2, 26, 15};

class RenderCompositeTest : public ::testing::Test {
protected:
	void SetUp() override { args.renderWindow = kWindow; }
	/*! Compares with `compositeOver` on CPU images, for overlays in several layouts.
	    @param open Puts the frame's pixels where the render expects them, and `close` brings them back. */
	template <typename Open, typename Close>
	void expectTheCpuComposite(const std::vector<Components>& layouts, const Open& open, const Close& close)
	{
		for (const BitDepth depth : {BitDepth::UInt8, BitDepth::Half, BitDepth::Float}) {
			for (const Components layout : layouts) {
				for (const Components from : {Components::RGBA, Components::RGB, Components::Alpha}) {
					ImageBuffer expected = stagePattern(kFrame, depth, layout, 5);
					ImageBuffer actual = stagePattern(kFrame, depth, layout, 5);
					// It leaves the frame on one side and the render window on the other.
					ImageBuffer overlay = stagePattern({-6, 4, 20, 30}, BitDepth::UInt8, from, 23);
					compositeOver(overlay.view(), 0.7f, expected.view(), kWindow);
					open(actual);
					const Error e = compositeOver(frame, overlay.view(), 0.7f);
					ASSERT_TRUE(e.ok()) << e.developerMessage();
					close(actual);
					for (int y = kFrame.y1; y < kFrame.y2; ++y) {
						for (int x = kFrame.x1; x < kFrame.x2; ++x) {
							for (std::size_t c = 0; c < componentCount(layout); ++c) {
								ASSERT_NEAR(readComponent(actual.view().pixel(x, y), depth, c), readComponent(expected.view().pixel(x, y), depth, c), 0.005f) << toString(depth) << " " << toString(from) << " over " << toString(layout) << " at " << x << "," << y << " channel " << c;
							}
						}
					}
				}
			}
		}
	}
	GpuImage gpu(GpuApi api, void* queue, void* handle, const ImageBuffer& image) const
	{
		GpuImage out;
		out.api = api;
		out.queue = queue;
		out.handle = handle;
		out.desc = image.desc();
		out.rowBytes = static_cast<std::ptrdiff_t>(image.rowBytes());
		return out;
	}

	RenderSnapshot snapshot;
	RenderArgs args;
	FakeThreading threading;
	FakeFeedback feedback;
	RenderFrame frame{snapshot, args, threading, feedback};
};

}  // namespace

TEST_F(RenderCompositeTest, AnOverlayGoesOverACpuFrame)
{
	expectTheCpuComposite({Components::RGBA, Components::RGB, Components::Alpha}, [this](ImageBuffer& image) { frame.output = image.view(); }, [](ImageBuffer&) {});
}

TEST_F(RenderCompositeTest, AnOverlayThatDrawsNothingIsNoError)
{
	ImageBuffer image = stagePattern(kFrame, BitDepth::Float, Components::RGBA, 5);
	const auto before = image.bytes();
	frame.output = image.view();
	EXPECT_TRUE(compositeOver(frame, stagePattern({100, 100, 110, 110}, BitDepth::Float, Components::RGBA, 1).view()).ok());
	EXPECT_TRUE(compositeOver(frame, stagePattern(kFrame, BitDepth::Float, Components::RGBA, 1).view(), 0).ok());
	EXPECT_EQ(image.bytes(), before);
	EXPECT_EQ(compositeOver(frame, ImageView{}).code(), ErrorCode::InvalidParameter);
}

TEST_F(RenderCompositeTest, AnOpenGLRenderIsRefused)
{
	args.openGLEnabled = true;
	EXPECT_EQ(compositeOver(frame, stagePattern(kFrame, BitDepth::Float, Components::RGBA, 1).view()).code(), ErrorCode::Unsupported);
}

TEST_F(RenderCompositeTest, TextOnAPointCoversTheSamePartOfThePictureAtEveryScale)
{
	EXPECT_TRUE(textArea("", {}, {50, 50}).empty());
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	TextStyle style;
	style.size = 60;
	const RectD area = textArea("HEH", style, {200, 100});
	EXPECT_DOUBLE_EQ((area.x1 + area.x2) / 2, 200);
	EXPECT_DOUBLE_EQ((area.y1 + area.y2) / 2, 100);
	const std::optional<ImageBuffer> natural = textImage("HEH", style, 0);
	EXPECT_EQ(area.width(), natural->desc().bounds.width());

	/*! The canonical extent of what a render draws. */
	const auto drawn = [&](const Point2D& scale, double aspect, const RectD& place) {
		args.renderScale = scale;
		args.renderWindow = toPixels({0, 0, 400, 200}, scale, aspect);
		ImageBuffer image = stagePattern(args.renderWindow, BitDepth::Float, Components::RGBA, 0);
		std::fill(image.bytes().begin(), image.bytes().end(), std::uint8_t{0});
		frame.output = image.view();
		frame.output.desc.pixelAspect = aspect;
		const Error e = drawText(frame, "HEH", style, place);
		EXPECT_TRUE(e.ok()) << e.describe();
		RectI inked;
		for (int y = args.renderWindow.y1; y < args.renderWindow.y2; ++y) {
			for (int x = args.renderWindow.x1; x < args.renderWindow.x2; ++x) {
				if (readComponent(image.view().pixel(x, y), BitDepth::Float, 3) > 0.5f) {
					inked = inked.unite({x, y, x + 1, y + 1});
				}
			}
		}
		return toCanonical(inked, scale, aspect);
	};
	const RectD full = drawn({1, 1}, 1, area);
	EXPECT_GT(full.width(), 80);
	EXPECT_GE(full.x1, area.x1);
	EXPECT_LE(full.x2, area.x2);
	struct Case {
		Point2D scale;
		double aspect;
	};
	for (const Case& c : {Case{{0.5, 0.5}, 1}, Case{{0.25, 0.25}, 1}, Case{{1, 1}, 2}, Case{{0.5, 0.5}, 0.5}, Case{{1, 0.5}, 1}}) {
		const RectD other = drawn(c.scale, c.aspect, area);
		const double x = 2 * c.aspect / c.scale.x;
		const double y = 2 / c.scale.y;
		EXPECT_NEAR(other.x1, full.x1, x) << c.scale.x << " " << c.aspect;
		EXPECT_NEAR(other.x2, full.x2, x) << c.scale.x << " " << c.aspect;
		EXPECT_NEAR(other.y1, full.y1, y) << c.scale.x << " " << c.aspect;
		EXPECT_NEAR(other.y2, full.y2, y) << c.scale.x << " " << c.aspect;
	}
	// A larger rectangle scales the text.
	const RectD wide = drawn({1, 1}, 1, {area.x1 - area.width() / 2, area.y1, area.x2 + area.width() / 2, area.y2});
	EXPECT_NEAR(wide.width(), full.width() * 2, 4);
	EXPECT_NEAR(wide.height(), full.height(), 2);
	// Nothing to draw is no error.
	EXPECT_TRUE(drawn({1, 1}, 1, {}).empty());
	EXPECT_TRUE(drawText(frame, "", style, area).ok());
}

TEST_F(RenderCompositeTest, TextIsDrawnFromItsLowerLeftCorner)
{
	args.renderWindow = {0, 0, 120, 60};
	ImageBuffer image = stagePattern(args.renderWindow, BitDepth::Float, Components::RGBA, 0);
	std::fill(image.bytes().begin(), image.bytes().end(), std::uint8_t{0});
	frame.output = image.view();
	EXPECT_EQ(drawText(frame, "", {}, 0, 0).ok(), false);
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	TextStyle style;
	style.color = {0, 1, 0, 1};
	ASSERT_TRUE(drawText(frame, "HH", style, 40, 20).ok());
	const std::optional<ImageBuffer> text = textImage("HH", style, 0);
	ASSERT_TRUE(text.has_value());
	const RectI placed{40, 20, 40 + text->desc().bounds.width(), 20 + text->desc().bounds.height()};
	for (int y = 0; y < 60; ++y) {
		for (int x = 0; x < 120; ++x) {
			const bool inside = x >= placed.x1 && x < placed.x2 && y >= placed.y1 && y < placed.y2;
			const float expected = inside ? readComponent(text->view().pixel(x - 40, y - 20), BitDepth::UInt8, 1) : 0.0f;
			ASSERT_NEAR(readComponent(image.view().pixel(x, y), BitDepth::Float, 1), expected, 1e-6f) << x << "," << y;
		}
	}
}

#if defined(OFXGRIP_HAS_METAL)
TEST_F(RenderCompositeTest, AnOverlayGoesOverAMetalFrame)
{
	const auto context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	metal::MetalBuffer buffer;
	expectTheCpuComposite(
	    {Components::RGBA, Components::Alpha},
	    [&](ImageBuffer& image) {
		    buffer = context->newBuffer(image.bytes().size(), image.bytes().data());
		    frame.outputGpu = gpu(GpuApi::Metal, context->queue(), buffer.handle(), image);
	    },
	    [&](ImageBuffer& image) {
		    ASSERT_TRUE(context->waitIdle().ok());
		    std::memcpy(image.bytes().data(), buffer.contents(), image.bytes().size());
	    });
}
#endif

#if defined(OFXGRIP_HAS_OPENCL)
TEST_F(RenderCompositeTest, AnOverlayGoesOverAnOpenCLFrame)
{
	const auto context = opencl::OpenCLContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No OpenCL device";
	}
	opencl::OpenCLBuffer buffer;
	expectTheCpuComposite(
	    {Components::RGBA, Components::RGB, Components::Alpha},
	    [&](ImageBuffer& image) {
		    buffer = context->newBuffer(image.bytes().size(), image.bytes().data());
		    frame.outputGpu = gpu(GpuApi::OpenCL, context->queue(), buffer.handle(), image);
	    },
	    [&](ImageBuffer& image) { ASSERT_TRUE(context->read(buffer.handle(), 0, image.bytes().size(), image.bytes().data()).ok()); });
}
#endif
