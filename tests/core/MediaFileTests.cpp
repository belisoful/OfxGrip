// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The system's image and movie readers over two small files: an image of four colored quarters, and a
// movie of a second with a white upper half over red, and over blue from the middle on.
#include <ofxgrip/core/MediaFile.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ofxgrip;

namespace {

const std::filesystem::path kFolder = OFXGRIP_MEDIA_FIXTURES;

[[maybe_unused]] std::array<int, 4> pixelOf(const ImageBuffer& image, int x, int y)
{
	const std::uint8_t* p = image.view().pixel(x, y);
	return {p[0], p[1], p[2], p[3]};
}

#if defined(__APPLE__) || defined(_WIN32)

/*! Which of white, red, and blue a color of the movie is. */
char tone(const std::array<int, 4>& color)
{
	const bool red = color[0] > 180;
	const bool green = color[1] > 180;
	const bool blue = color[2] > 180;
	return red && green && blue ? 'w' : red && !green && !blue ? 'r' : blue && !red && !green ? 'b' : '?';
}

/*! The tones of the picture's lower and upper half. */
std::string tones(const std::optional<ImageBuffer>& picture)
{
	if (!picture) {
		return "none";
	}
	const RectI bounds = picture->desc().bounds;
	return {tone(pixelOf(*picture, bounds.width() / 2, bounds.height() / 4)), tone(pixelOf(*picture, bounds.width() / 2, bounds.height() * 3 / 4))};
}

#endif

}  // namespace

#if defined(__APPLE__) || defined(_WIN32)

TEST(MediaFile, AnImageComesWithItsBottomRowFirst)
{
	const std::optional<ImageBuffer> image = readImageFile(kFolder / "quarters.png", 320);
	ASSERT_TRUE(image.has_value());
	// A small image keeps its size.
	EXPECT_EQ(image->desc().bounds, (RectI{0, 0, 8, 4}));
	EXPECT_EQ(image->desc().depth, BitDepth::UInt8);
	EXPECT_EQ(pixelOf(*image, 1, 3), (std::array<int, 4>{255, 0, 0, 255}));
	EXPECT_EQ(pixelOf(*image, 6, 3), (std::array<int, 4>{0, 255, 0, 255}));
	EXPECT_EQ(pixelOf(*image, 1, 0), (std::array<int, 4>{0, 0, 255, 255}));
	EXPECT_EQ(pixelOf(*image, 6, 0), (std::array<int, 4>{0, 0, 0, 0}));
}

TEST(MediaFile, ALargeImageIsReduced)
{
	const std::optional<ImageBuffer> image = readImageFile(kFolder / "quarters.png", 4);
	ASSERT_TRUE(image.has_value());
	EXPECT_EQ(image->desc().bounds, (RectI{0, 0, 4, 2}));
	EXPECT_GT(pixelOf(*image, 0, 1)[0], 180);
	EXPECT_LT(pixelOf(*image, 3, 0)[3], 80);
}

TEST(MediaFile, AFileThatIsNoMediaGivesNothing)
{
	const std::filesystem::path text = std::filesystem::path(ofxgrip::testing::testBuildRoot()) / ("no-media-" + ofxgrip::testing::currentTestTag() + ".png");
	std::ofstream(text) << "no picture";
	EXPECT_FALSE(readImageFile(text, 320).has_value());
	EXPECT_EQ(openMovieFile(text, 320), nullptr);
	EXPECT_FALSE(readImageFile(kFolder / "missing.png", 320).has_value());
	EXPECT_EQ(openMovieFile(kFolder / "missing.mp4", 320), nullptr);
	EXPECT_FALSE(readImageFile(kFolder / "quarters.png", 0).has_value());
	EXPECT_EQ(openMovieFile(kFolder / "two-colors.mp4", 0), nullptr);
}

TEST(MediaFile, AMovieGivesThePictureOfATime)
{
	// The preset browser reads on a thread of its own.
	std::thread([] {
		const std::unique_ptr<MovieReader> movie = openMovieFile(kFolder / "two-colors.mp4", 320);
		ASSERT_NE(movie, nullptr);
		EXPECT_NEAR(movie->duration(), 1.0, 0.05);
		const std::optional<ImageBuffer> first = movie->pictureAt(0);
		ASSERT_TRUE(first.has_value());
		EXPECT_EQ(first->desc().bounds, (RectI{0, 0, 64, 32}));
		EXPECT_EQ(pixelOf(*first, 3, 3)[3], 255);
		EXPECT_EQ(tones(first), "rw");
		EXPECT_EQ(tones(movie->pictureAt(0.45)), "rw");
		EXPECT_EQ(tones(movie->pictureAt(0.55)), "bw");
		EXPECT_EQ(tones(movie->pictureAt(0.95)), "bw");
		// Back to the start, as a loop does.
		EXPECT_EQ(tones(movie->pictureAt(0.05)), "rw");
	}).join();
}

TEST(MediaFile, AMoviesPicturesAreReduced)
{
	const std::unique_ptr<MovieReader> movie = openMovieFile(kFolder / "two-colors.mp4", 16);
	ASSERT_NE(movie, nullptr);
	const std::optional<ImageBuffer> picture = movie->pictureAt(0.7);
	ASSERT_TRUE(picture.has_value());
	EXPECT_EQ(picture->desc().bounds, (RectI{0, 0, 16, 8}));
	EXPECT_EQ(tones(picture), "bw");
}

#else

TEST(MediaFile, NothingReadsMediaHere)
{
	EXPECT_FALSE(readImageFile(kFolder / "quarters.png", 320).has_value());
	EXPECT_EQ(openMovieFile(kFolder / "two-colors.mp4", 320), nullptr);
}

#endif
