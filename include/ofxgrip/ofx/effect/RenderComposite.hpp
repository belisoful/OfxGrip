// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderComposite.hpp
	@brief Composites a CPU image or a text over a render's output, wherever the host put it.

	Introduced in OfxGrip 0.5.0. These are FxGrip's `fxg_compositeCIImage:opacity:` and
	`fxg_drawText:` for an OpenFX render. The output is a CPU, a Metal, an OpenCL, or a CUDA frame. A
	GPU frame gets the image through an upload, and its commands go on the host's queue.

	Call them after the commands that draw the frame. The positions are pixels of the output at the
	render's own scale.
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

OFXGRIP_NAMESPACE_END
