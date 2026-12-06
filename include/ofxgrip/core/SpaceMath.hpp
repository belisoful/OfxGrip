// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceMath.hpp
	@brief Vectors, quaternions, and 4×4 transforms for Space.

	Introduced in OfxGrip 0.5.0. These replace the Apple `simd` types FxGrip's Space code uses, with
	the same conventions:

	- A transform maps a point as `M * (p, 1)`. Matrices are column-major: `columns[3]` holds the
	  translation, and the upper-left 3×3 is rotation times scale.
	- A quaternion is `(x, y, z, w)` with `w` the real part, and acts on a vector as `q v q⁻¹`.

	Every operation is plain IEEE arithmetic in a fixed order, so results agree across compilers
	and architectures when the caller builds without floating-point contraction.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

/*! Three floats. Introduced in OfxGrip 0.5.0. */
struct Float3 {
	float x{0};
	float y{0};
	float z{0};

	constexpr Float3 operator+(Float3 o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
	constexpr Float3 operator-(Float3 o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
	constexpr Float3 operator-() const noexcept { return {-x, -y, -z}; }
	constexpr Float3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
	constexpr Float3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }
	constexpr Float3& operator+=(Float3 o) noexcept
	{
		x += o.x;
		y += o.y;
		z += o.z;
		return *this;
	}
	constexpr bool operator==(const Float3&) const noexcept = default;
};

constexpr float dot(Float3 a, Float3 b) noexcept
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}
constexpr Float3 cross(Float3 a, Float3 b) noexcept
{
	return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Float3 v) noexcept
{
	return std::sqrt(dot(v, v));
}
/*! The unit vector along `v`, or zero for a zero vector. */
inline Float3 normalize(Float3 v) noexcept
{
	const float n = length(v);
	return n > 0 ? v / n : Float3{};
}
inline float distance(Float3 a, Float3 b) noexcept
{
	return length(a - b);
}

/*! Four floats: a homogeneous point or a matrix column. Introduced in OfxGrip 0.5.0. */
struct Float4 {
	float x{0};
	float y{0};
	float z{0};
	float w{0};

	constexpr Float3 xyz() const noexcept { return {x, y, z}; }
	constexpr bool operator==(const Float4&) const noexcept = default;
};

/*! A rotation as a quaternion. Introduced in OfxGrip 0.5.0. */
struct Quat {
	float x{0};
	float y{0};
	float z{0};
	float w{1};

	/*! The rotation by `angle` radians about `axis`, which must be a unit vector. */
	static Quat fromAxisAngle(Float3 axis, float angle) noexcept;
	constexpr Float3 vector() const noexcept { return {x, y, z}; }
	/*! The rotation's angle in radians, 0 to 2π. */
	float angle() const noexcept;
	/*! The rotation's unit axis, or the x axis for no rotation. */
	Float3 axis() const noexcept;
	Quat inverse() const noexcept;
	Quat normalized() const noexcept;
	/*! The vector rotated. */
	Float3 act(Float3 v) const noexcept;
	/*! `this` after `o`: the rotation `o`, then `this`. */
	Quat operator*(const Quat& o) const noexcept;
	constexpr bool operator==(const Quat&) const noexcept = default;
};

constexpr float dot(const Quat& a, const Quat& b) noexcept
{
	return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

/*! A 4×4 transform, column-major. Introduced in OfxGrip 0.5.0. */
struct Float4x4 {
	Float4 columns[4]{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

	static constexpr Float4x4 identity() noexcept { return {}; }
	/*! A translation. */
	static constexpr Float4x4 translation(Float3 t) noexcept
	{
		Float4x4 m;
		m.columns[3] = {t.x, t.y, t.z, 1};
		return m;
	}
	/*! A rotation. */
	static Float4x4 rotation(const Quat& q) noexcept;
	/*! The matrix with rows and columns swapped. */
	Float4x4 transposed() const noexcept;
	/*! The inverse, or the identity for a singular matrix. */
	Float4x4 inverse() const noexcept;
	/*! The element at a row and a column. */
	float at(int row, int column) const noexcept;
	Float4 operator*(const Float4& v) const noexcept;
	Float4x4 operator*(const Float4x4& o) const noexcept;
	/*! A point transformed. */
	Float3 transformPoint(Float3 p) const noexcept;
	constexpr Float3 translationPart() const noexcept { return columns[3].xyz(); }
	constexpr bool operator==(const Float4x4&) const noexcept = default;
};

OFXGRIP_NAMESPACE_END
