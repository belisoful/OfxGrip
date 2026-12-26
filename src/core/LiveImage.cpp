// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/LiveImage.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

// In points.
constexpr double kInset = 6;
constexpr double kSlotGap = 6;
constexpr double kCaptionHeight = 16;
constexpr double kCheckerSize = 8;

/*! One component as a float in [0, 1]. */
template <BitDepth depth>
float component(const std::uint8_t* pixel, std::size_t index) noexcept
{
	if constexpr (depth == BitDepth::UInt8) {
		return static_cast<float>(pixel[index]) / 255.0f;
	} else if constexpr (depth == BitDepth::UInt16) {
		std::uint16_t value = 0;
		std::memcpy(&value, pixel + index * sizeof value, sizeof value);
		return static_cast<float>(value) / 65535.0f;
	} else {
		float value = 0;
		if constexpr (depth == BitDepth::Half) {
			std::uint16_t half = 0;
			std::memcpy(&half, pixel + index * sizeof half, sizeof half);
			value = halfToFloat(half);
		} else {
			std::memcpy(&value, pixel + index * sizeof value, sizeof value);
		}
		// The first comparison is false for a value that is not a number.
		return value > 0.0f ? std::min(value, 1.0f) : 0.0f;
	}
}

/*! One pixel as premultiplied RGBA. */
template <BitDepth depth>
std::array<float, 4> premultiplied(const std::uint8_t* pixel, const ImageDesc& desc) noexcept
{
	const float first = component<depth>(pixel, 0);
	if (desc.components == Components::Alpha) {
		return {first, first, first, 1.0f};
	}
	if (desc.components == Components::XY) {
		return {first, component<depth>(pixel, 1), 0.0f, 1.0f};
	}
	std::array<float, 4> out{first, component<depth>(pixel, 1), component<depth>(pixel, 2), 1.0f};
	if (desc.components == Components::RGBA && desc.premultiplication != Premultiplication::Opaque) {
		out[3] = component<depth>(pixel, 3);
		if (desc.premultiplication == Premultiplication::Unpremultiplied) {
			out[0] *= out[3];
			out[1] *= out[3];
			out[2] *= out[3];
		}
	}
	return out;
}

/*! Where each sample of each target pixel lies along one axis of the source. */
std::vector<int> samplePositions(int extent, int count, int samples)
{
	std::vector<int> positions;
	positions.reserve(static_cast<std::size_t>(count) * static_cast<std::size_t>(samples));
	for (int at = 0; at < count; ++at) {
		for (int sample = 0; sample < samples; ++sample) {
			// The middle of the sample's share of the axis, in whole numbers so a GPU finds the same pixel.
			const std::int64_t half = 2 * (static_cast<std::int64_t>(at) * samples + sample) + 1;
			positions.push_back(static_cast<int>(half * extent / (2 * static_cast<std::int64_t>(samples) * count)));
		}
	}
	return positions;
}

template <BitDepth depth>
void fill(const ImageView& image, const ImageView& to, int samples)
{
	const RectI from = image.desc.bounds;
	const int width = to.desc.bounds.width();
	const int height = to.desc.bounds.height();
	const auto pixelBytes = static_cast<std::ptrdiff_t>(image.desc.pixelBytes());
	const std::vector<int> columns = samplePositions(from.width(), width, samples);
	const std::vector<int> rows = samplePositions(from.height(), height, samples);
	const float weight = 255.0f / static_cast<float>(samples * samples);
	for (int y = 0; y < height; ++y) {
		std::uint8_t* target = to.pixel(0, y);
		for (int x = 0; x < width; ++x, target += 4) {
			std::array<float, 4> sum{};
			for (int j = 0; j < samples; ++j) {
				const std::uint8_t* row = image.data + rows[static_cast<std::size_t>(y * samples + j)] * image.rowBytes;
				for (int i = 0; i < samples; ++i) {
					const std::array<float, 4> value = premultiplied<depth>(row + columns[static_cast<std::size_t>(x * samples + i)] * pixelBytes, image.desc);
					for (std::size_t c = 0; c < 4; ++c) {
						sum[c] += value[c];
					}
				}
			}
			for (std::size_t c = 0; c < 4; ++c) {
				target[c] = static_cast<std::uint8_t>(sum[c] * weight + 0.5f);
			}
		}
	}
}

/*! A scaled copy. Each pixel is the mean of up to four source pixels spread over its cell, so the
    cost follows the snapshot's size and not the frame's. */
ImageBuffer snapshotOf(const ImageView& image, const RectI& bounds)
{
	ImageDesc desc;
	desc.bounds = bounds;
	desc.regionOfDefinition = bounds;
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	ImageBuffer out(desc);
	const int samples = LiveImageFeed::samplesPerAxis(image.desc, bounds);
	switch (image.desc.depth) {
	case BitDepth::UInt8: fill<BitDepth::UInt8>(image, out.view(), samples); break;
	case BitDepth::UInt16: fill<BitDepth::UInt16>(image, out.view(), samples); break;
	case BitDepth::Half: fill<BitDepth::Half>(image, out.view(), samples); break;
	case BitDepth::Float: fill<BitDepth::Float>(image, out.view(), samples); break;
	case BitDepth::None: break;
	}
	return out;
}

}  // namespace

std::string LiveFrame::description() const
{
	return std::to_string(source.bounds.width()) + " x " + std::to_string(source.bounds.height()) + " " + std::string(toString(source.components)) + " " + std::string(toString(source.depth));
}

// ---- The feed -----------------------------------------------------------------------------------

LiveImageFeed::LiveImageFeed(std::size_t slots, int snapshotSize) : snapshotSize_(std::max(0, snapshotSize)), frames_(slots) {}

bool LiveImageFeed::watched() const
{
	const std::lock_guard<std::mutex> lock(mutex_);
	return !watchers_.empty();
}

bool LiveImageFeed::publish(std::size_t slot, const ImageView& image)
{
	if (slot >= frames_.size() || !image.valid() || image.desc.depth == BitDepth::None || image.desc.components == Components::None || !watched()) {
		return false;
	}
	auto frame = std::make_shared<LiveFrame>();
	frame->pixels = snapshotOf(image, snapshotBounds(image.desc));
	frame->source = image.desc;
	return store(slot, std::move(frame));
}

bool LiveImageFeed::store(std::size_t slot, std::shared_ptr<const LiveFrame> frame)
{
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (slot >= frames_.size() || watchers_.empty()) {
			return false;
		}
		frames_[slot] = std::move(frame);
	}
	notify();
	return true;
}

RectI LiveImageFeed::snapshotBounds(const ImageDesc& image) const noexcept
{
	const int width = image.bounds.width();
	const int height = image.bounds.height();
	const int longest = std::max(width, height);
	const double scale = snapshotSize_ > 0 && longest > snapshotSize_ ? static_cast<double>(snapshotSize_) / longest : 1.0;
	return {0, 0, std::max(1, static_cast<int>(std::lround(width * scale))), std::max(1, static_cast<int>(std::lround(height * scale)))};
}

int LiveImageFeed::samplesPerAxis(const ImageDesc& image, const RectI& snapshot) noexcept
{
	return snapshot.width() < image.bounds.width() || snapshot.height() < image.bounds.height() ? 2 : 1;
}

void LiveImageFeed::clear(std::size_t slot)
{
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (slot >= frames_.size() || frames_[slot] == nullptr) {
			return;
		}
		frames_[slot].reset();
	}
	notify();
}

void LiveImageFeed::clear()
{
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		std::fill(frames_.begin(), frames_.end(), nullptr);
	}
	notify();
}

std::shared_ptr<const LiveFrame> LiveImageFeed::frame(std::size_t slot) const
{
	const std::lock_guard<std::mutex> lock(mutex_);
	return slot < frames_.size() ? frames_[slot] : nullptr;
}

void LiveImageFeed::watch(const void* view, std::function<void()> changed)
{
	unwatch(view);
	const std::lock_guard<std::mutex> lock(mutex_);
	watchers_.push_back({view, std::move(changed)});
}

void LiveImageFeed::unwatch(const void* view)
{
	const std::lock_guard<std::mutex> lock(mutex_);
	std::erase_if(watchers_, [view](const Watcher& watcher) { return watcher.view == view; });
}

void LiveImageFeed::notify() const
{
	std::vector<Watcher> watchers;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		watchers = watchers_;
	}
	for (const Watcher& watcher : watchers) {
		watcher.changed();
	}
}

// ---- The view -----------------------------------------------------------------------------------

struct LiveImageView::Pending {
	std::atomic<bool> redraw{false};
};

LiveImageView::LiveImageView(std::shared_ptr<LiveImageFeed> feed, LiveImageStyle style)
: feed_(feed != nullptr ? std::move(feed) : std::make_shared<LiveImageFeed>(0)), style_(std::move(style)), pending_(std::make_shared<Pending>())
{
}

LiveImageView::~LiveImageView()
{
	feed_->unwatch(this);
}

void LiveImageView::movedToWindow(bool inWindow)
{
	if (!inWindow) {
		feed_->unwatch(this);
		return;
	}
	// A render thread runs this, so it holds no strong reference: the view must die on its own thread.
	feed_->watch(this, [weak = weak_from_this(), pending = pending_] {
		if (pending->redraw.exchange(true)) {
			return;
		}
		const bool posted = postToWindowThread([weak, pending] {
			pending->redraw = false;
			if (const std::shared_ptr<LiveImageView> view = weak.lock()) {
				view->redraw();
			}
		});
		if (!posted) {
			pending->redraw = false;
		}
	});
	redraw();
}

RectD LiveImageView::slotBounds(std::size_t slot) const noexcept
{
	const auto count = static_cast<double>(std::max<std::size_t>(1, feed_->slotCount()));
	const double width = std::max(0.0, (size().width - 2 * kInset - (count - 1) * kSlotGap) / count);
	const double left = kInset + static_cast<double>(slot) * (width + kSlotGap);
	const double bottom = kInset + (style_.labels.empty() && !style_.showInfo ? 0.0 : kCaptionHeight);
	return {left, bottom, left + width, std::max(bottom, size().height - kInset)};
}

std::string LiveImageView::caption(std::size_t slot) const
{
	std::string text = slot < style_.labels.size() ? style_.labels[slot] : std::string();
	if (style_.showInfo) {
		if (const std::shared_ptr<const LiveFrame> frame = feed_->frame(slot)) {
			text += (text.empty() ? "" : "  ") + frame->description();
		}
	}
	return text;
}

void LiveImageView::draw(DrawKit& kit)
{
	kit.setColor({0.16f, 0.16f, 0.16f, 1});
	kit.rectangle({0, 0}, {size().width, size().height});
	for (std::size_t slot = 0; slot < feed_->slotCount(); ++slot) {
		const RectD r = slotBounds(slot);
		const double width = r.x2 - r.x1;
		const double height = r.y2 - r.y1;
		kit.setColor({0.1f, 0.1f, 0.1f, 1});
		kit.rectangle({r.x1, r.y1}, {r.x2, r.y2});
		const std::string text = caption(slot);
		if (!text.empty()) {
			kit.setColor({1, 1, 1, 0.8f});
			kit.text(text, {(r.x1 + r.x2) / 2, r.y1 - 2}, OverlayTextAlign::CenterTop);
		}
		const std::shared_ptr<const LiveFrame> frame = feed_->frame(slot);
		if (frame == nullptr || width <= 0 || height <= 0) {
			continue;
		}
		const double aspect = frame->source.pixelAspect > 0 ? frame->source.pixelAspect : 1.0;
		const double imageWidth = frame->source.bounds.width() * aspect;
		const double imageHeight = frame->source.bounds.height();
		const double scale = std::min(width / imageWidth, height / imageHeight);
		const Point2D middle{(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2};
		const Point2D low{middle.x - imageWidth * scale / 2, middle.y - imageHeight * scale / 2};
		const Point2D high{middle.x + imageWidth * scale / 2, middle.y + imageHeight * scale / 2};
		if (style_.checkerboard) {
			kit.setColor({0.55f, 0.55f, 0.55f, 1});
			kit.rectangle(low, high);
			kit.setColor({0.4f, 0.4f, 0.4f, 1});
			for (int row = 0; low.y + row * kCheckerSize < high.y; ++row) {
				for (int column = row % 2; low.x + column * kCheckerSize < high.x; column += 2) {
					const Point2D corner{low.x + column * kCheckerSize, low.y + row * kCheckerSize};
					kit.rectangle(corner, {std::min(corner.x + kCheckerSize, high.x), std::min(corner.y + kCheckerSize, high.y)});
				}
			}
		}
		kit.image(frame->pixels.view(), low, high);
	}
}

OFXGRIP_NAMESPACE_END
