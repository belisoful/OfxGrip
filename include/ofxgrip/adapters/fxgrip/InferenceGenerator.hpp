// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceGenerator.hpp
	@brief The generator base whose model produces each frame's image from no source.

	Introduced in OfxGrip 0.5.0. This is FxGrip's `FxGripMLImageGenerator` on OpenFX, the
	generator counterpart of `InferenceEffect`. The request carries `generatorInputs` (a prompt,
	conditioning data) and the inherited `inferenceParameters`. The per-frame cache and the disk
	tier apply unchanged. The signature includes the generator inputs, and the disk tier keys
	an output by the signature and the output's layout.

	A generator has no source to fall back to. While the backend is not ready, and when a run
	fails, the render calls `writePlaceholder`, whose default clears the window. A frame's
	output depends on its time only through the inputs and parameters, so a model that varies
	over time takes the time from one of them.

	A manifest for a generator declares `EffectKind::Generator`.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/InferenceEffect.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The generator. Introduced in OfxGrip 0.5.0. */
class InferenceGenerator : public InferenceEffect {
public:
	/*! The full pass: placeholder or cache or backend → destination. */
	Error render(RenderContext& context) override;

	/*! The named inputs of a frame's request. Default: none. Called once per render. */
	virtual std::map<std::string, InferenceItem> generatorInputs(const RenderSnapshot& snapshot) const;
	/*! Draws the frame while no output is available. Default: clears `window`. */
	virtual Error writePlaceholder(RenderContext& context, const RectI& window);

	/*! The inputs as signature text: values as text, images by a digest of their pixels. */
	static std::string inputsSignature(const std::map<std::string, InferenceItem>& inputs);
};

OFXGRIP_FXGRIP_NAMESPACE_END
