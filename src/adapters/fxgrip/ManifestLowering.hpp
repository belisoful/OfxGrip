// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ManifestLowering.hpp
	@brief Describes a manifest to the native layer: the effect, and the clips and parameters of a
	       context.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Events.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/adapters/fxgrip/Descriptor.hpp>
#include <ofxgrip/ofx/effect/EffectDescriptor.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What the parameters need beyond the manifest. */
struct ManifestSources {
	/*! `flattenedParameters` and `frameworkParameters`. */
	std::vector<ParameterSpec> parameters;
	/*! Where the presets that a presets control lists are. */
	std::filesystem::path bundlePath;
	std::filesystem::path userSupportDirectory;
	/*! The font families of the machine. */
	std::function<const std::vector<std::string>&()> systemFonts;
	/*! The bus of `ApiParameterAddPre` and `ApiParameterAdd`, or null for a description that is not
	    the host's. */
	EventBus* bus{nullptr};
};

/*! What was left out and why. */
struct ManifestReport {
	std::vector<std::string> omitted;
	std::vector<std::string> warnings;
};

void describeManifest(const EffectManifest& manifest, EffectDescriptor& effect);
void declareManifestClips(const EffectManifest& manifest, ContextDescriptor& context, ManifestReport& report);
Error declareManifestParameters(const EffectManifest& manifest, const ManifestSources& sources, ContextDescriptor& context, ManifestReport& report);

OFXGRIP_FXGRIP_NAMESPACE_END
