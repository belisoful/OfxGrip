// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EncodedValue.hpp
	@brief The framework's own value types as arbitrary parameters.

	Introduced in OfxGrip 0.5.0. A gradient, a set of curves, histogram levels, and a tracker's data have a
	form as bytes of their own, which FxGrip and AEGrip read too. `EncodedValue` gives them the operations
	an arbitrary parameter needs:

		GradientParam ramp = params.arbitrary<GradientValue>(5, "Ramp").control(240, 132);
		...
		const GradientData& gradient = frame.value(ramp).data;

	A text is a `TextValue`. OpenFX has a text parameter, so the host shows its own field for it.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Parameters.hpp>
#include <ofxgrip/core/Codec.hpp>
#include <ofxgrip/core/Curve.hpp>
#include <ofxgrip/core/Gradient.hpp>
#include <ofxgrip/core/Histogram.hpp>
#include <ofxgrip/core/ObjectTrackerData.hpp>

#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A value with a form as bytes and as text. Empty text is its default. */
template <typename T>
struct EncodedValue {
	/*! The version of the wrapping. The bytes of `T` carry their own. */
	static constexpr std::uint16_t kVersion = 1;
	T data;

	EncodedValue() { static_cast<void>(T::fromText({}, data)); }
	explicit(false) EncodedValue(T value) : data(std::move(value)) {}  // NOLINT(google-explicit-constructor)
	bool operator==(const EncodedValue&) const = default;

	void encode(ByteWriter& writer) const { writer.bytes(data.encode()); }
	static bool decode(ByteReader& reader, std::uint16_t, EncodedValue& out)
	{
		Bytes bytes;
		return reader.bytes(bytes) && T::decode(std::span<const std::uint8_t>(bytes), out.data).ok();
	}
	static EncodedValue interpolate(const EncodedValue& a, const EncodedValue& b, double t)
		requires requires(const T& value) {
			{ value.interpolated(value, 0.5) } -> std::same_as<T>;
		}
	{
		return a.data.interpolated(b.data, t);
	}
	std::string toText() const { return data.toText(); }
	static bool fromText(std::string_view text, EncodedValue& out) { return T::fromText(text, out.data).ok(); }
};

/*! A text as a parameter's value. The user types it in the host's panel. It holds its value between two
    keyframes. */
struct TextValue {
	static constexpr std::uint16_t kVersion = 1;
	/*! The host's text field edits the value. */
	static constexpr bool kPlainText = true;
	std::string text;

	TextValue() = default;
	explicit(false) TextValue(std::string value) : text(std::move(value)) {}  // NOLINT(google-explicit-constructor)
	bool operator==(const TextValue&) const = default;
	void encode(ByteWriter& writer) const { writer.str(text); }
	static bool decode(ByteReader& reader, std::uint16_t, TextValue& out) { return reader.str(out.text); }
	std::string toText() const { return text; }
	static bool fromText(std::string_view utf8, TextValue& out)
	{
		out.text = utf8;
		return true;
	}
};
using TextParam = ArbitraryParam<TextValue>;

using GradientValue = EncodedValue<GradientData>;
using CurvesValue = EncodedValue<CurveSet>;
using HistogramValue = EncodedValue<HistogramLevels>;
using TrackerValue = EncodedValue<ObjectTrackerData>;

using GradientParam = ArbitraryParam<GradientValue>;
using CurvesParam = ArbitraryParam<CurvesValue>;
using HistogramParam = ArbitraryParam<HistogramValue>;
using TrackerParam = ArbitraryParam<TrackerValue>;

OFXGRIP_AEGRIP_NAMESPACE_END
