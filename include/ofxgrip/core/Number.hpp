// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Number.hpp
	@brief Numbers from data the caller does not control: text read and written the same in every
	       locale, and conversions to an integer that are defined for every input.

	Introduced in OfxGrip 0.5.0. A host or another plug-in can set the process's locale, which moves
	the decimal separator of `strtod` and `printf`. These functions do not read the locale.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <concepts>
#include <limits>
#include <string>
#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! Reads a number from the whole of a text, with `.` as the decimal separator. Returns false for
    any other text. `nan` and `inf` read as such. Introduced in OfxGrip 0.5.0. */
bool parseNumber(std::string_view text, double& out);

/*! A number with a fixed count of decimals and `.` as the separator. Introduced in OfxGrip 0.5.0. */
std::string fixedNumber(double value, int decimals);

/*! The integer part of a number, clamped to the type's range. A NaN gives 0. Introduced in
    OfxGrip 0.5.0. */
template <std::integral T>
constexpr T integerFrom(double value) noexcept
{
	// The upper limit rounds up to a power of two in a double when T has more than 53 bits, so the
	// limit itself is out of range.
	constexpr auto kLowest = static_cast<double>(std::numeric_limits<T>::min());
	constexpr auto kHighest = static_cast<double>(std::numeric_limits<T>::max());
	if (value >= kHighest) {
		return std::numeric_limits<T>::max();
	}
	return value > kLowest ? static_cast<T>(value) : (value <= kLowest ? std::numeric_limits<T>::min() : T{0});
}

OFXGRIP_NAMESPACE_END
