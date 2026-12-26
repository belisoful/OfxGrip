// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ManifestPlugin.hpp
	@brief One registered version of a manifest-based effect: its manifest, and what the host was told
	       about it.
*/
#pragma once

#include "ManifestLowering.hpp"

#include <ofxgrip/adapters/fxgrip/Effect.hpp>
#include <ofxgrip/ofx/effect/Registration.hpp>

#include <atomic>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

class ManifestPlugin : public std::enable_shared_from_this<ManifestPlugin> {
public:
	/*! `major` is 0 for the current version. A deprecated major carries no deprecation list. */
	ManifestPlugin(std::shared_ptr<EffectFactory> factory, unsigned major);

	/*! What the native layer registers. It keeps this object alive. */
	EffectVersion version();
	const EffectManifest& manifest() const noexcept { return manifest_; }
	EffectFactory& factory() const noexcept { return *factory_; }
	/*! `flattenedParameters` and `frameworkParameters` of the manifest. */
	std::vector<ParameterSpec> parameters() const;
	Identity newIdentity(const std::string& bundlePath);

	void describe(EffectDescriptor& effect);
	/*! Posts the describe events when the description is the host's. An instance gets the
	    declarations the host got: the presets and the fonts of the machine may have changed since. */
	void describeInContext(ContextDescriptor& context);

private:
	void load(const HostProfile& profile, LogService& log);
	void unload();
	const std::vector<std::string>& systemFonts();
	void log(const ManifestReport& report) const;

	std::shared_ptr<EffectFactory> factory_;
	EffectManifest manifest_;
	/*! The copy the host sees, when the bundle has a table for the user's language. */
	std::optional<EffectManifest> localized_;
	LogService* log_{nullptr};
	bool parametersAdded_{false};
	std::atomic<unsigned> instances_{0};
	std::mutex mutex_;
	std::optional<std::vector<std::string>> systemFonts_;
	std::map<EffectKind, std::deque<ParamDeclaration>> declared_;
};

OFXGRIP_FXGRIP_NAMESPACE_END
