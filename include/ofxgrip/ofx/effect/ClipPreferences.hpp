// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ClipPreferences.hpp
	@brief The answers to the clip-preferences action.

	`ClipPreferences` was introduced in OfxGrip 0.1.0. The header was introduced in 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>

#include <map>
#include <optional>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

/*! The answers to the clip-preferences action. Empty optionals leave the host default. */
struct ClipPreferences {
	std::map<std::string, Components> components;
	std::map<std::string, BitDepth> depths;
	std::map<std::string, double> pixelAspects;
	std::optional<double> frameRate;
	std::optional<Field> fieldOrder;
	std::optional<Premultiplication> premultiplication;
	bool continuousSamples{false};
	bool frameVarying{false};
};

/*! Writes the answers to the action's out-arguments. Introduced in OfxGrip 0.5.0. */
void writeClipPreferences(const ClipPreferences& preferences, const PropertySet& outArgs);

OFXGRIP_NAMESPACE_END
