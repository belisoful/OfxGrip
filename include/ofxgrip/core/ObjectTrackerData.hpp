// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ObjectTrackerData.hpp
	@brief The value of an object-tracker parameter: its configuration, its region, and its samples.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripObjectTrackerData`. The value carries the
	whole tracker state, so it saves with the host document and travels in a preset. The
	configuration is set at design time and edited in the inspector. `initialBox` is the region
	the user places. The analysis pass writes one sample per frame.

	- Samples are sparse. A frame without a sample reads the latest sample before it.
	- With `smoothing` above zero, a frame's box and rotation average the samples within
	  `smoothing` frames on each side.
	- Coordinates are normalized to the frame with a lower-left origin.
	- OpenFX has no tracker parameter. The parameter lowers to a Custom parameter holding base64
	  of `encode`.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/ObjectTracker.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The tracked region's shape. Introduced in OfxGrip 0.5.0. */
enum class TrackerShape : std::uint8_t {
	/*! An axis-aligned box. */
	Rectangle = 0,
	/*! A rectangle that turns. Its rotation drives the angle parameter. */
	Quadrilateral = 1,
};

/*! What the region drives. Introduced in OfxGrip 0.5.0. */
enum class TrackerBehavior : std::uint8_t {
	PositionOnly = 0,
	PositionAndScale = 1,
};

/*! The analysis resolution. Introduced in OfxGrip 0.5.0. */
enum class TrackerResolution : std::uint8_t {
	Full = 0,
	/*! Half the frame's width and height, for speed on large frames. */
	Half = 1,
};

/*! A resolved transform: the box center, its size, and the rotation. Introduced in OfxGrip 0.5.0. */
struct TrackerTransform {
	Point2D location;
	double rotation{0};
	double width{0};
	double height{0};
	bool operator==(const TrackerTransform&) const = default;
};

/*! The tracker parameter's value. Introduced in OfxGrip 0.5.0. */
class ObjectTrackerData {
public:
	std::string label;
	TrackerShape shape{TrackerShape::Rectangle};
	TrackerBehavior behavior{TrackerBehavior::PositionAndScale};
	TrackerResolution resolution{TrackerResolution::Full};
	/*! The half-window, in frames, of the box smoother. 0 turns smoothing off. */
	int smoothing{0};
	/*! Analyzes the layers beneath this effect with it. */
	bool includeLeadingFilters{false};
	/*! Takes part in the analysis pass. */
	bool enabled{true};
	/*! The user-placed region. It seeds the tracker unless both corner parameters are linked. */
	RectD initialBox{0.4, 0.4, 0.6, 0.6};
	/*! The point parameter on the region's lower-left corner, or 0. */
	ParameterId lowerLeftParameter{0};
	/*! The point parameter on the region's upper-right corner, or 0. */
	ParameterId upperRightParameter{0};
	/*! The point parameter driven to the box center each frame, or 0. */
	ParameterId centerParameter{0};
	/*! Point parameters that ride with the object, keeping their offset from the center scaled
	    by the box's size change. */
	std::vector<ParameterId> anchorParameters;
	/*! The angle parameter driven in degrees by the quadrilateral's rotation, or 0. */
	ParameterId angleParameter{0};

	std::size_t sampleCount() const noexcept { return samples_.size(); }
	/*! The first sample's frame: the seed frame. */
	std::optional<int> seedFrame() const noexcept;
	/*! The sampled frames, ascending. */
	std::vector<int> sampleFrames() const;
	/*! The sample a frame holds. */
	std::optional<TrackerSample> sampleAt(int frame) const;
	/*! Records a frame's sample, replacing the one there. */
	void setSample(int frame, const TrackerSample& sample);
	/*! Removes a frame's sample. */
	void removeSample(int frame);
	/*! The sample at the greatest frame at or before `frame`. */
	std::optional<TrackerSample> latestSampleAtOrBefore(int frame) const;
	/*! Removes every sample and keeps the configuration. */
	void removeAllSamples() noexcept { samples_.clear(); }

	/*! The transform at a frame, held forward across gaps and smoothed. Nothing before the first
	    sample. */
	std::optional<TrackerTransform> transformAt(int frame) const;
	/*! The resolved box at a frame, whose corners and center drive the linked points. */
	std::optional<RectD> boxAt(int frame) const;
	/*! An anchor's position at a frame. It keeps its offset from the center at `seedFrame`,
	    scaled on each axis by the box's size change since then. Nothing when either frame has
	    no transform or the seed box is empty. */
	std::optional<Point2D> anchorAt(int frame, Point2D initialAnchor, int seedFrame) const;

	/*! The binary form, magic `OGOT`. */
	Bytes encode() const;
	/*! Reads a value `encode` wrote. Other bytes leave `out` at its defaults and return an error. */
	static Error decode(std::span<const std::uint8_t> bytes, ObjectTrackerData& out);
	/*! Reads base64 of `encode`. Empty text reads as the defaults. */
	static Error fromText(std::string_view text, ObjectTrackerData& out);
	/*! Base64 of `encode`. */
	std::string toText() const;

	bool operator==(const ObjectTrackerData&) const = default;

private:
	std::map<int, TrackerSample> samples_;
};

OFXGRIP_NAMESPACE_END
