// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  GeneratorEffect.hpp
	@brief The base of an effect that makes an image without an input.

	Introduced in OfxGrip 0.5.0. The effect runs in the Generator and the General context. The
	`GeneratorExtent` block gives the image its size, and its parameters come first.
*/
#pragma once

#include <ofxgrip/ofx/components/GeneratorExtent.hpp>
#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class GeneratorEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;

protected:
	/*! For a base class between this one and an effect. Each runs before the effect's own hook. */
	virtual void prepare(EffectDescriptor& effect) { (void)effect; }
	virtual void prepareContext(ContextDescriptor& context) { (void)context; }
	/*! Runs last, and narrows what the effect declared to what the machine can do. */
	virtual void conclude(EffectDescriptor& effect) { (void)effect; }
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	virtual void declare(ContextDescriptor& context) = 0;
	/*! Whether the user picks the size of the image. An effect that answers no gets no controls for it,
	    and its region of definition gives the size. */
	virtual bool userPicksExtent() const { return true; }
	/*! The size the user picks. Only an effect whose user picks one has it. */
	const GeneratorExtent& extent() const noexcept { return *extent_; }

private:
	GeneratorExtent* extent_{nullptr};
};

OFXGRIP_NAMESPACE_END
