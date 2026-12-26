// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  OpenCLLiveImage.hpp
	@brief Publishes OpenCL frames to a live image feed.

	Introduced in OfxGrip 0.5.0. A kernel scales the frame on the host's queue, with the pixels
	`LiveImageFeed::publish` picks on the CPU, and the small result is read back. The call waits for
	the queue, so a render takes longer while a window shows its images.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/LiveImage.hpp>

#include <cstddef>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

/*! Publishes an OpenCL `cl_mem` frame into a slot of `feed`. Does nothing while the feed is
    unwatched. Call it after the commands that draw the frame are enqueued. Introduced in
    OfxGrip 0.5.0. */
Error openCLLiveImage(LiveImageFeed& feed, std::size_t slot, const GpuImage& image);

}  // namespace opencl

OFXGRIP_NAMESPACE_END
