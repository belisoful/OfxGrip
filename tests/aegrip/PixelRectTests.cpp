// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/PixelRect.hpp>

#include <gtest/gtest.h>

#include <limits>

using namespace ofxgrip::aegrip;

TEST(PixelRect, EmptyRectanglesAreEqualAndNeutral)
{
	const PixelRect r{1, 2, 5, 9};
	EXPECT_EQ((PixelRect{3, 3, 3, 9}), PixelRect{});
	EXPECT_EQ(r.unite({}), r);
	EXPECT_EQ(PixelRect{}.unite(r), r);
	EXPECT_TRUE(r.intersect({}).empty());
	EXPECT_TRUE(r.contains({}));
	EXPECT_FALSE(PixelRect{}.contains(r));
	EXPECT_EQ((PixelRect{5, 5, 1, 1}).width(), 0);
}

TEST(PixelRect, GrowingCoversTheAmount)
{
	EXPECT_EQ((PixelRect{0, 0, 10, 10}).grownBy(1.25), (PixelRect{-2, -2, 12, 12}));
	EXPECT_EQ((PixelRect{0, 0, 10, 10}).grownBy(-2), (PixelRect{2, 2, 8, 8}));
	EXPECT_TRUE((PixelRect{0, 0, 10, 10}).grownBy(-5).empty());
	EXPECT_TRUE(PixelRect{}.grownBy(5).empty());
}

TEST(PixelRect, AnEndlessAmountStopsAtTheLimit)
{
	const PixelRect r = PixelRect{0, 0, 10, 10}.grownBy(std::numeric_limits<double>::infinity());
	EXPECT_EQ(r.left, -PixelRect::kFar);
	EXPECT_EQ(r.width(), 2 * PixelRect::kFar);
	EXPECT_EQ((PixelRect{0, 0, 10, 10}).grownBy(std::numeric_limits<double>::quiet_NaN()), (PixelRect{0, 0, 10, 10}));
}

TEST(PixelRect, TheFlipIsItsOwnReverse)
{
	const PixelRect top{2, 0, 6, 10};
	EXPECT_EQ(top.toRectI(100), (RectI{2, 90, 6, 100}));
	EXPECT_EQ(PixelRect::fromRectI(top.toRectI(100), 100), top);
}
