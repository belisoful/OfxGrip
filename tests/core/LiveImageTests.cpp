// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/LiveImage.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <limits>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

ImageBuffer filled(int width, int height, std::vector<float> color, Components components = Components::RGBA, BitDepth depth = BitDepth::Float, Premultiplication alpha = Premultiplication::Premultiplied)
{
	ImageDesc desc;
	// A frame need not start at 0.
	desc.bounds = {10, 20, 10 + width, 20 + height};
	desc.depth = depth;
	desc.components = components;
	desc.premultiplication = alpha;
	ImageBuffer buffer(desc);
	const ImageView view = buffer.view();
	for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
		for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
			for (std::size_t c = 0; c < color.size(); ++c) {
				writeComponent(view.pixel(x, y), depth, c, color[c]);
			}
		}
	}
	return buffer;
}

class LiveImageTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		view->setSize({212, 112});
		view->movedToWindow(true);
	}
	std::vector<int> pixel(std::size_t slot, int x = 0, int y = 0) const
	{
		const std::shared_ptr<const LiveFrame> frame = feed->frame(slot);
		if (frame == nullptr) {
			return {};
		}
		const std::uint8_t* p = frame->pixels.view().pixel(x, y);
		return {p[0], p[1], p[2], p[3]};
	}

	std::shared_ptr<LiveImageFeed> feed{std::make_shared<LiveImageFeed>(2, 64)};
	std::shared_ptr<LiveImageView> view{std::make_shared<LiveImageView>(feed, LiveImageStyle{{"A"}, true, true})};
};

}  // namespace

TEST_F(LiveImageTest, NothingIsStoredWithoutAViewInAWindow)
{
	const ImageBuffer image = filled(4, 4, {1, 1, 1, 1});
	view->movedToWindow(false);
	EXPECT_FALSE(feed->publish(0, image.view()));
	EXPECT_EQ(feed->frame(0), nullptr);
	view->movedToWindow(true);
	EXPECT_TRUE(feed->publish(0, image.view()));
	view.reset();
	EXPECT_FALSE(feed->watched());
	EXPECT_NE(feed->frame(0), nullptr) << "a view that opens later shows the last frame";
}

TEST_F(LiveImageTest, AFrameScalesDownToTheSnapshotSizeAndNeverUp)
{
	ASSERT_TRUE(feed->publish(0, filled(256, 128, {0.5f, 0, 0, 1}).view()));
	EXPECT_EQ(feed->frame(0)->pixels.desc().bounds, (RectI{0, 0, 64, 32}));
	EXPECT_EQ(feed->frame(0)->source.bounds.width(), 256);
	EXPECT_EQ(pixel(0, 63, 31), (std::vector<int>{128, 0, 0, 255}));
	ASSERT_TRUE(feed->publish(1, filled(8, 4, {0, 1, 0, 1}).view()));
	EXPECT_EQ(feed->frame(1)->pixels.desc().bounds, (RectI{0, 0, 8, 4}));
	// A line of one pixel keeps its height.
	ASSERT_TRUE(feed->publish(1, filled(1000, 1, {0, 1, 0, 1}).view()));
	EXPECT_EQ(feed->frame(1)->pixels.desc().bounds, (RectI{0, 0, 64, 1}));
}

TEST_F(LiveImageTest, EachLayoutBecomesPremultipliedColor)
{
	ASSERT_TRUE(feed->publish(0, filled(2, 2, {1, 0.5f, 0, 0.5f}, Components::RGBA, BitDepth::Half, Premultiplication::Unpremultiplied).view()));
	EXPECT_EQ(pixel(0), (std::vector<int>{128, 64, 0, 128}));
	ASSERT_TRUE(feed->publish(0, filled(2, 2, {1, 0, 0, 0}, Components::RGBA, BitDepth::UInt16, Premultiplication::Opaque).view()));
	EXPECT_EQ(pixel(0), (std::vector<int>{255, 0, 0, 255}));
	ASSERT_TRUE(feed->publish(0, filled(2, 2, {0, 0, 1}, Components::RGB, BitDepth::UInt8).view()));
	EXPECT_EQ(pixel(0), (std::vector<int>{0, 0, 255, 255}));
	ASSERT_TRUE(feed->publish(0, filled(2, 2, {1}, Components::Alpha).view()));
	EXPECT_EQ(pixel(0), (std::vector<int>{255, 255, 255, 255}));
}

TEST_F(LiveImageTest, ValuesOutsideTheRangeClamp)
{
	ASSERT_TRUE(feed->publish(0, filled(2, 2, {7, -3, std::numeric_limits<float>::quiet_NaN(), 1}).view()));
	EXPECT_EQ(pixel(0), (std::vector<int>{255, 0, 0, 255}));
}

TEST_F(LiveImageTest, ATopDownImageKeepsItsBottomRowFirst)
{
	ImageBuffer image = filled(1, 2, {1, 0, 0, 1});
	ImageView topDown = image.view();
	writeComponent(topDown.pixel(10, 21), BitDepth::Float, 2, 1);
	// The same memory read from its last row up.
	topDown.data += topDown.rowBytes;
	topDown.rowBytes = -topDown.rowBytes;
	ASSERT_TRUE(feed->publish(0, topDown));
	EXPECT_EQ(pixel(0, 0, 0), (std::vector<int>{255, 0, 255, 255}));
	EXPECT_EQ(pixel(0, 0, 1), (std::vector<int>{255, 0, 0, 255}));
}

TEST_F(LiveImageTest, ABadSlotOrImageIsRefused)
{
	EXPECT_FALSE(feed->publish(2, filled(2, 2, {1, 1, 1, 1}).view()));
	EXPECT_FALSE(feed->publish(0, ImageView{}));
	EXPECT_EQ(feed->frame(9), nullptr);
	feed->clear(9);
}

TEST_F(LiveImageTest, ClearingEmptiesOneSlotOrAll)
{
	const ImageBuffer image = filled(2, 2, {1, 1, 1, 1});
	feed->publish(0, image.view());
	feed->publish(1, image.view());
	feed->clear(0);
	EXPECT_EQ(feed->frame(0), nullptr);
	EXPECT_NE(feed->frame(1), nullptr);
	feed->clear();
	EXPECT_EQ(feed->frame(1), nullptr);
}

TEST_F(LiveImageTest, AFrameFitsItsSlotWithACaption)
{
	feed->publish(0, filled(200, 50, {1, 1, 1, 1}).view());
	EXPECT_EQ(view->caption(0), "A  200 x 50 rgba 32f");
	EXPECT_EQ(view->caption(1), "");
	RecordingDrawKit kit;
	view->draw(kit);
	ASSERT_EQ(kit.count("image"), 1u);
	const RectD slot = view->slotBounds(0);
	for (const DrawRecord& record : kit.records) {
		if (record.op == "image") {
			EXPECT_NEAR(record.points[0].x, slot.x1, 1e-9);
			EXPECT_NEAR(record.points[1].x, slot.x2, 1e-9);
			EXPECT_NEAR(record.points[1].y - record.points[0].y, (slot.x2 - slot.x1) / 4, 1e-9);
			EXPECT_NEAR(record.points[1].y + record.points[0].y, slot.y1 + slot.y2, 1e-9);
		}
	}
}

TEST_F(LiveImageTest, AViewWithoutAFeedOrASizeIsSafe)
{
	RecordingDrawKit kit;
	LiveImageView empty(nullptr);
	empty.draw(kit);
	EXPECT_EQ(kit.count("image"), 0u);
	feed->publish(0, filled(2, 2, {1, 1, 1, 1}).view());
	view->setSize({0, 0});
	view->draw(kit);
	EXPECT_EQ(kit.count("image"), 0u);
}

TEST_F(LiveImageTest, RenderThreadsPublishWhileTheViewDrawsAndLeaves)
{
	const ImageBuffer image = filled(32, 32, {1, 0, 0, 1});
	std::atomic<bool> stop{false};
	std::vector<std::thread> threads;
	for (std::size_t slot = 0; slot < 2; ++slot) {
		threads.emplace_back([&, slot] {
			while (!stop) {
				feed->publish(slot, image.view());
			}
		});
	}
	for (int i = 0; i < 100; ++i) {
		RecordingDrawKit kit;
		view->draw(kit);
		view->movedToWindow(i % 2 == 0);
	}
	stop = true;
	for (std::thread& thread : threads) {
		thread.join();
	}
	view->movedToWindow(false);
	EXPECT_FALSE(feed->watched());
}

TEST(DrawKitImage, AKitWithoutImagesDrawsAMosaic)
{
	class Plain final : public DrawKit {
	public:
		OverlayColor standardColor(OverlayColorRole) override { return {}; }
		void setColor(const OverlayColor& color) override { colors.push_back(color); }
		void setLineWidth(float) override {}
		void setStipple(OverlayStipple) override {}
		void lines(const std::vector<Point2D>&) override {}
		void lineStrip(const std::vector<Point2D>&) override {}
		void lineLoop(const std::vector<Point2D>&) override {}
		void rectangle(const Point2D& a, const Point2D& b) override { cells.push_back({a.x, a.y, b.x, b.y}); }
		void polygon(const std::vector<Point2D>&) override {}
		void ellipse(const Point2D&, const Point2D&) override {}
		void text(const std::string&, const Point2D&, OverlayTextAlign) override {}
		std::vector<OverlayColor> colors;
		std::vector<RectD> cells;
	};
	Plain kit;
	kit.image(filled(2, 1, {0.5f, 0, 0, 0.5f}, Components::RGBA, BitDepth::UInt8).view(), {0, 0}, {20, 10});
	ASSERT_EQ(kit.cells.size(), 2u);
	EXPECT_EQ(kit.cells[1], (RectD{10, 0, 20, 10}));
	EXPECT_NEAR(kit.colors[0].r, 1, 1e-6);
	EXPECT_NEAR(kit.colors[0].a, 0.5, 0.01);
	kit.image(filled(500, 300, {1, 1, 1, 1}, Components::RGBA, BitDepth::UInt8).view(), {0, 0}, {1, 1});
	EXPECT_EQ(kit.cells.size(), 2u + 48u * 48u);
	kit.image(filled(2, 2, {1, 1, 1, 1}).view(), {0, 0}, {1, 1});
	EXPECT_EQ(kit.cells.size(), 2u + 48u * 48u) << "a float image draws nothing";
}
