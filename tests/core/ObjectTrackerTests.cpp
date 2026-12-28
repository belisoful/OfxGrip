// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ObjectTracker.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <vector>

using namespace ofxgrip;

namespace {

/*! What the recording engine saw, shared because a factory is a plain function. */
struct Recording {
	std::vector<std::vector<std::uint8_t>> frames;
	int width{0};
	int height{0};
	RectD region;
	bool rotation{false};
	int resets{0};
	bool loseNext{false};
};
Recording gRecording;

class RecordingEngine final : public TrackerEngine {
public:
	std::optional<TrackerSample> start(const TrackerFrame& frame, const RectD& region, bool rotation) override
	{
		record(frame);
		gRecording.region = region;
		gRecording.rotation = rotation;
		box_ = region;
		return TrackerSample{region, rotation ? 0.25 : 0.0, 1.0f};
	}
	std::optional<TrackerSample> track(const TrackerFrame& frame) override
	{
		record(frame);
		if (gRecording.loseNext) {
			return std::nullopt;
		}
		box_ = {box_.x1 + 0.1, box_.y1, box_.x2 + 0.1, box_.y2};
		return TrackerSample{box_, 0.0, 0.5f};
	}
	void reset() override { ++gRecording.resets; }

private:
	static void record(const TrackerFrame& frame)
	{
		gRecording.width = frame.width;
		gRecording.height = frame.height;
		ASSERT_EQ(frame.rowBytes, static_cast<std::size_t>(frame.width) * 4);
		gRecording.frames.emplace_back(frame.pixels, frame.pixels + frame.rowBytes * static_cast<std::size_t>(frame.height));
	}
	RectD box_;
};

std::unique_ptr<TrackerEngine> makeRecordingEngine(TrackerLevel)
{
	return std::make_unique<RecordingEngine>();
}

std::unique_ptr<TrackerEngine> makeNoEngine(TrackerLevel)
{
	return nullptr;
}

/*! Installs a factory for one test and restores the platform's afterward. */
class TrackerFactoryScope {
public:
	explicit TrackerFactoryScope(TrackerEngineFactory factory)
	{
		gRecording = {};
		setTrackerEngineFactory(factory);
	}
	~TrackerFactoryScope() { setTrackerEngineFactory(nullptr); }
	TrackerFactoryScope(const TrackerFactoryScope&) = delete;
	TrackerFactoryScope& operator=(const TrackerFactoryScope&) = delete;
};

ImageBuffer floatFrame(int width, int height, Components components = Components::RGBA)
{
	ImageDesc desc;
	desc.bounds = {10, 20, 10 + width, 20 + height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::Float;
	desc.components = components;
	return ImageBuffer(desc);
}

void setFloat(ImageBuffer& image, int x, int y, std::initializer_list<float> values)
{
	std::uint8_t* p = image.view().pixel(x, y);
	std::size_t i = 0;
	for (float v : values) {
		std::memcpy(p + i * sizeof(float), &v, sizeof(float));
		++i;
	}
}

#if defined(__APPLE__)
/*! An 8-bit RGBA frame, black, with a white axis-aligned square of side `side` at (x, y). */
ImageBuffer squareFrame(int width, int height, int x, int y, int side)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	ImageBuffer image(desc);
	const ImageView v = image.view();
	for (int py = 0; py < height; ++py) {
		for (int px = 0; px < width; ++px) {
			const bool inside = px >= x && px < x + side && py >= y && py < y + side;
			std::uint8_t* p = v.pixel(px, py);
			p[0] = p[1] = p[2] = inside ? 255 : 0;
			p[3] = 255;
		}
	}
	return image;
}

/*! A frame with a white square of side `side` centered at (cx, cy), turned by `angle` radians. */
ImageBuffer turnedSquareFrame(int width, int height, double cx, double cy, double side, double angle)
{
	ImageDesc desc;
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	ImageBuffer image(desc);
	const ImageView v = image.view();
	const double c = std::cos(-angle);
	const double s = std::sin(-angle);
	for (int py = 0; py < height; ++py) {
		for (int px = 0; px < width; ++px) {
			const double dx = px + 0.5 - cx;
			const double dy = py + 0.5 - cy;
			const double u = dx * c - dy * s;
			const double w = dx * s + dy * c;
			const bool inside = std::abs(u) <= side / 2 && std::abs(w) <= side / 2;
			std::uint8_t* p = v.pixel(px, py);
			p[0] = p[1] = p[2] = inside ? 255 : 0;
			p[3] = 255;
		}
	}
	return image;
}
#endif

}  // namespace

TEST(ObjectTracker, HandsTheEngineTopDownEightBitFrames)
{
	TrackerFactoryScope scope(makeRecordingEngine);
	ObjectTracker tracker(TrackerLevel::Fast);
	ASSERT_TRUE(tracker.available());
	EXPECT_EQ(tracker.level(), TrackerLevel::Fast);

	ImageBuffer frame = floatFrame(2, 2);
	setFloat(frame, 10, 20, {1.0f, 0.0f, 0.0f, 1.0f});   // bottom left
	setFloat(frame, 11, 20, {0.0f, 1.0f, 0.0f, 1.0f});   // bottom right
	setFloat(frame, 10, 21, {0.0f, 0.0f, 0.5f, 1.0f});   // top left
	setFloat(frame, 11, 21, {2.0f, -1.0f, 1.0f, 0.0f});  // top right, out of range
	const RectD region{0.25, 0.25, 0.75, 0.5};
	ASSERT_TRUE(tracker.start(frame.view(), region));
	ASSERT_EQ(gRecording.frames.size(), 1u);
	EXPECT_EQ(gRecording.width, 2);
	EXPECT_EQ(gRecording.height, 2);
	EXPECT_EQ(gRecording.region, region);
	EXPECT_FALSE(gRecording.rotation);
	const std::vector<std::uint8_t> expected{
		0, 0, 128, 255, 255, 0, 255, 255,  // the top row first
		255, 0, 0, 255, 0, 255, 0, 255,
	};
	EXPECT_EQ(gRecording.frames[0], expected);
}

TEST(ObjectTracker, ReadsAnAlphaFrameAsGray)
{
	TrackerFactoryScope scope(makeRecordingEngine);
	ObjectTracker tracker;
	ImageBuffer frame = floatFrame(1, 1, Components::Alpha);
	setFloat(frame, 10, 20, {1.0f});
	ASSERT_TRUE(tracker.start(frame.view(), {0, 0, 1, 1}));
	const std::vector<std::uint8_t> expected{255, 255, 255, 255};
	EXPECT_EQ(gRecording.frames[0], expected);
}

TEST(ObjectTracker, KeepsTheLatestSampleAndForgetsItOnReset)
{
	TrackerFactoryScope scope(makeRecordingEngine);
	ObjectTracker tracker;
	ImageBuffer frame = floatFrame(4, 4);
	EXPECT_FALSE(tracker.track(frame.view()).has_value());
	EXPECT_FALSE(tracker.start(frame.view(), {0.5, 0.5, 0.5, 0.9}));
	EXPECT_TRUE(gRecording.frames.empty());

	tracker.tracksRotation = true;
	ASSERT_TRUE(tracker.start(frame.view(), {0.1, 0.2, 0.3, 0.4}));
	EXPECT_TRUE(gRecording.rotation);
	ASSERT_TRUE(tracker.lastSample().has_value());
	EXPECT_DOUBLE_EQ(tracker.lastSample()->rotation, 0.25);

	const std::optional<TrackerSample> moved = tracker.track(frame.view());
	ASSERT_TRUE(moved.has_value());
	EXPECT_NEAR(moved->center().x, 0.3, 1e-12);
	EXPECT_NEAR(moved->center().y, 0.3, 1e-12);
	EXPECT_FLOAT_EQ(moved->confidence, 0.5f);
	EXPECT_EQ(tracker.lastSample(), moved);

	gRecording.loseNext = true;
	EXPECT_FALSE(tracker.track(frame.view()).has_value());
	EXPECT_EQ(tracker.lastSample(), moved);

	const int resets = gRecording.resets;
	tracker.reset();
	EXPECT_EQ(gRecording.resets, resets + 1);
	EXPECT_FALSE(tracker.lastSample().has_value());
	EXPECT_FALSE(tracker.track(frame.view()).has_value());
}

TEST(ObjectTracker, AveragesBlocksAtHalfResolution)
{
	TrackerFactoryScope scope(makeRecordingEngine);
	ObjectTracker tracker;
	tracker.halfResolution = true;
	ImageBuffer frame = floatFrame(4, 2);
	setFloat(frame, 10, 20, {1.0f, 0.0f, 0.0f, 1.0f});
	setFloat(frame, 11, 21, {1.0f, 0.0f, 0.0f, 1.0f});
	setFloat(frame, 13, 21, {0.0f, 1.0f, 0.0f, 1.0f});
	ASSERT_TRUE(tracker.start(frame.view(), {0, 0, 1, 1}));
	EXPECT_EQ(gRecording.width, 2);
	EXPECT_EQ(gRecording.height, 1);
	const std::vector<std::uint8_t> expected{128, 0, 0, 255, 0, 64, 0, 255};
	EXPECT_EQ(gRecording.frames[0], expected);
}

TEST(ObjectTracker, IsUnavailableWithoutAnEngine)
{
	TrackerFactoryScope scope(makeNoEngine);
	ObjectTracker tracker;
	EXPECT_FALSE(tracker.available());
	ImageBuffer frame = floatFrame(2, 2);
	EXPECT_FALSE(tracker.start(frame.view(), {0, 0, 1, 1}));
	EXPECT_FALSE(tracker.track(frame.view()).has_value());
	tracker.reset();
	ObjectTracker moved = std::move(tracker);
	EXPECT_FALSE(moved.available());
}

TEST(ObjectTracker, TheMacFollowsAMovingSquareWithVision)
{
#if !defined(__APPLE__)
	GTEST_SKIP() << "Vision is the Mac's engine";
#else
	ObjectTracker tracker(TrackerLevel::Accurate);
	ASSERT_TRUE(tracker.available());
	constexpr int kSize = 256;
	constexpr int kSide = 48;
	// Row 0 is the bottom, so the square's normalized box matches its pixel box.
	const RectD seed{80.0 / kSize, 100.0 / kSize, (80.0 + kSide) / kSize, (100.0 + kSide) / kSize};
	ImageBuffer first = squareFrame(kSize, kSize, 80, 100, kSide);
	ASSERT_TRUE(tracker.start(first.view(), seed));
	EXPECT_EQ(tracker.lastSample()->box, seed);

	std::optional<TrackerSample> sample;
	for (int step = 1; step <= 6; ++step) {
		ImageBuffer next = squareFrame(kSize, kSize, 80 + 4 * step, 100 + 2 * step, kSide);
		sample = tracker.track(next.view());
		ASSERT_TRUE(sample.has_value()) << "lost at step " << step;
	}
	const double expectedX = (80.0 + 24.0 + kSide / 2.0) / kSize;
	const double expectedY = (100.0 + 12.0 + kSide / 2.0) / kSize;
	EXPECT_NEAR(sample->center().x, expectedX, 0.03);
	EXPECT_NEAR(sample->center().y, expectedY, 0.03);
	EXPECT_EQ(sample->rotation, 0.0);
#endif
}

TEST(ObjectTracker, TheMacTracksARectanglesTurnWithVision)
{
#if !defined(__APPLE__)
	GTEST_SKIP() << "Vision is the Mac's engine";
#else
	ObjectTracker tracker(TrackerLevel::Accurate);
	tracker.tracksRotation = true;
	constexpr int kSize = 256;
	const double angle = 0.2;
	ImageBuffer first = turnedSquareFrame(kSize, kSize, 128, 128, 90, angle);
	ASSERT_TRUE(tracker.start(first.view(), {0.25, 0.25, 0.75, 0.75}));
	ASSERT_TRUE(tracker.lastSample().has_value());
	const TrackerSample seed = *tracker.lastSample();
	EXPECT_NEAR(seed.center().x, 0.5, 0.03);
	EXPECT_NEAR(seed.center().y, 0.5, 0.03);
	// Any edge of a square reads as its top edge, so compare the angle modulo a quarter turn.
	const auto quarterTurnError = [](double measured, double expected) {
		const double quarter = std::numbers::pi / 2;
		const double d = std::remainder(measured - expected, quarter);
		return std::abs(d);
	};
	if (seed.rotation == 0.0) {
		GTEST_SKIP() << "Vision found no rectangle on this system";
	}
	EXPECT_LT(quarterTurnError(seed.rotation, angle), 0.05);

	std::optional<TrackerSample> next;
	for (int step = 1; step <= 5; ++step) {
		ImageBuffer turned = turnedSquareFrame(kSize, kSize, 128 + step, 128 - step, 90, angle + 0.02 * step);
		next = tracker.track(turned.view());
		ASSERT_TRUE(next.has_value()) << "lost at step " << step;
	}
	// Vision's rectangle tracker trails a steady turn by a few hundredths of a radian.
	EXPECT_GT(next->rotation, seed.rotation + 0.02);
	EXPECT_LT(quarterTurnError(next->rotation, angle + 0.1), 0.1);
#endif
}

TEST(ObjectTracker, ANanCountsAsZeroInTheHalfResolutionBlock)
{
	const TrackerFactoryScope scope(&makeRecordingEngine);
	ImageBuffer image = floatFrame(2, 2);
	for (int y = 20; y < 22; ++y) {
		for (int x = 10; x < 12; ++x) {
			setFloat(image, x, y, {1, 1, 1, 1});
		}
	}
	setFloat(image, 10, 20, {std::numeric_limits<float>::quiet_NaN(), 1, 1, 1});
	ObjectTracker tracker;
	tracker.halfResolution = true;
	ASSERT_TRUE(tracker.start(image.view(), {0, 0, 1, 1}));
	const std::vector<std::uint8_t>& seen = gRecording.frames.at(0);
	EXPECT_EQ(std::vector<int>(seen.begin(), seen.begin() + 4), (std::vector<int>{191, 255, 255, 255}));
}
