// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CustomInterpolation.hpp
	@brief A custom parameter's value between two keyframes.

	Introduced in OfxGrip 0.5.0. A custom parameter holds text. OfxGrip's value types store
	their `encode` bytes in base64: `ValueDictionary` (`OGVD`), `PathData` (`OGPD`),
	`CurveSet` (`OGCS`), `GradientData` (`OGGR`), and `HistogramLevels` (`OGHL`). A host that animates a custom parameter asks the plug-in for the value
	between two keyframes. This is FxGrip's `FxCustomParameterInterpolation_v2` conformance on
	`FxGripInterpolatingDictionary`, extended to the other value types.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/ValueDictionary.hpp>

#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The value types a custom parameter's text can hold. Introduced in OfxGrip 0.5.0. */
enum class CustomValueKind {
	Unknown,
	Dictionary,
	Path,
	CurveSet,
	Gradient,
	Histogram,
};

/*! The kind of value a custom parameter's text holds: base64 of an encoded dictionary, path,
    curve set, gradient, or histogram levels, or `Unknown` for any other text. Introduced in OfxGrip 0.5.0. */
CustomValueKind customValueKind(std::string_view text);

/*! The custom parameter text between `left` and `right` at `amount` (0 at the left keyframe,
    1 at the right). Introduced in OfxGrip 0.5.0.

    - Two dictionaries → `ValueDictionary::interpolated`, with `custom` for the values it
      cannot blend.
    - Two paths → `PathData::interpolated`.
    - Two curve sets → `CurveSet::interpolated`.
    - Two gradients → `GradientData::interpolated`.
    - Two histogram levels → `HistogramLevels::interpolated`.
    - Any other pair → `left`, or `right` once `amount` reaches 1.

    The result is base64 of the blended value's `encode` bytes. `amount` is clamped to 0...1.
    Any thread may call it. */
std::string interpolateCustomText(std::string_view left, std::string_view right, double amount, const ValueDictionary::CustomInterpolator& custom = {});

OFXGRIP_NAMESPACE_END
