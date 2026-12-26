// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/KernelGeometry.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

namespace {

std::optional<Point2D> pointOf(const KernelValueMap& values, ParameterId id) noexcept
{
	const auto it = values.find(id);
	const Point2D* point = it != values.end() ? it->second.tryAs<Point2D>() : nullptr;
	return point != nullptr ? std::optional<Point2D>(*point) : std::nullopt;
}

double numberOf(const KernelValueMap& values, ParameterId id) noexcept
{
	const auto it = values.find(id);
	return it != values.end() ? it->second.toDouble(0.0) : 0.0;
}

}  // namespace

Transform2D kernelPlacementTransform(const KernelPlacement& placement, const KernelValueMap& values, const RectD& region) noexcept
{
	const std::optional<Point2D> position = pointOf(values, placement.position);
	const double scale = placement.scale != kParameterIdNone ? numberOf(values, placement.scale) : 1.0;
	if (!position || !(scale > 0.0)) {
		return Transform2D::scaling({0, 0});
	}
	const Point2D center{(region.x1 + region.x2) / 2, (region.y1 + region.y2) / 2};
	return Transform2D::translation({position->x - center.x * scale, position->y - center.y * scale}) * Transform2D::scaling({scale, scale});
}

RectD kernelDrawBounds(const KernelMetadata& metadata, const KernelValueMap& values) noexcept
{
	RectD bounds;
	for (const KernelDrawArea& area : metadata.drawAreas) {
		const std::optional<Point2D> first = pointOf(values, area.first);
		if (!first) {
			continue;
		}
		if (area.radius != kParameterIdNone) {
			const double radius = numberOf(values, area.radius);
			if (radius > 0.0) {
				bounds = bounds.unite({first->x - radius, first->y - radius, first->x + radius, first->y + radius});
			}
		} else if (const std::optional<Point2D> second = pointOf(values, area.second)) {
			bounds = bounds.unite({std::min(first->x, second->x), std::min(first->y, second->y), std::max(first->x, second->x), std::max(first->y, second->y)});
		}
	}
	return bounds;
}

OFXGRIP_NAMESPACE_END
