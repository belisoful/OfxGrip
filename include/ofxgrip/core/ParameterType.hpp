// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParameterType.hpp
	@brief The type names a parameter record uses, in an effect manifest and in a kernel's metadata
	       block alike.

	Introduced in OfxGrip 0.5.0 as a header of its own; the type dates from 0.1.0. The names are
	part of the kernel contract (D-009), so the tools own them and the manifest uses them.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! The kind of a parameter. The numbers 0 to 19 mirror FxGrip's `FxParameterType` for the FxPlug
    native kinds, and 120 and up mirror FxGrip's custom controls, so a record converts between the
    two frameworks without a table. */
enum class ParameterType : std::int16_t {
	None = 0,
	Angle = 1,
	RGBA = 2,
	RGB = 3,
	Custom = 4,
	Float = 5,
	FontMenu = 6,
	Gradient = 7,
	Help = 8,
	Histogram = 9,
	ImageRef = 10,
	Int = 11,
	PathID = 12,
	Percent = 13,
	Point = 14,
	Menu = 15,
	PushButton = 16,
	String = 17,
	Toggle = 18,
	Group = 19,
	Point3D = 20,
	Blob = 21,       /*!< A byte-string value. Named `Blob`, as `ValueKind` is, because GCC's -Wshadow objects to `Bytes`. */
	Curves = 22,     /*!< A `CurveSet`: one curve per channel in `ParameterSpec::curves`. OfxGrip's own kind. */

	Section = 120,
	Random = 121,
	Capsule = 122,
	Banner = 123,
	Presets = 124,
	Status = 125,
	Progress = 126,
	Switch = 127,
	Divider = 128,
	WebView = 129,
	VideoView = 130,
	LiveImage = 131,
	TrackingOpacity = 132,
	Analyzer = 133,
	ObjectTracker = 134,
};

/*! The type-key string of a parameter type (`"float"`, `"menu"`, `"section"`, …), as FxGrip
    writes it in a configuration record. */
std::string_view toString(ParameterType type) noexcept;
/*! Parses a type-key string. `"integer"` and `"int"` both parse as `Int`; `"button"` as
    `PushButton`; `"toggle"` and `"bool"` as `Toggle`; `"menu"` and `"choice"` as `Menu`. */
bool parseParameterType(std::string_view text, ParameterType& out) noexcept;
/*! Whether a parameter of this type carries a value that belongs in the render snapshot. Groups,
    buttons, help, and the display-only controls carry none. */
bool parameterTypeHasValue(ParameterType type) noexcept;
/*! Whether the type is a container whose children are declared under it. */
constexpr bool parameterTypeIsGroup(ParameterType type) noexcept
{
	return type == ParameterType::Group || type == ParameterType::Section;
}

/*! The number of numeric components a value of this type holds, or 0 for a type without a
    numeric value. Introduced in OfxGrip 0.5.0. */
int parameterTypeDimensions(ParameterType type) noexcept;

/*! One option of a choice parameter. The key is stable across versions; the host index is
    generated from the option order. */
struct ChoiceOption {
	std::string key;
	std::string label;
	bool operator==(const ChoiceOption&) const = default;
};

OFXGRIP_NAMESPACE_END
