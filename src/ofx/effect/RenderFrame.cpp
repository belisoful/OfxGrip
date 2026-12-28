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

const InputImage* RenderFrame::hostInput(std::string_view clip) const noexcept
{
	for (const InputImage& image : unfiltered_) {
		if (image.clip == clip) {
			return &image;
		}
	}
	return input(clip);
}

Error RenderFrame::filterInput(std::string_view clip, InputFilter filter)
{
	const auto image = std::find_if(inputs.begin(), inputs.end(), [&](const InputImage& i) { return i.clip == clip; });
	if (image != inputs.end() && image->connected) {
		InputImage changed = *image;
		std::shared_ptr<void> owner;
		if (Error e = filter(changed, owner)) {
			return e.with("clip", std::string(clip));
		}
		if (hostInput(clip) == &*image) {
			unfiltered_.push_back(*image);
		}
		*image = std::move(changed);
		owners_.push_back(std::move(owner));
	}
	filters_.push_back({std::string(clip), std::move(filter)});
	return Error::none();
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
	for (const Filter& filter : filters_) {
		if (image.connected && filter.clip == clip) {
			std::shared_ptr<void> owner;
			image.connected = filter.run(image, owner).ok();
			owners_.push_back(std::move(owner));
		}
	}
	fetched_.push_back(std::move(image));
	return fetched_.back().connected ? &fetched_.back() : nullptr;
}

const InputImage* RenderFrame::inputPlane(std::string_view clip, const PlaneRequest& request)
{
	std::lock_guard<std::mutex> lock(fetchMutex_);
	for (const auto& [held, image] : planes_) {
		if (image.clip == clip && held == request) {
			return image.connected ? &image : nullptr;
		}
	}
	InputImage image;
	image.clip = std::string(clip);
	image.time = request.time.value_or(args.time);
	image.connected = planeFetcher_ && planeFetcher_(clip, request, image);
	const InputImage& held = planes_.emplace_back(request, std::move(image)).second;
	return held.connected ? &held : nullptr;
}

Error RenderFrame::forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount)
{
	if (bandCount == 0) {
		bandCount = std::max(1u, threading_.cpuCount() * 2);
	}
	const RectI window = args.renderWindow.empty() ? output.desc.bounds : args.renderWindow.intersect(output.desc.bounds);
	Error failure;
	const Error error = processBands(
	    window, bandCount,
	    [this, &failure](unsigned count, const std::function<void(unsigned)>& fn) { failure = threading_.parallelFor(count, [&fn](unsigned index, unsigned) { fn(index); }); },
	    [this]() { return abortRequested(); }, work);
	return error ? error : failure;
}

OFXGRIP_NAMESPACE_END
