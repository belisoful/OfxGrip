// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderLiveImage.hpp
	@brief Publishes a render's frames to a live image feed, whatever memory they are in.

	Introduced in OfxGrip 0.5.0. An effect holds one publisher per instance and calls it from its
	render:

	    publisher.publish(0, *frame.source());
	    // ... render ...
	    publisher.publishOutput(1, frame);

	Nothing is copied while no window shows the feed. A Metal frame is copied without a wait. An
	OpenCL or a CUDA frame makes the render wait for the copy. A host also renders thumbnails and proxies,
	and each replaces the last frame. An effect that shows only full frames checks `renderScale` first. A live image never fails a render, so a
	frame that cannot be published only answers false.
*/
#pragma once

#include <ofxgrip/core/LiveImage.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <cstddef>
#include <memory>

OFXGRIP_NAMESPACE_BEGIN

/*! The publisher. Any render thread may call it. Destroy it with the instance: it waits for the
    copies under way. Introduced in OfxGrip 0.5.0. */
class LiveImagePublisher {
public:
	explicit LiveImagePublisher(std::shared_ptr<LiveImageFeed> feed);
	~LiveImagePublisher();
	LiveImagePublisher(const LiveImagePublisher&) = delete;
	LiveImagePublisher& operator=(const LiveImagePublisher&) = delete;

	const std::shared_ptr<LiveImageFeed>& feed() const noexcept { return feed_; }
	bool publish(std::size_t slot, const ImageView& image);
	/*! After the commands that draw the frame are on the host's queue. */
	bool publish(std::size_t slot, const GpuImage& image);
	bool publish(std::size_t slot, const InputImage& input);
	/*! The render's output, once the effect has drawn it. A render of part of a frame is not
	    published, because each tile would replace the last. A planar render
	    (`RenderArgs::resolvePlanar`) is not published either: a feed takes interleaved pixels. */
	bool publishOutput(std::size_t slot, const RenderFrame& frame);

private:
	struct Impl;
	std::shared_ptr<LiveImageFeed> feed_;
	std::unique_ptr<Impl> impl_;
};

OFXGRIP_NAMESPACE_END
