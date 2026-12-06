// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/core/ObjectTracker.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

#if defined(__APPLE__)
// Defined by the Mac platform module (src/mac/VisionTracker.mm).
std::unique_ptr<TrackerEngine> makeVisionTrackerEngine(TrackerLevel level);
#endif

namespace {

std::atomic<TrackerEngineFactory> gFactory{nullptr};

std::unique_ptr<TrackerEngine> makeEngine(TrackerLevel level)
{
	if (TrackerEngineFactory factory = gFactory.load()) {
		return factory(level);
	}
#if defined(__APPLE__)
	return makeVisionTrackerEngine(level);
#else
	(void)level;
	return nullptr;
#endif
}

/*! A frame as the engine reads it, with the bytes it points into. */
struct EngineFrame {
	std::vector<std::uint8_t> bytes;
	TrackerFrame view;
};

/*! The frame as 8-bit RGBA with the top row first. `factor` 2 averages each 2×2 block. */
EngineFrame engineFrame(const ImageView& frame, int factor)
{
	const RectI& b = frame.desc.bounds;
	const int width = std::max(1, b.width() / factor);
	const int height = std::max(1, b.height() / factor);
	const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
	const std::size_t channels = componentCount(frame.desc.components);
	EngineFrame out;
	out.bytes.assign(rowBytes * static_cast<std::size_t>(height), 255);
	for (int ty = 0; ty < height; ++ty) {
		// Row 0 of the engine's frame is the image's top row.
		std::uint8_t* row = out.bytes.data() + static_cast<std::size_t>(ty) * rowBytes;
		const int top = b.y2 - (ty + 1) * factor;
		for (int tx = 0; tx < width; ++tx) {
			float sum[3] = {0, 0, 0};
			int count = 0;
			for (int dy = 0; dy < factor; ++dy) {
				for (int dx = 0; dx < factor; ++dx) {
					const std::uint8_t* pixel = frame.pixel(b.x1 + tx * factor + dx, std::max(b.y1, top + dy));
					if (pixel == nullptr) {
						continue;
					}
					for (std::size_t c = 0; c < 3; ++c) {
						// An alpha-only frame tracks its alpha as gray.
						const std::size_t source = channels == 1 ? 0 : c;
						sum[c] += std::clamp(readComponent(pixel, frame.desc.depth, source), 0.0f, 1.0f);
					}
					++count;
				}
			}
			std::uint8_t* target = row + static_cast<std::size_t>(tx) * 4;
			for (std::size_t c = 0; c < 3; ++c) {
				const float value = count > 0 ? sum[c] / static_cast<float>(count) : 0.0f;
				target[c] = static_cast<std::uint8_t>(std::lround(value * 255.0f));
			}
		}
	}
	out.view = TrackerFrame{out.bytes.data(), width, height, rowBytes};
	return out;
}

}  // namespace

void setTrackerEngineFactory(TrackerEngineFactory factory) noexcept
{
	gFactory.store(factory);
}

ObjectTracker::ObjectTracker(TrackerLevel level) : level_(level), engine_(makeEngine(level)) {}

ObjectTracker::~ObjectTracker() = default;
ObjectTracker::ObjectTracker(ObjectTracker&&) noexcept = default;
ObjectTracker& ObjectTracker::operator=(ObjectTracker&&) noexcept = default;

bool ObjectTracker::start(const ImageView& frame, const RectD& region)
{
	reset();
	if (engine_ == nullptr || region.empty() || !frame.valid() || frame.desc.bounds.empty()) {
		return false;
	}
	const EngineFrame image = engineFrame(frame, halfResolution ? 2 : 1);
	last_ = engine_->start(image.view, region, tracksRotation);
	started_ = last_.has_value();
	return started_;
}

std::optional<TrackerSample> ObjectTracker::track(const ImageView& frame)
{
	if (!started_ || engine_ == nullptr || !frame.valid() || frame.desc.bounds.empty()) {
		return std::nullopt;
	}
	const EngineFrame image = engineFrame(frame, halfResolution ? 2 : 1);
	std::optional<TrackerSample> sample = engine_->track(image.view);
	if (sample) {
		last_ = sample;
	}
	return sample;
}

void ObjectTracker::reset()
{
	if (engine_ != nullptr) {
		engine_->reset();
	}
	last_.reset();
	started_ = false;
}

OFXGRIP_NAMESPACE_END
