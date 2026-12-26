// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/FrameImages.hpp>

#include <ofxgrip/ofx/api/ResolveExtensions.hpp>

#include "ofxImageEffect.h"

#include <algorithm>
#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

FrameImages::FrameImages(HostInstance& host, const RenderArgs& args)
: host_(host), args_(args), copyFirst_(host.profile().has(Quirk::FusionPageMetalNotInPlace) && host.resolvePage() == resolve::kPageFusion)
{
}

Error FrameImages::fetchOutput(RenderFrame& frame, const std::vector<BitDepth>& depths)
{
	const Suites& suites = host_.suites();
	OfxImageClipHandle clip = host_.clipHandle(kOfxImageEffectOutputClipName);
	if (clip == nullptr) {
		return Error::make(ErrorCode::BadHandle, "Render without an output clip");
	}
	HostImage& holder = held_.emplace_back(HostImage{&suites, nullptr});
	if (suites.imageEffect->clipGetImage(clip, args_.time, nullptr, &holder.handle) != kOfxStatOK || holder.handle == nullptr) {
		return Error::make(ErrorCode::HostCall, "The host supplied no output image");
	}
	if (host_.firstRenderOn(args_.gpu)) {
		host_.log().info("First render on " + std::string(args_.gpu == GpuApi::None ? "the CPU" : toString(args_.gpu)));
	}
	if (!readHostImage(PropertySet(suites.property, holder.handle), args_, copyFirst_, frame.output, frame.outputGpu)) {
		return Error::make(ErrorCode::HostCall, "The output image has no data pointer");
	}
	if (std::find(depths.begin(), depths.end(), frame.output.desc.depth) == depths.end()) {
		return Error::make(ErrorCode::Format, "The host delivered an unsupported bit depth: " + std::string(toString(frame.output.desc.depth)));
	}
	return Error::none();
}

bool FrameImages::fetch(const std::string& clip, Time time, InputImage& image)
{
	const Suites& suites = host_.suites();
	OfxImageClipHandle handle = host_.clipHandle(clip);
	if (handle == nullptr || host_.clipProperties(clip).getInt(kOfxImageClipPropConnected, 1, 0) == 0) {
		return false;
	}
	HostImage& holder = held_.emplace_back(HostImage{&suites, nullptr});
	if (suites.imageEffect->clipGetImage(handle, time, nullptr, &holder.handle) != kOfxStatOK || holder.handle == nullptr) {
		return false;
	}
	return readHostImage(PropertySet(suites.property, holder.handle), args_, copyFirst_, image.view, image.gpu);
}

void FrameImages::fetchInputs(RenderFrame& frame, const std::vector<FrameInput>& inputs)
{
	const std::optional<Time> sourceTime = frame.snapshot.info().sourceTime;
	for (const FrameInput& input : inputs) {
		InputImage image;
		image.clip = input.clip;
		// A retimer's source is read at the frame the host names, not at the output time.
		image.time = sourceTime && input.clip == kOfxImageEffectSimpleSourceClipName ? std::floor(*sourceTime) : args_.time;
		image.connected = fetch(input.clip, image.time, image);
		frame.inputs.push_back(std::move(image));
	}
	frame.setFetcher([this, inputs](std::string_view clip, Time time, InputImage& image) {
		const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const FrameInput& i) { return i.clip == clip; });
		return input != inputs.end() && input->temporalAccess && fetch(input->clip, time, image);
	});
}

OFXGRIP_NAMESPACE_END
