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
	/*! Null when another object owns the host's side. */
	std::unique_ptr<HostInstance> ownedHost;
	HostInstance& host;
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
	std::vector<BitDepth> depths;

	Instance(const Suites& suites, const HostProfile& profile, const std::string& pluginId, LogService& log, OfxImageEffectHandle handle) : ownedHost(std::make_unique<HostInstance>(suites, profile, pluginId, log, handle)), host(*ownedHost) {}
	explicit Instance(HostInstance& shared) : host(shared) {}
};

OFXGRIP_NAMESPACE_END
