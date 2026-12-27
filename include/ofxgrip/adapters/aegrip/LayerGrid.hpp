// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  LayerGrid.hpp
	@brief Converts between OpenFX's coordinates and the pixels of the layer an effect is on.

	Introduced in OfxGrip 0.5.0. AEGrip counts the pixels of a layer from its top left corner, with y
	down. OpenFX counts canonical units and pixels from the lower left of the project, with y up. The
	layer is the region of definition of `Source`, and the project's extent where `Source` has no image.

	A canonical unit is a square pixel at full resolution. A pixel is `pixelAspect / scale` units wide and
	`1 / scale` high.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/adapters/aegrip/PixelRect.hpp>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

class LayerGrid {
public:
	LayerGrid() = default;
	/*! The grid of a layer that covers `layer` in canonical units, at a render scale. */
	LayerGrid(const RectD& layer, Point2D scale, double pixelAspect) noexcept;
	/*! The grid of a layer whose OpenFX pixels are known. */
	static LayerGrid ofPixels(const RectI& pixels, Point2D scale, double pixelAspect) noexcept;

	int width() const noexcept { return pixels_.width(); }
	int height() const noexcept { return pixels_.height(); }
	/*! The layer in OpenFX pixels. */
	const RectI& pixels() const noexcept { return pixels_; }
	PixelRect layerRect() const noexcept { return {0, 0, width(), height()}; }

	PixelRect fromPixels(const RectI& r) const noexcept { return {r.x1 - pixels_.x1, pixels_.y2 - r.y2, r.x2 - pixels_.x1, pixels_.y2 - r.y1}; }
	RectI toPixels(const PixelRect& r) const noexcept { return {r.left + pixels_.x1, pixels_.y2 - r.bottom, r.right + pixels_.x1, pixels_.y2 - r.top}; }
	/*! The smallest rectangle of pixels that covers a canonical one. */
	PixelRect fromCanonical(const RectD& r) const noexcept;
	RectD toCanonical(const PixelRect& r) const noexcept;
	Point2D fromCanonical(const Point2D& p) const noexcept;
	Point2D toCanonical(const Point2D& p) const noexcept;

private:
	RectI covering(const RectD& r) const noexcept;
	Point2D perUnit_{1, 1};  /*!< Pixels per canonical unit. */
	RectI pixels_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
