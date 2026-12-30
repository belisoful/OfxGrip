// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectInstance.hpp
	@brief What the dispatcher attaches to an `ImageEffect` object that is an instance.
*/
#pragma once

#include "ParamAccess.hpp"

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

struct ImageEffect::Instance {
	HostInstance host;
	EffectKind context{EffectKind::Filter};
	std::deque<ClipDeclaration> clips;
	std::vector<std::string> clipNames;
	/*! Null until the host's parameter set is bound. */
	std::unique_ptr<ParamSet> params;
	/*! What the features read and write. Set with `params`. */
	std::unique_ptr<ParamAccess> access;
	std::vector<std::unique_ptr<Component>> components;
	std::string bundlePath;
	bool colourManagement{false};
	bool temporalAccess{false};
	bool frameVarying{false};
	bool multiPlanar{false};
	std::vector<BitDepth> depths;
	/*! The depth of a generated frame, for a host that would pick 8 bits (Q-RESOLVE-065). */
	std::optional<BitDepth> generatedDepth;

	Instance(const Suites& suites, const HostProfile& profile, const std::string& pluginId, LogService& log, OfxImageEffectHandle handle) : host(suites, profile, pluginId, log, handle) {}
};

OFXGRIP_NAMESPACE_END
