// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostProfile.hpp
	@brief What the running OpenFX host offers, in AEGrip's terms.

	Introduced in OfxGrip 0.5.0. An effect asks `supports` and never compares the host (D-005). `native`
	gives OfxGrip's own profile, with the quirks.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/Namespace.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>

#include <cstdint>
#include <string_view>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! What a host offers. AEGrip's capabilities that name a part of Adobe's API have no counterpart. */
enum class Capability : std::uint8_t {
	MultiFrameRendering = 0,
	ParameterWrites,           /*!< The host keeps a value an effect writes. */
	OutputLargerThanLayer,     /*!< An effect can grow its output. */
	OtherTimes,                /*!< An effect can read a layer at another time. */
	Point3DParameter,
	ButtonParameter,
	CustomUI,                  /*!< An effect draws an overlay. */
	ParameterEnabledState,     /*!< The host shows a parameter as disabled. */
	UserInterface,             /*!< False in a render engine. */
};

/*! The name of a capability. */
std::string_view toString(Capability capability) noexcept;

/*! The running host. A view of OfxGrip's profile, which outlives it. */
class HostProfile {
public:
	explicit HostProfile(const ofxgrip::HostProfile& native) noexcept : native_(&native) {}

	bool supports(Capability capability) const noexcept;
	/*! OfxGrip's profile. Ask it `has(Quirk)`. */
	const ofxgrip::HostProfile& native() const noexcept { return *native_; }

private:
	const ofxgrip::HostProfile* native_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
