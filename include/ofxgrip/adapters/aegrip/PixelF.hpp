// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PixelF.hpp
	@brief The float color an author works with.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A pixel as floats. White is 1, and a 32-bit frame holds values outside 0 through 1. */
struct PixelF {
	float r{0};
	float g{0};
	float b{0};
	float a{0};

	/*! The color multiplied by alpha. Weighted sums, such as a blur, need this form. */
	constexpr PixelF premultiplied() const noexcept { return {r * a, g * a, b * a, a}; }
	/*! The reverse of `premultiplied`. A pixel with no alpha gives transparent black. */
	constexpr PixelF straight() const noexcept { return a > 0 ? PixelF{r / a, g / a, b / a, a} : PixelF{}; }
	constexpr bool operator==(const PixelF&) const noexcept = default;
};

OFXGRIP_AEGRIP_NAMESPACE_END
