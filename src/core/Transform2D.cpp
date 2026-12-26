// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Transform2D.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

OFXGRIP_NAMESPACE_BEGIN

Transform2D Transform2D::translation(Point2D offset) noexcept
{
	return {{1, 0, offset.x, 0, 1, offset.y, 0, 0, 1}};
}

Transform2D Transform2D::scaling(Point2D factor) noexcept
{
	return {{factor.x, 0, 0, 0, factor.y, 0, 0, 0, 1}};
}

Transform2D Transform2D::rotation(double degrees) noexcept
{
	// Exact at the quarter turns, so a quarter turn stays a permutation of pixels.
	const double turn = std::remainder(degrees, 360.0);
	const double radians = turn * std::numbers::pi / 180.0;
	const bool quarter = std::fmod(std::abs(turn), 90.0) == 0.0;
	const double s = quarter ? std::round(std::sin(radians)) : std::sin(radians);
	const double c = quarter ? std::round(std::cos(radians)) : std::cos(radians);
	return {{c, -s, 0, s, c, 0, 0, 0, 1}};
}

Transform2D Transform2D::skew(Point2D amount) noexcept
{
	return {{1, amount.x, 0, amount.y, 1, 0, 0, 0, 1}};
}

Transform2D Transform2D::operator*(const Transform2D& inner) const noexcept
{
	Transform2D out;
	for (std::size_t row = 0; row < 3; ++row) {
		for (std::size_t column = 0; column < 3; ++column) {
			double sum = 0;
			for (std::size_t k = 0; k < 3; ++k) {
				sum += m[row * 3 + k] * inner.m[k * 3 + column];
			}
			out.m[row * 3 + column] = sum;
		}
	}
	return out;
}

Transform2D Transform2D::about(Point2D center) const noexcept
{
	return translation(center) * *this * translation({-center.x, -center.y});
}

Transform2D Transform2D::inScale(Point2D scale) const noexcept
{
	return scaling(scale) * *this * scaling({1.0 / scale.x, 1.0 / scale.y});
}

std::optional<Transform2D> Transform2D::inverse() const noexcept
{
	const double a = m[4] * m[8] - m[5] * m[7];
	const double b = m[5] * m[6] - m[3] * m[8];
	const double c = m[3] * m[7] - m[4] * m[6];
	const double determinant = m[0] * a + m[1] * b + m[2] * c;
	if (!std::isfinite(determinant) || std::abs(determinant) < 1e-15) {
		return std::nullopt;
	}
	const double k = 1.0 / determinant;
	return Transform2D{{a * k, (m[2] * m[7] - m[1] * m[8]) * k, (m[1] * m[5] - m[2] * m[4]) * k,
	                    b * k, (m[0] * m[8] - m[2] * m[6]) * k, (m[2] * m[3] - m[0] * m[5]) * k,
	                    c * k, (m[1] * m[6] - m[0] * m[7]) * k, (m[0] * m[4] - m[1] * m[3]) * k}};
}

std::optional<Point2D> Transform2D::apply(Point2D point) const noexcept
{
	const double w = m[6] * point.x + m[7] * point.y + m[8];
	if (!(w > 0)) {
		return std::nullopt;
	}
	return Point2D{(m[0] * point.x + m[1] * point.y + m[2]) / w, (m[3] * point.x + m[4] * point.y + m[5]) / w};
}

std::optional<RectD> Transform2D::bounds(const RectD& rect) const noexcept
{
	std::optional<RectD> out;
	for (const Point2D corner : {Point2D{rect.x1, rect.y1}, Point2D{rect.x2, rect.y1}, Point2D{rect.x2, rect.y2}, Point2D{rect.x1, rect.y2}}) {
		const std::optional<Point2D> p = apply(corner);
		if (!p) {
			return std::nullopt;
		}
		out = out ? RectD{std::min(out->x1, p->x), std::min(out->y1, p->y), std::max(out->x2, p->x), std::max(out->y2, p->y)} : RectD{p->x, p->y, p->x, p->y};
	}
	return out;
}

bool Transform2D::isIdentity(double tolerance) const noexcept
{
	const Transform2D identity;
	for (std::size_t i = 0; i < m.size(); ++i) {
		if (!(std::abs(m[i] - identity.m[i]) <= tolerance)) {
			return false;
		}
	}
	return true;
}

OFXGRIP_NAMESPACE_END
