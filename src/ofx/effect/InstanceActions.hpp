// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceActions.hpp
	@brief The actions of an instance, run through its effect and its components. The dispatchers
	       of the native and the manifest-based effects share it.
*/
#pragma once

#include "ParamAccess.hpp"

#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/Actions.hpp>
#include <ofxgrip/ofx/PropertySet.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <deque>
#include <memory>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class InstanceActions {
public:
	explicit InstanceActions(LogService& log) : log_(log) {}

	/*! What makes an object an instance on a `HostInstance` that another object owns. */
	struct Attachment {
		EffectKind context{EffectKind::Filter};
		std::deque<ClipDeclaration> clips;
		std::vector<std::unique_ptr<Component>> components;
		std::unique_ptr<ParamAccess> params;
		std::string bundlePath;
		bool colourManagement{false};
		bool temporalAccess{false};
		std::vector<BitDepth> depths;
	};
	static void attach(ImageEffect& effect, HostInstance& host, Attachment attachment);
	/*! The parameters of a live instance, as its features reach them. */
	static ParamAccess& paramAccess(ImageEffect& effect);

	/*! Has the components add to a snapshot. */
	static void addToSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder);

	/*! Runs the components and then the effect, and saves the state. The components that were
	    created are destroyed when a later step fails. */
	Error create(ImageEffect& effect);
	static void destroy(ImageEffect& effect) noexcept;
	/*! Any action of a live instance except a change of a parameter or a clip. */
	OfxStatus dispatch(Action action, ImageEffect& effect, const PropertySet& in, const PropertySet& out);
	/*! A change the caller has accepted. `change.renderScale` is the host's. */
	OfxStatus changed(ImageEffect& effect, InstanceChangedArgs change);
	OfxStatus sync(ImageEffect& effect);
	/*! Has the components write what they keep, and saves the state. */
	static Error flush(ImageEffect& effect);

	static OfxStatus statusOf(const Error& e) noexcept { return e.ok() || e.isCancellation() ? kOfxStatOK : errorToStatus(e); }
	/*! Logs a failed step and gives its status. */
	OfxStatus finish(const char* what, const Error& e);

private:
	OfxStatus regionOfDefinition(ImageEffect& effect, const PropertySet& in, const PropertySet& out);
	OfxStatus regionsOfInterest(ImageEffect& effect, const PropertySet& in, const PropertySet& out);
	OfxStatus framesNeeded(ImageEffect& effect, const PropertySet& in, const PropertySet& out);
	OfxStatus identity(ImageEffect& effect, const PropertySet& in, const PropertySet& out);
	OfxStatus render(ImageEffect& effect, const PropertySet& in);

	LogService& log_;
};

OFXGRIP_NAMESPACE_END
