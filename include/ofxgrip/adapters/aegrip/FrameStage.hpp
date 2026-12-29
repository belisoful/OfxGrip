// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameStage.hpp
	@brief Draws one layer through a matrix, or two layers over each other, on the CPU and on the GPU.

	Introduced in OfxGrip 0.5.0. An effect that states `rendersOnGpu` uses them without a kernel of its own.
	The color is filtered and blended premultiplied, so a soft edge stays clean.

		Error preRender(PreRender& pre) const override { return requestTransformed(pre, kInput, matrixOf(pre)); }
		Error render(const RenderFrame& frame) const override { return drawTransformed(frame, kInput, matrixOf(frame)); }

	A matrix maps a pixel position of the layer to the place where it shows, both in the pixels of the render
	with y down. `Transform2D::inScale` brings a matrix over full-resolution pixels into them.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/PreRender.hpp>
#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>
#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/gpu/ResampleStage.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The pixels a rectangle covers after a matrix, rounded outward. Empty for an empty rectangle. A
    perspective that puts a corner behind the viewer gives the largest rectangle. */
PixelRect transformedRect(const PixelRect& rect, const Transform2D& matrix);

/*! Requests what the requested output shows of the layer the effect is on, and states the output, with room
    for the edge that the filter spreads. The descriptor states `expandsOutput`. */
Error requestTransformed(PreRender& pre, LayerRequest name, const Transform2D& matrix, ResampleFilter filter = ResampleFilter::Cubic);
/*! Draws a layer through a matrix. What the layer does not cover is transparent. */
Error drawTransformed(const RenderFrame& frame, LayerRequest source, const Transform2D& matrix, ResampleFilter filter = ResampleFilter::Cubic);

/*! Blends two layers. An amount of 0 shows `from`, and 1 shows `to`. A layer without pixels is transparent. */
Error drawDissolve(const RenderFrame& frame, LayerRequest from, LayerRequest to, double amount);

OFXGRIP_AEGRIP_NAMESPACE_END
