// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  TransitionEffect.hpp
	@brief The base of an effect that leads from one clip to another.

	Introduced in OfxGrip 0.5.0. The effect runs in the Transition context. The host states how far
	the transition has run. The first frame at 0 is `SourceFrom` and the last at 1 is `SourceTo`, and
	the host shows them without a render. The default render is a dissolve.
*/
#pragma once

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class TransitionEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;
	Error render(RenderFrame& frame) final;

protected:
	/*! For a base class between this one and an effect. Each runs before the effect's own hook. */
	virtual void prepare(EffectDescriptor& effect) { (void)effect; }
	virtual void prepareContext(ContextDescriptor& context) { (void)context; }
	/*! Runs last, and narrows what the effect declared to what the machine can do. */
	virtual void conclude(EffectDescriptor& effect) { (void)effect; }
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	virtual void declare(ContextDescriptor& context) { (void)context; }
	/*! Renders one frame. `amount` is above 0 and below 1, unless a host renders an identity. Either
	    image may be unconnected, and then counts as transparent. */
	virtual Error blend(RenderFrame& frame, const InputImage& from, const InputImage& to, double amount);
};

OFXGRIP_NAMESPACE_END
