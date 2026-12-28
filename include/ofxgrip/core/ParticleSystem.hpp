// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParticleSystem.hpp
	@brief A seeded, fixed-step particle system and the inter-particle field that couples systems.

	Introduced in OfxGrip 0.5.0. This is the simulation of FxGrip's `FxGripRealityKitParticleSystem`
	and `FxGripRealityKitParticleField`, engine-neutral C++ over the `Fmm` core. Every engine and
	the kernel renderer draw from it.

	A system steps from a fixed start on a fixed grid, so its state at step k is a function of the
	configuration, the seed, and k. A later step resumes from the current one. An earlier step, or
	any change to what shapes a step, restarts from zero. Either way a frame sees the state the same
	step sequence produces from an empty system, which the host's out-of-order rendering requires.

	- Per-particle variation comes from `particleRand`, keyed by the seed and the birth index, so the
	  same seed gives FxGrip's particles.
	- A system simulates in the space of whatever carries it. A field over several systems gathers
	  their particles into its own space through each member's transform.
	- Neither class is thread-safe. One thread steps a system at a time.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Fmm.hpp>
#include <ofxgrip/core/ParticleInteraction.hpp>
#include <ofxgrip/core/SpaceMath.hpp>
#include <ofxgrip/core/Types.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What a particle draws inside its square. Introduced in OfxGrip 0.5.0. */
enum class ParticleShape : std::uint8_t {
	/*! The whole square. */
	Square = 0,
	/*! The circle the square encloses. */
	Disc,
	/*! The same circle, full at the center and fading to nothing at the edge. */
	Soft,
};

/*! The emission and particle parameters. Angles are radians. Colors are linear RGBA in [0, 1].
    Introduced in OfxGrip 0.5.0. */
struct ParticleConfiguration {
	/*! Particles born per second while emitting. */
	float birthRate{100};
	/*! How long one emission lasts, in seconds. */
	float emissionDuration{1};
	/*! The pause between emissions when looping, in seconds. */
	float idleDuration{0};
	/*! Whether emission repeats after the duration and the idle. */
	bool loops{true};
	/*! The particle life, in seconds. */
	float lifeSpan{1};
	/*! The seeded spread of the life, in seconds. */
	float lifeSpanVariation{0};
	/*! The birth speed along `emittingDirection`. */
	float velocity{1};
	/*! The seeded spread of the birth velocity, per axis. */
	float velocityVariation{0};
	/*! The birth direction, normalized on use. A zero vector means +Y. */
	Float3 emittingDirection{0, 1, 0};
	/*! The full-cone spreading angle around the direction. Capped at `kParticleMaxSpreadAngle`. */
	float spreadingAngle{0};
	/*! The half extents of the box particles are born in, around the emitter's origin. */
	Float3 emitterExtent{};
	/*! The constant acceleration on every particle. */
	Float3 acceleration{};
	/*! The fraction of velocity removed per second. */
	float damping{0};
	/*! The side of a particle's billboard quad. */
	float size{0.1f};
	/*! The seeded spread of the size. */
	float sizeVariation{0};
	/*! The size at the end of the life, reached linearly from the birth size. */
	std::optional<float> sizeAtEnd;
	Float4 color{1, 1, 1, 1};
	/*! The seeded spread of the color, per channel. */
	Float4 colorVariation{};
	/*! The color at the end of the life, reached linearly from the birth color. */
	std::optional<Float4> colorAtEnd;
	/*! The birth rotation of the quad in its billboard plane. */
	float angle{0};
	/*! The seeded spread of the birth rotation. */
	float angleVariation{0};
	/*! The quad's rotation rate, per second. */
	float angularVelocity{0};
	/*! The mass an inter-particle force reads. A non-positive mass counts as 1. */
	float mass{1};
	/*! The charge an inter-particle force reads. */
	float charge{0};
	/*! The most particles alive at once. Zero derives the bound from the birth rate and the
	    longest life. A birth beyond the bound is dropped. */
	std::uint32_t maximumCount{0};
	/*! The seed of the per-particle variation. */
	std::uint32_t seed{0};
	/*! The shape every particle draws as. */
	ParticleShape shape{ParticleShape::Square};
	bool operator==(const ParticleConfiguration&) const = default;
};

/*! Hand-set particles: the state at step zero, which every restart reinstalls. Each list is as
    long as `positions` or empty, and an empty list takes the configuration's value.
    Introduced in OfxGrip 0.5.0. */
struct InitialParticles {
	std::vector<Float3> positions{};
	std::vector<Float3> velocities{};
	std::vector<float> ages{};
	std::vector<float> lifeSpans{};
	std::vector<float> sizes{};
	std::vector<Float4> colors{};
	std::vector<float> angles{};
};

class ParticleField;

/*! The system. Introduced in OfxGrip 0.5.0. */
class ParticleSystem {
public:
	/*! The step length when none is set: 1/60 second. */
	static constexpr double kDefaultTimeStep = 1.0 / 60.0;

	const ParticleConfiguration& configuration() const noexcept { return configuration_; }
	/*! Sets the parameters. A different value restarts the simulation. */
	void setConfiguration(const ParticleConfiguration& configuration);
	double timeStep() const noexcept { return timeStep_; }
	/*! Sets the fixed step in seconds. A different value restarts the simulation. */
	void setTimeStep(double seconds);
	double startTime() const noexcept { return startTime_; }
	/*! Sets the render time the simulation starts from. A different value restarts it. */
	void setStartTime(double seconds);
	/*! The force this system carries. It wins over a field's force and the scene's default. */
	const std::optional<ParticleInteraction>& interaction() const noexcept { return interaction_; }
	/*! Sets the force. A change takes effect as a restart at the next advance. */
	void setInteraction(std::optional<ParticleInteraction> interaction) { interaction_ = std::move(interaction); }
	/*! Installs hand-set particles as the initial condition and restarts. Lists of the wrong
	    length are an error and change nothing. Empty positions clear them. */
	Error setParticles(InitialParticles particles);

	std::size_t count() const noexcept { return positions_.size(); }
	std::span<const Float3> positions() const noexcept { return positions_; }
	std::span<const Float3> velocities() const noexcept { return velocities_; }
	std::span<const float> ages() const noexcept { return ages_; }
	std::span<const float> lifeSpans() const noexcept { return lifeSpans_; }
	/*! The birth sizes. */
	std::span<const float> sizes() const noexcept { return sizes_; }
	/*! The birth colors. */
	std::span<const Float4> colors() const noexcept { return colors_; }
	/*! The current quad rotations. */
	std::span<const float> angles() const noexcept { return angles_; }
	/*! The birth indices, which key each particle's variation. */
	std::span<const std::uint32_t> birthIndices() const noexcept { return birthIndices_; }
	/*! The step the state is at. Zero is the empty system at the start time. */
	long currentStep() const noexcept { return currentStep_; }
	/*! The steps simulated in total. A resume adds only the steps it advances. */
	long totalSimulationSteps() const noexcept { return totalSteps_; }
	/*! The most particles the system holds. At least 1. */
	std::size_t capacity() const noexcept;

	/*! The grid step nearest `seconds`, never negative. */
	long stepIndex(double seconds) const noexcept;
	/*! Returns to step zero: empty, or holding the hand-set particles. */
	void reset();
	/*! Advances the system alone, under its own force, to the step nearest `seconds`. */
	void advance(double seconds);
	/*! Advances the system alone, under its own force, to `step`. */
	void advanceToStep(long step);

	/*! The fraction of each particle's life that has passed, in [0, 1]. */
	std::vector<float> lifeFractions() const;
	/*! The size each particle draws at, with the end size blended in. */
	std::vector<float> renderedSizes() const;
	/*! The color each particle draws with, with the end color blended in. */
	std::vector<Float4> renderedColors() const;

private:
	friend class ParticleField;
	struct StepContext {
		std::optional<ParticleInteraction> interaction;
		std::vector<const ParticleSystem*> members;
		std::vector<Float4x4> transforms;
		double timeStep{0};
		double startTime{0};
		bool operator==(const StepContext&) const = default;
	};

	float effectiveTimeStep() const noexcept;
	void beginStep(float dt, float stepStartTime);
	void integrate(float dt);
	void ageAndCompact(float dt);
	bool isEmitting(float time) const noexcept;
	void emit(float dt, float stepStartTime);
	void applyVelocityDeltas(std::span<const Float3> deltas);
	void commit(long step, StepContext context, long stepped);

	ParticleConfiguration configuration_;
	double timeStep_{kDefaultTimeStep};
	double startTime_{0};
	std::optional<ParticleInteraction> interaction_;
	std::optional<InitialParticles> initial_;

	std::vector<Float3> positions_;
	std::vector<Float3> velocities_;
	std::vector<float> ages_;
	std::vector<float> lifeSpans_;
	std::vector<float> sizes_;
	std::vector<Float4> colors_;
	std::vector<float> angles_;
	std::vector<std::uint32_t> birthIndices_;
	long currentStep_{0};
	long totalSteps_{0};
	std::uint32_t birthCounter_{0};
	double birthAccumulator_{0};
	std::optional<StepContext> lastContext_;
};

/*! The inter-particle force over one or more systems, evaluated once per step.

    Introduced in OfxGrip 0.5.0. Every member's particles are both sources and targets, and one
    multipole evaluation per step serves them all. A field of one member evaluates in that member's
    own space, so a moving emitter does not change its particles' mutual force. The field steps its
    members in lockstep, and a member computed under a different context, or at a different step,
    restarts every member from zero.

    Gravity uses each source's mass and the strength as G. Electric uses each source's charge and
    each receiver's −k·q/m. Magnetic is the Biot-Savart field of the moving charges, and the
    acceleration is (strength·q/m)·(v × B). */
class ParticleField {
public:
	/*! A member system and the transform that places its space in the field's space. */
	struct Member {
		ParticleSystem* system{nullptr};
		Float4x4 transform;
	};

	/*! A field under a force, or under none, which only steps its members. */
	explicit ParticleField(std::optional<ParticleInteraction> interaction = std::nullopt) : interaction_(std::move(interaction)) {}

	/*! The members, in the order their particles are concatenated. The order fixes the sums. */
	std::vector<Member> members;
	/*! Runs the multipole method's tasks. Empty runs them on the calling thread. */
	FmmParallelFor parallelFor;

	/*! Advances every member to the step nearest `seconds` on the first member's grid. */
	void advance(double seconds);
	/*! Advances every member to `step`, resuming when every member's last step matches. */
	void advanceToStep(long step);

private:
	void applyInteraction(float dt);

	std::optional<ParticleInteraction> interaction_;
	FmmWorkspace workspace_;
	std::vector<float> x_, y_, z_, vx_, vy_, vz_, mass_, charge_, fx_, fy_, fz_, ax_, ay_, az_;
};

OFXGRIP_NAMESPACE_END
