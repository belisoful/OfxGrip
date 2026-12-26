// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/ChannelSelect.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>
#include <ofxgrip/ofx/effect/KernelBackends.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <algorithm>

OFXGRIP_NAMESPACE_BEGIN

std::array<bool, 4> ChannelSelect::channels(const RenderSnapshot& snapshot) const
{
	std::array<bool, 4> on{true, true, true, true};
	if (hostSelects_) {
		return on;
	}
	for (std::size_t c = 0; c < on.size(); ++c) {
		on[c] = channels_[c].in(snapshot, options_.defaults[c]);
	}
	return on;
}

void ChannelSelect::describe(ContextDescriptor& context)
{
	registerKernelBackends();
	const std::vector<std::string> clips = context.clipNames();
	hasSource_ = std::find(clips.begin(), clips.end(), options_.source) != clips.end();
	// Q-NATRON-009: the host adds the same four switches and applies them.
	hostSelects_ = context.host().capabilities.natron.channelSelector;
	if (hostSelects_) {
		return;
	}
	constexpr std::array<std::pair<const char*, const char*>, 4> kNames{{{"processRed", "Red"}, {"processGreen", "Green"}, {"processBlue", "Blue"}, {"processAlpha", "Alpha"}}};
	for (std::size_t c = 0; c < kNames.size(); ++c) {
		channels_[c] = context.params().addBoolean(kNames[c].first).label(kNames[c].second).hint(std::string("Applies the effect to the ") + kNames[c].second + " channel").defaultValue(options_.defaults[c]).parent(options_.parent);
	}
}

bool ChannelSelect::rendersOn(GpuApi api) const
{
	return renderStageRunsOn(api);
}

void ChannelSelect::identity(ImageEffect&, const IsIdentityArgs&, const RenderSnapshot& snapshot, std::optional<Identical>& answer)
{
	if (hasSource_ && channels(snapshot) == std::array<bool, 4>{}) {
		answer = Identical{options_.source, std::nullopt};
	}
}

bool ChannelSelect::changesRender(ImageEffect&, const RenderSnapshot& snapshot)
{
	return channels(snapshot) != std::array<bool, 4>{true, true, true, true};
}

Error ChannelSelect::rendered(ImageEffect&, RenderFrame& frame)
{
	const std::array<bool, 4> on = channels(frame.snapshot);
	if (on == std::array<bool, 4>{true, true, true, true}) {
		return Error::none();
	}
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.original = stageImage(frame.hostInput(options_.source));
	for (std::size_t c = 0; c < on.size(); ++c) {
		stage.channels[c] = on[c] ? 1.0f : 0.0f;
	}
	return runRenderStage(frame, std::move(stage));
}

OFXGRIP_NAMESPACE_END
