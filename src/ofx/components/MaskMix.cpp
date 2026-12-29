// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/MaskMix.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

double MaskMix::mix(const RenderSnapshot& snapshot) const
{
	return mix_ ? std::clamp(mix_.in(snapshot, 1), 0.0, 1.0) : 1.0;
}

bool MaskMix::inverted(const RenderSnapshot& snapshot) const
{
	return invert_ && invert_.in(snapshot);
}

/*! Whether a frame of the effect can be masked. The image of the frame decides. */
bool MaskMix::mayMask(const ImageEffect& effect, const RenderSnapshot& snapshot) const
{
	return options_.mask && (!apply_ || apply_.in(snapshot, true)) && effect.clip(options_.clip).connected();
}

MaskMix::Mask MaskMix::mask(ImageEffect& effect, const RenderFrame& frame) const
{
	if (!mayMask(effect, frame.snapshot)) {
		return {};
	}
	const InputImage* image = frame.hostInput(options_.clip);
	if (image != nullptr && image->connected) {
		return {true, image};
	}
	return {!alwaysConnected_, nullptr};
}

void MaskMix::describe(ContextDescriptor& context)
{
	registerKernelBackends();
	const std::vector<std::string> clips = context.clipNames();
	hasSource_ = std::find(clips.begin(), clips.end(), options_.source) != clips.end();
	ParamSetDescriptor& params = context.params();
	if (options_.mask) {
		context.addClip(options_.clip).components({Components::Alpha}).optional().mask();
		alwaysConnected_ = context.host().has(Quirk::MaskAlwaysConnected);
		if (alwaysConnected_) {
			apply_ = params.addBoolean("maskApply").label("Apply Mask").hint("Limits the effect to the mask").defaultValue(true).parent(options_.parent);
		}
		invert_ = params.addBoolean("maskInvert").label("Invert Mask").hint("Applies the effect outside the mask").defaultValue(false).parent(options_.parent);
	}
	if (options_.mix) {
		mix_ = params.addDouble("mix").label(options_.mixLabel).hint("Blends the source, at 0, with the effect, at 1").defaultValue(std::clamp(options_.mixDefault, 0.0, 1.0)).range(0, 1).displayRange(0, 1).increment(0.01).parent(options_.parent);
	}
}

bool MaskMix::rendersOn(GpuApi api) const
{
	return renderStageRunsOn(api);
}

void MaskMix::regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<RectD>& answer)
{
	if (!answer || !hasSource_ || (mix(snapshot) >= 1 && !mayMask(effect, snapshot))) {
		return;
	}
	if (const std::optional<RectD> source = effect.clip(options_.source).regionOfDefinition(snapshot.info().sourceTime.value_or(args.time))) {
		answer = answer->unite(*source);
	}
}

void MaskMix::regionsOfInterest(ImageEffect&, const RegionArgs& args, const RenderSnapshot&, std::optional<ClipRegions>& answer)
{
	if (!answer) {
		return;
	}
	if (const auto source = answer->find(options_.source); source != answer->end()) {
		source->second = source->second.unite(args.regionOfInterest);
	}
	if (options_.mask) {
		(*answer)[options_.clip] = args.regionOfInterest;
	}
}

void MaskMix::identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer)
{
	const double amount = mix(snapshot);
	if (amount <= 0 && hasSource_) {
		answer = Identical{options_.source, std::nullopt};
		return;
	}
	if (!answer || (amount >= 1 && !mayMask(effect, snapshot))) {
		return;
	}
	const bool sameClip = answer->clip == options_.source || (answer->clip.empty() && options_.source == kClipSource);
	const bool sameTime = !answer->time || *answer->time == snapshot.info().sourceTime.value_or(args.time);
	if (!sameClip || !sameTime) {
		answer.reset();
	}
}

bool MaskMix::changesRender(ImageEffect& effect, const RenderSnapshot& snapshot)
{
	return mix(snapshot) < 1 || mayMask(effect, snapshot);
}

Error MaskMix::rendered(ImageEffect& effect, RenderFrame& frame)
{
	const Mask used = mask(effect, frame);
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.mix = static_cast<float>(mix(frame.snapshot));
	if (!used.applies && stage.mix >= 1.0f) {
		return Error::none();
	}
	stage.original = stageImage(frame.hostInput(options_.source));
	stage.masked = used.applies;
	stage.mask = stageImage(used.image);
	stage.invertMask = inverted(frame.snapshot);
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
