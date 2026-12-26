// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ObjectTrackerAnalysis.hpp
	@brief Runs an effect's object-tracker parameters through an analysis pass.

	Introduced in OfxGrip 0.5.0. This is the object-tracker half of FxGrip's
	`FxGripTileableEffect+Analyze` and `FxGripObjectTrackerParameter`. The analysis pass creates
	one `ObjectTrackerAnalysis` over the instance's parameters, hands it every frame, and ends it.

	- `begin` reads each enabled tracker parameter's value, drops its samples, and reads its
	  linked corner and anchor points.
	- The first frame seeds each tracker. With both corner points linked, the seed region is the
	  rectangle between them. Otherwise it is the value's `initialBox`.
	- Each later frame adds the tracked sample.
	- `end` writes each value back and keyframes the linked center, angle, and anchor parameters
	  at every analyzed frame. The corner points are the user's region and stay as they are.

	Point parameters hold canonical coordinates. The samples are normalized to the frame, so the
	driver converts through the analyzed frame's region of definition.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/adapters/fxgrip/HostServices.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ObjectTracker.hpp>
#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/core/Types.hpp>

#include <map>
#include <optional>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The driver. Introduced in OfxGrip 0.5.0. */
class ObjectTrackerAnalysis {
public:
	explicit ObjectTrackerAnalysis(ParameterService& parameters);

	/*! Whether the effect has an enabled tracker parameter. */
	bool active() const noexcept { return !trackers_.empty(); }
	/*! The tracker parameters in the pass. */
	std::vector<ParameterId> parameters() const;

	/*! Reads the tracker parameters and the linked points at `time`. */
	void begin(Time time);
	/*! Seeds or advances every tracker. `extent` is the frame's region of definition in canonical
	    coordinates, the space of the point parameters. */
	void analyze(const ImageView& frame, Time time, long frameIndex, const RectD& extent);
	/*! Writes the values and keyframes the linked points. The first failed write is returned
	    after every other write is attempted. */
	Error end();

	/*! A tracker's working value during the pass. */
	const ObjectTrackerData* data(ParameterId id) const;

private:
	struct Tracker {
		ParameterId id{0};
		ObjectTrackerData data;
		ObjectTracker tracker;
		std::optional<Point2D> lowerLeft;
		std::optional<Point2D> upperRight;
		std::map<ParameterId, Point2D> anchorStarts;
		std::optional<long> seedFrame;
		RectD extent;
	};

	Error publish(Tracker& t);

	ParameterService& parameters_;
	std::vector<Tracker> trackers_;
	std::map<long, Time> times_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
