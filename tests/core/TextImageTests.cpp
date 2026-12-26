// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/TextImage.hpp>

#include <gtest/gtest.h>

using namespace ofxgrip;

namespace {

/*! The rows with any covered pixel, as [first, last], or {-1, -1}. */
std::pair<int, int> inkRows(const ImageBuffer& image)
{
	const ImageView v = image.view();
	int first = -1;
	int last = -1;
	for (int y = v.desc.bounds.y1; y < v.desc.bounds.y2; ++y) {
		for (int x = v.desc.bounds.x1; x < v.desc.bounds.x2; ++x) {
			if (v.pixel(x, y)[3] != 0) {
				first = first < 0 ? y : first;
				last = y;
				break;
			}
		}
	}
	return {first, last};
}

}  // namespace

TEST(TextImage, DrawsNothingForEmptyTextOrNoSize)
{
	EXPECT_FALSE(textImage("").has_value());
	TextStyle none;
	none.size = 0;
	EXPECT_FALSE(textImage("A", none).has_value());
	if (!textRenderingAvailable()) {
		EXPECT_FALSE(textImage("A").has_value());
	}
}

TEST(TextImage, DrawsPremultipliedColorSizedToTheTextAndPadding)
{
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	TextStyle style;
	style.color = {1.0, 0.0, 0.0, 0.5};
	std::optional<ImageBuffer> short_ = textImage("Hi", style, 0);
	std::optional<ImageBuffer> long_ = textImage("Hello, OfxGrip", style, 0);
	ASSERT_TRUE(short_.has_value());
	ASSERT_TRUE(long_.has_value());
	EXPECT_EQ(short_->desc().depth, BitDepth::UInt8);
	EXPECT_EQ(short_->desc().components, Components::RGBA);
	EXPECT_EQ(short_->desc().premultiplication, Premultiplication::Premultiplied);
	EXPECT_GT(long_->desc().bounds.width(), short_->desc().bounds.width());
	EXPECT_EQ(long_->desc().bounds.height(), short_->desc().bounds.height());
	std::optional<ImageBuffer> padded = textImage("Hi", style, 5);
	ASSERT_TRUE(padded.has_value());
	EXPECT_EQ(padded->desc().bounds.width(), short_->desc().bounds.width() + 10);
	EXPECT_EQ(padded->desc().bounds.height(), short_->desc().bounds.height() + 10);

	int covered = 0;
	const ImageView v = long_->view();
	for (int y = v.desc.bounds.y1; y < v.desc.bounds.y2; ++y) {
		for (int x = v.desc.bounds.x1; x < v.desc.bounds.x2; ++x) {
			const std::uint8_t* p = v.pixel(x, y);
			EXPECT_LE(p[0], p[3]);
			EXPECT_EQ(p[1], 0);
			EXPECT_EQ(p[2], 0);
			EXPECT_LE(p[3], 128);
			covered += p[3] >= 127 ? 1 : 0;
		}
	}
	EXPECT_GT(covered, 0);
}

TEST(TextImage, PutsTheFirstLineAtTheTop)
{
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	std::optional<ImageBuffer> one = textImage("Top", {}, 0);
	std::optional<ImageBuffer> two = textImage("Top\n", {}, 0);
	std::optional<ImageBuffer> below = textImage("\nTop", {}, 0);
	ASSERT_TRUE(one && two && below);
	EXPECT_EQ(two->desc().bounds.height(), 2 * one->desc().bounds.height());
	// Row 0 is the bottom: text on the first line inks the upper half.
	const auto [firstTop, lastTop] = inkRows(*two);
	const auto [firstBelow, lastBelow] = inkRows(*below);
	const int half = one->desc().bounds.height();
	EXPECT_GE(firstTop, half);
	EXPECT_LT(lastBelow, half);
	EXPECT_GE(firstBelow, 0);
	EXPECT_GE(lastTop, firstTop);
}

TEST(TextImage, BoldAndItalicChangeTheGlyphs)
{
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	TextStyle plain;
	TextStyle bold = plain;
	bold.bold = true;
	TextStyle missing = plain;
	missing.family = "No Such Family 1234";
	std::optional<ImageBuffer> a = textImage("Wide words", plain, 0);
	std::optional<ImageBuffer> b = textImage("Wide words", bold, 0);
	std::optional<ImageBuffer> c = textImage("Wide words", missing, 0);
	ASSERT_TRUE(a && b && c);
	EXPECT_NE(a->bytes(), b->bytes());
}

TEST(TextImage, DrawsCharactersBeyondAscii)
{
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	const std::optional<ImageBuffer> plain = textImage("Ete", {}, 0);
	const std::optional<ImageBuffer> accented = textImage("\xC3\x89t\xC3\xA9", {}, 0);
	ASSERT_TRUE(plain && accented);
	EXPECT_NEAR(accented->desc().bounds.width(), plain->desc().bounds.width(), 2) << "two bytes make one character";
	EXPECT_GT(inkRows(*accented).second, inkRows(*plain).second) << "the accent lies above the capital";
}

#if defined(__linux__)
TEST(TextImage, ABrokenSequenceDrawsAReplacement)
{
	if (!textRenderingAvailable()) {
		GTEST_SKIP() << "This system has no text renderer";
	}
	const std::optional<ImageBuffer> replacement = textImage("\xEF\xBF\xBD", {}, 0);
	ASSERT_TRUE(replacement.has_value());
	for (const char* broken : {"\xFF", "\xC3", "\xE2\x82", "\xC0", "\xF5"}) {
		const std::optional<ImageBuffer> drawn = textImage(broken, {}, 0);
		ASSERT_TRUE(drawn.has_value());
		EXPECT_EQ(drawn->bytes(), replacement->bytes());
	}
}
#endif
