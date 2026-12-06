// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "../../src/core/fmm/FmmTree.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace ofxgrip;

namespace {

/*! Values in [0, 1) from the LCG, each axis drawn in turn from one shared state. */
struct Cloud {
	std::vector<float> x;
	std::vector<float> y;
	std::vector<float> z;
};

Cloud unitCloud(std::uint32_t n, std::uint32_t seed)
{
	Cloud cloud{std::vector<float>(n), std::vector<float>(n), std::vector<float>(n)};
	std::uint32_t state = seed;
	const auto next = [&state] {
		state = state * 1664525u + 1013904223u;
		return static_cast<float>(state >> 8) / 16777216.0f;
	};
	for (std::uint32_t i = 0; i < n; ++i) {
		cloud.x[i] = next();
		cloud.y[i] = next();
		cloud.z[i] = next();
	}
	return cloud;
}

fmm::Tree build(const Cloud& cloud, std::uint32_t leafCapacity)
{
	fmm::Tree tree;
	EXPECT_TRUE(fmm::buildTree(tree, cloud.x.data(), cloud.y.data(), cloud.z.data(),
	                           static_cast<std::uint32_t>(cloud.x.size()), leafCapacity, fmm::kMaxDepth));
	return tree;
}

void expectPartition(const fmm::Tree& tree, std::uint32_t n)
{
	std::vector<std::uint32_t> seen(n, 0);
	for (std::uint32_t i = 0; i < n; ++i) {
		ASSERT_LT(tree.order[i], n);
		seen[tree.order[i]] += 1;
	}
	for (std::uint32_t i = 0; i < n; ++i) {
		EXPECT_EQ(seen[i], 1u) << "body " << i << " appears once";
	}
	std::uint32_t leafSum = 0;
	for (std::uint32_t c = 0; c < tree.cellCount; ++c) {
		const fmm::Cell& cell = tree.cells[c];
		EXPECT_GE(cell.bodyCount, 1u) << "no empty cells";
		if (cell.childCount != 0) {
			continue;
		}
		leafSum += cell.bodyCount;
		if (cell.level < tree.maxDepth) {
			EXPECT_LE(cell.bodyCount, tree.leafCapacity) << "a leaf above the maximum depth respects the capacity";
		}
	}
	EXPECT_EQ(leafSum, n) << "the leaves cover every body once";
}

void expectContainment(const fmm::Tree& tree, const Cloud& cloud)
{
	const float tolerance = tree.boxSize * 1e-4f + 1e-5f;
	for (std::uint32_t c = 0; c < tree.cellCount; ++c) {
		const fmm::Cell& cell = tree.cells[c];
		if (cell.childCount != 0) {
			continue;
		}
		for (std::uint32_t k = cell.firstBody; k < cell.firstBody + cell.bodyCount; ++k) {
			const std::uint32_t b = tree.order[k];
			EXPECT_LE(std::fabs(cloud.x[b] - cell.centerX), cell.radius + tolerance);
			EXPECT_LE(std::fabs(cloud.y[b] - cell.centerY), cell.radius + tolerance);
			EXPECT_LE(std::fabs(cloud.z[b] - cell.centerZ), cell.radius + tolerance);
		}
	}
}

}  // namespace

TEST(FmmTree, MortonKeyIncreasesAlongEachAxis)
{
	std::uint64_t previousX = 0;
	std::uint64_t previousY = 0;
	std::uint64_t previousZ = 0;
	for (std::uint32_t c = 1; c < 2048; ++c) {
		const std::uint64_t kx = fmm::mortonEncode(c, 0, 0);
		const std::uint64_t ky = fmm::mortonEncode(0, c, 0);
		const std::uint64_t kz = fmm::mortonEncode(0, 0, c);
		EXPECT_GT(kx, previousX);
		EXPECT_GT(ky, previousY);
		EXPECT_GT(kz, previousZ);
		previousX = kx;
		previousY = ky;
		previousZ = kz;
	}
}

TEST(FmmTree, MortonAxesOccupyDisjointBitLanes)
{
	const std::uint64_t kx = fmm::mortonEncode(0x1fffff, 0, 0);
	const std::uint64_t ky = fmm::mortonEncode(0, 0x1fffff, 0);
	const std::uint64_t kz = fmm::mortonEncode(0, 0, 0x1fffff);
	EXPECT_EQ(kx & ky, 0ull);
	EXPECT_EQ(kx & kz, 0ull);
	EXPECT_EQ(ky & kz, 0ull);
	EXPECT_EQ(kx | ky | kz, fmm::mortonEncode(0x1fffff, 0x1fffff, 0x1fffff));
}

TEST(FmmTree, UniformCloudPartitionsIntoCapacityRespectingLeavesThatContainTheirBodies)
{
	const std::uint32_t n = 4000;
	const Cloud cloud = unitCloud(n, 20260908u);
	const fmm::Tree tree = build(cloud, 64);
	expectPartition(tree, n);
	expectContainment(tree, cloud);
	EXPECT_LE(tree.cellCount, 8u * n) << "the cell count stays linear in the bodies";
}

TEST(FmmTree, TwoDistantBlobsMakeDeepCellsOnlyWhereBodiesAre)
{
	const std::uint32_t perBlob = 1000;
	const std::uint32_t n = perBlob * 2;
	Cloud cloud = unitCloud(n, 77u);
	for (std::uint32_t i = perBlob; i < n; ++i) {
		cloud.x[i] += 100.0f;
	}
	const fmm::Tree tree = build(cloud, 32);
	expectPartition(tree, n);
	expectContainment(tree, cloud);
	std::uint32_t maxLevel = 0;
	for (std::uint32_t c = 0; c < tree.cellCount; ++c) {
		maxLevel = std::max(maxLevel, tree.cells[c].level);
	}
	EXPECT_GT(maxLevel, 1u) << "clusters force subdivision below the root";
}

TEST(FmmTree, CoincidentBodiesKeepTheirInputOrder)
{
	const std::uint32_t n = 16;
	const Cloud cloud{std::vector<float>(n, 3.0f), std::vector<float>(n, -2.0f), std::vector<float>(n, 5.0f)};
	const fmm::Tree tree = build(cloud, 4);
	for (std::uint32_t i = 0; i < n; ++i) {
		EXPECT_EQ(tree.order[i], i) << "equal keys preserve input order";
	}
	std::uint32_t leafBodies = 0;
	for (std::uint32_t c = 0; c < tree.cellCount; ++c) {
		if (tree.cells[c].childCount == 0) {
			leafBodies += tree.cells[c].bodyCount;
		}
	}
	EXPECT_EQ(leafBodies, n);
}

TEST(FmmTree, BuildIsDeterministic)
{
	const std::uint32_t n = 500;
	const Cloud cloud = unitCloud(n, 5u);
	const fmm::Tree a = build(cloud, 16);
	const fmm::Tree b = build(cloud, 16);
	EXPECT_EQ(a.cellCount, b.cellCount);
	for (std::uint32_t i = 0; i < n; ++i) {
		EXPECT_EQ(a.order[i], b.order[i]);
	}
}

TEST(FmmTree, OneAndTwoBodiesBuildAndZeroBodiesFail)
{
	const Cloud one{{1.0f}, {2.0f}, {3.0f}};
	const fmm::Tree single = build(one, 64);
	EXPECT_EQ(single.cellCount, 1u);
	EXPECT_EQ(single.cells[0].bodyCount, 1u);
	EXPECT_EQ(single.cells[0].childCount, 0u);

	const Cloud two{{0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 1.0f}};
	const fmm::Tree pair = build(two, 1);
	expectPartition(pair, 2);
	expectContainment(pair, two);

	fmm::Tree empty;
	EXPECT_FALSE(fmm::buildTree(empty, two.x.data(), two.y.data(), two.z.data(), 0, 64, fmm::kMaxDepth));
}
