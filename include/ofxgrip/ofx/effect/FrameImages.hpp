// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameImages.hpp
	@brief Fetches the images of one render from the host and holds them until the render ends.

	Introduced in OfxGrip 0.5.0.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/ofx/effect/HostInstance.hpp>
#include <ofxgrip/ofx/effect/InputImage.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <deque>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! An input clip a render reads. */
struct FrameInput {
	std::string clip;
	bool temporalAccess{false};
};

/*! Declare it before the `RenderFrame` it fills, so the images outlive every view of them. */
class FrameImages {
public:
	/*! `plane` is the plane the frame holds. Empty has the host choose it, which every host can. */
	FrameImages(HostInstance& host, const RenderArgs& args, std::string plane = {});

	/*! Fetches the output image. Fails on an image without data, and on a depth `depths` does not
	    list, because a host may ignore the clip preferences (Q-OFX-ANY-003). */
	Error fetchOutput(RenderFrame& frame, const std::vector<BitDepth>& depths);
	/*! Fetches every input, and installs the fetcher for the frames a clip with temporal access
	    reads at other times. A connected clip without an image counts as unconnected
	    (Q-RESOLVE-002). */
	void fetchInputs(RenderFrame& frame, const std::vector<FrameInput>& inputs);
	/*! Waits for the host's own GPU work on the fetched images, where the host gives no order for
	    it (Q-RESOLVE-058). Call it after the fetches above. An image fetched later waits by itself. */
	Error finishHostWork() const;

private:
	bool fetch(const std::string& clip, const std::string& plane, Time time, int view, InputImage& image);
	bool fetchLater(const std::string& clip, const std::string& plane, Time time, int view, InputImage& image);
	OfxPropertySetHandle hostImage(OfxImageClipHandle clip, const std::string& plane, Time time, int view);
	HostInstance& host_;
	const RenderArgs& args_;
	bool copyFirst_;
	std::string plane_;
	std::deque<HostImage> held_;
};

OFXGRIP_NAMESPACE_END
