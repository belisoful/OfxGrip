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
	/*! For a base class between this one and an effect. It runs before `configure`. */
	virtual void prepare(EffectDescriptor& effect) { (void)effect; }
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	virtual void declare(ContextDescriptor& context) = 0;
	/*! The size of the image. */
	const GeneratorExtent& extent() const noexcept { return *extent_; }

private:
	GeneratorExtent* extent_{nullptr};
};

OFXGRIP_NAMESPACE_END
