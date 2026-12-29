// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleSystem.hpp>

#include <ofxgrip/core/Number.hpp>
#include <ofxgrip/core/SpaceMotion.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace {

Float4 add(Float4 a, Float4 b) noexcept
{
	return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}

Float4 multiply(Float4 a, Float4 b) noexcept
{
	return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w};
}

Float4 clamp01(Float4 v) noexcept
{
	return {std::clamp(v.x, 0.0f, 1.0f), std::clamp(v.y, 0.0f, 1.0f), std::clamp(v.z, 0.0f, 1.0f), std::clamp(v.w, 0.0f, 1.0f)};
}

float mix(float a, float b, float t) noexcept
{
	return a + (b - a) * t;
}

Float4 mix(Float4 a, Float4 b, float t) noexcept
{
	return {mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t), mix(a.w, b.w, t)};
}

// The rotation and scale of a transform as a matrix with no translation, so `transformPoint`
// turns a direction.
Float4x4 linearPart(const Float4x4& m) noexcept
{
	Float4x4 out = m;
	out.columns[3] = {0, 0, 0, 1};
	return out;
}

std::optional<ParticleInteraction> active(const std::optional<ParticleInteraction>& interaction)
{
	if (!interaction || !interaction->enabled || interaction->kind == InteractionKind::None) {
		return std::nullopt;
	}
	return interaction;
}

template <typename T>
void truncate(std::vector<T>& list, std::size_t count)
{
	list.resize(std::min(list.size(), count));
}

}  // namespace

void ParticleSystem::setConfiguration(const ParticleConfiguration& configuration)
{
	if (configuration == configuration_) {
		return;
	}
	configuration_ = configuration;
	reset();
}

void ParticleSystem::setTimeStep(double seconds)
{
	if (seconds == timeStep_) {
		return;
	}
	timeStep_ = seconds;
	reset();
}

void ParticleSystem::setStartTime(double seconds)
{
	if (seconds == startTime_) {
		return;
	}
	startTime_ = seconds;
	reset();
}

Error ParticleSystem::setParticles(InitialParticles particles)
{
	const std::size_t n = particles.positions.size();
	const auto fits = [n](std::size_t size) { return size == 0 || size == n; };
	if (particles.velocities.size() != n || !fits(particles.ages.size()) || !fits(particles.lifeSpans.size()) ||
	    !fits(particles.sizes.size()) || !fits(particles.colors.size()) || !fits(particles.angles.size())) {
		return Error::make(ErrorCode::Value, "Every particle list must be as long as the positions");
	}
	if (n == 0) {
		initial_.reset();
		reset();
		return Error::none();
	}
	if (particles.ages.empty()) {
		particles.ages.assign(n, 0.0f);
	}
	if (particles.lifeSpans.empty()) {
		particles.lifeSpans.assign(n, configuration_.lifeSpan);
	}
	if (particles.sizes.empty()) {
		particles.sizes.assign(n, configuration_.size);
	}
	if (particles.colors.empty()) {
		particles.colors.assign(n, configuration_.color);
	}
	if (particles.angles.empty()) {
		particles.angles.assign(n, configuration_.angle);
	}
	initial_ = std::move(particles);
	reset();
	return Error::none();
}

std::size_t ParticleSystem::capacity() const noexcept
{
	if (configuration_.maximumCount > 0) {
		return configuration_.maximumCount;
	}
	const float longestLife = std::max(0.0f, configuration_.lifeSpan + std::abs(configuration_.lifeSpanVariation));
	const double births = std::ceil(static_cast<double>(std::max(0.0f, configuration_.birthRate) * longestLife));
	return std::max<std::size_t>(1, static_cast<std::size_t>(births) + 16);
}

long ParticleSystem::stepIndex(double seconds) const noexcept
{
	const double step = timeStep_ > 0 ? timeStep_ : kDefaultTimeStep;
	const double target = std::max(seconds, startTime_);
	return std::max(0L, integerFrom<long>((target - startTime_) / step + 0.5));
}

float ParticleSystem::effectiveTimeStep() const noexcept
{
	return static_cast<float>(timeStep_ > 0 ? timeStep_ : kDefaultTimeStep);
}

void ParticleSystem::reset()
{
	positions_.clear();
	velocities_.clear();
	ages_.clear();
	lifeSpans_.clear();
	sizes_.clear();
	colors_.clear();
	angles_.clear();
	birthIndices_.clear();
	birthCounter_ = 0;
	birthAccumulator_ = 0;
	currentStep_ = 0;
	lastContext_.reset();
	if (!initial_) {
		return;
	}
	positions_ = initial_->positions;
	velocities_ = initial_->velocities;
	ages_ = initial_->ages;
	lifeSpans_ = initial_->lifeSpans;
	sizes_ = initial_->sizes;
	colors_ = initial_->colors;
	angles_ = initial_->angles;
	for (std::uint32_t i = 0; i < positions_.size(); ++i) {
		birthIndices_.push_back(i);
	}
	birthCounter_ = static_cast<std::uint32_t>(positions_.size());
}

void ParticleSystem::advance(double seconds)
{
	advanceToStep(stepIndex(seconds));
}

void ParticleSystem::advanceToStep(long step)
{
	ParticleField field(interaction_);
	field.members.push_back({this, Float4x4{}});
	field.advanceToStep(step);
}

void ParticleSystem::beginStep(float dt, float stepStartTime)
{
	ageAndCompact(dt);
	emit(dt, stepStartTime);
}

void ParticleSystem::integrate(float dt)
{
	const Float3 acceleration = configuration_.acceleration;
	const float damping = std::max(0.0f, 1.0f - configuration_.damping * dt);
	const float spin = configuration_.angularVelocity * dt;
	for (std::size_t i = 0; i < positions_.size(); ++i) {
		Float3 velocity = velocities_[i] + acceleration * dt;
		velocity = velocity * damping;
		velocities_[i] = velocity;
		positions_[i] += velocity * dt;
		angles_[i] += spin;
	}
}

void ParticleSystem::ageAndCompact(float dt)
{
	std::size_t write = 0;
	for (std::size_t read = 0; read < positions_.size(); ++read) {
		const float age = ages_[read] + dt;
		if (age >= lifeSpans_[read]) {
			continue;
		}
		if (write != read) {
			positions_[write] = positions_[read];
			velocities_[write] = velocities_[read];
			lifeSpans_[write] = lifeSpans_[read];
			sizes_[write] = sizes_[read];
			colors_[write] = colors_[read];
			angles_[write] = angles_[read];
			birthIndices_[write] = birthIndices_[read];
		}
		ages_[write] = age;
		++write;
	}
	truncate(positions_, write);
	truncate(velocities_, write);
	truncate(ages_, write);
	truncate(lifeSpans_, write);
	truncate(sizes_, write);
	truncate(colors_, write);
	truncate(angles_, write);
	truncate(birthIndices_, write);
}

bool ParticleSystem::isEmitting(float time) const noexcept
{
	if (configuration_.emissionDuration <= 0) {
		return false;
	}
	if (!configuration_.loops) {
		return time < configuration_.emissionDuration;
	}
	const float period = configuration_.emissionDuration + std::max(0.0f, configuration_.idleDuration);
	const float phase = time - period * std::floor(time / period);
	return phase < configuration_.emissionDuration;
}

void ParticleSystem::emit(float dt, float stepStartTime)
{
	const ParticleConfiguration& c = configuration_;
	if (c.birthRate <= 0 || !isEmitting(stepStartTime)) {
		return;
	}
	birthAccumulator_ += static_cast<double>(c.birthRate) * static_cast<double>(dt);
	const double whole = std::floor(birthAccumulator_);
	birthAccumulator_ -= whole;
	const long births = integerFrom<long>(whole);
	if (births <= 0) {
		return;
	}
	const std::size_t limit = capacity();
	const std::uint32_t seed = c.seed;
	const Float3 direction = length(c.emittingDirection) > 0 ? normalize(c.emittingDirection) : Float3{0, 1, 0};
	const Float3 baseVelocity = direction * c.velocity;
	const float spreadTangent = particleSpreadTangent(static_cast<double>(c.spreadingAngle));
	const float speed = length(baseVelocity);
	for (long b = 0; b < births; ++b) {
		if (positions_.size() >= limit) {
			return;
		}
		const std::uint32_t pid = birthCounter_++;
		Float3 velocity = baseVelocity + particleRand3(pid, seed, 0) * c.velocityVariation;
		if (spreadTangent > 0) {
			velocity += particleRand3(pid, seed, 3) * (speed * spreadTangent);
		}
		const float size = std::max(0.0f, c.size + particleRand(pid, seed, 6) * c.sizeVariation);
		const float life = std::max(0.001f, c.lifeSpan + particleRand(pid, seed, 7) * c.lifeSpanVariation);
		const Float4 jitter{particleRand(pid, seed, 8), particleRand(pid, seed, 9), particleRand(pid, seed, 10), particleRand(pid, seed, 11)};
		const Float4 color = clamp01(add(c.color, multiply(jitter, c.colorVariation)));
		const float angle = c.angle + particleRand(pid, seed, 12) * c.angleVariation;
		const Float3 r = particleRand3(pid, seed, 13);
		const Float3 position{r.x * c.emitterExtent.x, r.y * c.emitterExtent.y, r.z * c.emitterExtent.z};
		positions_.push_back(position);
		velocities_.push_back(velocity);
		ages_.push_back(0);
		lifeSpans_.push_back(life);
		sizes_.push_back(size);
		colors_.push_back(color);
		angles_.push_back(angle);
		birthIndices_.push_back(pid);
	}
}

std::vector<float> ParticleSystem::lifeFractions() const
{
	std::vector<float> out(ages_.size());
	for (std::size_t i = 0; i < ages_.size(); ++i) {
		const float life = lifeSpans_[i];
		out[i] = life > 0 ? std::min(1.0f, ages_[i] / life) : 1.0f;
	}
	return out;
}

std::vector<float> ParticleSystem::renderedSizes() const
{
	if (!configuration_.sizeAtEnd) {
		return sizes_;
	}
	const std::vector<float> fractions = lifeFractions();
	std::vector<float> out(sizes_.size());
	for (std::size_t i = 0; i < sizes_.size(); ++i) {
		out[i] = mix(sizes_[i], *configuration_.sizeAtEnd, fractions[i]);
	}
	return out;
}

std::vector<Float4> ParticleSystem::renderedColors() const
{
	if (!configuration_.colorAtEnd) {
		return colors_;
	}
	const std::vector<float> fractions = lifeFractions();
	std::vector<Float4> out(colors_.size());
	for (std::size_t i = 0; i < colors_.size(); ++i) {
		out[i] = mix(colors_[i], *configuration_.colorAtEnd, fractions[i]);
	}
	return out;
}

void ParticleSystem::applyVelocityDeltas(std::span<const Float3> deltas)
{
	const std::size_t n = std::min(deltas.size(), velocities_.size());
	for (std::size_t i = 0; i < n; ++i) {
		velocities_[i] += deltas[i];
	}
}

void ParticleSystem::commit(long step, StepContext context, long stepped)
{
	currentStep_ = step;
	lastContext_ = std::move(context);
	totalSteps_ += stepped;
}

void ParticleField::advance(double seconds)
{
	if (members.empty()) {
		return;
	}
	advanceToStep(members.front().system->stepIndex(seconds));
}

void ParticleField::advanceToStep(long target)
{
	if (members.empty()) {
		return;
	}
	ParticleSystem& first = *members.front().system;
	ParticleSystem::StepContext context;
	context.interaction = active(interaction_);
	for (const Member& member : members) {
		context.members.push_back(member.system);
		context.transforms.push_back(member.transform);
	}
	context.timeStep = first.timeStep();
	context.startTime = first.startTime();

	long from = first.currentStep();
	const bool resumable = std::all_of(members.begin(), members.end(), [&](const Member& member) {
		return member.system->lastContext_ == context && member.system->currentStep() == from;
	});
	if (!resumable || target < from) {
		for (Member& member : members) {
			member.system->reset();
		}
		from = 0;
	}

	const float dt = first.effectiveTimeStep();
	const float start = static_cast<float>(first.startTime());
	for (long step = from; step < target; ++step) {
		const float stepStart = start + static_cast<float>(step) * dt;
		for (Member& member : members) {
			member.system->beginStep(dt, stepStart);
		}
		applyInteraction(dt);
		for (Member& member : members) {
			member.system->integrate(dt);
		}
	}
	for (Member& member : members) {
		member.system->commit(target, context, std::max(0L, target - from));
	}
}

void ParticleField::applyInteraction(float dt)
{
	const std::optional<ParticleInteraction> config = active(interaction_);
	if (!config) {
		return;
	}
	const bool uniform = members.size() == 1;
	std::size_t total = 0;
	for (const Member& member : members) {
		total += member.system->count();
	}
	if (total <= 1) {
		return;
	}
	for (std::vector<float>* list : {&x_, &y_, &z_, &vx_, &vy_, &vz_, &mass_, &charge_, &fx_, &fy_, &fz_, &ax_, &ay_, &az_}) {
		list->assign(total, 0.0f);
	}

	std::size_t offset = 0;
	for (const Member& member : members) {
		const ParticleSystem& system = *member.system;
		const ParticleConfiguration& c = system.configuration();
		const float mass = c.mass > 0 ? c.mass : 1.0f;
		const Float4x4 rotation = linearPart(member.transform);
		for (std::size_t i = 0; i < system.count(); ++i) {
			Float3 p = system.positions_[i];
			Float3 v = system.velocities_[i];
			if (!uniform) {
				p = member.transform.transformPoint(p);
				v = rotation.transformPoint(v);
			}
			x_[offset + i] = p.x;
			y_[offset + i] = p.y;
			z_[offset + i] = p.z;
			vx_[offset + i] = v.x;
			vy_[offset + i] = v.y;
			vz_[offset + i] = v.z;
			mass_[offset + i] = mass;
			charge_[offset + i] = c.charge;
		}
		offset += system.count();
	}

	FmmParameters parameters;
	parameters.expansionOrder = config->expansionOrder();
	parameters.theta = config->theta();
	parameters.softening = static_cast<float>(config->softening);
	parameters.parallelFor = parallelFor;

	if (has(config->kind, InteractionKind::Gravity) && config->gravityStrength != 0) {
		fmmEvaluateField(workspace_, parameters, x_, y_, z_, mass_, fx_, fy_, fz_);
		const float g = static_cast<float>(config->gravityStrength);
		for (std::size_t i = 0; i < total; ++i) {
			ax_[i] += g * fx_[i];
			ay_[i] += g * fy_[i];
			az_[i] += g * fz_[i];
		}
	}
	if (has(config->kind, InteractionKind::Electric) && config->electricStrength != 0) {
		fmmEvaluateField(workspace_, parameters, x_, y_, z_, charge_, fx_, fy_, fz_);
		const float k = static_cast<float>(config->electricStrength);
		for (std::size_t i = 0; i < total; ++i) {
			const float coupling = -k * charge_[i] / mass_[i];
			ax_[i] += coupling * fx_[i];
			ay_[i] += coupling * fy_[i];
			az_[i] += coupling * fz_[i];
		}
	}
	if (has(config->kind, InteractionKind::Magnetic) && config->magneticStrength != 0) {
		fmmEvaluateBiotSavart(workspace_, parameters, x_, y_, z_, charge_, vx_, vy_, vz_, fx_, fy_, fz_);
		const float m = static_cast<float>(config->magneticStrength);
		for (std::size_t i = 0; i < total; ++i) {
			const float coupling = m * charge_[i] / mass_[i];
			const Float3 force = cross(Float3{vx_[i], vy_[i], vz_[i]}, Float3{fx_[i], fy_[i], fz_[i]}) * coupling;
			ax_[i] += force.x;
			ay_[i] += force.y;
			az_[i] += force.z;
		}
	}

	offset = 0;
	std::vector<Float3> deltas;
	for (Member& member : members) {
		ParticleSystem& system = *member.system;
		const Float4x4 inverse = linearPart(member.transform).inverse();
		deltas.assign(system.count(), Float3{});
		for (std::size_t i = 0; i < system.count(); ++i) {
			Float3 a{ax_[offset + i], ay_[offset + i], az_[offset + i]};
			if (!uniform) {
				a = inverse.transformPoint(a);
			}
			deltas[i] = a * dt;
		}
		system.applyVelocityDeltas(deltas);
		offset += system.count();
	}
}

OFXGRIP_NAMESPACE_END
