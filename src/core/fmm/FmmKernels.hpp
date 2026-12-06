// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FmmKernels.hpp
	@brief The particle-to-particle (P2P) near-field kernel of the Fast Multipole Method.

	Internal to core. This is FxGrip's `FxGripFMMKernels`. The kernel evaluates the exact softened
	field between two body ranges with `1 / std::sqrt(r²)`, which IEEE 754 rounds correctly, so it
	gives the same bits on every platform. Targets run in blocks of eight independent lanes, a shape
	the compiler may vectorize without reordering any sum.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cstdint>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

/*! Adds Σ_j ss_j · (s_j − t_i) / (|s_j − t_i|² + ε²)^{3/2} into (ex, ey, ez) for each target.

    Each target's sum runs in source order from zero and is then added to its accumulator. The
    target and source ranges may be the same arrays: with ε² > 0 the self term is exactly zero. */
void fieldP2P(const float* tx, const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt,
              const float* sx, const float* sy, const float* sz, const float* ss, std::uint32_t ns, float eps2) noexcept;

}  // namespace fmm

OFXGRIP_NAMESPACE_END
