// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/InteractionField.hpp>

#include <algorithm>
#include <optional>

OFXGRIP_NAMESPACE_BEGIN

namespace {

bool isActive(const ParticleInteraction& interaction) noexcept
{
	return interaction.enabled && interaction.kind != InteractionKind::None;
}

FmmParameters parametersFor(const ParticleInteraction& interaction)
{
	FmmParameters parameters;
	parameters.expansionOrder = interaction.expansionOrder();
	parameters.theta = interaction.theta();
	parameters.softening = static_cast<float>(interaction.softening);
	return parameters;
}

float receiverMass(float mass) noexcept
{
	return mass > 0 ? mass : 1.0f;
}

}  // namespace

void ParticleInteractionStep::apply(const ParticleInteraction& interaction, float mass, float charge, float dt,
                                    std::span<const Float3> positions, std::span<Float3> velocities)
{
	const std::size_t n = positions.size();
	if (!isActive(interaction) || n < 2 || velocities.size() != n) {
		return;
	}
	for (std::vector<float>* list : {&x_, &y_, &z_, &vx_, &vy_, &vz_, &strength_, &fx_, &fy_, &fz_}) {
		list->resize(n);
	}
	for (std::size_t i = 0; i < n; ++i) {
		x_[i] = positions[i].x;
		y_[i] = positions[i].y;
		z_[i] = positions[i].z;
		vx_[i] = velocities[i].x;
		vy_[i] = velocities[i].y;
		vz_[i] = velocities[i].z;
	}
	const FmmParameters parameters = parametersFor(interaction);
	const double m = receiverMass(mass);
	const double q = charge;

	// Mass and charge are the system's constants, so gravity and electric share one field over unit
	// strength: the coefficient is G·m − k·q²/m.
	double coefficient = 0;
	if (has(interaction.kind, InteractionKind::Gravity)) {
		coefficient += interaction.gravityStrength * m;
	}
	if (has(interaction.kind, InteractionKind::Electric)) {
		coefficient -= interaction.electricStrength * q * q / m;
	}
	if (coefficient != 0) {
		std::fill(strength_.begin(), strength_.end(), 1.0f);
		fmmEvaluateField(workspace_, parameters, x_, y_, z_, strength_, fx_, fy_, fz_);
		const float c = static_cast<float>(coefficient) * dt;
		for (std::size_t i = 0; i < n; ++i) {
			velocities[i] += Float3{fx_[i], fy_[i], fz_[i]} * c;
		}
	}
	if (has(interaction.kind, InteractionKind::Magnetic) && q != 0 && interaction.magneticStrength != 0) {
		std::fill(strength_.begin(), strength_.end(), charge);
		fmmEvaluateBiotSavart(workspace_, parameters, x_, y_, z_, strength_, vx_, vy_, vz_, fx_, fy_, fz_);
		const float c = static_cast<float>(interaction.magneticStrength * q / m) * dt;
		for (std::size_t i = 0; i < n; ++i) {
			const Float3 velocity{vx_[i], vy_[i], vz_[i]};
			velocities[i] += cross(velocity, Float3{fx_[i], fy_[i], fz_[i]}) * c;
		}
	}
}

// Where each force's channel sits in the built field, or -1 when that force is inactive. Magnetic
// takes three consecutive channels, the velocity-weighted charge per axis.
struct InteractionField::Built {
	std::optional<FmmField> field;
	int gravity{-1};
	int electric{-1};
	int magnetic{-1};
};

InteractionField::InteractionField(ParticleInteraction interaction) : interaction_(std::move(interaction)) {}

InteractionField::Slot& InteractionField::slotFor(const void* key)
{
	for (Slot& slot : slots_) {
		if (slot.key == key) {
			return slot;
		}
	}
	slots_.push_back(Slot{key, {}, {}, 1, 0});
	return slots_.back();
}

void InteractionField::addSource(const void* key)
{
	const std::lock_guard lock(mutex_);
	slotFor(key);
}

void InteractionField::setSources(const void* key, std::span<const Float3> positions,
                                  std::span<const Float3> velocities, float mass, float charge)
{
	const std::lock_guard lock(mutex_);
	Slot& slot = slotFor(key);
	slot.positions.assign(positions.begin(), positions.end());
	if (velocities.size() == positions.size()) {
		slot.velocities.assign(velocities.begin(), velocities.end());
	} else {
		slot.velocities.assign(positions.size(), Float3{});
	}
	slot.mass = receiverMass(mass);
	slot.charge = charge;
	stale_ = true;
}

void InteractionField::removeSource(const void* key)
{
	const std::lock_guard lock(mutex_);
	const auto found = std::find_if(slots_.begin(), slots_.end(), [key](const Slot& slot) { return slot.key == key; });
	if (found != slots_.end()) {
		slots_.erase(found);
		stale_ = true;
	}
}

std::size_t InteractionField::sourceCount() const
{
	const std::lock_guard lock(mutex_);
	return slots_.size();
}

std::shared_ptr<const InteractionField::Built> InteractionField::current() const
{
	const std::lock_guard lock(mutex_);
	if (!stale_) {
		return built_;
	}
	stale_ = false;
	built_.reset();
	if (!isActive(interaction_)) {
		return built_;
	}
	std::size_t total = 0;
	bool hasCharge = false;
	for (const Slot& slot : slots_) {
		total += slot.positions.size();
		hasCharge = hasCharge || slot.charge != 0;
	}
	auto built = std::make_shared<Built>();
	int channels = 0;
	if (has(interaction_.kind, InteractionKind::Gravity)) {
		built->gravity = channels++;
	}
	if (has(interaction_.kind, InteractionKind::Electric) && hasCharge) {
		built->electric = channels++;
	}
	if (has(interaction_.kind, InteractionKind::Magnetic) && hasCharge) {
		built->magnetic = channels;
		channels += 3;
	}
	if (total == 0 || channels == 0) {
		return built_;
	}

	std::vector<float> x, y, z;
	std::vector<std::vector<float>> strengths(static_cast<std::size_t>(channels));
	for (std::vector<float>* list : {&x, &y, &z}) {
		list->reserve(total);
	}
	for (std::vector<float>& channel : strengths) {
		channel.reserve(total);
	}
	const auto channel = [&strengths](int index) -> std::vector<float>& { return strengths[static_cast<std::size_t>(index)]; };
	for (const Slot& slot : slots_) {
		for (std::size_t i = 0; i < slot.positions.size(); ++i) {
			x.push_back(slot.positions[i].x);
			y.push_back(slot.positions[i].y);
			z.push_back(slot.positions[i].z);
			if (built->gravity >= 0) {
				channel(built->gravity).push_back(slot.mass);
			}
			if (built->electric >= 0) {
				channel(built->electric).push_back(slot.charge);
			}
			if (built->magnetic >= 0) {
				channel(built->magnetic).push_back(slot.charge * slot.velocities[i].x);
				channel(built->magnetic + 1).push_back(slot.charge * slot.velocities[i].y);
				channel(built->magnetic + 2).push_back(slot.charge * slot.velocities[i].z);
			}
		}
	}
	std::vector<std::span<const float>> spans(strengths.begin(), strengths.end());
	built->field = FmmField::buildChannels(workspace_, parametersFor(interaction_), x, y, z, spans);
	if (built->field) {
		built_ = std::move(built);
	}
	return built_;
}

Float3 InteractionField::accelerationAt(Float3 position, Float3 velocity, float mass, float charge) const
{
	const std::shared_ptr<const Built> built = current();
	if (!built) {
		return {};
	}
	Float3 e[5];
	built->field->evaluateChannelsAt(position, e);
	const float m = receiverMass(mass);
	Float3 acceleration;
	if (built->gravity >= 0) {
		acceleration += e[built->gravity] * static_cast<float>(interaction_.gravityStrength);
	}
	if (built->electric >= 0 && charge != 0) {
		acceleration += e[built->electric] * (-static_cast<float>(interaction_.electricStrength) * charge / m);
	}
	if (built->magnetic >= 0 && charge != 0) {
		const Float3* f = e + built->magnetic;
		// The three channels are the fields of the velocity components' potentials; B is their curl.
		const Float3 b{f[2].y - f[1].z, f[0].z - f[2].x, f[1].x - f[0].y};
		acceleration += cross(velocity, b) * (static_cast<float>(interaction_.magneticStrength) * charge / m);
	}
	return acceleration;
}

OFXGRIP_NAMESPACE_END
