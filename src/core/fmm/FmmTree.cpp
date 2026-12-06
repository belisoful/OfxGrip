// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "FmmTree.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

namespace {

/*! Spreads twenty-one low bits across every third bit of a 64-bit word: bit k moves to bit 3k. */
std::uint64_t part1By2(std::uint64_t n) noexcept
{
	n &= 0x1fffffull;
	n = (n | (n << 32)) & 0x1f00000000ffffull;
	n = (n | (n << 16)) & 0x1f0000ff0000ffull;
	n = (n | (n << 8)) & 0x100f00f00f00f00full;
	n = (n | (n << 4)) & 0x10c30c30c30c30c3ull;
	n = (n | (n << 2)) & 0x1249249249249249ull;
	return n;
}

/*! The three-bit octant of a key at a level, most significant level first. */
std::uint32_t octantOf(MortonKey key, std::uint32_t level) noexcept
{
	const std::uint32_t shift = 3u * (kMortonBits - 1u - level);
	return static_cast<std::uint32_t>((key >> shift) & 7u);
}

template <class T>
void ensureSize(std::vector<T>& values, std::size_t needed, std::uint64_t* allocationEvents)
{
	if (values.size() >= needed) {
		return;
	}
	if (values.capacity() < needed && allocationEvents != nullptr) {
		*allocationEvents += 1;
	}
	values.resize(needed);
}

void ensureCellCapacity(std::vector<Cell>& cells, std::uint32_t needed, std::uint64_t* allocationEvents)
{
	if (needed <= cells.size()) {
		return;
	}
	std::size_t capacity = cells.empty() ? 64u : cells.size();
	while (capacity < needed) {
		capacity *= 2u;
	}
	ensureSize(cells, capacity, allocationEvents);
}

/*! The quantized coordinate. A float clamp before the conversion keeps NaN and out-of-range values
    defined; finite in-range values truncate as FxGrip's integer conversion does. */
std::uint32_t quantize(float value, float minimum, float scale) noexcept
{
	constexpr float kMaxCoord = static_cast<float>((1u << kMortonBits) - 1u);
	float q = (value - minimum) * scale;
	if (!(q > 0.0f)) {
		q = 0.0f;
	}
	if (q > kMaxCoord) {
		q = kMaxCoord;
	}
	return static_cast<std::uint32_t>(q);
}

}  // namespace

MortonKey mortonEncode(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept
{
	return part1By2(x) | (part1By2(y) << 1) | (part1By2(z) << 2);
}

bool buildTree(Tree& tree, const float* x, const float* y, const float* z, std::uint32_t n,
               std::uint32_t leafCapacity, std::uint32_t maxDepth, std::uint64_t* allocationEvents)
{
	if (n == 0 || x == nullptr || y == nullptr || z == nullptr) {
		return false;
	}
	leafCapacity = std::max(leafCapacity, 1u);
	maxDepth = std::min(maxDepth, kMaxDepth);
	ensureSize(tree.order, n, allocationEvents);
	ensureSize(tree.sortedKeys, n, allocationEvents);
	ensureSize(tree.keys, n, allocationEvents);
	ensureSize(tree.scratch, n, allocationEvents);
	tree.bodyCount = n;
	tree.leafCapacity = leafCapacity;
	tree.maxDepth = maxDepth;

	float minX = x[0];
	float minY = y[0];
	float minZ = z[0];
	float maxX = x[0];
	float maxY = y[0];
	float maxZ = z[0];
	for (std::uint32_t i = 1; i < n; ++i) {
		minX = x[i] < minX ? x[i] : minX;
		maxX = x[i] > maxX ? x[i] : maxX;
		minY = y[i] < minY ? y[i] : minY;
		maxY = y[i] > maxY ? y[i] : maxY;
		minZ = z[i] < minZ ? z[i] : minZ;
		maxZ = z[i] > maxZ ? z[i] : maxZ;
	}
	float size = maxX - minX;
	if (maxY - minY > size) {
		size = maxY - minY;
	}
	if (maxZ - minZ > size) {
		size = maxZ - minZ;
	}
	if (!(size > 0.0f)) {
		size = 1.0f;
	}
	tree.boxMinX = minX;
	tree.boxMinY = minY;
	tree.boxMinZ = minZ;
	tree.boxSize = size;

	const float scale = static_cast<float>(1u << kMortonBits) / size;
	std::uint32_t* order = tree.order.data();
	MortonKey* keys = tree.keys.data();
	std::uint32_t* scratch = tree.scratch.data();
	for (std::uint32_t i = 0; i < n; ++i) {
		keys[i] = mortonEncode(quantize(x[i], minX, scale), quantize(y[i], minY, scale), quantize(z[i], minZ, scale));
		order[i] = i;
	}

	// Breadth-first, most-significant-digit build over the cell array itself: process the head,
	// partition its range by the level's octant, append its children at the tail.
	ensureCellCapacity(tree.cells, 1u, allocationEvents);
	const float half = size * 0.5f;
	Cell root;
	root.bodyCount = n;
	root.centerX = minX + half;
	root.centerY = minY + half;
	root.centerZ = minZ + half;
	root.radius = half;
	tree.cells[0] = root;
	std::uint32_t count = 1;

	for (std::uint32_t head = 0; head < count; ++head) {
		const Cell cell = tree.cells[head];
		if (cell.bodyCount <= leafCapacity || cell.level >= maxDepth) {
			continue;
		}
		const std::uint32_t lo = cell.firstBody;
		const std::uint32_t hi = lo + cell.bodyCount;
		const float childRadius = cell.radius * 0.5f;

		std::array<std::uint32_t, 8> octantCount{};
		for (std::uint32_t k = lo; k < hi; ++k) {
			octantCount[octantOf(keys[order[k]], cell.level)] += 1;
		}
		std::array<std::uint32_t, 8> place{};
		std::uint32_t running = lo;
		for (std::uint32_t o = 0; o < 8u; ++o) {
			place[o] = running;
			running += octantCount[o];
		}
		for (std::uint32_t k = lo; k < hi; ++k) {
			const std::uint32_t o = octantOf(keys[order[k]], cell.level);
			scratch[place[o]++] = order[k];
		}
		std::copy(scratch + lo, scratch + hi, order + lo);

		const std::uint32_t firstChild = count;
		std::uint32_t childCount = 0;
		std::uint32_t childStart = lo;
		for (std::uint32_t o = 0; o < 8u; ++o) {
			if (octantCount[o] == 0) {
				continue;
			}
			ensureCellCapacity(tree.cells, count + 1u, allocationEvents);
			Cell child;
			child.firstBody = childStart;
			child.bodyCount = octantCount[o];
			child.level = cell.level + 1u;
			child.centerX = cell.centerX + ((o & 1u) != 0 ? childRadius : -childRadius);
			child.centerY = cell.centerY + ((o & 2u) != 0 ? childRadius : -childRadius);
			child.centerZ = cell.centerZ + ((o & 4u) != 0 ? childRadius : -childRadius);
			child.radius = childRadius;
			tree.cells[count] = child;
			++count;
			++childCount;
			childStart += octantCount[o];
		}
		tree.cells[head].firstChild = firstChild;
		tree.cells[head].childCount = childCount;
	}

	for (std::uint32_t i = 0; i < n; ++i) {
		tree.sortedKeys[i] = keys[order[i]];
	}
	tree.cellCount = count;
	return true;
}

}  // namespace fmm

OFXGRIP_NAMESPACE_END
