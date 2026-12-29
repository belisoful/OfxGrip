// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <gtest/gtest.h>

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Path.hpp>
#include <ofxgrip/core/PixelF.hpp>
#include <ofxgrip/core/Types.hpp>

#include <array>
#include <vector>

using namespace ofxgrip;

namespace {

ImageBuffer imageOf(Components components, BitDepth depth)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {2, 3, 5, 5};
	desc.components = components;
	desc.depth = depth;
	return ImageBuffer(desc);
}

}  // namespace

TEST(PixelF, ReadsAndWritesEachDepthAndLayout)
{
	const PixelF color{1, 0, 1, 1};
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::Half, BitDepth::Float}) {
		ImageBuffer rgba = imageOf(Components::RGBA, depth);
		writePixel(rgba.view(), 4, 4, color);
		EXPECT_EQ(readPixel(rgba.view(), 4, 4), color);
		ImageBuffer rgb = imageOf(Components::RGB, depth);
		writePixel(rgb.view(), 2, 3, {1, 0, 1, 0});
		EXPECT_EQ(readPixel(rgb.view(), 2, 3), color);
		ImageBuffer alpha = imageOf(Components::Alpha, depth);
		writePixel(alpha.view(), 3, 3, color);
		EXPECT_EQ(readPixel(alpha.view(), 3, 3), (PixelF{0, 0, 0, 1}));
	}
}

TEST(PixelF, APlaceOutsideIsTransparentOrTheNearestPixel)
{
	ImageBuffer image = imageOf(Components::RGBA, BitDepth::Float);
	for (int y = 3; y < 5; ++y) {
		for (int x = 2; x < 5; ++x) {
			writePixel(image.view(), x, y, {static_cast<float>(x), static_cast<float>(y), 0, 1});
		}
	}
	writePixel(image.view(), 5, 4, {9, 9, 9, 9});
	writePixel(image.view(), 1, 4, {9, 9, 9, 9});
	EXPECT_EQ(readPixel(image.view(), 5, 4), PixelF{});
	EXPECT_EQ(readPixel(image.view(), 9, 9, PixelEdge::Clamp), (PixelF{4, 4, 0, 1}));
	EXPECT_EQ(readPixel(image.view(), 0, 0, PixelEdge::Clamp), (PixelF{2, 3, 0, 1}));
	EXPECT_EQ(readPixel(ImageView{}, 0, 0, PixelEdge::Clamp), PixelF{});
	writePixel(ImageView{}, 0, 0, {1, 1, 1, 1});
}

TEST(Types, ARegionGrowsByPixelsOfTheRender)
{
	EXPECT_EQ(grownByPixels({10, 10, 20, 20}, {2, 3}, {1, 1}), (RectD{8, 7, 22, 23}));
	EXPECT_EQ(grownByPixels({10, 10, 20, 20}, {2, 3}, {0.5, 0.5}, 2), (RectD{2, 4, 28, 26}));
	EXPECT_EQ(grownByPixels({10, 10, 20, 20}, {2, 3}, {0, 0}, 0), (RectD{8, 7, 22, 23}));
}

TEST(Path, TheCoverageIsAHalfOnTheOutline)
{
	const std::array<Point2D, 4> corners{{{10, 10}, {30, 10}, {30, 30}, {10, 30}}};
	const std::vector<Point2D> outline = PathData::fromLocations(corners, true).flattened();
	EXPECT_FLOAT_EQ(pathCoverage(outline, {20, 20}), 1);
	EXPECT_FLOAT_EQ(pathCoverage(outline, {5, 20}), 0);
	EXPECT_FLOAT_EQ(pathCoverage(outline, {10, 20}), 0.5f);
	// The feather is as wide as it is on its own axis.
	EXPECT_FLOAT_EQ(pathCoverage(outline, {12, 20}, {8, 1}), 0.75f);
	EXPECT_FLOAT_EQ(pathCoverage(outline, {8, 20}, {8, 1}), 0.25f);
	EXPECT_FLOAT_EQ(pathCoverage(outline, {20, 12}, {8, 1}), 1);
	// The corners alone, without the repeated first one, give the same shape.
	EXPECT_FLOAT_EQ(pathCoverage(corners, {10, 20}), 0.5f);
	EXPECT_FLOAT_EQ(pathCoverage(corners, {20, 20}), 1);
	EXPECT_FLOAT_EQ(pathCoverage(std::span<const Point2D>(corners).first(2), {20, 10}), 0);
}
