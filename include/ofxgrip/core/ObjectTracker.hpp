// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ObjectTracker.hpp
	@brief Tracks one object's region across a sequence of frames.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripObjectTracker`. The tracker starts on a
	frame with a region, then advances one frame per call and feeds each result into the next.
	Frames arrive in temporal order. A region is normalized to the frame with a lower-left origin,
	the convention of OpenFX canonical space and of Vision.

	The work happens in a `TrackerEngine`:

	- macOS: Vision (`VNTrackObjectRequest`, and `VNTrackRectangleRequest` when rotation is
	  tracked), from the Mac platform module.
	- Elsewhere: the engine a provider registers with `setTrackerEngineFactory`, for example a
	  model through the inference seam. Without one, `ObjectTracker::available` is false.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <memory>
#include <optional>

OFXGRIP_NAMESPACE_BEGIN

/*! The tracker's search effort. Introduced in OfxGrip 0.5.0. */
enum class TrackerLevel : std::uint8_t {
	Fast = 0,
	Accurate = 1,
};

/*! One frame's result. Introduced in OfxGrip 0.5.0. */
struct TrackerSample {
	/*! The region, normalized, with a lower-left origin. */
	RectD box;
	/*! Radians, counterclockwise. Zero unless rotation is tracked. */
	double rotation{0};
	/*! 0 to 1. */
	float confidence{0};

	Point2D center() const noexcept { return {(box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2}; }
	bool operator==(const TrackerSample&) const = default;
};

/*! A frame as an engine reads it: 8-bit RGBA, unpremultiplied alpha ignored, the top row first.
    The pointer is valid for the call only. */
struct TrackerFrame {
	const std::uint8_t* pixels{nullptr};
	int width{0};
	int height{0};
	std::size_t rowBytes{0};
};

/*! The platform's tracking. Introduced in OfxGrip 0.5.0. */
class TrackerEngine {
public:
	virtual ~TrackerEngine() = default;
	/*! Seeds the sequence. With `rotation`, the engine looks for a rectangle in the region and
	    tracks its angle, and tracks the region alone when it finds none. Nothing on failure. */
	virtual std::optional<TrackerSample> start(const TrackerFrame& frame, const RectD& region, bool rotation) = 0;
	/*! Advances one frame. Nothing when the object is lost. */
	virtual std::optional<TrackerSample> track(const TrackerFrame& frame) = 0;
	/*! Forgets the sequence. */
	virtual void reset() = 0;
};

/*! Makes an engine at a level. */
using TrackerEngineFactory = std::unique_ptr<TrackerEngine> (*)(TrackerLevel level);

/*! Replaces the platform's engine, or restores it with null. For a provider and for tests.
    Introduced in OfxGrip 0.5.0. */
void setTrackerEngineFactory(TrackerEngineFactory factory) noexcept;

/*! The tracker. Not thread-safe: one sequence runs on one thread at a time.
    Introduced in OfxGrip 0.5.0. */
class ObjectTracker {
public:
	explicit ObjectTracker(TrackerLevel level = TrackerLevel::Accurate);
	~ObjectTracker();
	ObjectTracker(ObjectTracker&&) noexcept;
	ObjectTracker& operator=(ObjectTracker&&) noexcept;

	/*! Whether an engine exists on this system. */
	bool available() const noexcept { return engine_ != nullptr; }
	TrackerLevel level() const noexcept { return level_; }
	/*! Tracks a rectangle's angle. Read at `start`. */
	bool tracksRotation{false};
	/*! Hands the engine frames at half the width and height. The samples stay normalized, so
	    they do not change scale. */
	bool halfResolution{false};

	/*! Seeds the tracker with the first frame and the region. False without an engine, with an
	    empty region, or with an unreadable frame. */
	bool start(const ImageView& frame, const RectD& region);
	/*! Advances one frame. Nothing when the object is lost, before `start`, or on failure. */
	std::optional<TrackerSample> track(const ImageView& frame);
	/*! Forgets the sequence and the last sample. */
	void reset();
	/*! The latest sample: the seed after `start`, then each tracked frame's. */
	const std::optional<TrackerSample>& lastSample() const noexcept { return last_; }

private:
	TrackerLevel level_;
	std::unique_ptr<TrackerEngine> engine_;
	std::optional<TrackerSample> last_;
	bool started_{false};
};

OFXGRIP_NAMESPACE_END
