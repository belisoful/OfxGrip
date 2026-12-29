// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FramePixels.hpp
	@brief Draws a CPU frame pixel by pixel, on the host's threads.

	Introduced in OfxGrip 0.5.0.

	@code
	return ofxgrip::forEachPixel(frame, source, [gain](ofxgrip::PixelF pixel, int, int) {
	    pixel.r *= gain;
	    return pixel;
	});
	@endcode

	The work runs on several threads at once. A pixel has the form the images store, premultiplied or
	straight. An effect that needs straight color adds the `Unpremultiply` component.
*/
#pragma once

#include <ofxgrip/core/PixelF.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <type_traits>

OFXGRIP_NAMESPACE_BEGIN

/*! Writes `color(x, y)` to each pixel of the render window. (0, 0) is the lower left of the project. */
template <typename Color>
	requires std::is_invocable_r_v<PixelF, const Color&, int, int>
Error forEachPixel(RenderFrame& frame, const Color& color)
{
	return frame.forEachBand([&](const RectI& band) {
		for (int y = band.y1; y < band.y2; ++y) {
			for (int x = band.x1; x < band.x2; ++x) {
				writePixel(frame.output, x, y, color(x, y));
			}
		}
	});
}

/*! Writes `color(pixel, x, y)` with the pixel of `input` at the same place, transparent outside of it. */
template <typename Color>
	requires std::is_invocable_r_v<PixelF, const Color&, PixelF, int, int>
Error forEachPixel(RenderFrame& frame, const InputImage& input, const Color& color)
{
	return forEachPixel(frame, [&](int x, int y) { return color(readPixel(input.view, x, y), x, y); });
}

OFXGRIP_NAMESPACE_END
