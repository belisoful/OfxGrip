// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/PixelF.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

PixelF readPixel(const ImageView& image, int x, int y, PixelEdge edge) noexcept
{
	const RectI& bounds = image.desc.bounds;
	if (!image.valid() || bounds.empty()) {
		return {};
	}
	if (edge == PixelEdge::Clamp) {
		x = std::clamp(x, bounds.x1, bounds.x2 - 1);
		y = std::clamp(y, bounds.y1, bounds.y2 - 1);
	} else if (x < bounds.x1 || x >= bounds.x2 || y < bounds.y1 || y >= bounds.y2) {
		return {};
	}
	const std::uint8_t* pixel = image.pixel(x, y);
	const auto read = [&](std::size_t c) { return readComponent(pixel, image.desc.depth, c); };
	if (image.desc.components == Components::Alpha) {
		return {0, 0, 0, read(0)};
	}
	return {read(0), read(1), read(2), image.desc.components == Components::RGB ? 1.0f : read(3)};
}

void writePixel(const ImageView& image, int x, int y, const PixelF& pixel) noexcept
{
	const RectI& bounds = image.desc.bounds;
	if (!image.valid() || x < bounds.x1 || x >= bounds.x2 || y < bounds.y1 || y >= bounds.y2) {
		return;
	}
	std::uint8_t* out = image.pixel(x, y);
	if (image.desc.components == Components::Alpha) {
		writeComponent(out, image.desc.depth, 0, pixel.a);
		return;
	}
	writeComponent(out, image.desc.depth, 0, pixel.r);
	writeComponent(out, image.desc.depth, 1, pixel.g);
	writeComponent(out, image.desc.depth, 2, pixel.b);
	if (image.desc.components == Components::RGBA) {
		writeComponent(out, image.desc.depth, 3, pixel.a);
	}
}

OFXGRIP_NAMESPACE_END
