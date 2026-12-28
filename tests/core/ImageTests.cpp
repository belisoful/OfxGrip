// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Image.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <set>
#include <thread>
#include <vector>

using namespace ofxgrip;

namespace {

ImageDesc desc(int w, int h, BitDepth depth, Components components = Components::RGBA)
{
	ImageDesc d;
	d.bounds = RectI{0, 0, w, h};
	d.regionOfDefinition = d.bounds;
	d.depth = depth;
	d.components = components;
	return d;
}

}  // namespace

TEST(Image, BufferRowsAreAlignedAndAddressable)
{
	ImageBuffer buffer(desc(5, 3, BitDepth::UInt8, Components::RGB));
	EXPECT_EQ(buffer.desc().pixelBytes(), 3u);
	EXPECT_EQ(buffer.desc().minimumRowBytes(), 15u);
	EXPECT_EQ(buffer.rowBytes(), 16u);
	EXPECT_EQ(buffer.bytes().size(), 48u);
	ImageView v = buffer.view();
	EXPECT_TRUE(v.valid());
	EXPECT_EQ(v.pixel(0, 0), v.data);
	EXPECT_EQ(v.pixel(1, 0), v.data + 3);
	EXPECT_EQ(v.pixel(0, 1), v.data + 16);
	EXPECT_EQ(v.pixel(5, 0), nullptr);
	EXPECT_EQ(v.pixel(-1, 0), nullptr);
}

TEST(Image, SubViewAndCopy)
{
	ImageBuffer a(desc(8, 8, BitDepth::Float));
	ImageBuffer b(desc(8, 8, BitDepth::Float));
	ImageView va = a.view();
	for (int y = 0; y < 8; ++y) {
		for (int x = 0; x < 8; ++x) {
			writeComponent(va.pixel(x, y), BitDepth::Float, 0, static_cast<float>(x + 10 * y));
		}
	}
	ImageView sub = va.subView(RectI{2, 2, 6, 6});
	EXPECT_EQ(sub.desc.bounds, (RectI{2, 2, 6, 6}));
	EXPECT_EQ(sub.pixel(2, 2), va.pixel(2, 2));
	EXPECT_EQ(sub.pixel(1, 1), nullptr);
	EXPECT_TRUE(va.subView(RectI{20, 20, 30, 30}).desc.bounds.empty());
	ASSERT_TRUE(b.view().copyFrom(sub).ok());
	EXPECT_FLOAT_EQ(readComponent(b.view().pixel(3, 4), BitDepth::Float, 0), 43.0f);
	EXPECT_FLOAT_EQ(readComponent(b.view().pixel(0, 0), BitDepth::Float, 0), 0.0f);
	ImageBuffer wrong(desc(8, 8, BitDepth::UInt8));
	EXPECT_EQ(wrong.view().copyFrom(va).code(), ErrorCode::Format);
	EXPECT_FALSE(ImageView{}.copyFrom(va).ok());
	va.clear();
	EXPECT_FLOAT_EQ(readComponent(va.pixel(5, 5), BitDepth::Float, 0), 0.0f);
}

TEST(Image, ComponentConversionsRoundTrip)
{
	std::uint8_t px[16] = {0};
	writeComponent(px, BitDepth::UInt8, 0, 0.5f);
	EXPECT_EQ(px[0], 128);
	EXPECT_NEAR(readComponent(px, BitDepth::UInt8, 0), 0.502f, 0.002f);
	writeComponent(px, BitDepth::UInt8, 1, 2.0f);
	EXPECT_EQ(px[1], 255);
	writeComponent(px, BitDepth::UInt16, 0, 0.25f);
	EXPECT_NEAR(readComponent(px, BitDepth::UInt16, 0), 0.25f, 0.0001f);
	writeComponent(px, BitDepth::Float, 0, -3.5f);
	EXPECT_FLOAT_EQ(readComponent(px, BitDepth::Float, 0), -3.5f);
	for (float v : {0.0f, 1.0f, 0.5f, -2.0f, 1000.0f, 0.001f}) {
		writeComponent(px, BitDepth::Half, 0, v);
		EXPECT_NEAR(readComponent(px, BitDepth::Half, 0), v, std::abs(v) * 0.001f + 1e-6f) << v;
	}
	EXPECT_EQ(readComponent(px, BitDepth::None, 0), 0.0f);
}

TEST(Image, ANaNIsZeroInAnIntegerDepth)
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	std::uint8_t px[4] = {9, 9, 9, 9};
	writeComponent(px, BitDepth::UInt8, 0, nan);
	EXPECT_EQ(px[0], 0);
	writeComponent(px, BitDepth::UInt16, 1, nan);
	EXPECT_EQ(readComponent(px, BitDepth::UInt16, 1), 0.0f);
	EXPECT_EQ(clampedToUnit(nan), 0.0f);
	EXPECT_EQ(clampedToUnit(-std::numeric_limits<float>::infinity()), 0.0f);
	EXPECT_EQ(clampedToUnit(0.25f), 0.25f);
	EXPECT_EQ(clampedToUnit(std::numeric_limits<float>::infinity()), 1.0f);
}

TEST(Image, BandsCoverTheWindowOnce)
{
	std::vector<int> rows(37, 0);
	std::mutex m;
	Error e = processBands(
	    RectI{0, 0, 10, 37}, 8,
	    [](unsigned count, const std::function<void(unsigned)>& fn) {
		    std::vector<std::thread> threads;
		    for (unsigned i = 0; i < count; ++i) {
			    threads.emplace_back([&fn, i]() { fn(i); });
		    }
		    for (std::thread& t : threads) {
			    t.join();
		    }
	    },
	    []() { return false; },
	    [&](const RectI& band) {
		    std::lock_guard<std::mutex> lock(m);
		    for (int y = band.y1; y < band.y2; ++y) {
			    rows[static_cast<std::size_t>(y)]++;
		    }
	    });
	EXPECT_TRUE(e.ok());
	for (int count : rows) {
		EXPECT_EQ(count, 1);
	}
}

TEST(Image, BandsReportCancellation)
{
	int calls = 0;
	Error e = processBands(
	    RectI{0, 0, 4, 4}, 4, [](unsigned count, const std::function<void(unsigned)>& fn) {
		    for (unsigned i = 0; i < count; ++i) {
			    fn(i);
		    }
	    },
	    [&]() { return calls >= 2; }, [&](const RectI&) { ++calls; });
	EXPECT_TRUE(e.isCancellation());
	EXPECT_EQ(calls, 2);
	EXPECT_TRUE(processBands(RectI{}, 4, nullptr, nullptr, nullptr).ok());
}

TEST(Image, GpuApiNames)
{
	EXPECT_EQ(toString(GpuApi::None), "cpu");
	EXPECT_EQ(toString(GpuApi::Metal), "metal");
	EXPECT_EQ(toString(GpuApi::D3D12), "d3d12");
	GpuImage g;
	EXPECT_EQ(g.api, GpuApi::None);
	EXPECT_FALSE(g.needsIntermediateCopy);
}

namespace {

void fill(const ImageView& view, std::initializer_list<float> values)
{
	for (int y = view.desc.bounds.y1; y < view.desc.bounds.y2; ++y) {
		for (int x = view.desc.bounds.x1; x < view.desc.bounds.x2; ++x) {
			std::size_t c = 0;
			for (float v : values) {
				writeComponent(view.pixel(x, y), view.desc.depth, c++, v);
			}
		}
	}
}

float at(const ImageView& view, int x, int y, std::size_t c)
{
	return readComponent(view.pixel(x, y), view.desc.depth, c);
}

}  // namespace

TEST(ImageComposite, SourceOverScalesTheOverlayByTheOpacity)
{
	ImageBuffer frame(desc(4, 4, BitDepth::Float));
	fill(frame.view(), {0.2f, 0.4f, 0.6f, 1.0f});
	ImageBuffer overlay(desc(2, 2, BitDepth::Float));
	fill(overlay.view(), {0.5f, 0.0f, 0.25f, 0.5f});
	ImageView placed = overlay.view();
	placed.desc.bounds = {1, 1, 3, 3};
	compositeOver(placed, 0.5f, frame.view());
	// a = 0.25; out = overlay × 0.5 + frame × 0.75.
	EXPECT_FLOAT_EQ(at(frame.view(), 1, 1, 0), 0.25f + 0.15f);
	EXPECT_FLOAT_EQ(at(frame.view(), 2, 2, 1), 0.0f + 0.3f);
	EXPECT_FLOAT_EQ(at(frame.view(), 2, 1, 2), 0.125f + 0.45f);
	EXPECT_FLOAT_EQ(at(frame.view(), 1, 2, 3), 0.25f + 0.75f);
	EXPECT_FLOAT_EQ(at(frame.view(), 0, 0, 0), 0.2f) << "outside the overlay";
	EXPECT_FLOAT_EQ(at(frame.view(), 3, 3, 1), 0.4f) << "outside the overlay";
}

TEST(ImageComposite, TheWindowAndAZeroOpacityLimitTheChange)
{
	ImageBuffer frame(desc(4, 1, BitDepth::UInt8));
	fill(frame.view(), {0, 0, 0, 0});
	ImageBuffer overlay(desc(4, 1, BitDepth::Float));
	fill(overlay.view(), {1, 1, 1, 1});
	compositeOver(overlay.view(), 0.0f, frame.view());
	EXPECT_EQ(frame.view().pixel(0, 0)[0], 0);
	compositeOver(overlay.view(), 1.0f, frame.view(), RectI{2, 0, 3, 1});
	EXPECT_EQ(frame.view().pixel(1, 0)[0], 0);
	EXPECT_EQ(frame.view().pixel(2, 0)[0], 255);
	EXPECT_EQ(frame.view().pixel(2, 0)[3], 255);
	EXPECT_EQ(frame.view().pixel(3, 0)[0], 0);
}

TEST(ImageComposite, ComponentLayoutsMix)
{
	ImageBuffer rgbFrame(desc(1, 1, BitDepth::Float, Components::RGB));
	fill(rgbFrame.view(), {1, 1, 1});
	ImageBuffer mask(desc(1, 1, BitDepth::Float, Components::Alpha));
	fill(mask.view(), {0.5f});
	compositeOver(mask.view(), 1.0f, rgbFrame.view());
	EXPECT_FLOAT_EQ(at(rgbFrame.view(), 0, 0, 0), 0.5f) << "an alpha overlay is black";

	ImageBuffer alphaFrame(desc(1, 1, BitDepth::Float, Components::Alpha));
	fill(alphaFrame.view(), {0.5f});
	ImageBuffer opaque(desc(1, 1, BitDepth::Float, Components::RGB));
	fill(opaque.view(), {0.3f, 0.3f, 0.3f});
	compositeOver(opaque.view(), 0.5f, alphaFrame.view());
	EXPECT_FLOAT_EQ(at(alphaFrame.view(), 0, 0, 0), 0.75f) << "an RGB overlay is opaque";
}

TEST(PixelFingerprint, FollowsThePixelsAndTheDescriptionAndNotThePadding)
{
	EXPECT_EQ(pixelFingerprint(ImageView{}), 0u);
	// 7 pixels of 3 bytes leave a tail after the blocks of 32 bytes, and 13 fill one.
	for (const int width : {1, 7, 13}) {
		ImageDesc desc;
		desc.bounds = {2, 1, 2 + width, 4};
		desc.regionOfDefinition = desc.bounds;
		desc.depth = BitDepth::UInt8;
		desc.components = Components::RGB;
		ImageBuffer image(desc);
		const std::uint64_t blank = pixelFingerprint(image.view());
		EXPECT_NE(blank, 0u);
		std::set<std::uint64_t> seen{blank};
		for (int y = 1; y < 4; ++y) {
			for (std::size_t byte = 0; byte < desc.minimumRowBytes(); ++byte) {
				std::uint8_t& value = image.view().pixel(2, y)[byte];
				value = 1;
				EXPECT_TRUE(seen.insert(pixelFingerprint(image.view())).second) << width << " " << y << " " << byte;
				value = 0;
			}
		}
		EXPECT_EQ(pixelFingerprint(image.view()), blank);

		ImageView moved = image.view();
		moved.desc.bounds = {3, 1, 3 + width, 4};
		EXPECT_NE(pixelFingerprint(moved), blank);

		// The same rows, top down, with a gap after each.
		const std::size_t rowBytes = desc.minimumRowBytes();
		std::vector<std::uint8_t> padded(3 * (rowBytes + 5), 0xEE);
		ImageView gaps{desc, padded.data() + 2 * (rowBytes + 5), -static_cast<std::ptrdiff_t>(rowBytes + 5)};
		ASSERT_TRUE(gaps.copyFrom(image.view()).ok());
		EXPECT_EQ(pixelFingerprint(gaps), blank);
	}
}

TEST(ImageAverage, IsTheMeanOfTheStoredValuesInAWindow)
{
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		ImageBuffer image(desc(4, 2, depth));
		for (int x = 0; x < 4; ++x) {
			for (int y = 0; y < 2; ++y) {
				writeComponent(image.view().pixel(x, y), depth, 0, x < 2 ? 1.0f : 0.0f);
				writeComponent(image.view().pixel(x, y), depth, 2, y == 0 ? 1.0f : 0.0f);
				writeComponent(image.view().pixel(x, y), depth, 3, 1.0f);
			}
		}
		EXPECT_EQ(averageColor(image.view()), (RGBA{0.5, 0, 0.5, 1}));
		EXPECT_EQ(averageColor(image.view(), {1, 1, 9, 9}), (RGBA{1.0 / 3, 0, 0, 1}));
		EXPECT_EQ(averageColor(image.view(), {8, 8, 9, 9}), (RGBA{0, 0, 0, 0}));
	}
	ImageBuffer rgb(desc(1, 1, BitDepth::Float, Components::RGB));
	EXPECT_EQ(averageColor(rgb.view()), (RGBA{0, 0, 0, 1}));
	ImageBuffer alpha(desc(1, 1, BitDepth::Float, Components::Alpha));
	writeComponent(alpha.view().pixel(0, 0), BitDepth::Float, 0, 0.5f);
	EXPECT_EQ(averageColor(alpha.view()), (RGBA{0, 0, 0, 0.5}));
	EXPECT_EQ(averageColor(ImageView{}), (RGBA{0, 0, 0, 0}));
}
