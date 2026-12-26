// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Transform2D.hpp
	@brief A 3×3 matrix over the points of an image plane.

	Introduced in OfxGrip 0.5.0. A point is a column with a third coordinate of 1, and the result is
	divided by its third coordinate, so a matrix may hold a perspective.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <array>
#include <optional>

OFXGRIP_NAMESPACE_BEGIN

struct Transform2D {
	/*! Row by row. */
	std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};

	static Transform2D translation(Point2D offset) noexcept;
	static Transform2D scaling(Point2D factor) noexcept;
	/*! Counterclockwise where y points up. */
	static Transform2D rotation(double degrees) noexcept;
	/*! Moves x by `x` per unit of y, and y by `y` per unit of x. */
	static Transform2D skew(Point2D amount) noexcept;

	/*! Applies `inner` first. */
	Transform2D operator*(const Transform2D& inner) const noexcept;
	/*! The same transform with `center` in place of the origin. */
	Transform2D about(Point2D center) const noexcept;
	/*! The same transform over coordinates that are `scale` times these. */
	Transform2D inScale(Point2D scale) const noexcept;
	/*! Nothing for a matrix that maps the plane to a line or a point. */
	std::optional<Transform2D> inverse() const noexcept;

	/*! Nothing for a point the perspective puts at or behind the viewer. */
	std::optional<Point2D> apply(Point2D point) const noexcept;
	/*! The bounds of a rectangle's image. Nothing where a corner has none, because the image is then
	    unbounded. */
	std::optional<RectD> bounds(const RectD& rect) const noexcept;
	/*! Whether every number is within `tolerance` of the identity's. */
	bool isIdentity(double tolerance = 1e-9) const noexcept;
	/*! Whether the matrix has no perspective. */
	bool isAffine() const noexcept { return m[6] == 0 && m[7] == 0 && m[8] == 1; }

	bool operator==(const Transform2D&) const = default;
};

OFXGRIP_NAMESPACE_END
