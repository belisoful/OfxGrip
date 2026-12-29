// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/features/TrackerPass.hpp>

#include <algorithm>
#include <numbers>

OFXGRIP_NAMESPACE_BEGIN

RectD trackerRegion(const Point2D& corner, const Point2D& opposite, const RectD& extent)
{
	const double width = extent.width() > 0 ? extent.width() : 1.0;
	const double height = extent.height() > 0 ? extent.height() : 1.0;
	return {(std::min(corner.x, opposite.x) - extent.x1) / width, (std::min(corner.y, opposite.y) - extent.y1) / height,
	        (std::max(corner.x, opposite.x) - extent.x1) / width, (std::max(corner.y, opposite.y) - extent.y1) / height};
}

TrackerPass::TrackerPass(ObjectTrackerData data, TrackerLevel level) : data_(std::move(data)), tracker_(level)
{
	data_.removeAllSamples();
	tracker_.tracksRotation = data_.shape == TrackerShape::Quadrilateral;
	tracker_.halfResolution = data_.resolution == TrackerResolution::Half;
}

Error TrackerPass::analyze(const ImageView& frame, Time time, long frameIndex, Bytes&, bool&)
{
	const int index = static_cast<int>(frameIndex);
	times_[index] = time;
	if (!started_) {
		if (!tracker_.start(frame, data_.initialBox)) {
			return Error::make(ErrorCode::Unsupported, tracker_.available() ? "The tracker cannot start with this region." : "This system has no object tracker.");
		}
		started_ = true;
		// The user's region is the first sample. It takes the angle the tracker found, so that the angle does
		// not jump at the second frame.
		const double rotation = tracker_.lastSample() ? tracker_.lastSample()->rotation : 0.0;
		data_.setSample(index, TrackerSample{data_.initialBox, rotation, 1.0f});
		return Error::none();
	}
	if (const std::optional<TrackerSample> sample = tracker_.track(frame)) {
		data_.setSample(index, *sample);
	}
	return Error::none();
}

std::vector<std::pair<Time, Point2D>> TrackerPass::centers(const RectD& extent) const
{
	std::vector<std::pair<Time, Point2D>> out;
	for (const auto& [index, time] : times_) {
		if (const std::optional<TrackerTransform> transform = data_.transformAt(index)) {
			out.emplace_back(time, Point2D{extent.x1 + transform->location.x * extent.width(), extent.y1 + transform->location.y * extent.height()});
		}
	}
	return out;
}

std::vector<std::pair<Time, double>> TrackerPass::angles() const
{
	std::vector<std::pair<Time, double>> out;
	for (const auto& [index, time] : times_) {
		if (const std::optional<TrackerTransform> transform = data_.transformAt(index)) {
			out.emplace_back(time, transform->rotation * 180.0 / std::numbers::pi);
		}
	}
	return out;
}

OFXGRIP_NAMESPACE_END
