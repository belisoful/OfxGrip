// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "../../src/core/fmm/FmmExpansion.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace ofxgrip;

namespace {

struct Points {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> z;
	std::vector<float> s;

	std::uint32_t count() const { return static_cast<std::uint32_t>(x.size()); }
};

/*! Unit sources in the cube of half-width `radius` about `center`. */
Points cluster(std::uint32_t n, std::array<float, 3> center, float radius, std::uint32_t seed)
{
	Points points{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n), std::vector<float>(n, 1.0f)};
	std::uint32_t state = seed;
	const auto next = [&state, radius] {
		state = state * 1664525u + 1013904223u;
		return (static_cast<float>(state >> 8) / 16777216.0f - 0.5f) * 2.0f * radius;
	};
	for (std::uint32_t j = 0; j < n; ++j) {
		points.x[j] = center[0] + next();
		points.y[j] = center[1] + next();
		points.z[j] = center[2] + next();
	}
	return points;
}

/*! The unsoftened direct field at the targets, in double. */
Points directField(const Points& targets, const Points& sources)
{
	const std::uint32_t nt = targets.count();
	Points field{std::vector<float>(nt), std::vector<float>(nt), std::vector<float>(nt), {}};
	for (std::uint32_t i = 0; i < nt; ++i) {
		double fx = 0;
		double fy = 0;
		double fz = 0;
		for (std::uint32_t j = 0; j < sources.count(); ++j) {
			const double dx = static_cast<double>(sources.x[j]) - targets.x[i];
			const double dy = static_cast<double>(sources.y[j]) - targets.y[i];
			const double dz = static_cast<double>(sources.z[j]) - targets.z[i];
			const double r2 = dx * dx + dy * dy + dz * dz;
			const double w = sources.s[j] / (r2 * std::sqrt(r2));
			fx += w * dx;
			fy += w * dy;
			fz += w * dz;
		}
		field.x[i] = static_cast<float>(fx);
		field.y[i] = static_cast<float>(fy);
		field.z[i] = static_cast<float>(fz);
	}
	return field;
}

/*! The worst relative difference between two fields over all targets. */
float worstRelativeError(const Points& a, const Points& b)
{
	float worst = 0;
	for (std::size_t i = 0; i < a.x.size(); ++i) {
		const float dx = a.x[i] - b.x[i];
		const float dy = a.y[i] - b.y[i];
		const float dz = a.z[i] - b.z[i];
		const float magnitude = std::sqrt(b.x[i] * b.x[i] + b.y[i] * b.y[i] + b.z[i] * b.z[i]) + 1e-20f;
		worst = std::max(worst, std::sqrt(dx * dx + dy * dy + dz * dz) / magnitude);
	}
	return worst;
}

Points zeroField(std::uint32_t n)
{
	return {std::vector<float>(n, 0.0f), std::vector<float>(n, 0.0f), std::vector<float>(n, 0.0f), {}};
}

Points targetsAt(std::initializer_list<std::array<float, 3>> positions)
{
	Points targets;
	for (const std::array<float, 3>& p : positions) {
		targets.x.push_back(p[0]);
		targets.y.push_back(p[1]);
		targets.z.push_back(p[2]);
	}
	return targets;
}

float multipoleClusterError(std::uint32_t order, float separation)
{
	const Points sources = cluster(60, {0, 0, 0}, 1.0f, 4242u);
	Points targets;
	for (std::uint32_t i = 0; i < 8; ++i) {
		const float th = static_cast<float>(i) * 0.9f;
		const float ph = static_cast<float>(i) * 1.7f;
		targets.x.push_back(separation * std::cos(th) * std::sin(ph));
		targets.y.push_back(separation * std::sin(th) * std::sin(ph));
		targets.z.push_back(separation * std::cos(ph));
	}
	const fmm::ExpansionTables tables(order);
	std::vector<float> moments(tables.momentCount, 0.0f);
	fmm::p2m(tables, 0, 0, 0, sources.x.data(), sources.y.data(), sources.z.data(), sources.s.data(), sources.count(),
	         moments.data());
	Points field = zeroField(targets.count());
	fmm::m2pField(tables, 0, 0, 0, moments.data(), targets.x.data(), targets.y.data(), targets.z.data(), field.x.data(),
	              field.y.data(), field.z.data(), targets.count());
	return worstRelativeError(field, directField(targets, sources));
}

}  // namespace

TEST(FmmExpansion, DerivativesOfTheInverseDistanceMatchTheirClosedForms)
{
	const fmm::ExpansionTables t(4);
	const float x = 0.7f;
	const float y = -1.3f;
	const float z = 0.5f;
	const double r2 = static_cast<double>(x) * x + static_cast<double>(y) * y + static_cast<double>(z) * z;
	const double r = std::sqrt(r2);
	const double r5 = r2 * r2 * r;
	std::vector<float> d(t.derivCount);
	fmm::evalDerivatives(t, x, y, z, d.data());
	const auto at = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
		return d[static_cast<std::size_t>(t.derivativeIndex(a, b, c))];
	};

	EXPECT_NEAR(at(0, 0, 0), 1.0 / r, 1e-5);
	EXPECT_NEAR(at(1, 0, 0), -x / (r2 * r), 1e-5);
	EXPECT_NEAR(at(0, 1, 0), -y / (r2 * r), 1e-5);
	EXPECT_NEAR(at(2, 0, 0), (3.0 * x * x - r2) / r5, 1e-5);
	EXPECT_NEAR(at(1, 1, 0), 3.0 * x * y / r5, 1e-5);
	EXPECT_NEAR(at(0, 1, 1), 3.0 * y * z / r5, 1e-5);
	EXPECT_NEAR(at(2, 0, 0) + at(0, 2, 0) + at(0, 0, 2), 0.0f, 1e-4f) << "1/r is harmonic away from the origin";
	EXPECT_EQ(t.derivativeIndex(5, 4, 0), -1) << "beyond the derivative order";
}

TEST(FmmExpansion, MonopoleAtTheCenterReproducesTheExactField)
{
	const fmm::ExpansionTables t(4);
	const Points source{{1.0f}, {2.0f}, {-0.5f}, {3.0f}};
	std::vector<float> moments(t.momentCount, 0.0f);
	fmm::p2m(t, 1.0f, 2.0f, -0.5f, source.x.data(), source.y.data(), source.z.data(), source.s.data(), 1,
	         moments.data());

	const Points target = targetsAt({{5.0f, -3.0f, 4.0f}});
	Points field = zeroField(1);
	fmm::m2pField(t, 1.0f, 2.0f, -0.5f, moments.data(), target.x.data(), target.y.data(), target.z.data(),
	              field.x.data(), field.y.data(), field.z.data(), 1);
	const Points direct = directField(target, source);
	EXPECT_NEAR(field.x[0], direct.x[0], 1e-4f);
	EXPECT_NEAR(field.y[0], direct.y[0], 1e-4f);
	EXPECT_NEAR(field.z[0], direct.z[0], 1e-4f);
}

TEST(FmmExpansion, MultipoleErrorFallsAsTheOrderRises)
{
	// Cluster radius 1 and targets at distance 4: acceptance ratio 0.25.
	const float e2 = multipoleClusterError(2, 4.0f);
	const float e4 = multipoleClusterError(4, 4.0f);
	const float e6 = multipoleClusterError(6, 4.0f);
	EXPECT_LT(e2, 1e-2f);
	EXPECT_LT(e4, 1e-3f);
	EXPECT_LT(e4, e2);
	EXPECT_LT(e6, e4);
}

TEST(FmmExpansion, MultipoleErrorFallsAsTheTargetMovesAway)
{
	EXPECT_LT(multipoleClusterError(4, 8.0f), multipoleClusterError(4, 3.0f));
}

TEST(FmmExpansion, TermCountFollowsTheClosedForm)
{
	EXPECT_EQ(fmm::termCount(0), 1u);
	EXPECT_EQ(fmm::termCount(2), 10u);
	EXPECT_EQ(fmm::termCount(4), 35u);
	EXPECT_EQ(fmm::termCount(6), 84u);
	EXPECT_EQ(fmm::ExpansionTables(99).order, fmm::kMaxOrder) << "an order above the maximum is clamped";
}

TEST(FmmTranslation, M2MShiftsMomentsToTheParentAndKeepsTheField)
{
	const fmm::ExpansionTables t(4);
	const std::array<float, 3> cc{0.2f, -0.1f, 0.15f};
	const Points sources = cluster(40, cc, 0.5f, 99u);
	std::vector<float> child(t.momentCount, 0.0f);
	fmm::p2m(t, cc[0], cc[1], cc[2], sources.x.data(), sources.y.data(), sources.z.data(), sources.s.data(),
	         sources.count(), child.data());
	std::vector<float> parent(t.momentCount, 0.0f);
	fmm::m2m(t, cc[0], cc[1], cc[2], child.data(), 0, 0, 0, parent.data());

	Points targets;
	for (std::uint32_t i = 0; i < 6; ++i) {
		const float fi = static_cast<float>(i);
		targets.x.push_back(5.0f + fi);
		targets.y.push_back(-4.0f + 0.5f * fi);
		targets.z.push_back(3.0f - 0.3f * fi);
	}
	Points field = zeroField(6);
	fmm::m2pField(t, 0, 0, 0, parent.data(), targets.x.data(), targets.y.data(), targets.z.data(), field.x.data(),
	              field.y.data(), field.z.data(), 6);
	EXPECT_LT(worstRelativeError(field, directField(targets, sources)), 1e-3f);
}

TEST(FmmTranslation, M2LThenL2PReproducesADistantClustersField)
{
	const fmm::ExpansionTables t(4);
	const Points sources = cluster(50, {0, 0, 0}, 1.0f, 7u);
	std::vector<float> moments(t.momentCount, 0.0f);
	fmm::p2m(t, 0, 0, 0, sources.x.data(), sources.y.data(), sources.z.data(), sources.s.data(), sources.count(),
	         moments.data());
	const std::array<float, 3> cl{10.0f, 0.0f, 0.0f};
	std::vector<float> local(t.momentCount, 0.0f);
	fmm::m2l(t, 0, 0, 0, moments.data(), cl[0], cl[1], cl[2], local.data());

	Points targets;
	for (std::uint32_t i = 0; i < 8; ++i) {
		const float fi = static_cast<float>(i);
		targets.x.push_back(cl[0] + 0.3f * std::cos(fi));
		targets.y.push_back(cl[1] + 0.3f * std::sin(fi));
		targets.z.push_back(cl[2] + 0.2f * std::cos(fi * 0.7f));
	}
	Points field = zeroField(8);
	fmm::l2pField(t, cl[0], cl[1], cl[2], local.data(), targets.x.data(), targets.y.data(), targets.z.data(),
	              field.x.data(), field.y.data(), field.z.data(), 8);
	EXPECT_LT(worstRelativeError(field, directField(targets, sources)), 2e-3f);
}

TEST(FmmTranslation, L2LShiftsALocalExpansionWithoutChangingItsField)
{
	const fmm::ExpansionTables t(4);
	const Points sources = cluster(50, {0, 0, 0}, 1.0f, 31u);
	std::vector<float> moments(t.momentCount, 0.0f);
	fmm::p2m(t, 0, 0, 0, sources.x.data(), sources.y.data(), sources.z.data(), sources.s.data(), sources.count(),
	         moments.data());
	std::vector<float> parentLocal(t.momentCount, 0.0f);
	fmm::m2l(t, 0, 0, 0, moments.data(), 10.0f, 1.0f, -1.0f, parentLocal.data());
	std::vector<float> childLocal(t.momentCount, 0.0f);
	fmm::l2l(t, 10.0f, 1.0f, -1.0f, parentLocal.data(), 10.2f, 1.1f, -0.9f, childLocal.data());

	const Points target = targetsAt({{10.1f, 1.05f, -0.95f}});
	Points fromParent = zeroField(1);
	Points fromChild = zeroField(1);
	fmm::l2pField(t, 10.0f, 1.0f, -1.0f, parentLocal.data(), target.x.data(), target.y.data(), target.z.data(),
	              fromParent.x.data(), fromParent.y.data(), fromParent.z.data(), 1);
	fmm::l2pField(t, 10.2f, 1.1f, -0.9f, childLocal.data(), target.x.data(), target.y.data(), target.z.data(),
	              fromChild.x.data(), fromChild.y.data(), fromChild.z.data(), 1);
	EXPECT_LT(worstRelativeError(fromChild, fromParent), 1e-4f);
}

TEST(FmmTranslation, FullChainFromP2MToL2PReproducesADistantClustersField)
{
	const fmm::ExpansionTables t(4);
	const std::array<float, 3> leaf{0.3f, 0.2f, -0.2f};
	const Points sources = cluster(60, leaf, 0.4f, 5u);
	std::vector<float> leafMoments(t.momentCount, 0.0f);
	fmm::p2m(t, leaf[0], leaf[1], leaf[2], sources.x.data(), sources.y.data(), sources.z.data(), sources.s.data(),
	         sources.count(), leafMoments.data());
	std::vector<float> sourceMoments(t.momentCount, 0.0f);
	fmm::m2m(t, leaf[0], leaf[1], leaf[2], leafMoments.data(), 0, 0, 0, sourceMoments.data());
	const std::array<float, 3> localCenter{12.0f, 2.0f, 1.0f};
	std::vector<float> local(t.momentCount, 0.0f);
	fmm::m2l(t, 0, 0, 0, sourceMoments.data(), localCenter[0], localCenter[1], localCenter[2], local.data());
	const std::array<float, 3> childCenter{12.1f, 1.9f, 1.05f};
	std::vector<float> childLocal(t.momentCount, 0.0f);
	fmm::l2l(t, localCenter[0], localCenter[1], localCenter[2], local.data(), childCenter[0], childCenter[1],
	         childCenter[2], childLocal.data());

	Points targets;
	for (std::uint32_t i = 0; i < 6; ++i) {
		const float fi = static_cast<float>(i);
		targets.x.push_back(childCenter[0] + 0.1f * std::cos(fi));
		targets.y.push_back(childCenter[1] + 0.1f * std::sin(fi));
		targets.z.push_back(childCenter[2] + 0.05f * std::cos(fi));
	}
	Points field = zeroField(6);
	fmm::l2pField(t, childCenter[0], childCenter[1], childCenter[2], childLocal.data(), targets.x.data(),
	              targets.y.data(), targets.z.data(), field.x.data(), field.y.data(), field.z.data(), 6);
	EXPECT_LT(worstRelativeError(field, directField(targets, sources)), 3e-3f);
}
