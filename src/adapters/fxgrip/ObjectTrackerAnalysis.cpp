// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/ObjectTrackerAnalysis.hpp>

#include <ofxgrip/adapters/fxgrip/Manifest.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

std::optional<Point2D> pointAt(ParameterService& parameters, ParameterId id, Time time)
{
	if (id == 0) {
		return std::nullopt;
	}
	Value value;
	if (parameters.get(id, time, value)) {
		return std::nullopt;
	}
	if (const Point2D* p = value.tryAs<Point2D>()) {
		return *p;
	}
	return std::nullopt;
}

Point2D normalized(Point2D canonical, const RectD& extent)
{
	const double width = extent.width() > 0 ? extent.width() : 1.0;
	const double height = extent.height() > 0 ? extent.height() : 1.0;
	return {(canonical.x - extent.x1) / width, (canonical.y - extent.y1) / height};
}

Point2D canonical(Point2D normal, const RectD& extent)
{
	return {extent.x1 + normal.x * extent.width(), extent.y1 + normal.y * extent.height()};
}

void keep(Error& first, Error e)
{
	if (e && !first) {
		first = std::move(e);
	}
}

}  // namespace

ObjectTrackerAnalysis::ObjectTrackerAnalysis(ParameterService& parameters) : parameters_(parameters) {}

std::vector<ParameterId> ObjectTrackerAnalysis::parameters() const
{
	std::vector<ParameterId> out;
	for (const Tracker& t : trackers_) {
		out.push_back(t.id);
	}
	return out;
}

void ObjectTrackerAnalysis::begin(Time time)
{
	trackers_.clear();
	times_.clear();
	for (ParameterId id : parameters_.ids()) {
		const ParameterSpec* spec = parameters_.spec(id);
		if (spec == nullptr || spec->type != ParameterType::ObjectTracker) {
			continue;
		}
		Value value;
		ObjectTrackerData data;
		if (!parameters_.getCurrent(id, value)) {
			if (const std::string* text = value.tryAs<std::string>()) {
				// A value this build cannot read starts over from the defaults.
				(void)ObjectTrackerData::fromText(*text, data);
			}
		}
		if (!data.enabled) {
			continue;
		}
		data.removeAllSamples();
		Tracker t{id, std::move(data), ObjectTracker(TrackerLevel::Accurate), {}, {}, {}, {}, {}};
		t.tracker.tracksRotation = t.data.shape == TrackerShape::Quadrilateral;
		t.tracker.halfResolution = t.data.resolution == TrackerResolution::Half;
		t.lowerLeft = pointAt(parameters_, t.data.lowerLeftParameter, time);
		t.upperRight = pointAt(parameters_, t.data.upperRightParameter, time);
		for (ParameterId anchor : t.data.anchorParameters) {
			if (std::optional<Point2D> p = pointAt(parameters_, anchor, time)) {
				t.anchorStarts[anchor] = *p;
			}
		}
		trackers_.push_back(std::move(t));
	}
}

void ObjectTrackerAnalysis::analyze(const ImageView& frame, Time time, long frameIndex, const RectD& extent)
{
	times_[frameIndex] = time;
	const int index = static_cast<int>(frameIndex);
	for (Tracker& t : trackers_) {
		if (!t.seedFrame) {
			t.extent = extent;
			if (t.lowerLeft && t.upperRight) {
				const Point2D a = normalized(*t.lowerLeft, extent);
				const Point2D b = normalized(*t.upperRight, extent);
				t.data.initialBox = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
			}
			t.seedFrame = frameIndex;
			// The user's region is the first sample, whether or not an engine exists. It takes the
			// angle of the rectangle a quadrilateral tracker found, so the angle does not jump at
			// the second frame. FxGrip stores zero there.
			(void)t.tracker.start(frame, t.data.initialBox);
			const double rotation = t.tracker.lastSample() ? t.tracker.lastSample()->rotation : 0.0;
			t.data.setSample(index, TrackerSample{t.data.initialBox, rotation, 1.0f});
			continue;
		}
		if (std::optional<TrackerSample> sample = t.tracker.track(frame)) {
			t.data.setSample(index, *sample);
		}
	}
}

Error ObjectTrackerAnalysis::end()
{
	Error first;
	for (Tracker& t : trackers_) {
		keep(first, parameters_.setCurrent(t.id, Value(t.data.toText())));
		keep(first, publish(t));
	}
	return first;
}

Error ObjectTrackerAnalysis::publish(Tracker& t)
{
	Error first;
	if (!t.seedFrame) {
		return first;
	}
	const int seed = static_cast<int>(*t.seedFrame);
	for (int frame : t.data.sampleFrames()) {
		const auto time = times_.find(frame);
		if (time == times_.end()) {
			continue;
		}
		const std::optional<TrackerTransform> transform = t.data.transformAt(frame);
		if (!transform) {
			continue;
		}
		if (t.data.angleParameter != 0) {
			keep(first, parameters_.set(t.data.angleParameter, time->second, Value(transform->rotation * 180.0 / std::numbers::pi)));
		}
		if (t.data.centerParameter != 0) {
			keep(first, parameters_.set(t.data.centerParameter, time->second, Value(canonical(transform->location, t.extent))));
		}
		for (const auto& [anchor, start] : t.anchorStarts) {
			if (std::optional<Point2D> moved = t.data.anchorAt(frame, normalized(start, t.extent), seed)) {
				keep(first, parameters_.set(anchor, time->second, Value(canonical(*moved, t.extent))));
			}
		}
	}
	return first;
}

const ObjectTrackerData* ObjectTrackerAnalysis::data(ParameterId id) const
{
	for (const Tracker& t : trackers_) {
		if (t.id == id) {
			return &t.data;
		}
	}
	return nullptr;
}

OFXGRIP_FXGRIP_NAMESPACE_END
