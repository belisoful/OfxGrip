// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SimulationStore.hpp
	@brief A per-step store of physics-body transforms, in memory or in frame data.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripPhysicsSimulationStore`. A physics engine
	memoizes each simulated step's body transforms in a store, keyed by step index, and replays
	them in place of simulating again. A record maps a body name to its transform.

	A signature names the simulation's inputs: bodies, gravity, time step, and initial conditions.
	`invalidateIfSignatureChanged` clears the store when the signature differs, so a changed
	scene never replays a stale pose.

	- `MemorySimulationStore` is the session cache. It does not persist.
	- `FrameDataSimulationStore` writes through a `FrameData`, so a bake saves with the document.
	  The signature is the record at `kSignatureRecord`, below every step.

	Both stores are safe to call from several render threads.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/FrameData.hpp>
#include <ofxgrip/core/SpaceMath.hpp>
#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/core/Value.hpp>

#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

/*! One step's bodies: each body's name and transform. Introduced in OfxGrip 0.5.0. */
using BodyTransforms = std::map<std::string, Float4x4>;

/*! The binary form of a step, magic `OGBT`: each transform is 16 little-endian floats, column by
    column, FxGrip's layout with a fixed byte order. Introduced in OfxGrip 0.5.0. */
Bytes encodeBodyTransforms(const BodyTransforms& transforms);
/*! Reads a step `encodeBodyTransforms` wrote. Introduced in OfxGrip 0.5.0. */
Error decodeBodyTransforms(std::span<const std::uint8_t> bytes, BodyTransforms& out);

/*! How a physics engine supplies a frame's state. Introduced in OfxGrip 0.5.0. */
enum class SimulationMode : std::uint8_t {
	/*! Simulates from the start to the frame on every render. */
	Recompute = 0,
	/*! Stores each step and replays it on a later render of that step or an earlier one. */
	SessionCache = 1,
};

/*! The store. It holds the steps of one simulation at a time. Introduced in OfxGrip 0.5.0.
    @discussion A simulation is known by its signature: what its steps follow from beyond the time. Renders
    of an effect before and after a change overlap, so each reads and stores under the signature of its own.
    A render first calls `invalidateIfSignatureChanged`. A call without a signature reads and stores for
    whichever simulation the store holds, which is safe where one render runs at a time. */
class SimulationStore {
public:
	virtual ~SimulationStore() = default;
	/*! A step's transforms, or nothing on a miss and for another simulation than the stored one. */
	virtual std::optional<BodyTransforms> transformsAt(long step, std::optional<std::string_view> signature = std::nullopt) const = 0;
	/*! Stores a step's transforms. An empty map is ignored, and so is a step of another simulation than the
	    stored one. A store without a signature takes this one. */
	virtual void setTransforms(long step, const BodyTransforms& transforms, std::optional<std::string_view> signature = std::nullopt) = 0;
	/*! Removes every step. */
	virtual void invalidate() = 0;
	/*! Removes every step when `signature` differs from the stored one, then stores it. */
	virtual void invalidateIfSignatureChanged(std::string_view signature) = 0;
};

/*! The session cache. Introduced in OfxGrip 0.5.0. */
class MemorySimulationStore final : public SimulationStore {
public:
	std::optional<BodyTransforms> transformsAt(long step, std::optional<std::string_view> signature = std::nullopt) const override;
	void setTransforms(long step, const BodyTransforms& transforms, std::optional<std::string_view> signature = std::nullopt) override;
	void invalidate() override;
	void invalidateIfSignatureChanged(std::string_view signature) override;

private:
	mutable std::mutex mutex_;
	std::map<long, BodyTransforms> steps_;
	std::optional<std::string> signature_;
};

/*! The store over a `FrameData`, which the caller owns and keeps alive. Introduced in OfxGrip 0.5.0.
    @discussion Bytes that the host saved, and the ones its undo holds, can still name the spill files of removed
    steps. Removing steps therefore leaves their files, and the frame data takes a new `instanceUuid`, so later
    steps go to files of their own. */
class FrameDataSimulationStore final : public SimulationStore {
public:
	/*! The record that holds the signature. No step of a simulation has this number. */
	static constexpr long kSignatureRecord = std::numeric_limits<std::int32_t>::min();

	explicit FrameDataSimulationStore(FrameData& frameData) : frameData_(frameData) {}
	std::optional<BodyTransforms> transformsAt(long step, std::optional<std::string_view> signature = std::nullopt) const override;
	void setTransforms(long step, const BodyTransforms& transforms, std::optional<std::string_view> signature = std::nullopt) override;
	void invalidate() override;
	void invalidateIfSignatureChanged(std::string_view signature) override;
	/*! The stored signature. */
	std::optional<std::string> signature() const;
	/*! Calls `body` with the frame data under the store's lock, so a reader such as a save
	    never sees a step half written by a render thread. */
	template <typename Body>
	decltype(auto) locked(Body&& body)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return std::forward<Body>(body)(frameData_);
	}
	/*! The read-only form of `locked`. */
	template <typename Body>
	decltype(auto) locked(Body&& body) const
	{
		std::lock_guard<std::mutex> lock(mutex_);
		return std::forward<Body>(body)(std::as_const(frameData_));
	}

private:
	/*! Drops every record and leaves its file. */
	void forget();
	FrameData& frameData_;
	mutable std::mutex mutex_;
};

OFXGRIP_NAMESPACE_END
