// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <algorithm>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

const InputImage* RenderFrame::input(std::string_view clip) const noexcept
{
	for (const InputImage& image : inputs) {
		if (image.clip == clip) {
			return &image;
		}
	}
	return nullptr;
}

const InputImage* RenderFrame::inputAt(std::string_view clip, Time time)
{
	const InputImage* rendered = input(clip);
	if (rendered == nullptr ? time == args.time : rendered->time == time) {
		return rendered;
	}
	std::lock_guard<std::mutex> lock(fetchMutex_);
	for (const InputImage& image : fetched_) {
		if (image.clip == clip && image.time == time) {
			return image.connected ? &image : nullptr;
		}
	}
	InputImage image;
	image.clip = std::string(clip);
	image.time = time;
	if (fetcher_) {
		image.connected = fetcher_(clip, time, image);
	}
	fetched_.push_back(std::move(image));
	return fetched_.back().connected ? &fetched_.back() : nullptr;
}

Error RenderFrame::forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount)
{
	if (bandCount == 0) {
		bandCount = std::max(1u, threading_.cpuCount() * 2);
	}
	const RectI window = args.renderWindow.empty() ? output.desc.bounds : args.renderWindow.intersect(output.desc.bounds);
	return processBands(
	    window, bandCount,
	    [this](unsigned count, const std::function<void(unsigned)>& fn) { threading_.parallelFor(count, [&fn](unsigned index, unsigned) { fn(index); }); },
	    [this]() { return abortRequested(); }, work);
}

OFXGRIP_NAMESPACE_END
