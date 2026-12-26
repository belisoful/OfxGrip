// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CudaLiveImage.hpp
	@brief Publishes CUDA frames to a live image feed.

	Introduced in OfxGrip 0.5.0. The frame is copied to host memory once the host's stream has
	drained, and `LiveImageFeed::publish` scales it. The call waits for the copy, so a render takes
	longer while a window shows its images.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/LiveImage.hpp>
#include <ofxgrip/gpu/CudaDriver.hpp>

#include <cstddef>

OFXGRIP_NAMESPACE_BEGIN

namespace cuda {

/*! Publishes a frame in CUDA device memory into a slot of `feed`. Does nothing while the feed is
    unwatched. The host's CUDA context is current, as in a render. A null `driver` means the
    system's. Introduced in OfxGrip 0.5.0. */
Error cudaLiveImage(LiveImageFeed& feed, std::size_t slot, const GpuImage& image, const CudaDriver* driver = nullptr);

}  // namespace cuda

OFXGRIP_NAMESPACE_END
