// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "../../src/core/fmm/FmmKernels.hpp"

#include <ofxgrip/core/Fmm.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace ofxgrip;

namespace {

std::vector<float> lcgCloud(std::uint32_t n, std::uint32_t seed, float span)
{
	std::vector<float> values(n);
	std::uint32_t state = seed;
	for (float& value : values) {
		state = state * 1664525u + 1013904223u;
		value = (static_cast<float>(state >> 8) / 16777216.0f - 0.5f) * span;
	}
	return values;
}

float relativeError(float ax, float ay, float az, float bx, float by, float bz)
{
	const float dx = ax - bx;
	const float dy = ay - by;
	const float dz = az - bz;
	return std::sqrt(dx * dx + dy * dy + dz * dz) / (std::sqrt(bx * bx + by * by + bz * bz) + 1e-20f);
}

}  // namespace

TEST(FmmKernels, SelfInteractionEqualsTheDirectReferenceBitForBit)
{
	for (std::uint32_t n = 1; n <= 300; n = n < 16 ? n + 1 : n + 37) {
		const std::vector<float> x = lcgCloud(n, 11u + n, 4.0f);
		const std::vector<float> y = lcgCloud(n, 22u + n, 4.0f);
		const std::vector<float> z = lcgCloud(n, 33u + n, 4.0f);
		const std::vector<float> s(n, 1.0f);
		const float eps = 1e-2f;
		std::vector<float> ex(n, 0.0f);
		std::vector<float> ey(n, 0.0f);
		std::vector<float> ez(n, 0.0f);
		std::vector<float> dx(n);
		std::vector<float> dy(n);
		std::vector<float> dz(n);

		fmm::fieldP2P(x.data(), y.data(), z.data(), ex.data(), ey.data(), ez.data(), n, x.data(), y.data(), z.data(),
		              s.data(), n, eps * eps);
		fmmEvaluateFieldDirect(eps, x, y, z, s, dx, dy, dz);

		// Both sum in source order with the exact reciprocal square root, and the self term adds an
		// exact zero, so the kernel and the reference agree bit for bit.
		EXPECT_EQ(0, std::memcmp(ex.data(), dx.data(), sizeof(float) * n)) << "n=" << n;
		EXPECT_EQ(0, std::memcmp(ey.data(), dy.data(), sizeof(float) * n)) << "n=" << n;
		EXPECT_EQ(0, std::memcmp(ez.data(), dz.data(), sizeof(float) * n)) << "n=" << n;
	}
}

TEST(FmmKernels, DisjointSetsMatchAHandSummedReference)
{
	const std::uint32_t nt = 50;
	const std::uint32_t ns = 70;
	const std::vector<float> tx = lcgCloud(nt, 1, 2.0f);
	const std::vector<float> ty = lcgCloud(nt, 2, 2.0f);
	const std::vector<float> tz = lcgCloud(nt, 3, 2.0f);
	const std::vector<float> sx = lcgCloud(ns, 4, 2.0f);
	const std::vector<float> sy = lcgCloud(ns, 5, 2.0f);
	const std::vector<float> sz = lcgCloud(ns, 6, 2.0f);
	std::vector<float> ss(ns);
	for (std::uint32_t j = 0; j < ns; ++j) {
		ss[j] = j % 2 != 0 ? 1.0f : 2.0f;
	}
	const float eps2 = 1e-4f;
	std::vector<float> ex(nt, 0.0f);
	std::vector<float> ey(nt, 0.0f);
	std::vector<float> ez(nt, 0.0f);
	fmm::fieldP2P(tx.data(), ty.data(), tz.data(), ex.data(), ey.data(), ez.data(), nt, sx.data(), sy.data(), sz.data(),
	              ss.data(), ns, eps2);

	for (std::uint32_t i = 0; i < nt; ++i) {
		float rx = 0;
		float ry = 0;
		float rz = 0;
		for (std::uint32_t j = 0; j < ns; ++j) {
			const float dx = sx[j] - tx[i];
			const float dy = sy[j] - ty[i];
			const float dz = sz[j] - tz[i];
			const float r2 = dx * dx + dy * dy + dz * dz + eps2;
			const float w = ss[j] / (r2 * std::sqrt(r2));
			rx += w * dx;
			ry += w * dy;
			rz += w * dz;
		}
		EXPECT_LT(relativeError(ex[i], ey[i], ez[i], rx, ry, rz), 5e-5f) << "target " << i;
	}
}

TEST(FmmKernels, AccumulatesAcrossCalls)
{
	const std::uint32_t nt = 24;
	const std::uint32_t ns = 40;
	const std::vector<float> tx = lcgCloud(nt, 7, 3.0f);
	const std::vector<float> ty = lcgCloud(nt, 8, 3.0f);
	const std::vector<float> tz = lcgCloud(nt, 9, 3.0f);
	const std::vector<float> sx = lcgCloud(ns, 10, 3.0f);
	const std::vector<float> sy = lcgCloud(ns, 11, 3.0f);
	const std::vector<float> sz = lcgCloud(ns, 12, 3.0f);
	const std::vector<float> ss(ns, 1.0f);
	const float eps2 = 1e-3f;

	std::vector<float> wx(nt, 0.0f);
	std::vector<float> wy(nt, 0.0f);
	std::vector<float> wz(nt, 0.0f);
	fmm::fieldP2P(tx.data(), ty.data(), tz.data(), wx.data(), wy.data(), wz.data(), nt, sx.data(), sy.data(), sz.data(),
	              ss.data(), ns, eps2);

	std::vector<float> px(nt, 0.0f);
	std::vector<float> py(nt, 0.0f);
	std::vector<float> pz(nt, 0.0f);
	const std::uint32_t half = ns / 2;
	fmm::fieldP2P(tx.data(), ty.data(), tz.data(), px.data(), py.data(), pz.data(), nt, sx.data(), sy.data(), sz.data(),
	              ss.data(), half, eps2);
	fmm::fieldP2P(tx.data(), ty.data(), tz.data(), px.data(), py.data(), pz.data(), nt, sx.data() + half,
	              sy.data() + half, sz.data() + half, ss.data() + half, ns - half, eps2);

	// Two calls group the same terms differently, so the sums agree to rounding.
	for (std::uint32_t i = 0; i < nt; ++i) {
		EXPECT_LT(relativeError(px[i], py[i], pz[i], wx[i], wy[i], wz[i]), 1e-4f) << "target " << i;
	}
}

TEST(FmmKernels, IsDeterministic)
{
	const std::uint32_t n = 133;
	const std::vector<float> x = lcgCloud(n, 101, 5.0f);
	const std::vector<float> y = lcgCloud(n, 102, 5.0f);
	const std::vector<float> z = lcgCloud(n, 103, 5.0f);
	const std::vector<float> s(n, 1.0f);
	const float eps2 = 1e-3f;
	std::vector<float> a(3u * n, 0.0f);
	std::vector<float> b(3u * n, 0.0f);
	fmm::fieldP2P(x.data(), y.data(), z.data(), a.data(), a.data() + n, a.data() + 2u * n, n, x.data(), y.data(),
	              z.data(), s.data(), n, eps2);
	fmm::fieldP2P(x.data(), y.data(), z.data(), b.data(), b.data() + n, b.data() + 2u * n, n, x.data(), y.data(),
	              z.data(), s.data(), n, eps2);
	EXPECT_EQ(0, std::memcmp(a.data(), b.data(), sizeof(float) * a.size()));
}
