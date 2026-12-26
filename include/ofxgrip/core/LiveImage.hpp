// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  LiveImage.hpp
	@brief A strip of images fed from the render pass to the plug-in's window.

	Introduced in OfxGrip 0.5.0. This is FxGrip's live image parameter without the parameter: a host
	renders and shows the plug-in's window in one process, so a frame reaches the window in memory
	and never enters the project.

	- The effect holds a `LiveImageFeed` and publishes to it from a render, on any thread.
	- A `LiveImageView` shows the feed in a window. Publishing stores nothing while no view is in a
	  window, so a render without the window pays nothing for it.
	- A slot keeps its latest frame. Many publishes between two draws cause one draw.
	- A host that exports while the window is open renders through the same instance, so the strip
	  then shows the exported frames.
*/
#pragma once

#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/ViewContent.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! One published image. Introduced in OfxGrip 0.5.0. */
struct LiveFrame {
	/*! 8-bit premultiplied RGBA, no larger than the feed's snapshot size. */
	ImageBuffer pixels;
	/*! The size and layout of the image it was taken from. */
	ImageDesc source;
	/*! For example `1920 x 1080 rgba 32f`. */
	std::string description() const;
};

/*! The latest frame of each slot. Every function may run on any thread. Introduced in
    OfxGrip 0.5.0. */
class LiveImageFeed {
public:
	static constexpr int kDefaultSnapshotSize = 640;

	/*! `snapshotSize` limits a snapshot's longest side in pixels. 0 keeps the full size. */
	explicit LiveImageFeed(std::size_t slots, int snapshotSize = kDefaultSnapshotSize);
	LiveImageFeed(const LiveImageFeed&) = delete;
	LiveImageFeed& operator=(const LiveImageFeed&) = delete;

	std::size_t slotCount() const noexcept { return frames_.size(); }
	/*! Whether a view of the feed is in a window. */
	bool watched() const;
	/*! The source pixels each axis of a snapshot pixel averages: 2 when it is scaled down, or 1. */
	static int samplesPerAxis(const ImageDesc& image, const RectI& snapshot) noexcept;
	/*! Copies a CPU image into a slot, scaled down to the snapshot size. Returns whether it was
	    stored: not while the feed is unwatched, for a slot it lacks, or for an image without pixels.
	    @discussion Values outside 0 to 1 clamp, and no color conversion applies. An image without
	    alpha counts as opaque, and an Alpha image shows as gray. */
	bool publish(std::size_t slot, const ImageView& image);
	/*! Stores a snapshot made elsewhere, such as on a GPU. `snapshotBounds` tells its size. */
	bool store(std::size_t slot, std::shared_ptr<const LiveFrame> frame);
	/*! The bounds of a snapshot of an image, at 0, 0. */
	RectI snapshotBounds(const ImageDesc& image) const noexcept;
	/*! Empties a slot, or every slot. */
	void clear(std::size_t slot);
	void clear();
	/*! The latest frame of a slot, or null. */
	std::shared_ptr<const LiveFrame> frame(std::size_t slot) const;

private:
	friend class LiveImageView;
	void watch(const void* view, std::function<void()> changed);
	void unwatch(const void* view);
	void notify() const;

	struct Watcher {
		const void* view;
		std::function<void()> changed;
	};
	int snapshotSize_;
	mutable std::mutex mutex_;
	std::vector<std::shared_ptr<const LiveFrame>> frames_;
	std::vector<Watcher> watchers_;
};

/*! The look of a strip. Introduced in OfxGrip 0.5.0. */
struct LiveImageStyle {
	/*! A caption under each slot. A slot past the last label has none. */
	std::vector<std::string> labels;
	/*! Adds each frame's `description` to its caption. */
	bool showInfo{false};
	/*! Draws a checkerboard behind each frame. */
	bool checkerboard{true};
};

/*! The strip: one slot after another across the view, each frame fitted into its slot. Hold it in a
    `std::shared_ptr`, as `makeContentView` takes it. Introduced in OfxGrip 0.5.0. */
class LiveImageView final : public ViewContent, public std::enable_shared_from_this<LiveImageView> {
public:
	explicit LiveImageView(std::shared_ptr<LiveImageFeed> feed, LiveImageStyle style = {});
	~LiveImageView() override;

	const std::shared_ptr<LiveImageFeed>& feed() const noexcept { return feed_; }
	/*! The part of the view a slot's image can cover. */
	RectD slotBounds(std::size_t slot) const noexcept;
	std::string caption(std::size_t slot) const;

	void draw(DrawKit& kit) override;
	void movedToWindow(bool inWindow) override;

private:
	/*! Set from the first publish until the redraw it asks for. */
	struct Pending;

	std::shared_ptr<LiveImageFeed> feed_;
	LiveImageStyle style_;
	std::shared_ptr<Pending> pending_;
};

OFXGRIP_NAMESPACE_END
