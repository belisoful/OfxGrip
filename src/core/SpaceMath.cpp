// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/SpaceMath.hpp>

OFXGRIP_NAMESPACE_BEGIN

Quat Quat::fromAxisAngle(Float3 axis, float angle) noexcept
{
	const float half = angle * 0.5f;
	const float s = std::sin(half);
	return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

float Quat::angle() const noexcept
{
	return 2.0f * std::atan2(length(vector()), w);
}

Float3 Quat::axis() const noexcept
{
	const float n = length(vector());
	return n > 0 ? vector() / n : Float3{1, 0, 0};
}

Quat Quat::inverse() const noexcept
{
	const float n = dot(*this, *this);
	if (n <= 0) {
		return {};
	}
	return {-x / n, -y / n, -z / n, w / n};
}

Quat Quat::normalized() const noexcept
{
	const float n = std::sqrt(dot(*this, *this));
	if (n <= 0) {
		return {};
	}
	return {x / n, y / n, z / n, w / n};
}

Float3 Quat::act(Float3 v) const noexcept
{
	const Quat p{v.x, v.y, v.z, 0};
	const Quat r = (*this * p) * inverse();
	return r.vector();
}

Quat Quat::operator*(const Quat& o) const noexcept
{
	const Float3 a = vector();
	const Float3 b = o.vector();
	const Float3 v = b * w + a * o.w + cross(a, b);
	return {v.x, v.y, v.z, w * o.w - dot(a, b)};
}

Float4x4 Float4x4::rotation(const Quat& q) noexcept
{
	const float xx = q.x * q.x;
	const float yy = q.y * q.y;
	const float zz = q.z * q.z;
	const float xy = q.x * q.y;
	const float xz = q.x * q.z;
	const float yz = q.y * q.z;
	const float wx = q.w * q.x;
	const float wy = q.w * q.y;
	const float wz = q.w * q.z;
	Float4x4 m;
	m.columns[0] = {1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 0};
	m.columns[1] = {2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0};
	m.columns[2] = {2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy), 0};
	return m;
}

float Float4x4::at(int row, int column) const noexcept
{
	const Float4& c = columns[column];
	switch (row) {
	case 0:
		return c.x;
	case 1:
		return c.y;
	case 2:
		return c.z;
	default:
		return c.w;
	}
}

Float4x4 Float4x4::transposed() const noexcept
{
	Float4x4 t;
	for (int c = 0; c < 4; ++c) {
		t.columns[c] = {at(c, 0), at(c, 1), at(c, 2), at(c, 3)};
	}
	return t;
}

Float4x4 Float4x4::inverse() const noexcept
{
	// Cofactors in double, so a well-conditioned transform inverts to within a float ulp.
	double m[16];
	for (int c = 0; c < 4; ++c) {
		for (int r = 0; r < 4; ++r) {
			m[c * 4 + r] = at(r, c);
		}
	}
	double inv[16];
	inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
	inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
	inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
	inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
	inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
	inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
	inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
	inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
	inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
	inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
	inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
	inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
	inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
	inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
	inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
	inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
	const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
	if (det == 0.0 || !std::isfinite(det)) {
		return identity();
	}
	Float4x4 out;
	for (int c = 0; c < 4; ++c) {
		out.columns[c] = {static_cast<float>(inv[c * 4] / det), static_cast<float>(inv[c * 4 + 1] / det), static_cast<float>(inv[c * 4 + 2] / det), static_cast<float>(inv[c * 4 + 3] / det)};
	}
	return out;
}

Float4 Float4x4::operator*(const Float4& v) const noexcept
{
	const Float4& a = columns[0];
	const Float4& b = columns[1];
	const Float4& c = columns[2];
	const Float4& d = columns[3];
	return {a.x * v.x + b.x * v.y + c.x * v.z + d.x * v.w, a.y * v.x + b.y * v.y + c.y * v.z + d.y * v.w, a.z * v.x + b.z * v.y + c.z * v.z + d.z * v.w, a.w * v.x + b.w * v.y + c.w * v.z + d.w * v.w};
}

Float4x4 Float4x4::operator*(const Float4x4& o) const noexcept
{
	Float4x4 out;
	for (int c = 0; c < 4; ++c) {
		out.columns[c] = *this * o.columns[c];
	}
	return out;
}

Float3 Float4x4::transformPoint(Float3 p) const noexcept
{
	return (*this * Float4{p.x, p.y, p.z, 1}).xyz();
}

OFXGRIP_NAMESPACE_END
