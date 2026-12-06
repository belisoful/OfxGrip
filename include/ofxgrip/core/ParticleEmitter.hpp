// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParticleEmitter.hpp
	@brief A particle system an effect instance owns, sampled at any frame in any order.

	Introduced in OfxGrip 0.5.0. This is the simulation half of FxGrip's
	`FxGripRealityKitParticleSystem` as the Space effect uses it. A host renders frames
	concurrently, out of order, and again. The emitter keeps one working system and a checkpoint
	copy of it every `checkpointInterval` steps. A frame resumes from the nearest checkpoint at or
	before its step, so a scrub backward costs at most one interval of steps.

	The particles at a step are a function of the setup and the step alone: the simulation steps
	on a fixed grid from the start time, and a checkpoint holds exactly the state a run from step
	zero reaches. A different setup clears the checkpoints. The emitter serializes its callers
	with a lock, so it is safe on render threads, and its state is a cache that never changes a
	frame's pixels.
*/
#pragma once

#include <ofxgrip/core/ParticleInteraction.hpp>
#include <ofxgrip/core/ParticleSystem.hpp>
#include <ofxgrip/core/SceneEngine.hpp>

#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What a simulation depends on. Introduced in OfxGrip 0.5.0. */
struct ParticleSetup {
	ParticleConfiguration configuration;
	double timeStep{ParticleSystem::kDefaultTimeStep};
	/*! The render time, in seconds, the simulation starts from. */
	double startTime{0};
	std::optional<ParticleInteraction> interaction;
	bool operator==(const ParticleSetup&) const = default;
};

/*! The emitter. Introduced in OfxGrip 0.5.0. */
class ParticleEmitter {
public:
	/*! The default steps between checkpoints: one second at the default step. */
	static constexpr long kDefaultCheckpointInterval = 60;
	/*! The default number of checkpoints kept. The ones farthest from the requested step go
	    first. */
	static constexpr std::size_t kDefaultCheckpointLimit = 32;

	explicit ParticleEmitter(long checkpointInterval = kDefaultCheckpointInterval, std::size_t checkpointLimit = kDefaultCheckpointLimit);

	/*! Appends the sprites at `seconds`, placed in the world by `systemToWorld`. */
	void appendSpritesAt(const ParticleSetup& setup, double seconds, const Float4x4& systemToWorld, std::vector<ParticleSprite>& out);
	/*! Runs `body` with the system advanced to the step nearest `seconds`, under the lock. */
	template <typename Body>
	void withSystemAt(const ParticleSetup& setup, double seconds, Body&& body)
	{
		std::lock_guard lock(mutex_);
		body(systemAtLocked(setup, seconds));
	}
	/*! The checkpoints held. */
	std::size_t checkpointCount() const;
	/*! The steps simulated since the emitter was made, which a test reads to see a resume. */
	long simulatedSteps() const;

private:
	const ParticleSystem& systemAtLocked(const ParticleSetup& setup, double seconds);
	void advanceLocked(long step);
	void trimLocked(long near);

	long interval_;
	std::size_t limit_;
	mutable std::mutex mutex_;
	std::optional<ParticleSetup> setup_;
	ParticleSystem working_;
	std::map<long, ParticleSystem> checkpoints_;
	long simulated_{0};
};

OFXGRIP_NAMESPACE_END
