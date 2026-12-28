// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/FrameImages.hpp>

#include <ofxgrip/ofx/api/NukeExtensions.hpp>
#include <ofxgrip/ofx/api/ResolveExtensions.hpp>

#if defined(OFXGRIP_HAS_CUDA)
#include <ofxgrip/gpu/CudaHostWork.hpp>
#endif

#include "ofxImageEffect.h"

#include <algorithm>
#include <cmath>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {
const std::string kColour = nuke::kPlaneColour;
}

FrameImages::FrameImages(HostInstance& host, const RenderArgs& args, std::string plane)
: host_(host), args_(args), copyFirst_(host.profile().has(Quirk::FusionPageMetalNotInPlace) && host.resolvePage() == resolve::kPageFusion), plane_(std::move(plane))
{
}

/*! Fetches an image and holds it. Null where the host has none. */
OfxPropertySetHandle FrameImages::hostImage(OfxImageClipHandle clip, const std::string& plane, Time time, int view)
{
	const Suites& suites = host_.suites();
	OfxPropertySetHandle image = nullptr;
	OfxStatus status = kOfxStatFailed;
	const EffectLock::HostCall waiting(host_.effectLock());
	if (plane.empty() && view == args_.nukeView) {
		status = suites.imageEffect->clipGetImage(clip, time, nullptr, &image);
	} else if (const std::string& name = plane.empty() ? kColour : plane; suites.planesV2 != nullptr && suites.planesV2->clipGetImagePlane != nullptr) {
		status = suites.planesV2->clipGetImagePlane(clip, time, view, name.c_str(), nullptr, &image);
	} else if (view != args_.nukeView) {
		return nullptr;
	} else if (suites.planesV1 != nullptr && suites.planesV1->clipGetImagePlane != nullptr) {
		status = suites.planesV1->clipGetImagePlane(clip, time, name.c_str(), nullptr, &image);
	} else if (name == kColour) {
		status = suites.imageEffect->clipGetImage(clip, time, nullptr, &image);
	}
	if (status != kOfxStatOK || image == nullptr) {
		return nullptr;
	}
	// The holder releases what it has when it ends, so a temporary one must not have the image.
	HostImage& holder = held_.emplace_back(HostImage{&suites, nullptr});
	holder.handle = image;
	return image;
}

Error FrameImages::fetchOutput(RenderFrame& frame, const std::vector<BitDepth>& depths)
{
	const Suites& suites = host_.suites();
	OfxImageClipHandle clip = host_.clipHandle(kOfxImageEffectOutputClipName);
	if (clip == nullptr) {
		return Error::make(ErrorCode::BadHandle, "Render without an output clip");
	}
	OfxPropertySetHandle image = hostImage(clip, plane_, args_.time, args_.nukeView);
	if (image == nullptr) {
		return Error::make(ErrorCode::HostCall, "The host supplied no output image").with("plane", frame.plane);
	}
	if (host_.firstRenderOn(args_.gpu)) {
		host_.log().info("First render on " + std::string(args_.gpu == GpuApi::None ? "the CPU" : toString(args_.gpu)));
	}
	if (!readHostImage(PropertySet(suites.property, image), args_, copyFirst_, frame.output, frame.outputGpu)) {
		return Error::make(ErrorCode::HostCall, "The output image has no data pointer");
	}
	if (frame.outputIsGpu() && frame.output.desc.components == Components::XY) {
		return Error::make(ErrorCode::Unsupported, "A GPU render has no image of two channels").with("plane", frame.plane);
	}
	if (std::find(depths.begin(), depths.end(), frame.output.desc.depth) == depths.end()) {
		return Error::make(ErrorCode::Format, "The host delivered an unsupported bit depth: " + std::string(toString(frame.output.desc.depth)));
	}
	return Error::none();
}

bool FrameImages::fetch(const std::string& clip, const std::string& plane, Time time, int view, InputImage& image)
{
	const Suites& suites = host_.suites();
	OfxImageClipHandle handle = host_.clipHandle(clip);
	if (handle == nullptr || host_.clipProperties(clip).getInt(kOfxImageClipPropConnected, 1, 0) == 0) {
		return false;
	}
	OfxPropertySetHandle fetched = hostImage(handle, plane, time, view);
	return fetched != nullptr && readHostImage(PropertySet(suites.property, fetched), args_, copyFirst_, image.view, image.gpu);
}

Error FrameImages::finishHostWork() const
{
#if defined(OFXGRIP_HAS_CUDA)
	if (args_.gpu == GpuApi::Cuda) {
		return cuda::cudaFinishHostWork(args_.gpuQueue);
	}
#endif
	return Error::none();
}

bool FrameImages::fetchLater(const std::string& clip, const std::string& plane, Time time, int view, InputImage& image)
{
	if (!fetch(clip, plane, time, view, image)) {
		return false;
	}
	if (const Error e = finishHostWork()) {
		host_.log().error(e.describe());
		return false;
	}
	return true;
}

void FrameImages::fetchInputs(RenderFrame& frame, const std::vector<FrameInput>& inputs)
{
	const std::optional<Time> sourceTime = frame.snapshot.info().sourceTime;
	for (const FrameInput& input : inputs) {
		InputImage image;
		image.clip = input.clip;
		// A retimer's source is read at the frame the host names, not at the output time.
		image.time = sourceTime && input.clip == kOfxImageEffectSimpleSourceClipName ? std::floor(*sourceTime) : args_.time;
		image.connected = fetch(input.clip, plane_, image.time, args_.nukeView, image);
		frame.inputs.push_back(std::move(image));
	}
	frame.setFetcher([this, inputs](std::string_view clip, Time time, InputImage& image) {
		const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const FrameInput& i) { return i.clip == clip; });
		return input != inputs.end() && input->temporalAccess && fetchLater(input->clip, plane_, time, args_.nukeView, image);
	});
	frame.setPlaneFetcher([this, inputs](std::string_view clip, const PlaneRequest& request, InputImage& image) {
		const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const FrameInput& i) { return i.clip == clip; });
		return input != inputs.end() && fetchLater(input->clip, request.plane, request.time.value_or(args_.time), request.view.value_or(args_.nukeView), image);
	});
}

OFXGRIP_NAMESPACE_END
