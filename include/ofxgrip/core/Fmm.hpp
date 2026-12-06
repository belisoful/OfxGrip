// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Fmm.hpp
	@brief An adaptive Fast Multipole Method for the inter-particle field, in O(N) per step.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripFMM`. It evaluates the field every particle
	exerts on every other in linear time, so a deterministic re-simulation stays affordable.

	- `fmmEvaluateField` evaluates the softened Laplace field for gravity and electric forces.
	- `fmmEvaluateBiotSavart` evaluates the magnetic field of moving charges.
	- `FmmField` holds a built source field and evaluates it at arbitrary target points.
	- `fmmEvaluateFieldDirect` and `fmmEvaluateBiotSavartDirect` are the O(N²) references with the
	  same semantics.

	Inputs are structure-of-arrays of single-precision floats. The caller folds the per-receiver
	coupling (the gravitational constant times receiver mass, or the electric constant times
	receiver charge) into the returned field, so one evaluation serves gravity and electric alike.

	The output is bit-identical on every platform, for every thread count:

	- The interaction phase splits into a frontier of `kFmmTaskCount` target subtrees. The count is
	  fixed, so the traversal is the same on every machine.
	- Each task writes only the locals and fields of its own subtree, and every per-target sum runs
	  in a fixed order.
	- The implementation builds without floating-point contraction, and its only libm function is
	  `sqrt`, which IEEE 754 rounds correctly.
*/
#pragma once

#include <ofxgrip/core/SpaceMath.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>

OFXGRIP_NAMESPACE_BEGIN

/*! One task of a parallel loop. Introduced in OfxGrip 0.5.0. */
using FmmTask = std::function<void(std::size_t task)>;

/*! Runs `task` once for every index below `taskCount` and returns when all have finished. The tasks
    write disjoint memory, so any order and any concurrency give the same result.
    Introduced in OfxGrip 0.5.0. */
using FmmParallelFor = std::function<void(std::size_t taskCount, const FmmTask& task)>;

/*! The number of target subtrees the interaction phase splits into. A small tree yields fewer.
    Introduced in OfxGrip 0.5.0. */
inline constexpr std::size_t kFmmTaskCount = 64;

/*! The highest multipole order. A higher `FmmParameters::expansionOrder` is clamped to it.
    Introduced in OfxGrip 0.5.0. */
inline constexpr std::uint32_t kFmmMaxExpansionOrder = 7;

/*! The accuracy tier, which sets the multipole order and the acceptance ratio.
    Introduced in OfxGrip 0.5.0. */
enum class FmmAccuracy : std::uint8_t {
	/*! Order 2, θ 0.7. The fastest and least accurate. */
	Draft,
	/*! Order 4, θ 0.5. The default balance. */
	Standard,
	/*! Order 6, θ 0.4. The most accurate and slowest. */
	Fine,
};

/*! The knobs that trade accuracy against speed. Introduced in OfxGrip 0.5.0. */
struct FmmParameters {
	/*! The multipole order. Higher is more accurate and slower. */
	std::uint32_t expansionOrder{4};
	/*! The multipole acceptance ratio. A cell pair interacts by multipole when (rA + rB) / distance is
	    below it. Smaller is more accurate. */
	float theta{0.5f};
	/*! The body count above which a cell subdivides. */
	std::uint32_t leafCapacity{64};
	/*! At or below this body count, the evaluation is a direct sum. */
	std::uint32_t directThreshold{2048};
	/*! The softening length ε, in world units, that bounds the near force. It must be positive. */
	float softening{1e-3f};
	/*! Runs the interaction tasks. Empty runs them in order on the calling thread. */
	FmmParallelFor parallelFor;
};

/*! The default parameters with the tier's order and acceptance ratio. Introduced in OfxGrip 0.5.0. */
FmmParameters fmmParameters(FmmAccuracy accuracy) noexcept;

/*! A parallel loop over `threadCount` threads, the calling thread among them. 0 selects the hardware
    concurrency. Each call starts and joins its own threads. Introduced in OfxGrip 0.5.0. */
FmmParallelFor fmmThreadPoolParallelFor(unsigned threadCount = 0);

/*! The reusable scratch memory for a series of evaluations.

    Introduced in OfxGrip 0.5.0. The workspace grows its buffers as needed and reuses them, so a warm
    evaluation at the same size allocates nothing. It also caches the expansion tables of the last
    order used. It is not thread-safe; give each concurrent evaluation its own workspace. */
class FmmWorkspace {
public:
	FmmWorkspace();
	~FmmWorkspace();
	FmmWorkspace(FmmWorkspace&&) noexcept;
	FmmWorkspace& operator=(FmmWorkspace&&) noexcept;
	FmmWorkspace(const FmmWorkspace&) = delete;
	FmmWorkspace& operator=(const FmmWorkspace&) = delete;

	/*! The largest per-evaluation working set so far, in bytes. */
	std::uint64_t arenaHighWaterMark() const noexcept;
	/*! The buffer growths so far. Unchanged across warm evaluations at the same size. */
	std::uint64_t allocationCount() const noexcept;

	struct Impl;

private:
	friend Impl& fmmWorkspaceImpl(FmmWorkspace& workspace) noexcept;
	std::unique_ptr<Impl> impl_;
};

/*! Evaluates E_i = Σ_{j≠i} strength_j · (r_j − r_i) / (|r_j − r_i|² + ε²)^{3/2} at every source.

    Introduced in OfxGrip 0.5.0. Every span holds n = `x.size()` elements; a shorter span, or n = 0,
    makes the call a no-op. At or below `directThreshold` bodies the result equals
    `fmmEvaluateFieldDirect` bit for bit. */
void fmmEvaluateField(FmmWorkspace& workspace, const FmmParameters& parameters, std::span<const float> x,
                      std::span<const float> y, std::span<const float> z, std::span<const float> strength,
                      std::span<float> ex, std::span<float> ey, std::span<float> ez);

/*! Evaluates B_i = Σ_{j≠i} strength_j · (v_j × (r_i − r_j)) / (|r_i − r_j|² + ε²)^{3/2} at every source.

    Introduced in OfxGrip 0.5.0. The caller forms the magnetic force q_i (v_i × B_i). The field is the
    curl of a vector potential whose components are Laplace potentials of the velocity components, so
    three scalar evaluations and a curl give it in O(N). Span rules follow `fmmEvaluateField`. */
void fmmEvaluateBiotSavart(FmmWorkspace& workspace, const FmmParameters& parameters, std::span<const float> x,
                           std::span<const float> y, std::span<const float> z, std::span<const float> strength,
                           std::span<const float> vx, std::span<const float> vy, std::span<const float> vz,
                           std::span<float> bx, std::span<float> by, std::span<float> bz);

/*! The direct O(N²) reference for `fmmEvaluateField`. Introduced in OfxGrip 0.5.0. */
void fmmEvaluateFieldDirect(float softening, std::span<const float> x, std::span<const float> y,
                            std::span<const float> z, std::span<const float> strength, std::span<float> ex,
                            std::span<float> ey, std::span<float> ez) noexcept;

/*! The direct O(N²) reference for `fmmEvaluateBiotSavart`. Introduced in OfxGrip 0.5.0. */
void fmmEvaluateBiotSavartDirect(float softening, std::span<const float> x, std::span<const float> y,
                                 std::span<const float> z, std::span<const float> strength,
                                 std::span<const float> vx, std::span<const float> vy, std::span<const float> vz,
                                 std::span<float> bx, std::span<float> by, std::span<float> bz) noexcept;

/*! A built source field that evaluates at arbitrary target points.

    Introduced in OfxGrip 0.5.0. A physics field asks for the force at one target at a time, so it
    needs the source expansion built once and then queried per point. The field holds the tree, the
    multipole and local expansions, and the near-leaf lists of a set of sources.

    The build runs the dual-tree traversal of `fmmEvaluateField`, so every leaf carries the local
    expansion of the whole far field and a list of the near leaves the multipole cannot cover. A query
    is one local evaluation plus that leaf's near sum. A point outside the tree, or in an octant that
    holds no sources, falls back to a walk from the root.

    Several strength channels over the same positions share one tree and one traversal. The magnetic
    force needs three channels over the velocity-weighted charge, at the cost of one tree. */
class FmmField {
public:
	/*! Builds a one-channel field. Nothing for n = 0, mismatched spans, or exhausted memory. */
	static std::optional<FmmField> build(FmmWorkspace& workspace, const FmmParameters& parameters,
	                                     std::span<const float> x, std::span<const float> y,
	                                     std::span<const float> z, std::span<const float> strength);
	/*! Builds a field with one channel per strength span. Nothing for n = 0, no channel, mismatched
	    spans, or exhausted memory. */
	static std::optional<FmmField> buildChannels(FmmWorkspace& workspace, const FmmParameters& parameters,
	                                             std::span<const float> x, std::span<const float> y,
	                                             std::span<const float> z,
	                                             std::span<const std::span<const float>> strengths);

	~FmmField();
	FmmField(FmmField&&) noexcept;
	FmmField& operator=(FmmField&&) noexcept;
	FmmField(const FmmField&) = delete;
	FmmField& operator=(const FmmField&) = delete;

	/*! The number of strength channels. */
	std::uint32_t channelCount() const noexcept;
	/*! The field at one target. Zero for a multi-channel field. */
	Float3 evaluateAt(Float3 target) const noexcept;
	/*! Every channel's field at one target, in one tree walk. `out` holds at least `channelCount()`
	    elements; a shorter span is zeroed. */
	void evaluateChannelsAt(Float3 target, std::span<Float3> out) const noexcept;

	struct Impl;

private:
	explicit FmmField(std::unique_ptr<Impl> impl) noexcept;
	std::unique_ptr<Impl> impl_;
};

OFXGRIP_NAMESPACE_END
