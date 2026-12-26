// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/GeneratorEffect.hpp>

#include <ofxgrip/ofx/effect/KernelBackends.hpp>

OFXGRIP_NAMESPACE_BEGIN

void GeneratorEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Generator, EffectKind::General};
	prepare(effect);
	configure(effect);
	conclude(effect);
}

void GeneratorEffect::describeInContext(ContextDescriptor& context)
{
	if (userPicksExtent()) {
		extent_ = &context.add<GeneratorExtent>();
	}
	prepareContext(context);
	declare(context);
}

OFXGRIP_NAMESPACE_END
