// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleEmitter.hpp>

#include <algorithm>
#include <cstdlib>

OFXGRIP_NAMESPACE_BEGIN

ParticleEmitter::ParticleEmitter(long checkpointInterval, std::size_t checkpointLimit)
: interval_(std::max(1L, checkpointInterval)), limit_(std::max<std::size_t>(1, checkpointLimit))
{
}

void ParticleEmitter::appendSpritesAt(const ParticleSetup& setup, double seconds, const Float4x4& systemToWorld, std::vector<ParticleSprite>& out)
{
	std::lock_guard lock(mutex_);
	appendSprites(systemAtLocked(setup, seconds), systemToWorld, out);
}

std::size_t ParticleEmitter::checkpointCount() const
{
	std::lock_guard lock(mutex_);
	return checkpoints_.size();
}

long ParticleEmitter::simulatedSteps() const
{
	std::lock_guard lock(mutex_);
	return simulated_;
}

const ParticleSystem& ParticleEmitter::systemAtLocked(const ParticleSetup& setup, double seconds)
{
	if (!setup_ || *setup_ != setup) {
		setup_ = setup;
		checkpoints_.clear();
		working_ = ParticleSystem{};
		working_.setConfiguration(setup.configuration);
		working_.setTimeStep(setup.timeStep);
		working_.setStartTime(setup.startTime);
		working_.setInteraction(setup.interaction);
	}
	const long target = working_.stepIndex(seconds);
	if (target < working_.currentStep()) {
		// A checkpoint is a copy of the working system, so it resumes where it was taken.
		auto at = checkpoints_.upper_bound(target);
		if (at != checkpoints_.begin()) {
			working_ = std::prev(at)->second;
		} else {
			working_.reset();
		}
	}
	advanceLocked(target);
	trimLocked(target);
	return working_;
}

void ParticleEmitter::advanceLocked(long target)
{
	while (working_.currentStep() < target) {
		const long next = std::min(target, (working_.currentStep() / interval_ + 1) * interval_);
		const long before = working_.totalSimulationSteps();
		working_.advanceToStep(next);
		simulated_ += working_.totalSimulationSteps() - before;
		if (next % interval_ == 0) {
			checkpoints_.try_emplace(next, working_);
		}
	}
}

void ParticleEmitter::trimLocked(long near)
{
	while (checkpoints_.size() > limit_) {
		auto farthest = checkpoints_.begin();
		for (auto it = checkpoints_.begin(); it != checkpoints_.end(); ++it) {
			if (std::labs(it->first - near) > std::labs(farthest->first - near)) {
				farthest = it;
			}
		}
		checkpoints_.erase(farthest);
	}
}

OFXGRIP_NAMESPACE_END
