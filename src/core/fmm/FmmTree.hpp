// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FmmTree.hpp
	@brief The adaptive octree the Fast Multipole Method builds over the particles each step.

	Internal to core. This is FxGrip's `FxGripFMMTree`. The build quantizes the particles to
	21-bit-per-axis Morton keys and grows an adaptive octree breadth-first, so a cell's children are
	contiguous and each level is a contiguous run. A cell subdivides when it holds more than the leaf
	capacity and its level is below the maximum depth. Empty octants create no cell, so every cell
	holds at least one body and the leaves partition the particles.

	The build is a pure function of the input positions. The octant partition is a stable counting
	sort, so equal keys keep their input order.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace fmm {

/*! The Morton bits per axis. Twenty-one bits pack a three-axis key into a 63-bit word, which keeps
    the leaves small under the clustering a mutual-attraction force produces. */
inline constexpr std::uint32_t kMortonBits = 21;
/*! The maximum octree depth. */
inline constexpr std::uint32_t kMaxDepth = kMortonBits;

using MortonKey = std::uint64_t;

/*! One node of the octree.

    - `firstBody` → index into the sorted body arrays of the cell's first body.
    - `bodyCount` → bodies in the cell.
    - `firstChild` → index of the first child, valid when `childCount` is above 0.
    - `childCount` → children; 0 marks a leaf.
    - `level` → depth from the root, which is level 0.
    - `centerX`, `centerY`, `centerZ` → center of the cell's cube.
    - `radius` → half-width of the cell's cube. */
struct Cell {
	std::uint32_t firstBody{0};
	std::uint32_t bodyCount{0};
	std::uint32_t firstChild{0};
	std::uint32_t childCount{0};
	std::uint32_t level{0};
	float centerX{0};
	float centerY{0};
	float centerZ{0};
	float radius{0};
};

/*! A built octree with its sorted body order. The vectors grow and never shrink, so a tree rebuilt at
    the same size reuses its memory. Only the first `bodyCount` entries of `order` and `sortedKeys`
    and the first `cellCount` cells are valid.

    - `order` → permutation from sorted position to original body index.
    - `sortedKeys` → the Morton key of each body in sorted order.
    - `cells` → the cells in breadth-first order; the root is `cells[0]`.
    - `keys`, `scratch` → build scratch. */
struct Tree {
	std::uint32_t bodyCount{0};
	std::vector<std::uint32_t> order;
	std::vector<MortonKey> sortedKeys;
	std::vector<Cell> cells;
	std::uint32_t cellCount{0};
	std::uint32_t leafCapacity{0};
	std::uint32_t maxDepth{0};
	float boxMinX{0};
	float boxMinY{0};
	float boxMinZ{0};
	float boxSize{0};
	std::vector<MortonKey> keys;
	std::vector<std::uint32_t> scratch;
};

/*! Interleaves three `kMortonBits`-bit coordinates into a key, x in the low bit of each triple. */
MortonKey mortonEncode(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept;

/*! Builds the tree over `n` positions into `tree`, reusing its memory. `leafCapacity` is clamped to
    at least 1 and `maxDepth` to `kMaxDepth`. Each growth of a vector adds 1 to `*allocationEvents`
    when it is given. Returns false for n = 0. Throws `std::bad_alloc` when memory runs out. */
bool buildTree(Tree& tree, const float* x, const float* y, const float* z, std::uint32_t n,
               std::uint32_t leafCapacity, std::uint32_t maxDepth, std::uint64_t* allocationEvents = nullptr);

}  // namespace fmm

OFXGRIP_NAMESPACE_END
