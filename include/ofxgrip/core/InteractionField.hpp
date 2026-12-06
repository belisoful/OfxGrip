// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InteractionField.hpp
	@brief The inter-particle force for an engine that steps its own particles.

	Introduced in OfxGrip 0.5.0. This is the engine-neutral core of FxGrip's
	`FxGripInteractionFieldState` and `SCNParticleSystem (FxGripInteraction)`. SceneKit steps its
	particles itself and offers two hooks: a modifier that sees one system's particles each step, and
	a custom physics field that sees one target at a time.

	- `ParticleInteractionStep` serves the modifier. It applies one step of the force among one
	  system's particles.
	- `InteractionField` serves the physics field. Modifiers record each source system's particles,
	  and the field builds one multipole expansion over every source and answers a query per target.

	The force follows `ParticleField`. Gravity uses each source's mass and the strength as G.
	Electric uses each source's charge and each receiver's −k·q/m. Magnetic is the Biot-Savart field
	of the moving charges, and the acceleration is (strength·q/m)·(v × B).
*/
#pragma once

#include <ofxgrip/core/Fmm.hpp>
#include <ofxgrip/core/ParticleInteraction.hpp>
#include <ofxgrip/core/SpaceMath.hpp>

#include <cstddef>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One step of the inter-particle force within one particle system. Introduced in OfxGrip 0.5.0.
    @discussion Every particle shares the system's mass and charge. The scratch buffers grow to the
    largest count seen, so a warm step allocates nothing. Not thread-safe. */
class ParticleInteractionStep {
public:
	/*! Adds `dt` seconds of the force to `velocities`. A disabled interaction, a kind of none, or
	    fewer than two particles changes nothing. `positions` and `velocities` hold one element per
	    particle; mismatched spans change nothing. */
	void apply(const ParticleInteraction& interaction, float mass, float charge, float dt,
	           std::span<const Float3> positions, std::span<Float3> velocities);

private:
	FmmWorkspace workspace_;
	std::vector<float> x_, y_, z_, vx_, vy_, vz_, strength_, fx_, fy_, fz_;
};

/*! The inter-particle force from a set of source systems, queried at one target at a time.
    Introduced in OfxGrip 0.5.0.
    @discussion Each source system has a slot, keyed by an opaque pointer, that holds its latest
    particles. Slots concatenate in the order they were added, which fixes the sums, so a source
    added before its first step keeps its place. A change to any slot marks the expansion stale, and
    the next query rebuilds it once. One tree carries every active force as a channel. Every member
    is thread-safe; a query reads a built expansion that stays alive until the query ends. */
class InteractionField {
public:
	explicit InteractionField(ParticleInteraction interaction);

	/*! The force configuration. */
	const ParticleInteraction& interaction() const noexcept { return interaction_; }

	/*! Adds an empty slot for `key` unless it has one. */
	void addSource(const void* key);
	/*! Records `key`'s particles, adding its slot when it has none. Empty `velocities` reads as zero
	    velocity; otherwise it matches `positions` in size. A mass of zero or less reads as 1. */
	void setSources(const void* key, std::span<const Float3> positions, std::span<const Float3> velocities,
	                float mass, float charge);
	/*! Drops `key`'s slot. */
	void removeSource(const void* key);
	/*! The number of slots. */
	std::size_t sourceCount() const;

	/*! The acceleration of a receiver at `position`. A mass of zero or less reads as 1. */
	Float3 accelerationAt(Float3 position, Float3 velocity, float mass, float charge) const;

private:
	struct Slot {
		const void* key{nullptr};
		std::vector<Float3> positions;
		std::vector<Float3> velocities;
		float mass{1};
		float charge{0};
	};
	struct Built;

	Slot& slotFor(const void* key);
	std::shared_ptr<const Built> current() const;

	ParticleInteraction interaction_;
	mutable std::mutex mutex_;
	std::vector<Slot> slots_;
	mutable bool stale_{false};
	mutable std::shared_ptr<const Built> built_;
	mutable FmmWorkspace workspace_;
};

OFXGRIP_NAMESPACE_END
