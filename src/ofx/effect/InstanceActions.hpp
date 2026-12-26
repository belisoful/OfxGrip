// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceActions.hpp
	@brief The actions of an instance, run through its effect and its components.
*/
#pragma once

#include "ParamAccess.hpp"

#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/PropertySet.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class InstanceActions {
public:
	explicit InstanceActions(LogService& log) : log_(log) {}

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
	/*! An action OpenFX does not have, for the components to answer. */
	OfxStatus hostAction(const char* name, ImageEffect& effect, const PropertySet& in, const PropertySet& out);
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
	/*! Renders one plane. An empty name leaves the image to the host. */
	OfxStatus renderPlane(ImageEffect& effect, const RenderSnapshot& snapshot, const RenderArgs& args, const std::string& plane);

	LogService& log_;
};

OFXGRIP_NAMESPACE_END
