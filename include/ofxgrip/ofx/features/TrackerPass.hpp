// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TrackerPass.hpp
	@brief The analysis pass that follows an object through a clip, for a native effect.

	Introduced in OfxGrip 0.5.0. The FxGrip adapter runs its tracker parameters itself. A native effect runs
	this pass with the `Analysis` feature, and keeps what it wants of the result: the data in a custom
	parameter, or keyframes of a point.

	@code
	ofxgrip::ObjectTrackerData data;
	data.initialBox = ofxgrip::trackerRegion(params().get(low_), params().get(high_), extent);
	ofxgrip::TrackerPass pass(data);
	if (const ofxgrip::Error e = analysis_->run(*this, request, pass).error) {
	    return e;
	}
	return params().setKeys(center_, pass.centers(extent));
	@endcode

	`ObjectTrackerData` counts a region in fractions of the frame with y up.
*/
#pragma once

#include <ofxgrip/core/ObjectTracker.hpp>
#include <ofxgrip/core/ObjectTrackerData.hpp>
#include <ofxgrip/ofx/features/Analysis.hpp>

#include <map>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! The region between two opposite corners in canonical coordinates, as fractions of a frame's `extent`. */
RectD trackerRegion(const Point2D& corner, const Point2D& opposite, const RectD& extent);

class TrackerPass final : public AnalysisPass {
public:
	/*! Follows the data's initial box with the data's shape and resolution. Samples it has are dropped. */
	explicit TrackerPass(ObjectTrackerData data, TrackerLevel level = TrackerLevel::Accurate);

	/*! The first frame starts the tracker. `Unsupported` on a system without one, and an error for a region
	    it cannot start with. A frame without the object gets no sample. */
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override;

	/*! The settings with a sample for each frame that shows the object. */
	const ObjectTrackerData& data() const noexcept { return data_; }
	/*! The object's center in each frame of the pass, smoothed as the data asks, in canonical coordinates.
	    A frame without a sample keeps the last center. */
	std::vector<std::pair<Time, Point2D>> centers(const RectD& extent) const;
	/*! The object's angle in degrees, counterclockwise. Zeros unless the shape is a quadrilateral. */
	std::vector<std::pair<Time, double>> angles() const;

private:
	ObjectTrackerData data_;
	ObjectTracker tracker_;
	std::map<int, Time> times_;
	bool started_{false};
};

OFXGRIP_NAMESPACE_END
