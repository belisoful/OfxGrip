// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ParticleInteraction.hpp>

#include <ofxgrip/core/Codec.hpp>

#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "OGPI";
constexpr std::uint32_t kVersion = 1;
constexpr std::uint8_t kAllKinds = 0x7;

}  // namespace

ParticleInteraction ParticleInteraction::gravity(double strength) noexcept
{
	ParticleInteraction out;
	out.enabled = true;
	out.kind = InteractionKind::Gravity;
	out.gravityStrength = strength;
	return out;
}

std::uint32_t ParticleInteraction::expansionOrder() const noexcept
{
	switch (accuracy) {
	case InteractionAccuracy::Draft:
		return 2;
	case InteractionAccuracy::Fine:
		return 6;
	default:
		return 4;
	}
}

float ParticleInteraction::theta() const noexcept
{
	switch (accuracy) {
	case InteractionAccuracy::Draft:
		return 0.7f;
	case InteractionAccuracy::Fine:
		return 0.4f;
	default:
		return 0.5f;
	}
}

Bytes ParticleInteraction::encode() const
{
	Bytes out;
	ByteWriter w(out);
	w.raw(kMagic);
	w.u32(kVersion);
	w.u8(enabled ? 1 : 0);
	w.u8(static_cast<std::uint8_t>(kind));
	w.f64(gravityStrength);
	w.f64(electricStrength);
	w.f64(magneticStrength);
	w.f64(softening);
	w.u8(static_cast<std::uint8_t>(accuracy));
	return out;
}

Error ParticleInteraction::decode(std::span<const std::uint8_t> bytes, ParticleInteraction& out)
{
	out = ParticleInteraction{};
	ByteReader r(bytes);
	std::uint32_t version = 0;
	if (!r.magic(kMagic) || !r.u32(version)) {
		return Error::make(ErrorCode::Codec, "The bytes are not particle-interaction settings");
	}
	if (version != kVersion) {
		return Error::make(ErrorCode::Codec, "The particle-interaction settings have a version this build does not read").with("version", std::to_string(version));
	}
	ParticleInteraction value;
	std::uint8_t enabled = 0;
	std::uint8_t kind = 0;
	std::uint8_t accuracy = 0;
	if (!r.u8(enabled) || !r.u8(kind) || !r.f64(value.gravityStrength) || !r.f64(value.electricStrength) || !r.f64(value.magneticStrength) || !r.f64(value.softening) || !r.u8(accuracy) || kind > kAllKinds || accuracy > static_cast<std::uint8_t>(InteractionAccuracy::Fine)) {
		return Error::make(ErrorCode::Codec, "The bytes are not particle-interaction settings");
	}
	value.enabled = enabled != 0;
	value.kind = static_cast<InteractionKind>(kind);
	value.accuracy = static_cast<InteractionAccuracy>(accuracy);
	out = value;
	return Error::none();
}

OFXGRIP_NAMESPACE_END
