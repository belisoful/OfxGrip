// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>

#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

OFXGRIP_NAMESPACE_BEGIN

void FilterEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Filter, EffectKind::General};
	prepare(effect);
	configure(effect);
	conclude(effect);
}

void FilterEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource);
	}
	prepareContext(context);
	declare(context);
}

Error FilterEffect::render(RenderFrame& frame)
{
	if (frame.args.openGLEnabled) {
		return filterInOpenGL(frame);
	}
	const InputImage* source = frame.input(kClipSource);
	return source != nullptr && source->connected ? filter(frame, *source) : clearOutput(frame);
}

Error FilterEffect::filterInOpenGL(RenderFrame&)
{
	return Error::make(ErrorCode::Unsupported, "The effect has no OpenGL render");
}

OFXGRIP_NAMESPACE_END
