// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderComposite.hpp
	@brief Composites a CPU image or a text over a render's output, wherever the host put it.

	Introduced in OfxGrip 0.5.0. These are FxGrip's `fxg_compositeCIImage:opacity:` and
	`fxg_drawText:` for an OpenFX render. The output is a CPU, a Metal, an OpenCL, or a CUDA frame. A
	GPU frame gets the image through an upload, and its commands go on the host's queue.

	Call them after the commands that draw the frame. Integer positions are pixels of the output at the
	render's own scale. A `RectD` is canonical, so what it places covers the same part of the picture at
	every render scale and pixel aspect ratio.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/TextImage.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <string_view>

OFXGRIP_NAMESPACE_BEGIN

/*! Composites `overlay` over the output with source-over, within the render window.
    @discussion The rules are those of `compositeOver` in `Image.hpp`: the overlay holds premultiplied
    color, its bounds place it, and `opacity`, clamped to [0, 1], scales it. An overlay that misses the
    render window draws nothing and is no error. */
Error compositeOver(RenderFrame& frame, const ImageView& overlay, float opacity = 1.0f);

/*! Draws a text with the lower left corner of its image at (x, y).
    @discussion Fails where the system has no text renderer, and for an empty text. */
Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, int x, int y);

/*! The canonical rectangle a text covers when it is centered on a canonical point, as a point parameter
    gives it. `TextStyle::size` then counts canonical units. An effect also grows its region of definition
    by the rectangle. Empty for a text without an image. Introduced in OfxGrip 0.5.0. */
RectD textArea(std::string_view utf8, const TextStyle& style, const Point2D& center);

/*! Draws a text scaled to a canonical rectangle, such as the one `textArea` gives.
    @discussion The font is rasterized at the size the render needs, so the text is sharp at every scale.
    An empty text or rectangle draws nothing and is no error. Fails where the system has no text
    renderer. Introduced in OfxGrip 0.5.0. */
Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, const RectD& area);

OFXGRIP_NAMESPACE_END
