// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "FmmKernels.hpp"

#include <array>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

namespace {

constexpr std::uint32_t kLanes = 8;
using Lanes = std::array<float, kLanes>;

}  // namespace

void fieldP2P(const float* tx, const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt,
              const float* sx, const float* sy, const float* sz, const float* ss, std::uint32_t ns, float eps2) noexcept
{
	if (nt == 0 || ns == 0) {
		return;
	}
	for (std::uint32_t base = 0; base < nt; base += kLanes) {
		const std::uint32_t blockCount = nt - base < kLanes ? nt - base : kLanes;
		Lanes bx{};
		Lanes by{};
		Lanes bz{};
		for (std::uint32_t l = 0; l < blockCount; ++l) {
			bx[l] = tx[base + l];
			by[l] = ty[base + l];
			bz[l] = tz[base + l];
		}
		Lanes accx{};
		Lanes accy{};
		Lanes accz{};
		for (std::uint32_t j = 0; j < ns; ++j) {
			const float px = sx[j];
			const float py = sy[j];
			const float pz = sz[j];
			const float strength = ss[j];
			for (std::uint32_t l = 0; l < kLanes; ++l) {
				const float dx = px - bx[l];
				const float dy = py - by[l];
				const float dz = pz - bz[l];
				const float r2 = dx * dx + dy * dy + dz * dz + eps2;
				const float inv = 1.0f / std::sqrt(r2);
				const float w = strength * inv * inv * inv;
				accx[l] += w * dx;
				accy[l] += w * dy;
				accz[l] += w * dz;
			}
		}
		for (std::uint32_t l = 0; l < blockCount; ++l) {
			ex[base + l] += accx[l];
			ey[base + l] += accy[l];
			ez[base + l] += accz[l];
		}
	}
}

}  // namespace fmm

OFXGRIP_NAMESPACE_END
