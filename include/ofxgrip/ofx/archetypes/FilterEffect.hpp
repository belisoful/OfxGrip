// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FilterEffect.hpp
	@brief The base of an effect with one input.

	Introduced in OfxGrip 0.5.0. The effect runs in the Filter and the General context, with `Source`
	in both. A frame without a source image is transparent, and `filter` does not run for it.

	@code
	class Invert final : public ofxgrip::FilterEffect {
	protected:
		void configure(ofxgrip::EffectDescriptor& effect) override { effect.label = "Invert"; }
		void declare(ofxgrip::ContextDescriptor& context) override { context.add<ofxgrip::MaskMix>(); }
		ofxgrip::Error filter(ofxgrip::RenderFrame& frame, const ofxgrip::InputImage& source) override;
	};
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

class FilterEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	Error render(RenderFrame& frame) final;

protected:
	/*! For a base class between this one and an effect. Each runs before the effect's own hook. */
	virtual void prepare(EffectDescriptor& effect) { (void)effect; }
	virtual void prepareContext(ContextDescriptor& context) { (void)context; }
	/*! Runs last, and narrows what the effect declared to what the machine can do. */
	virtual void conclude(EffectDescriptor& effect) { (void)effect; }
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	/*! Declares the parameters, the blocks, and further clips. */
	virtual void declare(ContextDescriptor& context) = 0;
	/*! Renders the output from a source that has an image. */
	virtual Error filter(RenderFrame& frame, const InputImage& source) = 0;
	/*! Renders through OpenGL, where the frame has no images. */
	virtual Error filterInOpenGL(RenderFrame& frame);
};

OFXGRIP_NAMESPACE_END
