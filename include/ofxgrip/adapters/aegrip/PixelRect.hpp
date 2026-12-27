// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PixelRect.hpp
	@brief A rectangle of layer pixels with y counted down from the top.

	Introduced in OfxGrip 0.5.0. The tools' `RectI` counts y up. The two are separate types, so a mix-up
	does not compile.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/core/Types.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A pixel rectangle. `right` and `bottom` are exclusive. Every empty rectangle equals every other. */
struct PixelRect {
	static constexpr int kFar = 1073741823;
	int left{0};
	int top{0};
	int right{0};
	int bottom{0};

	constexpr bool empty() const noexcept { return right <= left || bottom <= top; }
	constexpr int width() const noexcept { return empty() ? 0 : right - left; }
	constexpr int height() const noexcept { return empty() ? 0 : bottom - top; }
	constexpr bool contains(const PixelRect& o) const noexcept
	{
		return o.empty() || (!empty() && o.left >= left && o.top >= top && o.right <= right && o.bottom <= bottom);
	}
	constexpr PixelRect intersect(const PixelRect& o) const noexcept
	{
		const PixelRect r{std::max(left, o.left), std::max(top, o.top), std::min(right, o.right), std::min(bottom, o.bottom)};
		return empty() || o.empty() || r.empty() ? PixelRect{} : r;
	}
	constexpr PixelRect unite(const PixelRect& o) const noexcept
	{
		if (empty()) {
			return o.empty() ? PixelRect{} : o;
		}
		return o.empty() ? *this : PixelRect{std::min(left, o.left), std::min(top, o.top), std::max(right, o.right), std::max(bottom, o.bottom)};
	}
	/*! The rectangle with every side moved out by whole pixels that cover the amounts. An empty
	    rectangle stays empty. A side stops at a distance of `kFar`, so a width always fits. */
	PixelRect grownBy(double x, double y) const noexcept
	{
		if (empty()) {
			return {};
		}
		const auto moved = [](int side, double amount) { return static_cast<int>(std::clamp<double>(side + amount, -kFar, kFar)); };
		const double across = std::isnan(x) ? 0.0 : std::ceil(x);
		const double down = std::isnan(y) ? 0.0 : std::ceil(y);
		const PixelRect r{moved(left, -across), moved(top, -down), moved(right, across), moved(bottom, down)};
		return r.empty() ? PixelRect{} : r;
	}
	PixelRect grownBy(double amount) const noexcept { return grownBy(amount, amount); }

	/*! The rectangle in the tools' form, which counts y up from the bottom of a layer of this height. */
	constexpr RectI toRectI(int layerHeight) const noexcept { return {left, layerHeight - bottom, right, layerHeight - top}; }
	/*! The reverse of `toRectI`. */
	static constexpr PixelRect fromRectI(const RectI& r, int layerHeight) noexcept { return {r.x1, layerHeight - r.y2, r.x2, layerHeight - r.y1}; }

	constexpr bool operator==(const PixelRect& o) const noexcept
	{
		return (empty() && o.empty()) || (left == o.left && top == o.top && right == o.right && bottom == o.bottom);
	}
};

OFXGRIP_AEGRIP_NAMESPACE_END
