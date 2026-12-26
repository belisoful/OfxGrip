// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/TransitionEffect.hpp>

#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

namespace {

double amountOf(const RenderSnapshot& snapshot)
{
	return std::clamp(snapshot.info().transition.value_or(0.0), 0.0, 1.0);
}

}  // namespace

void TransitionEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Transition};
	prepare(effect);
	configure(effect);
	conclude(effect);
}

void TransitionEffect::describeInContext(ContextDescriptor& context)
{
	prepareContext(context);
	declare(context);
}

std::optional<Identical> TransitionEffect::identity(const IsIdentityArgs&, const RenderSnapshot& snapshot)
{
	const double amount = amountOf(snapshot);
	if (amount <= 0) {
		return Identical{kClipSourceFrom, std::nullopt};
	}
	return amount >= 1 ? std::optional<Identical>(Identical{kClipSourceTo, std::nullopt}) : std::nullopt;
}

Error TransitionEffect::render(RenderFrame& frame)
{
	static const InputImage none;
	const InputImage* from = frame.input(kClipSourceFrom);
	const InputImage* to = frame.input(kClipSourceTo);
	return blend(frame, from != nullptr ? *from : none, to != nullptr ? *to : none, amountOf(frame.snapshot));
}

Error TransitionEffect::blend(RenderFrame& frame, const InputImage& from, const InputImage& to, double amount)
{
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.original = stageImage(&from);
	stage.image = stageImage(&to);
	stage.mix = static_cast<float>(amount);
	stage.destination = stageOutput(frame);
	stage.window = frame.args.renderWindow;
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
