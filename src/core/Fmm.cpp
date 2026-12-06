// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/Fmm.hpp>

#include "fmm/FmmExpansion.hpp"
#include "fmm/FmmKernels.hpp"
#include "fmm/FmmTree.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <new>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace {

using Tables = std::shared_ptr<const fmm::ExpansionTables>;

constexpr std::uint32_t kNoCell = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kFrontierCapacity = kFmmTaskCount + 8u;

template <class T>
T* ensureSize(std::vector<T>& values, std::size_t needed, std::uint64_t& allocations)
{
	if (values.size() < needed) {
		if (values.capacity() < needed) {
			allocations += 1;
		}
		values.resize(needed);
	}
	return values.data();
}

std::size_t offset(std::uint32_t index, std::uint32_t stride) noexcept
{
	return static_cast<std::size_t>(index) * stride;
}

void runTasks(const FmmParallelFor& parallelFor, std::size_t taskCount, const FmmTask& task)
{
	if (!parallelFor || taskCount <= 1u) {
		for (std::size_t k = 0; k < taskCount; ++k) {
			task(k);
		}
		return;
	}
	parallelFor(taskCount, task);
}

/*! Splits the fullest frontier cell until there are `kFmmTaskCount` target cells, or no cell can
    split within the capacity. The frontier cells' subtrees partition the bodies, so tasks rooted at
    them write disjoint locals and fields. */
std::uint32_t buildFrontier(const fmm::Tree& tree, std::uint32_t* frontier)
{
	std::uint32_t count = 0;
	frontier[count++] = 0;
	while (count < kFmmTaskCount) {
		std::uint32_t best = kNoCell;
		std::uint32_t bestBodies = 0;
		for (std::uint32_t i = 0; i < count; ++i) {
			const fmm::Cell& cell = tree.cells[frontier[i]];
			if (cell.childCount > 0 && cell.bodyCount > bestBodies) {
				bestBodies = cell.bodyCount;
				best = i;
			}
		}
		if (best == kNoCell || count + tree.cells[frontier[best]].childCount > kFrontierCapacity) {
			break;
		}
		const fmm::Cell cell = tree.cells[frontier[best]];
		frontier[best] = cell.firstChild;
		for (std::uint32_t k = 1; k < cell.childCount; ++k) {
			frontier[count++] = cell.firstChild + k;
		}
	}
	return count;
}

/*! The multipole acceptance test, with a softening guard: the far field is unsoftened, so a pair is
    far only when its closest possible bodies are beyond the softening length. */
bool wellSeparated(const fmm::Cell& a, const fmm::Cell& b, float theta2, float softening) noexcept
{
	const float dx = a.centerX - b.centerX;
	const float dy = a.centerY - b.centerY;
	const float dz = a.centerZ - b.centerZ;
	const float dist2 = dx * dx + dy * dy + dz * dz;
	const float rsum = a.radius + b.radius;
	const float clearance = rsum + softening;
	return rsum * rsum < theta2 * dist2 && dist2 > clearance * clearance;
}

/*! Whether the traversal splits A (true) or B (false) for a pair that is neither far nor two leaves. */
bool splitsTarget(const fmm::Cell& a, const fmm::Cell& b) noexcept
{
	return b.childCount == 0 || (a.childCount > 0 && a.radius >= b.radius);
}

bool spansHold(std::size_t n, std::initializer_list<std::size_t> sizes) noexcept
{
	return std::all_of(sizes.begin(), sizes.end(), [n](std::size_t size) { return size >= n; });
}

}  // namespace

// ---- Workspace -------------------------------------------------------------------------------------

struct FmmWorkspace::Impl {
	fmm::Tree tree;
	std::vector<float> sx;
	std::vector<float> sy;
	std::vector<float> sz;
	std::vector<float> ss;
	std::vector<float> fex;
	std::vector<float> fey;
	std::vector<float> fez;
	std::vector<float> moments;
	std::vector<float> locals;
	std::vector<std::uint32_t> frontier;
	std::vector<float> biotScratch;
	Tables tables;
	std::uint64_t highWaterMark{0};
	std::uint64_t allocations{0};

	/*! The tables for `order`, rebuilt only when the clamped order changes. A built field keeps its
	    own reference, so a rebuild never invalidates it. */
	Tables tablesFor(std::uint32_t order)
	{
		const std::uint32_t clamped = std::min(order, kFmmMaxExpansionOrder);
		if (tables == nullptr || tables->order != clamped) {
			tables = std::make_shared<const fmm::ExpansionTables>(clamped);
		}
		return tables;
	}
};

FmmWorkspace::FmmWorkspace() : impl_(std::make_unique<Impl>()) {}
FmmWorkspace::~FmmWorkspace() = default;
FmmWorkspace::FmmWorkspace(FmmWorkspace&&) noexcept = default;
FmmWorkspace& FmmWorkspace::operator=(FmmWorkspace&&) noexcept = default;

std::uint64_t FmmWorkspace::arenaHighWaterMark() const noexcept
{
	return impl_ != nullptr ? impl_->highWaterMark : 0u;
}

std::uint64_t FmmWorkspace::allocationCount() const noexcept
{
	return impl_ != nullptr ? impl_->allocations : 0u;
}

FmmWorkspace::Impl& fmmWorkspaceImpl(FmmWorkspace& workspace) noexcept
{
	return *workspace.impl_;
}

// ---- Parameters and threads ------------------------------------------------------------------------

FmmParameters fmmParameters(FmmAccuracy accuracy) noexcept
{
	FmmParameters parameters;
	switch (accuracy) {
	case FmmAccuracy::Draft:
		parameters.expansionOrder = 2;
		parameters.theta = 0.7f;
		break;
	case FmmAccuracy::Fine:
		parameters.expansionOrder = 6;
		parameters.theta = 0.4f;
		break;
	case FmmAccuracy::Standard:
		break;
	}
	return parameters;
}

FmmParallelFor fmmThreadPoolParallelFor(unsigned threadCount)
{
	const unsigned threads = threadCount > 0 ? threadCount : std::max(std::thread::hardware_concurrency(), 1u);
	return [threads](std::size_t taskCount, const FmmTask& task) {
		const std::size_t workers = std::min<std::size_t>(threads, taskCount);
		std::atomic<std::size_t> next{0};
		auto drain = [&next, taskCount, &task] {
			for (std::size_t k = next.fetch_add(1, std::memory_order_relaxed); k < taskCount;
			     k = next.fetch_add(1, std::memory_order_relaxed)) {
				task(k);
			}
		};
		std::vector<std::thread> pool;
		for (std::size_t i = 1; i < workers; ++i) {
			// A thread that cannot start leaves its share to the others.
			try {
				pool.emplace_back(drain);
			} catch (const std::system_error&) {
				break;
			} catch (const std::bad_alloc&) {
				break;
			}
		}
		drain();
		for (std::thread& thread : pool) {
			thread.join();
		}
	};
}

// ---- Direct references -----------------------------------------------------------------------------

void fmmEvaluateFieldDirect(float softening, std::span<const float> x, std::span<const float> y,
                            std::span<const float> z, std::span<const float> strength, std::span<float> ex,
                            std::span<float> ey, std::span<float> ez) noexcept
{
	const std::size_t n = x.size();
	if (n == 0 || !spansHold(n, {y.size(), z.size(), strength.size(), ex.size(), ey.size(), ez.size()})) {
		return;
	}
	const float eps2 = softening * softening;
	for (std::size_t i = 0; i < n; ++i) {
		float ax = 0.0f;
		float ay = 0.0f;
		float az = 0.0f;
		const float xi = x[i];
		const float yi = y[i];
		const float zi = z[i];
		for (std::size_t j = 0; j < n; ++j) {
			if (j == i) {
				continue;
			}
			const float dx = x[j] - xi;
			const float dy = y[j] - yi;
			const float dz = z[j] - zi;
			const float r2 = dx * dx + dy * dy + dz * dz + eps2;
			const float inv = 1.0f / std::sqrt(r2);
			const float w = strength[j] * inv * inv * inv;
			ax += w * dx;
			ay += w * dy;
			az += w * dz;
		}
		ex[i] = ax;
		ey[i] = ay;
		ez[i] = az;
	}
}

void fmmEvaluateBiotSavartDirect(float softening, std::span<const float> x, std::span<const float> y,
                                 std::span<const float> z, std::span<const float> strength,
                                 std::span<const float> vx, std::span<const float> vy, std::span<const float> vz,
                                 std::span<float> bx, std::span<float> by, std::span<float> bz) noexcept
{
	const std::size_t n = x.size();
	if (n == 0 || !spansHold(n, {y.size(), z.size(), strength.size(), vx.size(), vy.size(), vz.size(), bx.size(),
	                             by.size(), bz.size()})) {
		return;
	}
	const float eps2 = softening * softening;
	for (std::size_t i = 0; i < n; ++i) {
		float sx = 0.0f;
		float sy = 0.0f;
		float sz = 0.0f;
		const float xi = x[i];
		const float yi = y[i];
		const float zi = z[i];
		for (std::size_t j = 0; j < n; ++j) {
			if (j == i) {
				continue;
			}
			// The separation runs from source j to target i.
			const float rx = xi - x[j];
			const float ry = yi - y[j];
			const float rz = zi - z[j];
			const float r2 = rx * rx + ry * ry + rz * rz + eps2;
			const float inv = 1.0f / std::sqrt(r2);
			const float w = strength[j] * inv * inv * inv;
			const float cx = vy[j] * rz - vz[j] * ry;
			const float cy = vz[j] * rx - vx[j] * rz;
			const float cz = vx[j] * ry - vy[j] * rx;
			sx += w * cx;
			sy += w * cy;
			sz += w * cz;
		}
		bx[i] = sx;
		by[i] = sy;
		bz[i] = sz;
	}
}

// ---- Batch field -----------------------------------------------------------------------------------

namespace {

/*! The state of one adaptive evaluation, shared read-only by the tasks except for the disjoint
    locals and fields each task owns. */
struct BatchWork {
	const fmm::Tree* tree{nullptr};
	const fmm::ExpansionTables* tables{nullptr};
	std::uint32_t momentCount{0};
	float theta2{0};
	float eps2{0};
	float softening{0};
	const float* moments{nullptr};
	float* locals{nullptr};
	const float* sx{nullptr};
	const float* sy{nullptr};
	const float* sz{nullptr};
	const float* ss{nullptr};
	float* fex{nullptr};
	float* fey{nullptr};
	float* fez{nullptr};
};

/*! A far pair goes to A's local by M2L, a pair of leaves to A's field by P2P, and anything else
    recurses into the larger cell. One ordered pass covers every interaction once. */
void traverse(const BatchWork& w, std::uint32_t ai, std::uint32_t bi) noexcept
{
	const fmm::Cell& a = w.tree->cells[ai];
	const fmm::Cell& b = w.tree->cells[bi];
	if (wellSeparated(a, b, w.theta2, w.softening)) {
		fmm::m2l(*w.tables, b.centerX, b.centerY, b.centerZ, w.moments + offset(bi, w.momentCount), a.centerX, a.centerY,
		         a.centerZ, w.locals + offset(ai, w.momentCount));
		return;
	}
	if (a.childCount == 0 && b.childCount == 0) {
		fmm::fieldP2P(w.sx + a.firstBody, w.sy + a.firstBody, w.sz + a.firstBody, w.fex + a.firstBody,
		              w.fey + a.firstBody, w.fez + a.firstBody, a.bodyCount, w.sx + b.firstBody, w.sy + b.firstBody,
		              w.sz + b.firstBody, w.ss + b.firstBody, b.bodyCount, w.eps2);
		return;
	}
	if (splitsTarget(a, b)) {
		for (std::uint32_t k = 0; k < a.childCount; ++k) {
			traverse(w, a.firstChild + k, bi);
		}
		return;
	}
	for (std::uint32_t k = 0; k < b.childCount; ++k) {
		traverse(w, ai, b.firstChild + k);
	}
}

/*! The adaptive evaluation. Throws `std::bad_alloc` when a buffer cannot grow. */
void evaluateAdaptive(FmmWorkspace::Impl& ws, const FmmParameters& parameters, std::uint32_t n, const float* x,
                      const float* y, const float* z, const float* strength, float* ex, float* ey, float* ez)
{
	fmm::Tree& tree = ws.tree;
	if (!fmm::buildTree(tree, x, y, z, n, parameters.leafCapacity, fmm::kMaxDepth, &ws.allocations)) {
		return;
	}
	const Tables tables = ws.tablesFor(parameters.expansionOrder);
	const std::uint32_t mc = tables->momentCount;
	const std::uint32_t cc = tree.cellCount;
	const std::size_t cellFloats = offset(cc, mc);

	float* sx = ensureSize(ws.sx, n, ws.allocations);
	float* sy = ensureSize(ws.sy, n, ws.allocations);
	float* sz = ensureSize(ws.sz, n, ws.allocations);
	float* ss = ensureSize(ws.ss, n, ws.allocations);
	float* fex = ensureSize(ws.fex, n, ws.allocations);
	float* fey = ensureSize(ws.fey, n, ws.allocations);
	float* fez = ensureSize(ws.fez, n, ws.allocations);
	float* moments = ensureSize(ws.moments, cellFloats, ws.allocations);
	float* locals = ensureSize(ws.locals, cellFloats, ws.allocations);
	std::uint32_t* frontier = ensureSize(ws.frontier, kFrontierCapacity, ws.allocations);
	const std::uint64_t workingSet =
	    7u * sizeof(float) * std::uint64_t{n} + 2u * sizeof(float) * std::uint64_t{cellFloats} +
	    sizeof(std::uint32_t) * std::uint64_t{kFrontierCapacity};
	ws.highWaterMark = std::max(ws.highWaterMark, workingSet);

	std::fill(fex, fex + n, 0.0f);
	std::fill(fey, fey + n, 0.0f);
	std::fill(fez, fez + n, 0.0f);
	std::fill(moments, moments + cellFloats, 0.0f);
	std::fill(locals, locals + cellFloats, 0.0f);
	for (std::uint32_t i = 0; i < n; ++i) {
		const std::uint32_t o = tree.order[i];
		sx[i] = x[o];
		sy[i] = y[o];
		sz[i] = z[o];
		ss[i] = strength[o];
	}

	// Upward pass. Reverse cell order visits children before parents, since the build appends them after.
	for (std::uint32_t ci = cc; ci-- > 0;) {
		const fmm::Cell& cell = tree.cells[ci];
		float* m = moments + offset(ci, mc);
		if (cell.childCount == 0) {
			fmm::p2m(*tables, cell.centerX, cell.centerY, cell.centerZ, sx + cell.firstBody, sy + cell.firstBody,
			         sz + cell.firstBody, ss + cell.firstBody, cell.bodyCount, m);
			continue;
		}
		for (std::uint32_t k = 0; k < cell.childCount; ++k) {
			const fmm::Cell& child = tree.cells[cell.firstChild + k];
			fmm::m2m(*tables, child.centerX, child.centerY, child.centerZ, moments + offset(cell.firstChild + k, mc),
			         cell.centerX, cell.centerY, cell.centerZ, m);
		}
	}

	BatchWork work;
	work.tree = &tree;
	work.tables = tables.get();
	work.momentCount = mc;
	work.theta2 = parameters.theta * parameters.theta;
	work.eps2 = parameters.softening * parameters.softening;
	work.softening = parameters.softening;
	work.moments = moments;
	work.locals = locals;
	work.sx = sx;
	work.sy = sy;
	work.sz = sz;
	work.ss = ss;
	work.fex = fex;
	work.fey = fey;
	work.fez = fez;
	const std::uint32_t taskCount = buildFrontier(tree, frontier);
	runTasks(parameters.parallelFor, taskCount, [&work, frontier](std::size_t k) { traverse(work, frontier[k], 0); });

	// Downward pass: locals flow parent to child by L2L, and each leaf's local adds to its field.
	for (std::uint32_t ci = 0; ci < cc; ++ci) {
		const fmm::Cell& cell = tree.cells[ci];
		const float* l = locals + offset(ci, mc);
		if (cell.childCount == 0) {
			fmm::l2pField(*tables, cell.centerX, cell.centerY, cell.centerZ, l, sx + cell.firstBody, sy + cell.firstBody,
			              sz + cell.firstBody, fex + cell.firstBody, fey + cell.firstBody, fez + cell.firstBody,
			              cell.bodyCount);
			continue;
		}
		for (std::uint32_t k = 0; k < cell.childCount; ++k) {
			const fmm::Cell& child = tree.cells[cell.firstChild + k];
			fmm::l2l(*tables, cell.centerX, cell.centerY, cell.centerZ, l, child.centerX, child.centerY, child.centerZ,
			         locals + offset(cell.firstChild + k, mc));
		}
	}

	for (std::uint32_t i = 0; i < n; ++i) {
		const std::uint32_t o = tree.order[i];
		ex[o] = fex[i];
		ey[o] = fey[i];
		ez[o] = fez[i];
	}
}

}  // namespace

void fmmEvaluateField(FmmWorkspace& workspace, const FmmParameters& parameters, std::span<const float> x,
                      std::span<const float> y, std::span<const float> z, std::span<const float> strength,
                      std::span<float> ex, std::span<float> ey, std::span<float> ez)
{
	const std::size_t n = x.size();
	if (n == 0 || !spansHold(n, {y.size(), z.size(), strength.size(), ex.size(), ey.size(), ez.size()})) {
		return;
	}
	if (n <= parameters.directThreshold || n > std::numeric_limits<std::uint32_t>::max()) {
		fmmEvaluateFieldDirect(parameters.softening, x, y, z, strength, ex, ey, ez);
		return;
	}
	try {
		evaluateAdaptive(fmmWorkspaceImpl(workspace), parameters, static_cast<std::uint32_t>(n), x.data(), y.data(),
		                 z.data(), strength.data(), ex.data(), ey.data(), ez.data());
	} catch (const std::bad_alloc&) {
		fmmEvaluateFieldDirect(parameters.softening, x, y, z, strength, ex, ey, ez);
	}
}

void fmmEvaluateBiotSavart(FmmWorkspace& workspace, const FmmParameters& parameters, std::span<const float> x,
                           std::span<const float> y, std::span<const float> z, std::span<const float> strength,
                           std::span<const float> vx, std::span<const float> vy, std::span<const float> vz,
                           std::span<float> bx, std::span<float> by, std::span<float> bz)
{
	const std::size_t n = x.size();
	if (n == 0 || !spansHold(n, {y.size(), z.size(), strength.size(), vx.size(), vy.size(), vz.size(), bx.size(),
	                             by.size(), bz.size()})) {
		return;
	}
	if (n <= parameters.directThreshold) {
		fmmEvaluateBiotSavartDirect(parameters.softening, x, y, z, strength, vx, vy, vz, bx, by, bz);
		return;
	}
	FmmWorkspace::Impl& ws = fmmWorkspaceImpl(workspace);
	float* scratch = nullptr;
	try {
		scratch = ensureSize(ws.biotScratch, 4u * n, ws.allocations);
	} catch (const std::bad_alloc&) {
		fmmEvaluateBiotSavartDirect(parameters.softening, x, y, z, strength, vx, vy, vz, bx, by, bz);
		return;
	}
	const std::span<float> charge(scratch, n);
	const std::span<float> gx(scratch + n, n);
	const std::span<float> gy(scratch + 2u * n, n);
	const std::span<float> gz(scratch + 3u * n, n);
	std::fill_n(bx.begin(), n, 0.0f);
	std::fill_n(by.begin(), n, 0.0f);
	std::fill_n(bz.begin(), n, 0.0f);

	// B = curl F, where F_c is the Laplace potential of strength · v_c. The scalar field of each
	// component is the gradient G^c = ∇F_c, and the curl takes:
	//   B_x = ∂_y F_z − ∂_z F_y,  B_y = ∂_z F_x − ∂_x F_z,  B_z = ∂_x F_y − ∂_y F_x.
	const std::span<const float> velocity[3] = {vx, vy, vz};
	for (std::size_t component = 0; component < 3u; ++component) {
		for (std::size_t i = 0; i < n; ++i) {
			charge[i] = strength[i] * velocity[component][i];
		}
		fmmEvaluateField(workspace, parameters, x, y, z, charge, gx, gy, gz);
		for (std::size_t i = 0; i < n; ++i) {
			if (component == 0) {
				by[i] += gz[i];
				bz[i] -= gy[i];
			} else if (component == 1) {
				bx[i] -= gz[i];
				bz[i] += gx[i];
			} else {
				bx[i] += gy[i];
				by[i] -= gx[i];
			}
		}
	}
}

// ---- Built field -----------------------------------------------------------------------------------

struct FmmField::Impl {
	fmm::Tree tree;
	Tables tables;
	std::uint32_t momentCount{0};
	std::uint32_t channelCount{0};
	std::uint32_t bodyCount{0};
	/*! Moments and locals of cell ci, channel c start at (ci · channelCount + c) · momentCount. */
	std::vector<float> moments;
	std::vector<float> locals;
	/*! The near source leaves of target leaf ci are nearCells[nearStart[ci], nearStart[ci + 1]). */
	std::vector<std::uint32_t> nearStart;
	std::vector<std::uint32_t> nearCells;
	std::vector<float> sx;
	std::vector<float> sy;
	std::vector<float> sz;
	/*! The sorted strengths of channel c start at c · bodyCount. */
	std::vector<float> ss;
	float theta2{0};
	float eps2{0};
	float softening{0};
	bool hasLocals{false};

	std::size_t slot(std::uint32_t cell, std::uint32_t channel) const noexcept
	{
		return (static_cast<std::size_t>(cell) * channelCount + channel) * momentCount;
	}
	const float* strengths(std::uint32_t channel) const noexcept
	{
		return ss.data() + static_cast<std::size_t>(channel) * bodyCount;
	}
};

namespace {

/*! One task's state for the build traversal: it fills its subtree's locals and records the near leaf
    pairs, since the targets are unknown until a query. */
struct FieldBuildWork {
	const FmmField::Impl* field{nullptr};
	float* locals{nullptr};
	std::vector<std::uint32_t> pairs;
	bool failed{false};
};

void traverseField(FieldBuildWork& w, std::uint32_t ai, std::uint32_t bi)
{
	const FmmField::Impl& f = *w.field;
	const fmm::Cell& a = f.tree.cells[ai];
	const fmm::Cell& b = f.tree.cells[bi];
	if (wellSeparated(a, b, f.theta2, f.softening)) {
		for (std::uint32_t c = 0; c < f.channelCount; ++c) {
			fmm::m2l(*f.tables, b.centerX, b.centerY, b.centerZ, f.moments.data() + f.slot(bi, c), a.centerX, a.centerY,
			         a.centerZ, w.locals + f.slot(ai, c));
		}
		return;
	}
	if (a.childCount == 0 && b.childCount == 0) {
		w.pairs.push_back(ai);
		w.pairs.push_back(bi);
		return;
	}
	if (splitsTarget(a, b)) {
		for (std::uint32_t k = 0; k < a.childCount; ++k) {
			traverseField(w, a.firstChild + k, bi);
		}
		return;
	}
	for (std::uint32_t k = 0; k < b.childCount; ++k) {
		traverseField(w, ai, b.firstChild + k);
	}
}

/*! Fills every cell's local expansion and the near lists, then flows the locals down by L2L. Returns
    false when memory runs out; the field then answers by walks. */
bool fillLocals(FmmField::Impl& f, const FmmParameters& parameters)
{
	try {
		const std::uint32_t cc = f.tree.cellCount;
		f.locals.assign(f.slot(cc, 0), 0.0f);
		f.nearStart.assign(static_cast<std::size_t>(cc) + 1u, 0u);
		std::vector<std::uint32_t> frontier(kFrontierCapacity);
		const std::uint32_t taskCount = buildFrontier(f.tree, frontier.data());
		std::vector<FieldBuildWork> works(taskCount);
		for (FieldBuildWork& work : works) {
			work.field = &f;
			work.locals = f.locals.data();
		}
		runTasks(parameters.parallelFor, taskCount, [&works, &frontier](std::size_t k) {
			try {
				traverseField(works[k], frontier[k], 0);
			} catch (const std::bad_alloc&) {
				works[k].failed = true;
			}
		});
		std::size_t total = 0;
		for (const FieldBuildWork& work : works) {
			if (work.failed) {
				return false;
			}
			total += work.pairs.size() / 2u;
		}
		// A counting sort by target cell over the tasks in order fixes each near list's order.
		for (const FieldBuildWork& work : works) {
			for (std::size_t i = 0; i < work.pairs.size(); i += 2u) {
				f.nearStart[static_cast<std::size_t>(work.pairs[i]) + 1u] += 1u;
			}
		}
		for (std::uint32_t ci = 0; ci < cc; ++ci) {
			f.nearStart[ci + 1u] += f.nearStart[ci];
		}
		f.nearCells.assign(total, 0u);
		std::vector<std::uint32_t> cursor(f.nearStart);
		for (const FieldBuildWork& work : works) {
			for (std::size_t i = 0; i < work.pairs.size(); i += 2u) {
				f.nearCells[cursor[work.pairs[i]]++] = work.pairs[i + 1u];
			}
		}
	} catch (const std::bad_alloc&) {
		return false;
	}

	for (std::uint32_t ci = 0; ci < f.tree.cellCount; ++ci) {
		const fmm::Cell& cell = f.tree.cells[ci];
		for (std::uint32_t k = 0; k < cell.childCount; ++k) {
			const fmm::Cell& child = f.tree.cells[cell.firstChild + k];
			for (std::uint32_t c = 0; c < f.channelCount; ++c) {
				fmm::l2l(*f.tables, cell.centerX, cell.centerY, cell.centerZ, f.locals.data() + f.slot(ci, c),
				         child.centerX, child.centerY, child.centerZ, f.locals.data() + f.slot(cell.firstChild + k, c));
			}
		}
	}
	return true;
}

/*! Walks the tree for one target: a well-separated cell contributes its multipole, a near leaf its
    sources, and anything else splits. The acceptance test reads only positions, so every channel
    rides the one walk. */
void walk(const FmmField::Impl& f, std::uint32_t ci, const float* t, std::span<Float3> out) noexcept
{
	const fmm::Cell& cell = f.tree.cells[ci];
	const float dx = cell.centerX - t[0];
	const float dy = cell.centerY - t[1];
	const float dz = cell.centerZ - t[2];
	const float dist2 = dx * dx + dy * dy + dz * dz;
	const float clearance = cell.radius + f.softening;
	if (cell.radius * cell.radius < f.theta2 * dist2 && dist2 > clearance * clearance) {
		for (std::uint32_t c = 0; c < f.channelCount; ++c) {
			fmm::m2pField(*f.tables, cell.centerX, cell.centerY, cell.centerZ, f.moments.data() + f.slot(ci, c), &t[0],
			              &t[1], &t[2], &out[c].x, &out[c].y, &out[c].z, 1);
		}
		return;
	}
	if (cell.childCount == 0) {
		for (std::uint32_t c = 0; c < f.channelCount; ++c) {
			fmm::fieldP2P(&t[0], &t[1], &t[2], &out[c].x, &out[c].y, &out[c].z, 1, f.sx.data() + cell.firstBody,
			              f.sy.data() + cell.firstBody, f.sz.data() + cell.firstBody, f.strengths(c) + cell.firstBody,
			              cell.bodyCount, f.eps2);
		}
		return;
	}
	for (std::uint32_t k = 0; k < cell.childCount; ++k) {
		walk(f, cell.firstChild + k, t, out);
	}
}

/*! The leaf whose cube contains the point, or `kNoCell` outside the tree or in an octant without
    sources, which has no cell. */
std::uint32_t leafContaining(const FmmField::Impl& f, const float* t) noexcept
{
	const auto inside = [t](const fmm::Cell& cell) {
		return std::fabs(t[0] - cell.centerX) <= cell.radius && std::fabs(t[1] - cell.centerY) <= cell.radius &&
		       std::fabs(t[2] - cell.centerZ) <= cell.radius;
	};
	if (!inside(f.tree.cells[0])) {
		return kNoCell;
	}
	std::uint32_t ci = 0;
	while (f.tree.cells[ci].childCount > 0) {
		const fmm::Cell& cell = f.tree.cells[ci];
		std::uint32_t next = kNoCell;
		for (std::uint32_t k = 0; k < cell.childCount; ++k) {
			if (inside(f.tree.cells[cell.firstChild + k])) {
				next = cell.firstChild + k;
				break;
			}
		}
		if (next == kNoCell) {
			return kNoCell;
		}
		ci = next;
	}
	return ci;
}

}  // namespace

FmmField::FmmField(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
FmmField::~FmmField() = default;
FmmField::FmmField(FmmField&&) noexcept = default;
FmmField& FmmField::operator=(FmmField&&) noexcept = default;

std::optional<FmmField> FmmField::build(FmmWorkspace& workspace, const FmmParameters& parameters,
                                        std::span<const float> x, std::span<const float> y, std::span<const float> z,
                                        std::span<const float> strength)
{
	const std::span<const float> channels[1] = {strength};
	return buildChannels(workspace, parameters, x, y, z, channels);
}

std::optional<FmmField> FmmField::buildChannels(FmmWorkspace& workspace, const FmmParameters& parameters,
                                                std::span<const float> x, std::span<const float> y,
                                                std::span<const float> z,
                                                std::span<const std::span<const float>> strengths)
{
	const std::size_t n = x.size();
	if (n == 0 || strengths.empty() || n > std::numeric_limits<std::uint32_t>::max() ||
	    strengths.size() > std::numeric_limits<std::uint32_t>::max() || !spansHold(n, {y.size(), z.size()})) {
		return std::nullopt;
	}
	for (const std::span<const float>& channel : strengths) {
		if (channel.size() < n) {
			return std::nullopt;
		}
	}
	try {
		auto f = std::make_unique<Impl>();
		const auto bodies = static_cast<std::uint32_t>(n);
		const auto channels = static_cast<std::uint32_t>(strengths.size());
		if (!fmm::buildTree(f->tree, x.data(), y.data(), z.data(), bodies, parameters.leafCapacity, fmm::kMaxDepth)) {
			return std::nullopt;
		}
		f->tables = fmmWorkspaceImpl(workspace).tablesFor(parameters.expansionOrder);
		f->momentCount = f->tables->momentCount;
		f->channelCount = channels;
		f->bodyCount = bodies;
		f->theta2 = parameters.theta * parameters.theta;
		f->eps2 = parameters.softening * parameters.softening;
		f->softening = parameters.softening;
		f->sx.resize(n);
		f->sy.resize(n);
		f->sz.resize(n);
		f->ss.resize(n * channels);
		f->moments.assign(f->slot(f->tree.cellCount, 0), 0.0f);
		for (std::uint32_t i = 0; i < bodies; ++i) {
			const std::uint32_t o = f->tree.order[i];
			f->sx[i] = x[o];
			f->sy[i] = y[o];
			f->sz[i] = z[o];
			for (std::uint32_t c = 0; c < channels; ++c) {
				f->ss[static_cast<std::size_t>(c) * n + i] = strengths[c][o];
			}
		}
		const fmm::ExpansionTables& tables = *f->tables;
		for (std::uint32_t ci = f->tree.cellCount; ci-- > 0;) {
			const fmm::Cell& cell = f->tree.cells[ci];
			for (std::uint32_t c = 0; c < channels; ++c) {
				float* m = f->moments.data() + f->slot(ci, c);
				if (cell.childCount == 0) {
					fmm::p2m(tables, cell.centerX, cell.centerY, cell.centerZ, f->sx.data() + cell.firstBody,
					         f->sy.data() + cell.firstBody, f->sz.data() + cell.firstBody,
					         f->strengths(c) + cell.firstBody, cell.bodyCount, m);
					continue;
				}
				for (std::uint32_t k = 0; k < cell.childCount; ++k) {
					const fmm::Cell& child = f->tree.cells[cell.firstChild + k];
					fmm::m2m(tables, child.centerX, child.centerY, child.centerZ,
					         f->moments.data() + f->slot(cell.firstChild + k, c), cell.centerX, cell.centerY,
					         cell.centerZ, m);
				}
			}
		}
		f->hasLocals = fillLocals(*f, parameters);
		if (!f->hasLocals) {
			f->locals = {};
			f->nearStart = {};
			f->nearCells = {};
		}
		return FmmField(std::move(f));
	} catch (const std::bad_alloc&) {
		return std::nullopt;
	}
}

std::uint32_t FmmField::channelCount() const noexcept
{
	return impl_ != nullptr ? impl_->channelCount : 0u;
}

void FmmField::evaluateChannelsAt(Float3 target, std::span<Float3> out) const noexcept
{
	std::fill(out.begin(), out.end(), Float3{});
	if (impl_ == nullptr || out.size() < impl_->channelCount) {
		return;
	}
	const Impl& f = *impl_;
	const float t[3] = {target.x, target.y, target.z};
	const std::uint32_t leaf = f.hasLocals ? leafContaining(f, t) : kNoCell;
	if (leaf == kNoCell) {
		walk(f, 0, t, out);
		return;
	}
	const fmm::Cell& cell = f.tree.cells[leaf];
	for (std::uint32_t c = 0; c < f.channelCount; ++c) {
		fmm::l2pField(*f.tables, cell.centerX, cell.centerY, cell.centerZ, f.locals.data() + f.slot(leaf, c), &t[0],
		              &t[1], &t[2], &out[c].x, &out[c].y, &out[c].z, 1);
	}
	for (std::uint32_t e = f.nearStart[leaf]; e < f.nearStart[leaf + 1u]; ++e) {
		const fmm::Cell& source = f.tree.cells[f.nearCells[e]];
		for (std::uint32_t c = 0; c < f.channelCount; ++c) {
			fmm::fieldP2P(&t[0], &t[1], &t[2], &out[c].x, &out[c].y, &out[c].z, 1, f.sx.data() + source.firstBody,
			              f.sy.data() + source.firstBody, f.sz.data() + source.firstBody,
			              f.strengths(c) + source.firstBody, source.bodyCount, f.eps2);
		}
	}
}

Float3 FmmField::evaluateAt(Float3 target) const noexcept
{
	Float3 result;
	if (impl_ == nullptr || impl_->channelCount != 1) {
		return result;
	}
	evaluateChannelsAt(target, std::span<Float3>(&result, 1));
	return result;
}

OFXGRIP_NAMESPACE_END
