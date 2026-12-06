// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Histogram.hpp>

#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Plist.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGHL";
constexpr std::uint32_t kVersion = 1;

double lerp(double a, double b, double t) noexcept
{
	return a + (b - a) * t;
}

}  // namespace

double ChannelLevels::apply(double value) const noexcept
{
	const double range = whiteIn - blackIn;
	double t = range != 0.0 ? (value - blackIn) / range : (value >= whiteIn ? 1.0 : 0.0);
	t = std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 0.0;
	const double g = gamma > 0.0 && std::isfinite(gamma) ? gamma : 1.0;
	if (g != 1.0) {
		t = std::pow(t, 1.0 / g);
	}
	return blackOut + (whiteOut - blackOut) * t;
}

RGBA HistogramLevels::apply(const RGBA& color) const noexcept
{
	const ChannelLevels& master = channel(HistogramChannel::RGB);
	return RGBA{master.apply(channel(HistogramChannel::Red).apply(color.r)), master.apply(channel(HistogramChannel::Green).apply(color.g)), master.apply(channel(HistogramChannel::Blue).apply(color.b)),
	            channel(HistogramChannel::Alpha).apply(color.a)};
}

HistogramLevels HistogramLevels::interpolated(const HistogramLevels& right, double amount) const noexcept
{
	const double t = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 0.0;
	HistogramLevels out;
	for (std::size_t i = 0; i < kChannelCount; ++i) {
		const ChannelLevels& a = channels_[i];
		const ChannelLevels& b = right.channels_[i];
		out.channels_[i] = ChannelLevels{lerp(a.blackIn, b.blackIn, t), lerp(a.blackOut, b.blackOut, t), lerp(a.whiteIn, b.whiteIn, t), lerp(a.whiteOut, b.whiteOut, t), lerp(a.gamma, b.gamma, t)};
	}
	return out;
}

Bytes HistogramLevels::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	for (const ChannelLevels& c : channels_) {
		w.f64(c.blackIn);
		w.f64(c.blackOut);
		w.f64(c.whiteIn);
		w.f64(c.whiteOut);
		w.f64(c.gamma);
	}
	return out;
}

Error HistogramLevels::decode(std::span<const std::uint8_t> bytes, HistogramLevels& out)
{
	out = HistogramLevels{};
	const auto malformed = []() { return Error::make(ErrorCode::Codec, "The bytes are not histogram levels"); };
	ByteReader r(bytes);
	std::uint32_t version = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return malformed();
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The histogram levels have a version this build does not read").with("version", std::to_string(version));
	}
	HistogramLevels decoded;
	for (ChannelLevels& c : decoded.channels_) {
		if (!r.f64(c.blackIn) || !r.f64(c.blackOut) || !r.f64(c.whiteIn) || !r.f64(c.whiteOut) || !r.f64(c.gamma)) {
			return malformed();
		}
	}
	out = decoded;
	return Error::none();
}

Error HistogramLevels::fromText(std::string_view text, HistogramLevels& out)
{
	if (text.empty()) {
		out = HistogramLevels{};
		return Error::none();
	}
	Bytes bytes;
	if (!base64Decode(text, bytes)) {
		out = HistogramLevels{};
		return Error::make(ErrorCode::Codec, "The text is not base64");
	}
	return decode(bytes, out);
}

std::string HistogramLevels::toText() const
{
	return base64Encode(encode());
}

OFXGRIP_NAMESPACE_END
