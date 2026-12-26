// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Registration.hpp
	@brief Registers a native effect with its bundle.

	Introduced in OfxGrip 0.5.0.

	@code
	static void registerEffects() { ofxgrip::registerEffect<Gain>({.identifier = "com.example.Gain", .major = 1, .minor = 2}); }
	OFXGRIP_BUNDLE(registerEffects)
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/PluginRegistry.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

using EffectMaker = std::function<std::unique_ptr<ImageEffect>()>;

/*! Who an effect is. A project saves the identifier and the major version. */
struct EffectRegistration {
	std::string identifier;  /*!< Reverse-DNS, for example `com.example.Gain`. */
	unsigned major{1};
	unsigned minor{0};
	/*! Older major versions the effect still opens. The host gets a plug-in record for each. */
	std::vector<unsigned> deprecatedMajors{};
	/*! Makes the objects that only describe the effect. Without it they are of the effect's class. */
	EffectMaker describer{};
	/*! Runs in the load action, after the host is probed. An `OfxGripException` fails the load. */
	std::function<void(const HostProfile& host, LogService& log)> onLoad{};
	/*! Runs in the unload action. */
	std::function<void()> onUnload{};
};

/*! One major version of an effect, with a registration and a maker of its own. Its
    `deprecatedMajors` is not read. */
struct EffectVersion {
	EffectRegistration registration;
	EffectMaker make;
};

/*! Registers versions that describe themselves differently under one identifier. Returns the index of
    the first, or -1 when the bundle is full or has the identifier already. */
int registerEffectVersions(std::vector<EffectVersion> versions);

/*! Returns the index of the current version's slot, or -1 when the bundle is full or has the
    identifier already. */
int registerEffect(EffectRegistration registration, EffectMaker make);

template <typename T>
int registerEffect(EffectRegistration registration)
{
	return registerEffect(std::move(registration), [] { return std::make_unique<T>(); });
}

OFXGRIP_NAMESPACE_END
