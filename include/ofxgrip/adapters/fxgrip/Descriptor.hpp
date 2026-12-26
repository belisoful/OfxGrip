// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Descriptor.hpp
	@brief How a manifest's parameters look to an OpenFX host, and the parameters the framework
	       adds to them.

	Introduced in OfxGrip 0.1.0. The type table follows `Research/Comparison.md` §5.4.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>
#include <ofxgrip/core/InstanceChannel.hpp>
#include <ofxgrip/adapters/fxgrip/Manifest.hpp>
#include <ofxgrip/ofx/api/Names.hpp>

#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The OpenFX parameter type a manifest type lowers to, or null when it has no form. */
const char* ofxParameterTypeFor(ParameterType type, const HostProfile& profile) noexcept;

/*! The name of the hidden string parameter that keeps a font menu's family name.
    @discussion A host without string-valued choices stores the menu as an index into this
    machine's font list. The adapter declares this string beside the menu and keeps the family
    name in it, so an instance created where the list differs finds its family again. Introduced
    in OfxGrip 0.5.0. */
std::string fontFamilyParameterName(std::string_view key);

/*! The hidden framework parameters appended to a manifest: the instance state string, the
    About and Debug menus when the manifest asks for them (`about`, `debugMenu`), the licensing
    toggle and menu when the manifest declares a licensing provider, and the channel integer when
    the manifest property `channel` is true. */
std::vector<ParameterSpec> frameworkParameters(const EffectManifest& manifest = {}, bool debugAllowed = true);

/*! The Color Space menu of an effect whose manifest declares `colorManagement`: `Automatic`,
    then `colorSpaceChoices()` in order. `Automatic` follows the host's colourspace name. Any
    other choice names the colourspace itself, for a host that reports none (Q-RESOLVE-028).
    Introduced in OfxGrip 0.5.0. */
inline constexpr const char* kColorSpaceParameterKey = "ofxgrip_colorspace";
inline constexpr ParameterId kParameterIdColorSpace = 9992;
inline constexpr const char* kAboutMenuParameterKey = "ofxgrip_about";
inline constexpr ParameterId kParameterIdAboutMenu = 9993;
inline constexpr const char* kDebugMenuParameterKey = "ofxgrip_debug";
inline constexpr ParameterId kParameterIdDebugMenu = 9994;

/*! The OpenFX names and IDs of the licensing parameters. Introduced in OfxGrip 0.4.0. */
inline constexpr const char* kLicenseStatusParameterKey = "ofxgrip_licensed";
inline constexpr ParameterId kParameterIdLicenseStatus = 9996;
inline constexpr const char* kLicensingMenuParameterKey = "ofxgrip_licensing";
inline constexpr ParameterId kParameterIdLicensingMenu = 9997;

/*! The hidden integer a companion changes to wake an instance, so the instance channel's relay
    applies the waiting presets (`ChannelRelay.hpp`). Declared when the manifest property
    `channel` is true. Introduced in OfxGrip 0.5.0. */
inline constexpr const char* kChannelParameterKey = kChannelNudgeParameterKey;
inline constexpr ParameterId kParameterIdChannel = 9991;

OFXGRIP_FXGRIP_NAMESPACE_END
