// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Transform2D.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

namespace {

void expectPoint(const std::optional<Point2D>& point, Point2D expected)
{
	ASSERT_TRUE(point);
	EXPECT_NEAR(point->x, expected.x, 1e-9);
	EXPECT_NEAR(point->y, expected.y, 1e-9);
}

}  // namespace

TEST(Transform2D, TheInnerTransformAppliesFirst)
{
	const Transform2D t = Transform2D::translation({10, 0}) * Transform2D::scaling({2, 3});
	expectPoint(t.apply({1, 1}), {12, 3});
	expectPoint(Transform2D::rotation(90).apply({1, 0}), {0, 1});
	expectPoint(Transform2D::skew({0.5, 0}).apply({1, 2}), {2, 2});
	expectPoint(Transform2D::rotation(180).about({5, 5}).apply({5, 6}), {5, 4});
}

TEST(Transform2D, AQuarterTurnIsExact)
{
	EXPECT_EQ(Transform2D::rotation(90).m, (std::array<double, 9>{0, -1, 0, 1, 0, 0, 0, 0, 1}));
	EXPECT_EQ(Transform2D::rotation(-450), Transform2D::rotation(270));
	EXPECT_TRUE(Transform2D::rotation(720).isIdentity(0));
}

TEST(Transform2D, TheInverseUndoesIt)
{
	const Transform2D t = Transform2D::translation({3, -4}) * Transform2D::rotation(31) * Transform2D::skew({0.2, 0.1}) * Transform2D::scaling({2, 0.5});
	ASSERT_TRUE(t.inverse());
	EXPECT_TRUE((*t.inverse() * t).isIdentity());
	EXPECT_TRUE((t * *t.inverse()).isIdentity());
	EXPECT_FALSE(Transform2D::scaling({0, 1}).inverse());
}

TEST(Transform2D, AScaleOfTheCoordinatesScalesOnlyTheTranslation)
{
	const Transform2D half = (Transform2D::translation({10, 20}) * Transform2D::rotation(30)).inScale({0.5, 0.5});
	const Transform2D expected = Transform2D::translation({5, 10}) * Transform2D::rotation(30);
	for (std::size_t i = 0; i < 9; ++i) {
		EXPECT_NEAR(half.m[i], expected.m[i], 1e-12);
	}
}

TEST(Transform2D, APerspectiveHasNoImageBehindTheViewer)
{
	Transform2D t;
	t.m[6] = -0.1;
	EXPECT_FALSE(t.isAffine());
	expectPoint(t.apply({5, 5}), {10, 10});
	EXPECT_FALSE(t.apply({10, 0}));
	EXPECT_FALSE(t.bounds({0, 0, 20, 20}));
	EXPECT_EQ(t.bounds({0, 0, 5, 1}), (RectD{0, 0, 10, 2}));
}

TEST(Transform2D, TheBoundsHoldEveryCorner)
{
	EXPECT_EQ(Transform2D::rotation(90).bounds({0, 0, 4, 2}), (RectD{-2, 0, 0, 4}));
	EXPECT_EQ(Transform2D::scaling({-1, 1}).bounds({1, 0, 4, 2}), (RectD{-4, 0, -1, 2}));
}
