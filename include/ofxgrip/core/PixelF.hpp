// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PixelF.hpp
	@brief One pixel as floats, and how a CPU image is read and written with it.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>

#include <cstdint>

OFXGRIP_NAMESPACE_BEGIN

/*! A pixel as floats. White is 1, and a float image holds values outside 0 through 1. */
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

/*! What a read outside an image gives. */
enum class PixelEdge : std::uint8_t {
	Transparent = 0,  /*!< Zero. */
	Clamp,            /*!< The nearest pixel of the image. */
};

/*! The pixel at (x, y) as the image stores it, which `ImageDesc::premultiplication` tells. An image
    without data reads zero. An RGB image has an alpha of 1. The one channel of an alpha image is `a`. */
PixelF readPixel(const ImageView& image, int x, int y, PixelEdge edge = PixelEdge::Transparent) noexcept;
/*! Writes the channels the image has. A pixel outside its bounds is left alone. */
void writePixel(const ImageView& image, int x, int y, const PixelF& pixel) noexcept;

OFXGRIP_NAMESPACE_END
