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

/*! The applications AEGrip tells apart. An OpenFX host is none of them. */
enum class HostApp : std::uint8_t {
	Unknown = 0,  /*!< Every OpenFX host. `HostProfile::native` names it. */
	AfterEffects,
	PremierePro,
};

/*! The name of a host application. `Unknown` gives "OpenFX". */
std::string_view toString(HostApp app) noexcept;

/*! What a host offers. AEGrip's capabilities that name a part of Adobe's API are left out: how the host
    calls the effect, and how it stores its frames. */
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
	CustomUIOnStandardParameters, /*!< An effect draws the control of any parameter, in a panel over the image. */
	CompositionScene,          /*!< An effect reads the camera and the lights. No OpenFX host has them. */
	SharedEffectData,          /*!< The instance and its renders share memory while the host runs. */
	ClipInfo,                  /*!< An effect reads the clip it is on. No OpenFX host describes it. */
};

/*! The name of a capability. */
std::string_view toString(Capability capability) noexcept;

/*! The running host. A view of OfxGrip's profile, which outlives it. */
class HostProfile {
public:
	explicit HostProfile(const ofxgrip::HostProfile& native) noexcept : native_(&native) {}

	/*! `HostApp::Unknown`. An effect asks what the host offers, and shows `native().hostLabel` to a user. */
	HostApp app() const noexcept { return HostApp::Unknown; }
	bool supports(Capability capability) const noexcept;
	/*! OfxGrip's profile. Ask it `has(Quirk)`. */
	const ofxgrip::HostProfile& native() const noexcept { return *native_; }

private:
	const ofxgrip::HostProfile* native_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
