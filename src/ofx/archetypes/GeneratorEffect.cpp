// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/GeneratorEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

void GeneratorEffect::describe(EffectDescriptor& effect)
{
	effect.contexts = {EffectKind::Generator, EffectKind::General};
	prepare(effect);
	configure(effect);
}

void GeneratorEffect::describeInContext(ContextDescriptor& context)
{
	extent_ = &context.add<GeneratorExtent>();
	declare(context);
}

OFXGRIP_NAMESPACE_END
