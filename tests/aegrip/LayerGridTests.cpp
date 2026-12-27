// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/LayerGrid.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip::aegrip;

TEST(LayerGrid, TheFirstRowIsTheTopOfTheLayer)
{
	const LayerGrid grid(RectD{0, 0, 200, 100}, {1, 1}, 1);
	EXPECT_EQ(grid.layerRect(), (PixelRect{0, 0, 200, 100}));
	EXPECT_EQ(grid.toPixels(PixelRect{0, 0, 10, 1}), (RectI{0, 99, 10, 100}));
	EXPECT_EQ(grid.fromPixels(RectI{0, 99, 10, 100}), (PixelRect{0, 0, 10, 1}));
	EXPECT_EQ(grid.toCanonical(Point2D{0, 0}), (Point2D{0, 100}));
	EXPECT_EQ(grid.fromCanonical(Point2D{200, 0}), (Point2D{200, 100}));
}

TEST(LayerGrid, ALayerLiesAnywhereInTheProject)
{
	const LayerGrid grid(RectD{-20, 30, 80, 90}, {0.5, 0.5}, 2);
	// A pixel is two units wide at a pixel aspect of 2, and the scale halves both axes.
	EXPECT_EQ(grid.width(), 25);
	EXPECT_EQ(grid.height(), 30);
	EXPECT_EQ(grid.fromCanonical(Point2D{-20, 90}), (Point2D{0, 0}));
	EXPECT_EQ(grid.fromCanonical(Point2D{80, 30}), (Point2D{25, 30}));
	const Point2D there = grid.toCanonical(Point2D{12.5, 7});
	EXPECT_EQ(grid.fromCanonical(there), (Point2D{12.5, 7}));
	const PixelRect part{3, 4, 9, 11};
	EXPECT_EQ(grid.fromPixels(grid.toPixels(part)), part);
	EXPECT_EQ(grid.fromCanonical(grid.toCanonical(part)), part);
}

TEST(LayerGrid, APartOfAPixelCountsAsAWholeOne)
{
	const LayerGrid grid(RectD{0, 0, 100, 100}, {1, 1}, 1);
	EXPECT_EQ(grid.fromCanonical(RectD{10.2, 10.2, 19.8, 19.8}), (PixelRect{10, 80, 20, 90}));
}
