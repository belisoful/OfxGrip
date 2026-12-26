// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/RetimerEffect.hpp>

#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! A source time as a frame and the fraction after it. A time a rounding error off a frame is on it. */
struct Between {
	explicit Between(Time time) : frame(std::floor(time)), amount(time - frame)
	{
		constexpr double kOnFrame = 1e-6;
		if (amount > 1 - kOnFrame) {
			frame += 1;
			amount = 0;
		} else if (amount < kOnFrame) {
			amount = 0;
		}
	}
	Time frame;
	double amount;
};

}  // namespace

void RetimerEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Retimer};
	effect.temporalAccess = true;
	configure(effect);
}

void RetimerEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource);
	}
	context.clip(kClipSource).temporalAccess();
	declare(context);
}

Time RetimerEffect::sourceTime(const RenderSnapshot& snapshot) const
{
	return snapshot.info().sourceTime.value_or(snapshot.info().time);
}

std::optional<ClipFrames> RetimerEffect::framesNeeded(Time, const RenderSnapshot& snapshot)
{
	const Between at(sourceTime(snapshot));
	return ClipFrames{{kClipSource, {{at.frame, at.amount > 0 ? at.frame + 1 : at.frame}}}};
}

std::optional<Identical> RetimerEffect::identity(const IsIdentityArgs&, const RenderSnapshot& snapshot)
{
	const Between at(sourceTime(snapshot));
	return at.amount == 0 ? std::optional<Identical>(Identical{kClipSource, at.frame}) : std::nullopt;
}

Error RetimerEffect::render(RenderFrame& frame)
{
	const Between at(sourceTime(frame.snapshot));
	const InputImage* before = frame.inputAt(kClipSource, at.frame);
	const InputImage* after = at.amount > 0 ? frame.inputAt(kClipSource, at.frame + 1) : before;
	before = before != nullptr ? before : after;
	after = after != nullptr ? after : before;
	if (before == nullptr) {
		return clearOutput(frame);
	}
	return blend(frame, *before, *after, at.amount);
}

Error RetimerEffect::blend(RenderFrame& frame, const InputImage& before, const InputImage& after, double amount)
{
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.original = stageImage(&before);
	stage.image = stageImage(&after);
	stage.mix = static_cast<float>(amount);
	stage.destination = stageOutput(frame);
	stage.window = frame.args.renderWindow;
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
