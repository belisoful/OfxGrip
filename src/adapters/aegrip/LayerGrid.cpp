// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/LayerGrid.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A host's canonical bounds come from a division by the scale, so an edge can miss its pixel by a
    rounding error. */
constexpr double kSlack = 1e-3;

/*! An infinite region, which OpenFX allows, stops here. */
int toPixel(double value) noexcept
{
	constexpr double kFar = PixelRect::kFar / 4.0;
	return static_cast<int>(std::isnan(value) ? 0.0 : std::clamp(value, -kFar, kFar));
}

}  // namespace

LayerGrid::LayerGrid(const RectD& layer, Point2D scale, double pixelAspect) noexcept
: perUnit_{(scale.x > 0 ? scale.x : 1.0) / (pixelAspect > 0 ? pixelAspect : 1.0), scale.y > 0 ? scale.y : 1.0}
{
	pixels_ = covering(layer);
}

LayerGrid LayerGrid::ofPixels(const RectI& pixels, Point2D scale, double pixelAspect) noexcept
{
	LayerGrid grid({}, scale, pixelAspect);
	grid.pixels_ = pixels;
	return grid;
}

RectI LayerGrid::covering(const RectD& r) const noexcept
{
	return {toPixel(std::floor(r.x1 * perUnit_.x + kSlack)), toPixel(std::floor(r.y1 * perUnit_.y + kSlack)), toPixel(std::ceil(r.x2 * perUnit_.x - kSlack)), toPixel(std::ceil(r.y2 * perUnit_.y - kSlack))};
}

PixelRect LayerGrid::fromCanonical(const RectD& r) const noexcept
{
	return fromPixels(covering(r));
}

RectD LayerGrid::toCanonical(const PixelRect& r) const noexcept
{
	if (r.empty()) {
		return {};
	}
	const RectI p = toPixels(r);
	return {p.x1 / perUnit_.x, p.y1 / perUnit_.y, p.x2 / perUnit_.x, p.y2 / perUnit_.y};
}

Point2D LayerGrid::fromCanonical(const Point2D& p) const noexcept
{
	return {p.x * perUnit_.x - pixels_.x1, pixels_.y2 - p.y * perUnit_.y};
}

Point2D LayerGrid::toCanonical(const Point2D& p) const noexcept
{
	return {(p.x + pixels_.x1) / perUnit_.x, (pixels_.y2 - p.y) / perUnit_.y};
}

OFXGRIP_AEGRIP_NAMESPACE_END
