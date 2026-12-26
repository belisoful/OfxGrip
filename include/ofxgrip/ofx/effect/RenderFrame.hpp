// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderFrame.hpp
	@brief What a render reads and writes: the snapshot, the arguments, and the images.

	Introduced in OfxGrip 0.5.0. `RenderContext` adds the services of a manifest-based effect.
*/
#pragma once

#include <ofxgrip/ofx/effect/RenderSnapshot.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/ofx/api/Actions.hpp>
#include <ofxgrip/ofx/api/NukeExtensions.hpp>
#include <ofxgrip/ofx/effect/InputImage.hpp>

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! Which image of a clip to fetch, on a host with Nuke's plane extension. */
struct PlaneRequest {
	/*! A plane's name (`NukeExtensions.hpp`), or a custom plane's (`natron::Plane`). */
	std::string plane{nuke::kPlaneColour};
	/*! Unset is the render time. */
	std::optional<Time> time{};
	/*! Unset is the rendered view. */
	std::optional<int> view{};
	bool operator==(const PlaneRequest&) const = default;
};

class RenderFrame {
public:
	RenderFrame(const RenderSnapshot& snapshotRef, const RenderArgs& argsRef, ThreadingService& threading, FeedbackService& feedback)
	: snapshot(snapshotRef), args(argsRef), threading_(threading), feedback_(feedback)
	{
	}
	RenderFrame(const RenderFrame&) = delete;
	RenderFrame& operator=(const RenderFrame&) = delete;

	const RenderSnapshot& snapshot;
	const RenderArgs& args;
	ImageView output;
	GpuImage outputGpu;
	std::vector<InputImage> inputs;
	/*! The plane the images hold. The color, except in an effect that renders planes. The framework
	    then renders one frame per plane. */
	std::string plane{nuke::kPlaneColour};

	bool outputIsGpu() const noexcept { return outputGpu.api != GpuApi::None; }
	/*! The input for a clip name, or null. */
	const InputImage* input(std::string_view clip) const noexcept;
	/*! The first input, or null for a generator. */
	const InputImage* source() const noexcept { return inputs.empty() ? nullptr : &inputs.front(); }
	/*! The host's image of a clip, also where a filter changed `input(clip)`. */
	const InputImage* hostInput(std::string_view clip) const noexcept;
	bool abortRequested() { return feedback_.abortRequested(); }
	ThreadingService& threading() const noexcept { return threading_; }
	/*! Runs `work` over horizontal bands of the render window on the threading service, polling
	    abort between bands. */
	Error forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount = 0);
	/*! The input for a clip at a frame.
	    @discussion At the time `input(clip)` holds, which is the render time outside a
	    retimer's `Source`, this is `input(clip)`. At another time the frame asks the host on the
	    first call and holds the image until the render returns. Null when the clip declares no
	    temporal access, the clip is unconnected, or the host has no image. Safe on the bands of
	    `forEachBand`. The effect names the frames it reads in its frames-needed hook. */
	const InputImage* inputAt(std::string_view clip, Time time);

	/*! One plane of a clip at a frame and a view, as the host has it. No filter changes it. Null when
	    the clip is unconnected or the host has no such image. Safe on the bands of `forEachBand`. The
	    effect names the planes and the frames it reads (`nuke::Planes`, `nuke::Views`). */
	const InputImage* inputPlane(std::string_view clip, const PlaneRequest& request);

	/*! Changes an input image before the effect reads it. The filter points the image at pixels of
	    its own and gives the frame their owner. The frame holds it until the render returns. */
	using InputFilter = std::function<Error(InputImage& image, std::shared_ptr<void>& owner)>;
	/*! Runs `filter` on a clip's image, and on each other frame of it `inputAt` fetches. A component
	    calls it from its `rendering` hook. An unconnected clip is left alone. Where the filter fails
	    on a fetched frame, `inputAt` returns null. */
	Error filterInput(std::string_view clip, InputFilter filter);

	/*! Fetches an input at another time. The dispatcher installs it. */
	using Fetcher = std::function<bool(std::string_view clip, Time time, InputImage& image)>;
	void setFetcher(Fetcher fetcher) { fetcher_ = std::move(fetcher); }
	using PlaneFetcher = std::function<bool(std::string_view clip, const PlaneRequest& request, InputImage& image)>;
	void setPlaneFetcher(PlaneFetcher fetcher) { planeFetcher_ = std::move(fetcher); }

protected:
	/*! Another view of a frame's images. The frame outlives it. */
	RenderFrame(const RenderFrame& frame, ThreadingService& threading, FeedbackService& feedback)
	: snapshot(frame.snapshot), args(frame.args), output(frame.output), outputGpu(frame.outputGpu), inputs(frame.inputs), plane(frame.plane), threading_(threading), feedback_(feedback), fetcher_(frame.fetcher_), planeFetcher_(frame.planeFetcher_), filters_(frame.filters_), unfiltered_(frame.unfiltered_)
	{
	}

private:
	ThreadingService& threading_;
	FeedbackService& feedback_;
	struct Filter {
		std::string clip;
		InputFilter run;
	};
	Fetcher fetcher_;
	PlaneFetcher planeFetcher_;
	std::vector<Filter> filters_;
	std::deque<InputImage> unfiltered_;
	std::vector<std::shared_ptr<void>> owners_;
	std::mutex fetchMutex_;
	std::deque<InputImage> fetched_;
	std::deque<std::pair<PlaneRequest, InputImage>> planes_;
};

OFXGRIP_NAMESPACE_END
