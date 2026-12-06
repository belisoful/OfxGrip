// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "FmmExpansion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

namespace {

constexpr std::uint32_t kMaxDerivativeOrder = derivativeOrder(kMaxOrder);
using MomentPowers = std::array<double, kMaxOrder + 1u>;

/*! Fills the moment multi-indices of total order 0, 1, …, order in a fixed enumeration. */
void enumerate(std::uint32_t order, std::vector<std::uint8_t>& a, std::vector<std::uint8_t>& b,
               std::vector<std::uint8_t>& c)
{
	a.clear();
	b.clear();
	c.clear();
	for (std::uint32_t total = 0; total <= order; ++total) {
		for (std::uint32_t ai = 0; ai <= total; ++ai) {
			for (std::uint32_t bi = 0; bi <= total - ai; ++bi) {
				a.push_back(static_cast<std::uint8_t>(ai));
				b.push_back(static_cast<std::uint8_t>(bi));
				c.push_back(static_cast<std::uint8_t>(total - ai - bi));
			}
		}
	}
}

/*! n! by repeated multiplication. Exact in double for every n the tables use. */
double factorial(std::uint32_t n) noexcept
{
	double f = 1.0;
	for (std::uint32_t i = 2; i <= n; ++i) {
		f *= static_cast<double>(i);
	}
	return f;
}

std::uint32_t flatten(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t stride) noexcept
{
	return (a * stride + b) * stride + c;
}

using TermList = std::vector<DerivativeTerm>;

void addTerm(TermList& list, double coef, std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t m)
{
	if (coef == 0.0) {
		return;
	}
	for (DerivativeTerm& t : list) {
		if (t.a == a && t.b == b && t.c == c && t.m == m) {
			t.coef += coef;
			return;
		}
	}
	list.push_back({coef, a, b, c, m});
}

/*! d/dx [coef x^a y^b z^c r^-m] = coef a x^(a-1) y^b z^c r^-m − coef m x^(a+1) y^b z^c r^-(m+2). */
void differentiate(const TermList& in, std::uint32_t axis, TermList& out)
{
	for (const DerivativeTerm& t : in) {
		const std::array<std::uint8_t, 3> e{t.a, t.b, t.c};
		if (e[axis] > 0) {
			std::array<std::uint8_t, 3> down = e;
			down[axis] = static_cast<std::uint8_t>(e[axis] - 1u);
			addTerm(out, t.coef * static_cast<double>(e[axis]), down[0], down[1], down[2], t.m);
		}
		std::array<std::uint8_t, 3> up = e;
		up[axis] = static_cast<std::uint8_t>(e[axis] + 1u);
		addTerm(out, -t.coef * static_cast<double>(t.m), up[0], up[1], up[2], static_cast<std::uint8_t>(t.m + 2u));
	}
}

void fillPowers(double dx, double dy, double dz, std::uint32_t order, MomentPowers& xp, MomentPowers& yp,
                MomentPowers& zp) noexcept
{
	xp[0] = 1.0;
	yp[0] = 1.0;
	zp[0] = 1.0;
	for (std::uint32_t e = 1; e <= order; ++e) {
		xp[e] = xp[e - 1] * dx;
		yp[e] = yp[e - 1] * dy;
		zp[e] = zp[e - 1] * dz;
	}
}

std::size_t index(std::int32_t value) noexcept
{
	return static_cast<std::size_t>(value);
}

}  // namespace

ExpansionTables::ExpansionTables(std::uint32_t requestedOrder)
{
	order = std::min(requestedOrder, kMaxOrder);
	derivOrder = derivativeOrder(order);
	momentCount = termCount(order);
	derivCount = termCount(derivOrder);

	enumerate(order, ma, mb, mc);
	invFactorial.resize(momentCount);
	sign.resize(momentCount);
	for (std::uint32_t k = 0; k < momentCount; ++k) {
		const std::uint32_t a = ma[k];
		const std::uint32_t b = mb[k];
		const std::uint32_t c = mc[k];
		invFactorial[k] = static_cast<float>(1.0 / (factorial(a) * factorial(b) * factorial(c)));
		sign[k] = ((a + b + c) & 1u) != 0 ? -1.0f : 1.0f;
	}

	std::vector<std::uint8_t> da;
	std::vector<std::uint8_t> db;
	std::vector<std::uint8_t> dc;
	enumerate(derivOrder, da, db, dc);
	const std::uint32_t stride = derivOrder + 1u;
	derivIndex.assign(static_cast<std::size_t>(stride) * stride * stride, -1);
	for (std::uint32_t d = 0; d < derivCount; ++d) {
		derivIndex[flatten(da[d], db[d], dc[d], stride)] = static_cast<std::int32_t>(d);
	}

	// Each derivative differentiates the parent one lower on its first nonzero axis.
	std::vector<TermList> lists(derivCount);
	for (std::uint32_t d = 0; d < derivCount; ++d) {
		const std::uint32_t a = da[d];
		const std::uint32_t b = db[d];
		const std::uint32_t c = dc[d];
		if (a + b + c == 0) {
			addTerm(lists[d], 1.0, 0, 0, 0, 1);
		} else {
			const std::uint32_t axis = a > 0 ? 0u : (b > 0 ? 1u : 2u);
			const std::uint32_t pa = axis == 0 ? a - 1u : a;
			const std::uint32_t pb = axis == 1 ? b - 1u : b;
			const std::uint32_t pc = axis == 2 ? c - 1u : c;
			const std::int32_t parent = derivIndex[flatten(pa, pb, pc, stride)];
			differentiate(lists[index(parent)], axis, lists[d]);
		}
		for (const DerivativeTerm& t : lists[d]) {
			maxExponent = std::max({maxExponent, static_cast<std::uint32_t>(t.a), static_cast<std::uint32_t>(t.b),
			                        static_cast<std::uint32_t>(t.c)});
			maxRPower = std::max(maxRPower, static_cast<std::uint32_t>(t.m));
		}
	}
	termStart.resize(static_cast<std::size_t>(derivCount) + 1u);
	for (std::uint32_t d = 0; d < derivCount; ++d) {
		termStart[d] = static_cast<std::uint32_t>(terms.size());
		terms.insert(terms.end(), lists[d].begin(), lists[d].end());
	}
	termStart[derivCount] = static_cast<std::uint32_t>(terms.size());

	for (std::vector<std::int32_t>& plus : momentPlus) {
		plus.resize(momentCount);
	}
	for (std::uint32_t k = 0; k < momentCount; ++k) {
		const std::uint32_t a = ma[k];
		const std::uint32_t b = mb[k];
		const std::uint32_t c = mc[k];
		momentPlus[0][k] = derivIndex[flatten(a + 1u, b, c, stride)];
		momentPlus[1][k] = derivIndex[flatten(a, b + 1u, c, stride)];
		momentPlus[2][k] = derivIndex[flatten(a, b, c + 1u, stride)];
	}

	const std::uint32_t mstride = order + 1u;
	momentIndex.assign(static_cast<std::size_t>(mstride) * mstride * mstride, -1);
	for (std::uint32_t k = 0; k < momentCount; ++k) {
		momentIndex[flatten(ma[k], mb[k], mc[k], mstride)] = static_cast<std::int32_t>(k);
	}

	sumIndex.resize(static_cast<std::size_t>(momentCount) * momentCount);
	for (std::uint32_t b = 0; b < momentCount; ++b) {
		for (std::uint32_t a = 0; a < momentCount; ++a) {
			const std::uint32_t sa = static_cast<std::uint32_t>(ma[a]) + ma[b];
			const std::uint32_t sb = static_cast<std::uint32_t>(mb[a]) + mb[b];
			const std::uint32_t sc = static_cast<std::uint32_t>(mc[a]) + mc[b];
			sumIndex[static_cast<std::size_t>(b) * momentCount + a] = derivIndex[flatten(sa, sb, sc, stride)];
		}
	}

	binomial.assign(static_cast<std::size_t>(mstride) * mstride, 0.0);
	for (std::uint32_t n = 0; n <= order; ++n) {
		for (std::uint32_t k = 0; k <= n; ++k) {
			binomial[static_cast<std::size_t>(n) * mstride + k] = factorial(n) / (factorial(k) * factorial(n - k));
		}
	}
}

std::int32_t ExpansionTables::derivativeIndex(std::uint32_t a, std::uint32_t b, std::uint32_t c) const noexcept
{
	if (a + b + c > derivOrder) {
		return -1;
	}
	return derivIndex[flatten(a, b, c, derivOrder + 1u)];
}

void evalDerivatives(const ExpansionTables& tables, float ux, float uy, float uz, float* out) noexcept
{
	const double r2 = static_cast<double>(ux) * ux + static_cast<double>(uy) * uy + static_cast<double>(uz) * uz;
	const double rinv = 1.0 / std::sqrt(r2);

	std::array<double, kMaxDerivativeOrder + 1u> xp{};
	std::array<double, kMaxDerivativeOrder + 1u> yp{};
	std::array<double, kMaxDerivativeOrder + 1u> zp{};
	std::array<double, 2u * kMaxDerivativeOrder + 2u> rp{};
	xp[0] = 1.0;
	yp[0] = 1.0;
	zp[0] = 1.0;
	for (std::uint32_t e = 1; e <= tables.maxExponent; ++e) {
		xp[e] = xp[e - 1] * static_cast<double>(ux);
		yp[e] = yp[e - 1] * static_cast<double>(uy);
		zp[e] = zp[e - 1] * static_cast<double>(uz);
	}
	rp[0] = 1.0;
	for (std::uint32_t m = 1; m <= tables.maxRPower; ++m) {
		rp[m] = rp[m - 1] * rinv;
	}

	for (std::uint32_t d = 0; d < tables.derivCount; ++d) {
		double value = 0.0;
		for (std::uint32_t i = tables.termStart[d]; i < tables.termStart[d + 1u]; ++i) {
			const DerivativeTerm& t = tables.terms[i];
			value += t.coef * xp[t.a] * yp[t.b] * zp[t.c] * rp[t.m];
		}
		out[d] = static_cast<float>(value);
	}
}

void p2m(const ExpansionTables& tables, float cx, float cy, float cz, const float* sx, const float* sy, const float* sz,
         const float* ss, std::uint32_t ns, float* moments) noexcept
{
	MomentPowers xp{};
	MomentPowers yp{};
	MomentPowers zp{};
	for (std::uint32_t j = 0; j < ns; ++j) {
		fillPowers(static_cast<double>(sx[j]) - cx, static_cast<double>(sy[j]) - cy, static_cast<double>(sz[j]) - cz,
		           tables.order, xp, yp, zp);
		const double s = static_cast<double>(ss[j]);
		for (std::uint32_t k = 0; k < tables.momentCount; ++k) {
			const double mono = xp[tables.ma[k]] * yp[tables.mb[k]] * zp[tables.mc[k]];
			moments[k] += static_cast<float>(s * mono * static_cast<double>(tables.invFactorial[k]));
		}
	}
}

void m2pField(const ExpansionTables& tables, float cx, float cy, float cz, const float* moments, const float* tx,
              const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt) noexcept
{
	std::array<float, kMaxDerivativeCount> deriv{};
	for (std::uint32_t i = 0; i < nt; ++i) {
		evalDerivatives(tables, tx[i] - cx, ty[i] - cy, tz[i] - cz, deriv.data());
		double fx = 0.0;
		double fy = 0.0;
		double fz = 0.0;
		for (std::uint32_t k = 0; k < tables.momentCount; ++k) {
			const double sm = static_cast<double>(tables.sign[k]) * static_cast<double>(moments[k]);
			fx += sm * static_cast<double>(deriv[index(tables.momentPlus[0][k])]);
			fy += sm * static_cast<double>(deriv[index(tables.momentPlus[1][k])]);
			fz += sm * static_cast<double>(deriv[index(tables.momentPlus[2][k])]);
		}
		ex[i] += static_cast<float>(fx);
		ey[i] += static_cast<float>(fy);
		ez[i] += static_cast<float>(fz);
	}
}

void m2m(const ExpansionTables& tables, float ccx, float ccy, float ccz, const float* childMoments, float cpx, float cpy,
         float cpz, float* parentMoments) noexcept
{
	MomentPowers xp{};
	MomentPowers yp{};
	MomentPowers zp{};
	fillPowers(static_cast<double>(ccx) - cpx, static_cast<double>(ccy) - cpy, static_cast<double>(ccz) - cpz,
	           tables.order, xp, yp, zp);
	const std::uint32_t mstride = tables.order + 1u;
	for (std::uint32_t pa = 0; pa < tables.momentCount; ++pa) {
		const std::uint32_t aa = tables.ma[pa];
		const std::uint32_t ab = tables.mb[pa];
		const std::uint32_t ac = tables.mc[pa];
		double sum = 0.0;
		for (std::uint32_t pg = 0; pg < tables.momentCount; ++pg) {
			const std::uint32_t ga = tables.ma[pg];
			const std::uint32_t gb = tables.mb[pg];
			const std::uint32_t gc = tables.mc[pg];
			if (ga > aa || gb > ab || gc > ac) {
				continue;
			}
			const std::uint32_t da = aa - ga;
			const std::uint32_t db = ab - gb;
			const std::uint32_t dc = ac - gc;
			const std::int32_t di = tables.momentIndex[flatten(da, db, dc, mstride)];
			sum += static_cast<double>(childMoments[pg]) * xp[da] * yp[db] * zp[dc] *
			       static_cast<double>(tables.invFactorial[index(di)]);
		}
		parentMoments[pa] += static_cast<float>(sum);
	}
}

void m2l(const ExpansionTables& tables, float cmx, float cmy, float cmz, const float* moments, float clx, float cly,
         float clz, float* local) noexcept
{
	std::array<float, kMaxDerivativeCount> deriv{};
	evalDerivatives(tables, clx - cmx, cly - cmy, clz - cmz, deriv.data());
	const std::uint32_t mc = tables.momentCount;
	for (std::uint32_t pb = 0; pb < mc; ++pb) {
		double sum = 0.0;
		const std::int32_t* row = tables.sumIndex.data() + static_cast<std::size_t>(pb) * mc;
		for (std::uint32_t pa = 0; pa < mc; ++pa) {
			sum += static_cast<double>(tables.sign[pa]) * static_cast<double>(moments[pa]) *
			       static_cast<double>(deriv[index(row[pa])]);
		}
		local[pb] += static_cast<float>(static_cast<double>(tables.invFactorial[pb]) * sum);
	}
}

void l2l(const ExpansionTables& tables, float cpx, float cpy, float cpz, const float* parentLocal, float ccx, float ccy,
         float ccz, float* childLocal) noexcept
{
	MomentPowers xp{};
	MomentPowers yp{};
	MomentPowers zp{};
	fillPowers(static_cast<double>(ccx) - cpx, static_cast<double>(ccy) - cpy, static_cast<double>(ccz) - cpz,
	           tables.order, xp, yp, zp);
	const std::size_t bstride = tables.order + 1u;
	for (std::uint32_t pd = 0; pd < tables.momentCount; ++pd) {
		const std::uint32_t da = tables.ma[pd];
		const std::uint32_t db = tables.mb[pd];
		const std::uint32_t dc = tables.mc[pd];
		double sum = 0.0;
		for (std::uint32_t pb = 0; pb < tables.momentCount; ++pb) {
			const std::uint32_t ba = tables.ma[pb];
			const std::uint32_t bb = tables.mb[pb];
			const std::uint32_t bc = tables.mc[pb];
			if (ba < da || bb < db || bc < dc) {
				continue;
			}
			const double coef = tables.binomial[ba * bstride + da] * tables.binomial[bb * bstride + db] *
			                    tables.binomial[bc * bstride + dc];
			sum += static_cast<double>(parentLocal[pb]) * coef * xp[ba - da] * yp[bb - db] * zp[bc - dc];
		}
		childLocal[pd] += static_cast<float>(sum);
	}
}

void l2pField(const ExpansionTables& tables, float clx, float cly, float clz, const float* local, const float* tx,
              const float* ty, const float* tz, float* ex, float* ey, float* ez, std::uint32_t nt) noexcept
{
	MomentPowers xp{};
	MomentPowers yp{};
	MomentPowers zp{};
	for (std::uint32_t i = 0; i < nt; ++i) {
		fillPowers(static_cast<double>(tx[i]) - clx, static_cast<double>(ty[i]) - cly, static_cast<double>(tz[i]) - clz,
		           tables.order, xp, yp, zp);
		double fx = 0.0;
		double fy = 0.0;
		double fz = 0.0;
		for (std::uint32_t pb = 0; pb < tables.momentCount; ++pb) {
			const std::uint32_t ba = tables.ma[pb];
			const std::uint32_t bb = tables.mb[pb];
			const std::uint32_t bc = tables.mc[pb];
			const double value = static_cast<double>(local[pb]);
			// E_i = Σ_β L_β β_i (t − c_L)^{β − e_i}.
			if (ba > 0) {
				fx += value * static_cast<double>(ba) * xp[ba - 1] * yp[bb] * zp[bc];
			}
			if (bb > 0) {
				fy += value * static_cast<double>(bb) * xp[ba] * yp[bb - 1] * zp[bc];
			}
			if (bc > 0) {
				fz += value * static_cast<double>(bc) * xp[ba] * yp[bb] * zp[bc - 1];
			}
		}
		ex[i] += static_cast<float>(fx);
		ey[i] += static_cast<float>(fy);
		ez[i] += static_cast<float>(fz);
	}
}

}  // namespace fmm

OFXGRIP_NAMESPACE_END
