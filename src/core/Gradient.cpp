// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Gradient.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGGR";
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kMaximumStops = 4096;
// A midpoint at an end would put the whole blend in one point.
constexpr double kMidpointMargin = 1e-3;

double unit(double value) noexcept
{
	return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}

double lerp(double a, double b, double t) noexcept
{
	return a + (b - a) * t;
}

RGBA lerp(const RGBA& a, const RGBA& b, double t) noexcept
{
	return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t), lerp(a.a, b.a, t)};
}

GradientStop normalized(GradientStop stop) noexcept
{
	stop.location = unit(stop.location);
	stop.midpoint = std::clamp(unit(stop.midpoint), kMidpointMargin, 1.0 - kMidpointMargin);
	return stop;
}

}  // namespace

GradientData::GradientData(std::vector<GradientStop> stops)
{
	for (GradientStop& stop : stops) {
		stop = normalized(stop);
	}
	std::stable_sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.location < b.location; });
	stops_ = std::move(stops);
}

GradientData GradientData::blackToWhite()
{
	return GradientData({GradientStop{0.0, RGBA{0, 0, 0, 1}, 0.5}, GradientStop{1.0, RGBA{1, 1, 1, 1}, 0.5}});
}

RGBA GradientData::colorAt(double location) const noexcept
{
	if (stops_.empty()) {
		return RGBA{0, 0, 0, 0};
	}
	const double at = unit(location);
	if (at <= stops_.front().location) {
		return stops_.front().color;
	}
	if (at >= stops_.back().location) {
		return stops_.back().color;
	}
	const auto next = std::upper_bound(stops_.begin(), stops_.end(), at, [](double value, const GradientStop& stop) { return value < stop.location; });
	const GradientStop& left = *(next - 1);
	const GradientStop& right = *next;
	const double span = right.location - left.location;
	if (span <= 0.0) {
		return right.color;
	}
	const double t = (at - left.location) / span;
	const double m = left.midpoint;
	const double weight = t < m ? 0.5 * t / m : 0.5 + 0.5 * (t - m) / (1.0 - m);
	return lerp(left.color, right.color, weight);
}

std::vector<RGBA> GradientData::sampled(std::size_t count) const
{
	std::vector<RGBA> out;
	out.reserve(count);
	for (std::size_t i = 0; i < count; ++i) {
		out.push_back(colorAt((static_cast<double>(i) + 0.5) / static_cast<double>(count)));
	}
	return out;
}

GradientData GradientData::interpolated(const GradientData& right, double amount) const
{
	const double weight = unit(amount);
	if (stops_.size() != right.stops_.size()) {
		return weight < 0.5 ? *this : right;
	}
	std::vector<GradientStop> stops;
	stops.reserve(stops_.size());
	for (std::size_t i = 0; i < stops_.size(); ++i) {
		const GradientStop& a = stops_[i];
		const GradientStop& b = right.stops_[i];
		stops.push_back(GradientStop{lerp(a.location, b.location, weight), lerp(a.color, b.color, weight), lerp(a.midpoint, b.midpoint, weight)});
	}
	return GradientData(std::move(stops));
}

Bytes GradientData::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	w.u32(static_cast<std::uint32_t>(stops_.size()));
	for (const GradientStop& stop : stops_) {
		w.f64(stop.location);
		w.f64(stop.color.r);
		w.f64(stop.color.g);
		w.f64(stop.color.b);
		w.f64(stop.color.a);
		w.f64(stop.midpoint);
	}
	return out;
}

Error GradientData::decode(std::span<const std::uint8_t> bytes, GradientData& out)
{
	out = GradientData{};
	const auto malformed = []() { return Error::make(ErrorCode::Codec, "The bytes are not a gradient"); };
	ByteReader r(bytes);
	std::uint32_t version = 0;
	std::uint32_t count = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return malformed();
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The gradient has a version this build does not read").with("version", std::to_string(version));
	}
	if (!r.u32(count) || count > kMaximumStops) {
		return malformed();
	}
	std::vector<GradientStop> stops;
	for (std::uint32_t i = 0; i < count; ++i) {
		GradientStop stop;
		if (!r.f64(stop.location) || !r.f64(stop.color.r) || !r.f64(stop.color.g) || !r.f64(stop.color.b) || !r.f64(stop.color.a) || !r.f64(stop.midpoint)) {
			return malformed();
		}
		stops.push_back(stop);
	}
	out = GradientData(std::move(stops));
	return Error::none();
}

Error GradientData::fromText(std::string_view text, GradientData& out)
{
	if (text.empty()) {
		out = blackToWhite();
		return Error::none();
	}
	Bytes bytes;
	if (!base64Decode(text, bytes)) {
		out = GradientData{};
		return Error::make(ErrorCode::Codec, "The text is not base64");
	}
	return decode(bytes, out);
}

std::string GradientData::toText() const
{
	return base64Encode(encode());
}

ImageBuffer gradientImage(const GradientData& gradient, int width)
{
	ImageDesc desc;
	desc.bounds = RectI{0, 0, std::max(width, 1), 1};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	desc.premultiplication = Premultiplication::Unpremultiplied;
	ImageBuffer image(desc);
	const std::vector<RGBA> samples = gradient.sampled(static_cast<std::size_t>(desc.bounds.width()));
	std::uint8_t* row = image.bytes().data();
	for (std::size_t i = 0; i < samples.size(); ++i) {
		const float texel[4] = {static_cast<float>(samples[i].r), static_cast<float>(samples[i].g), static_cast<float>(samples[i].b), static_cast<float>(samples[i].a)};
		std::memcpy(row + i * sizeof texel, texel, sizeof texel);
	}
	return image;
}

OFXGRIP_NAMESPACE_END
