// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ObjectTrackerData.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <algorithm>
#include <iterator>
#include <limits>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGOT";
constexpr std::uint32_t kVersion = 1;

void writeRect(ByteWriter& w, const RectD& r)
{
	w.f64(r.x1);
	w.f64(r.y1);
	w.f64(r.x2);
	w.f64(r.y2);
}

bool readRect(ByteReader& r, RectD& out)
{
	return r.f64(out.x1) && r.f64(out.y1) && r.f64(out.x2) && r.f64(out.y2);
}

template<typename Enum>
bool readEnum(ByteReader& r, Enum& out, Enum last)
{
	std::uint8_t raw = 0;
	if (!r.u8(raw) || raw > static_cast<std::uint8_t>(last)) {
		return false;
	}
	out = static_cast<Enum>(raw);
	return true;
}

}  // namespace

std::optional<int> ObjectTrackerData::seedFrame() const noexcept
{
	if (samples_.empty()) {
		return std::nullopt;
	}
	return samples_.begin()->first;
}

std::vector<int> ObjectTrackerData::sampleFrames() const
{
	std::vector<int> out;
	out.reserve(samples_.size());
	for (const auto& [frame, sample] : samples_) {
		out.push_back(frame);
	}
	return out;
}

std::optional<TrackerSample> ObjectTrackerData::sampleAt(int frame) const
{
	const auto it = samples_.find(frame);
	if (it == samples_.end()) {
		return std::nullopt;
	}
	return it->second;
}

void ObjectTrackerData::setSample(int frame, const TrackerSample& sample)
{
	samples_[frame] = sample;
}

void ObjectTrackerData::removeSample(int frame)
{
	samples_.erase(frame);
}

std::optional<TrackerSample> ObjectTrackerData::latestSampleAtOrBefore(int frame) const
{
	auto it = samples_.upper_bound(frame);
	if (it == samples_.begin()) {
		return std::nullopt;
	}
	return std::prev(it)->second;
}

std::optional<TrackerTransform> ObjectTrackerData::transformAt(int frame) const
{
	const std::optional<TrackerSample> base = latestSampleAtOrBefore(frame);
	if (!base) {
		return std::nullopt;
	}
	double x = base->box.x1;
	double y = base->box.y1;
	double width = base->box.width();
	double height = base->box.height();
	double rotation = base->rotation;
	if (smoothing > 0) {
		double sumX = 0;
		double sumY = 0;
		double sumWidth = 0;
		double sumHeight = 0;
		double sumRotation = 0;
		int count = 0;
		// The ends of the window can leave the range of a frame number.
		const auto last = samples_.upper_bound(static_cast<int>(std::min<std::int64_t>(std::int64_t{frame} + smoothing, std::numeric_limits<int>::max())));
		for (auto it = samples_.lower_bound(static_cast<int>(std::max<std::int64_t>(std::int64_t{frame} - smoothing, std::numeric_limits<int>::min()))); it != last; ++it) {
			const RectD& box = it->second.box;
			sumX += box.x1;
			sumY += box.y1;
			sumWidth += box.width();
			sumHeight += box.height();
			sumRotation += it->second.rotation;
			++count;
		}
		if (count > 0) {
			x = sumX / count;
			y = sumY / count;
			width = sumWidth / count;
			height = sumHeight / count;
			rotation = sumRotation / count;
		}
	}
	return TrackerTransform{{x + width / 2, y + height / 2}, rotation, width, height};
}

std::optional<RectD> ObjectTrackerData::boxAt(int frame) const
{
	const std::optional<TrackerTransform> t = transformAt(frame);
	if (!t) {
		return std::nullopt;
	}
	return RectD{t->location.x - t->width / 2, t->location.y - t->height / 2, t->location.x + t->width / 2, t->location.y + t->height / 2};
}

std::optional<Point2D> ObjectTrackerData::anchorAt(int frame, Point2D initialAnchor, int seed) const
{
	const std::optional<TrackerTransform> start = transformAt(seed);
	const std::optional<TrackerTransform> now = transformAt(frame);
	if (!start || !now || start->width <= 0 || start->height <= 0) {
		return std::nullopt;
	}
	const double scaleX = now->width / start->width;
	const double scaleY = now->height / start->height;
	return Point2D{now->location.x + (initialAnchor.x - start->location.x) * scaleX, now->location.y + (initialAnchor.y - start->location.y) * scaleY};
}

Bytes ObjectTrackerData::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	w.str(label);
	w.u8(static_cast<std::uint8_t>(shape));
	w.u8(static_cast<std::uint8_t>(behavior));
	w.u8(static_cast<std::uint8_t>(resolution));
	w.i32(smoothing);
	w.u8(static_cast<std::uint8_t>((includeLeadingFilters ? 1 : 0) | (enabled ? 2 : 0)));
	writeRect(w, initialBox);
	w.u32(lowerLeftParameter);
	w.u32(upperRightParameter);
	w.u32(centerParameter);
	w.u32(angleParameter);
	w.u32(static_cast<std::uint32_t>(anchorParameters.size()));
	for (ParameterId id : anchorParameters) {
		w.u32(id);
	}
	w.u32(static_cast<std::uint32_t>(samples_.size()));
	for (const auto& [frame, sample] : samples_) {
		w.i32(frame);
		writeRect(w, sample.box);
		w.f64(sample.rotation);
		w.f64(static_cast<double>(sample.confidence));
	}
	return out;
}

Error ObjectTrackerData::decode(std::span<const std::uint8_t> bytes, ObjectTrackerData& out)
{
	out = ObjectTrackerData{};
	const auto malformed = [&out]() {
		out = ObjectTrackerData{};
		return Error::make(ErrorCode::Codec, "The bytes are not object-tracker data");
	};
	ByteReader r(bytes);
	std::uint32_t version = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return malformed();
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The object-tracker data has a version this build does not read").with("version", std::to_string(version));
	}
	ObjectTrackerData value;
	std::uint8_t flags = 0;
	if (!r.str(value.label) || !readEnum(r, value.shape, TrackerShape::Quadrilateral) || !readEnum(r, value.behavior, TrackerBehavior::PositionAndScale) || !readEnum(r, value.resolution, TrackerResolution::Half) || !r.i32(value.smoothing) || !r.u8(flags) || !readRect(r, value.initialBox)) {
		return malformed();
	}
	value.includeLeadingFilters = (flags & 1) != 0;
	value.enabled = (flags & 2) != 0;
	std::uint32_t anchors = 0;
	if (!r.u32(value.lowerLeftParameter) || !r.u32(value.upperRightParameter) || !r.u32(value.centerParameter) || !r.u32(value.angleParameter) || !r.u32(anchors)) {
		return malformed();
	}
	// A count the input cannot hold stops at its first missing byte.
	for (std::uint32_t i = 0; i < anchors; ++i) {
		ParameterId id = 0;
		if (!r.u32(id)) {
			return malformed();
		}
		value.anchorParameters.push_back(id);
	}
	std::uint32_t count = 0;
	if (!r.u32(count)) {
		return malformed();
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		int frame = 0;
		TrackerSample sample;
		double confidence = 0;
		if (!r.i32(frame) || !readRect(r, sample.box) || !r.f64(sample.rotation) || !r.f64(confidence)) {
			return malformed();
		}
		sample.confidence = static_cast<float>(confidence);
		value.samples_[frame] = sample;
	}
	out = std::move(value);
	return Error::none();
}

Error ObjectTrackerData::fromText(std::string_view text, ObjectTrackerData& out)
{
	if (text.empty()) {
		out = ObjectTrackerData{};
		return Error::none();
	}
	Bytes bytes;
	if (!base64Decode(text, bytes)) {
		out = ObjectTrackerData{};
		return Error::make(ErrorCode::Codec, "The text is not base64");
	}
	return decode(bytes, out);
}

std::string ObjectTrackerData::toText() const
{
	return base64Encode(encode());
}

OFXGRIP_NAMESPACE_END
