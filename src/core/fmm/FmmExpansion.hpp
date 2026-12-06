// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FmmExpansion.hpp
	@brief The Cartesian multipole machinery of the Fast Multipole Method.

	Internal to core. This is FxGrip's `FxGripFMMExpansion`. The far field is a Taylor expansion of the
	Laplace potential φ(t) = Σ_j s_j / |t − r_j| in Cartesian multi-indices. Every operator rests on
	the Cartesian derivatives of 1/r up to a given order, which the tables build once by symbolic
	differentiation.

	- P2M: M_α = Σ_j s_j (r_j − c)^α / α!
	- M2P: E_i(t) = Σ_{|α|≤P} (−1)^{|α|} M_α (D^{α+e_i} g)(t − c), with g = 1/r.

	Arithmetic runs in double and stores in float. Every sum runs in a fixed index order, so the
	operators give the same bits on every platform when the translation unit builds without
	floating-point contraction. The one libm call is `std::sqrt`, which IEEE 754 rounds correctly.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

/*! The highest supported moment order. The power tables of the operators are sized for it. */
inline constexpr std::uint32_t kMaxOrder = 7;

/*! The number of Cartesian multi-indices with |α| ≤ order: (order+1)(order+2)(order+3)/6. */
constexpr std::uint32_t termCount(std::uint32_t order) noexcept
{
	return (order + 1u) * (order + 2u) * (order + 3u) / 6u;
}

/*! The derivative order the tables carry for a moment order: 2P covers M2L, and at least P+1
    covers the field. */
constexpr std::uint32_t derivativeOrder(std::uint32_t order) noexcept
{
	return 2u * order > order + 1u ? 2u * order : order + 1u;
}

/*! The largest derivative count, the length of a scratch buffer for any supported order. */
inline constexpr std::uint32_t kMaxDerivativeCount = termCount(derivativeOrder(kMaxOrder));

/*! One term of a derivative of 1/r: coef · x^a y^b z^c · r^(−m). */
struct DerivativeTerm {
	double coef{0};
	std::uint8_t a{0};
	std::uint8_t b{0};
	std::uint8_t c{0};
	std::uint8_t m{0};
};

/*! Read-only tables for one moment order: multi-index lists, inverse factorials, binomials, and the
    symbolic derivative terms of 1/r. Shared read-only, so several threads may use one at once. */
struct ExpansionTables {
	/*! Builds the tables for moment order `order`, clamped to `kMaxOrder`. */
	explicit ExpansionTables(std::uint32_t order);

	std::uint32_t order{0};
	std::uint32_t derivOrder{0};
	std::uint32_t momentCount{0};
	std::uint32_t derivCount{0};
	std::vector<std::uint8_t> ma;
	std::vector<std::uint8_t> mb;
	std::vector<std::uint8_t> mc;
	std::vector<float> invFactorial;
	std::vector<float> sign;
	/*! (a, b, c) → derivative index, stride derivOrder + 1, −1 where |a+b+c| exceeds derivOrder. */
	std::vector<std::int32_t> derivIndex;
	/*! Per moment α, the derivative index of α + e_axis. */
	std::vector<std::int32_t> momentPlus[3];
	/*! (a, b, c) → moment index, stride order + 1. */
	std::vector<std::int32_t> momentIndex;
	/*! [β · momentCount + α] → derivative index of α + β. */
	std::vector<std::int32_t> sumIndex;
	/*! C(n, k) at [n · (order + 1) + k]. */
	std::vector<double> binomial;
	/*! The terms of derivative d are terms[termStart[d], termStart[d + 1]). */
	std::vector<DerivativeTerm> terms;
	std::vector<std::uint32_t> termStart;
	std::uint32_t maxExponent{0};
	std::uint32_t maxRPower{1};

	/*! The derivative index of a multi-index, or −1 when |a+b+c| exceeds the derivative order. */
	std::int32_t derivativeIndex(std::uint32_t a, std::uint32_t b, std::uint32_t c) const noexcept;
};

/*! Fills the derivatives of 1/r at (ux, uy, uz) ≠ 0 into `out`, which holds `derivCount` floats. */
void evalDerivatives(const ExpansionTables& tables, float ux, float uy, float uz, float* out) noexcept;

/*! Adds s_j (r_j − c)^α / α! of every source into `moments`. */
void p2m(const ExpansionTables& tables, float cx, float cy, float cz, const float* sx, const float* sy, const float* sz,
         const float* ss, std::uint32_t ns, float* moments) noexcept;

/*! Adds the field of a multipole expansion at each target into (ex, ey, ez). Valid outside the
    expansion's cluster. */
void m2pField(const ExpansionTables& tables, float cx, float cy, float cz, const float* moments, const float* tx,
              const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt) noexcept;

/*! Adds a child's moments, shifted to the parent center, into `parentMoments`. */
void m2m(const ExpansionTables& tables, float ccx, float ccy, float ccz, const float* childMoments, float cpx, float cpy,
         float cpz, float* parentMoments) noexcept;

/*! Adds the local expansion about (clx, cly, clz) of a well-separated multipole into `local`. */
void m2l(const ExpansionTables& tables, float cmx, float cmy, float cmz, const float* moments, float clx, float cly,
         float clz, float* local) noexcept;

/*! Adds a parent local expansion, shifted to the child center, into `childLocal`. */
void l2l(const ExpansionTables& tables, float cpx, float cpy, float cpz, const float* parentLocal, float ccx, float ccy,
         float ccz, float* childLocal) noexcept;

/*! Adds the field of a local expansion at each target into (ex, ey, ez). */
void l2pField(const ExpansionTables& tables, float clx, float cly, float clz, const float* local, const float* tx,
              const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt) noexcept;

}  // namespace fmm

OFXGRIP_NAMESPACE_END
