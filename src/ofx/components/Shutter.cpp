// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/components/Shutter.hpp>

#include <ofxgrip/ofx/effect/ImageEffect.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_NAMESPACE_BEGIN

FrameRange Shutter::interval(const RenderSnapshot& snapshot, Time time) const
{
	const double length = std::max(0.0, shutter_.in(snapshot, options_.defaultShutter));
	if (length == 0) {
		return {time, time};
	}
	double opens = 0;
	switch (static_cast<Phase>(phase_.in(snapshot))) {
	case Phase::Start:
		break;
	case Phase::End:
		opens = -length;
		break;
	case Phase::Custom:
		opens = offset_.in(snapshot);
		break;
	case Phase::Centered:
	default:
		opens = -length / 2;
		break;
	}
	return {time + opens, time + opens + length};
}

std::vector<Time> Shutter::times(const RenderSnapshot& snapshot, Time time) const
{
	const FrameRange open = interval(snapshot, time);
	const int count = open.last > open.first ? std::clamp(samples_.in(snapshot, options_.defaultSamples), 1, options_.maximumSamples) : 1;
	std::vector<Time> out;
	for (int i = 0; i < count; ++i) {
		out.push_back(open.first + (open.last - open.first) * (i + 0.5) / count);
	}
	return out;
}

void Shutter::describe(ContextDescriptor& context)
{
	const std::vector<std::string> names = context.clipNames();
	for (const std::string& clip : options_.clips) {
		if (std::find(names.begin(), names.end(), clip) != names.end()) {
			context.clip(clip).temporalAccess();
			clips_.push_back(clip);
		}
	}
	ParamSetDescriptor& params = context.params();
	shutter_ = params.addDouble("shutter").label("Shutter").hint("How long the shutter is open, in frames").defaultValue(options_.defaultShutter).range(0, 100).displayRange(0, 2).increment(0.01).parent(options_.parent);
	phase_ = params.addChoice("shutterPhase").label("Shutter Phase").hint("Where the open time lies around the frame").option("Centered").option("Start").option("End").option("Custom").defaultIndex(0).parent(options_.parent);
	offset_ = params.addDouble("shutterOffset").label("Shutter Offset").hint("When the shutter opens, in frames from the frame's time").defaultValue(0).displayRange(-1, 1).increment(0.01).parent(options_.parent);
	samples_ = params.addInteger("shutterSamples").label("Shutter Samples").hint("The images averaged into one frame").defaultValue(options_.defaultSamples).range(1, options_.maximumSamples).displayRange(1, options_.maximumSamples).parent(options_.parent);
}

Error Shutter::showOffset(ImageEffect& effect) const
{
	return effect.params().setEnabled(offset_, effect.params().get(phase_) == static_cast<int>(Phase::Custom));
}

Error Shutter::created(ImageEffect& effect)
{
	return showOffset(effect);
}

Error Shutter::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	return !change.isClip && change.name == phase_.name ? showOffset(effect) : Error::none();
}

void Shutter::framesNeeded(ImageEffect&, Time time, const RenderSnapshot& snapshot, std::optional<ClipFrames>& answer)
{
	if (clips_.empty()) {
		return;
	}
	const FrameRange open = interval(snapshot, snapshot.info().sourceTime.value_or(time));
	if (!answer) {
		answer.emplace();
	}
	for (const std::string& clip : clips_) {
		(*answer)[clip].push_back({std::floor(open.first), std::ceil(open.last)});
	}
}

OFXGRIP_NAMESPACE_END
