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

#include <ofxgrip/core/HostProfile.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/PluginRegistry.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! Who an effect is. A project saves the identifier and the major version. */
struct EffectRegistration {
	std::string identifier;  /*!< Reverse-DNS, for example `com.example.Gain`. */
	unsigned major{1};
	unsigned minor{0};
	/*! Older major versions the effect still opens. The host gets a plug-in record for each. */
	std::vector<unsigned> deprecatedMajors{};
	/*! Runs in the load action, after the host is probed. */
	std::function<void(const HostProfile& host, LogService& log)> onLoad{};
	/*! Runs in the unload action. */
	std::function<void()> onUnload{};
};

using EffectMaker = std::function<std::unique_ptr<ImageEffect>()>;

/*! Returns the index of the current version's slot, or -1 when the bundle is full or has the
    identifier already. */
int registerEffect(EffectRegistration registration, EffectMaker make);

template <typename T>
int registerEffect(EffectRegistration registration)
{
	return registerEffect(std::move(registration), [] { return std::make_unique<T>(); });
}

OFXGRIP_NAMESPACE_END
