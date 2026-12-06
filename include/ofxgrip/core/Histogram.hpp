// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Histogram.hpp
	@brief Histogram levels as a value: black and white points in and out, and gamma, per channel.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripHistogram`, the value of FxPlug's
	histogram parameter. OpenFX has no histogram parameter, so a histogram parameter lowers to a
	Custom parameter holding base64 of `HistogramLevels::encode`.

	A channel maps a value in three steps:

	- `blackIn` to `whiteIn` → 0 to 1, clamped.
	- That fraction raised to `1 / gamma`.
	- 0 to 1 → `blackOut` to `whiteOut`.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The channels, in FxPlug's `FxHistogramChannel` order. Introduced in OfxGrip 0.5.0. */
enum class HistogramChannel : std::uint8_t {
	RGB = 0,
	Red,
	Green,
	Blue,
	Alpha,
};

/*! One channel's levels. The defaults leave a value unchanged. Introduced in OfxGrip 0.5.0. */
struct ChannelLevels {
	double blackIn{0};
	double blackOut{0};
	double whiteIn{1};
	double whiteOut{1};
	double gamma{1};
	/*! The value mapped through the levels. A non-positive gamma reads as 1. */
	double apply(double value) const noexcept;
	bool operator==(const ChannelLevels&) const = default;
};

/*! The five channels' levels. Introduced in OfxGrip 0.5.0. */
class HistogramLevels {
public:
	static constexpr std::size_t kChannelCount = 5;

	const ChannelLevels& channel(HistogramChannel which) const noexcept { return channels_[static_cast<std::size_t>(which)]; }
	ChannelLevels& channel(HistogramChannel which) noexcept { return channels_[static_cast<std::size_t>(which)]; }

	/*! A color through the levels: each color component through its own channel and then the RGB
	    channel, and alpha through the Alpha channel. */
	RGBA apply(const RGBA& color) const noexcept;
	/*! The levels blended toward `right` field by field, for a value between two keyframes. */
	HistogramLevels interpolated(const HistogramLevels& right, double amount) const noexcept;

	/*! The binary form, magic `OGHL`. */
	Bytes encode() const;
	/*! Reads levels `encode` wrote. Other bytes leave `out` at the defaults and return an error. */
	static Error decode(std::span<const std::uint8_t> bytes, HistogramLevels& out);
	/*! Reads base64 of `encode`. Empty text reads as the defaults. */
	static Error fromText(std::string_view text, HistogramLevels& out);
	/*! Base64 of `encode`. */
	std::string toText() const;

	bool operator==(const HistogramLevels&) const = default;

private:
	std::array<ChannelLevels, kChannelCount> channels_{};
};

OFXGRIP_NAMESPACE_END
