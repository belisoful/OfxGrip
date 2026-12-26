// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ExtensionProperty.hpp
	@brief A descriptor property that one host adds to OpenFX.

	Introduced in OfxGrip 0.5.0. The modules under `ext/` make them. A host without the property keeps
	its descriptor as it is.
*/
#pragma once

#include <ofxgrip/core/Types.hpp>
#include <ofxgrip/ofx/host/HostProfile.hpp>

#include <string>
#include <variant>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

struct ExtensionProperty {
	std::string name;
	std::variant<int, std::string, std::vector<std::string>> value;
	/*! Tells whether to write it to a host. Null writes it to every host. */
	bool (*when)(const HostProfile& host){nullptr};
	bool operator==(const ExtensionProperty&) const = default;
};

OFXGRIP_NAMESPACE_END
