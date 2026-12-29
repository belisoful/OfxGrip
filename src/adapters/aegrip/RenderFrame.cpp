// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>

#include <ofxgrip/adapters/aegrip/Effect.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/ofx/effect/RenderStage.hpp>
#include <ofxgrip/ofx/effect/RenderWatermark.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <mutex>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

/*! A mistake in the effect's code. The entry point's catch boundary reports it. */
[[noreturn]] void misuse(std::string why)
{
	throw OfxGripException(Error::make(ErrorCode::Render, "The effect failed.", std::move(why)));
}

/*! The storage type of a depth, and its white for the integer ones. The row loops run once per pixel of
    a frame, so they convert in place where `readComponent` would be a call per channel. */
template <BitDepth kDepth>
struct Storage;
template <>
struct Storage<BitDepth::UInt8> {
	using Type = std::uint8_t;
	static constexpr float kWhite = 255.0f;
};
template <>
struct Storage<BitDepth::UInt16> {
	using Type = std::uint16_t;
	static constexpr float kWhite = 65535.0f;
};
template <>
struct Storage<BitDepth::Half> {
	using Type = std::uint16_t;
};
template <>
struct Storage<BitDepth::Float> {
	using Type = float;
};

template <BitDepth kDepth>
float toFloat(typename Storage<kDepth>::Type stored) noexcept
{
	if constexpr (kDepth == BitDepth::Float) {
		return stored;
	} else if constexpr (kDepth == BitDepth::Half) {
		return halfToFloat(stored);
	} else {
		return static_cast<float>(stored) / Storage<kDepth>::kWhite;
	}
}

template <BitDepth kDepth>
typename Storage<kDepth>::Type fromFloat(float value) noexcept
{
	if constexpr (kDepth == BitDepth::Float) {
		return value;
	} else if constexpr (kDepth == BitDepth::Half) {
		return floatToHalf(value);
	} else {
		// The first comparison sends a NaN to 0, as `writeComponent` does.
		const float inside = value > 0.0f ? std::min(value, 1.0f) : 0.0f;
		return static_cast<typename Storage<kDepth>::Type>(inside * Storage<kDepth>::kWhite + 0.5f);
	}
}

template <BitDepth kDepth>
void decode(const std::uint8_t* from, std::span<PixelF> to) noexcept
{
	typename Storage<kDepth>::Type stored[4];
	for (PixelF& pixel : to) {
		std::memcpy(stored, from, sizeof stored);
		pixel = {toFloat<kDepth>(stored[0]), toFloat<kDepth>(stored[1]), toFloat<kDepth>(stored[2]), toFloat<kDepth>(stored[3])};
		from += sizeof stored;
	}
}

template <BitDepth kDepth>
void encode(std::span<const PixelF> from, std::uint8_t* to) noexcept
{
	for (const PixelF& pixel : from) {
		const typename Storage<kDepth>::Type stored[4] = {fromFloat<kDepth>(pixel.r), fromFloat<kDepth>(pixel.g), fromFloat<kDepth>(pixel.b), fromFloat<kDepth>(pixel.a)};
		std::memcpy(to, stored, sizeof stored);
		to += sizeof stored;
	}
}

/*! Calls `use` with a depth as a type. */
template <typename Use>
void withDepth(BitDepth depth, const Use& use)
{
	switch (depth) {
	case BitDepth::UInt8:
		return use.template operator()<BitDepth::UInt8>();
	case BitDepth::UInt16:
		return use.template operator()<BitDepth::UInt16>();
	case BitDepth::Half:
		return use.template operator()<BitDepth::Half>();
	case BitDepth::Float:
		return use.template operator()<BitDepth::Float>();
	case BitDepth::None:
		break;
	}
}

/*! The part of a row of `count` pixels from `left` that lies inside the bounds. */
struct Overlap {
	std::size_t skip{0};
	std::size_t count{0};
};

Overlap overlapOf(const PixelRect& bounds, int left, int y, std::size_t count) noexcept
{
	if (bounds.empty() || y < bounds.top || y >= bounds.bottom) {
		return {};
	}
	const std::int64_t first = std::max<std::int64_t>(left, bounds.left);
	const std::int64_t end = std::min<std::int64_t>(static_cast<std::int64_t>(left) + static_cast<std::int64_t>(count), bounds.right);
	return end <= first ? Overlap{} : Overlap{static_cast<std::size_t>(first - left), static_cast<std::size_t>(end - first)};
}

}  // namespace

std::uint8_t* FrameImage::address(int x, int y) const noexcept
{
	const RectI pixel = grid_.toPixels({x, y, x + 1, y + 1});
	return image_.cpu.pixel(pixel.x1, pixel.y1);
}

void FrameImage::readRow(int left, int y, std::span<PixelF> out) const noexcept
{
	const Overlap inside = empty() || isGpu() ? Overlap{} : overlapOf(bounds_, left, y, out.size());
	std::fill(out.begin(), out.end(), PixelF{});
	const std::uint8_t* from = inside.count == 0 ? nullptr : address(left + static_cast<int>(inside.skip), y);
	if (from == nullptr) {
		return;
	}
	withDepth(depth(), [&]<BitDepth kDepth>() { decode<kDepth>(from, out.subspan(inside.skip, inside.count)); });
}

void FrameImage::writeRow(int left, int y, std::span<const PixelF> in) const noexcept
{
	const Overlap inside = empty() || isGpu() ? Overlap{} : overlapOf(bounds_, left, y, in.size());
	std::uint8_t* to = inside.count == 0 ? nullptr : address(left + static_cast<int>(inside.skip), y);
	if (to == nullptr) {
		return;
	}
	withDepth(depth(), [&]<BitDepth kDepth>() { encode<kDepth>(in.subspan(inside.skip, inside.count), to); });
}

PixelF FrameImage::at(int x, int y) const noexcept
{
	PixelF out;
	readRow(x, y, {&out, 1});
	return out;
}

PixelF FrameImage::sample(double x, double y) const noexcept
{
	const PixelRect& b = bounds_;
	// Outside this range no pixel contributes. The test also keeps a NaN out of the conversion below.
	if (empty() || !(x > b.left - 1.0 && x < b.right + 1.0 && y > b.top - 1.0 && y < b.bottom + 1.0)) {
		return {};
	}
	const double left = std::floor(x - 0.5);
	const double top = std::floor(y - 0.5);
	const float across = static_cast<float>(x - 0.5 - left);
	const float down = static_cast<float>(y - 0.5 - top);
	PixelF upper[2];
	PixelF lower[2];
	readRow(static_cast<int>(left), static_cast<int>(top), upper);
	readRow(static_cast<int>(left), static_cast<int>(top) + 1, lower);
	if (across == 0.0f && down == 0.0f) {
		return upper[0];
	}
	PixelF sum;
	const auto add = [&sum](const PixelF& pixel, float weight) {
		const PixelF p = pixel.premultiplied();
		sum = {sum.r + p.r * weight, sum.g + p.g * weight, sum.b + p.b * weight, sum.a + p.a * weight};
	};
	add(upper[0], (1 - across) * (1 - down));
	add(upper[1], across * (1 - down));
	add(lower[0], (1 - across) * down);
	add(lower[1], across * down);
	return sum.straight();
}

const FrameImage& RenderFrame::layer(LayerRequest request) const
{
	for (const Layer& layer : layers_) {
		if (layer.request == request) {
			return layer.image;
		}
	}
	misuse("render reads the layer request " + std::to_string(request.number) + ", which preRender did not make");
}

Error RenderFrame::forEachRow(const std::function<void(int left, int y, std::span<PixelF> row)>& work) const
{
	if (isGpu()) {
		misuse("render reads the pixels of a GPU frame. A kernel does that");
	}
	const unsigned height = static_cast<unsigned>(area_.height());
	if (height == 0) {
		return Error::none();
	}
	ThreadingService& threads = threading();
	// Several bands per thread keep the threads busy where rows differ in cost, and bound the time to
	// notice an abort.
	const unsigned bands = threads.isSpawnedThread() ? 1 : std::clamp(threads.cpuCount() * 4, 1u, height);
	std::atomic<bool> stopped{false};
	std::mutex mutex;
	std::exception_ptr failure;
	const auto run = [&](unsigned index, unsigned count) {
		const auto edge = [&](unsigned band) { return area_.top + static_cast<int>(static_cast<std::uint64_t>(height) * band / count); };
		// An exception must not leave through the host's thread.
		try {
			std::vector<PixelF> row(static_cast<std::size_t>(area_.width()));
			for (int y = edge(index); y < edge(index + 1); ++y) {
				if (stopped || aborted()) {
					stopped = true;
					return;
				}
				work(area_.left, y, row);
				output_.writeRow(area_.left, y, row);
			}
		} catch (...) {
			stopped = true;
			const std::lock_guard lock(mutex);
			if (failure == nullptr) {
				failure = std::current_exception();
			}
		}
	};
	Error error;
	if (bands == 1) {
		run(0, 1);
	} else {
		error = threads.parallelFor(bands, run);
	}
	if (failure != nullptr) {
		std::rethrow_exception(failure);
	}
	if (error) {
		return error;
	}
	return stopped ? Error::cancelled() : Error::none();
}

Error RenderFrame::copy(LayerRequest source) const
{
	const FrameImage& image = layer(source);
	if (isGpu()) {
		PixelStage stage;
		stage.operation = PixelOperation::Copy;
		stage.image = image.forKernel();
		stage.destination = output_.forKernel();
		stage.window = grid_.toPixels(area_);
		return image.empty() ? clearOutput(native_) : runRenderStage(native_, std::move(stage));
	}
	// Every format goes through floats and back without a change.
	return forEachRow([&image](int left, int y, std::span<PixelF> row) { image.readRow(left, y, row); });
}

Error RenderFrame::draw(const Watermark& mark) const
{
	return applyRenderWatermark(native_, mark.configuration());
}

void RenderFrame::bind(KernelDispatch& dispatch, std::initializer_list<LayerRequest> sources) const
{
	dispatch.destination = output_.forKernel();
	dispatch.window = grid_.toPixels(area_);
	dispatch.imageBounds = grid_.toPixels(snapshot_.largestResult());
	dispatch.pixelScale = info().downsample;
	dispatch.threading = &threading();
	dispatch.abort = [this] { return aborted(); };
	dispatch.sources.clear();
	for (const LayerRequest source : sources) {
		dispatch.sources.push_back(kernelImage(source));
	}
}

Error RenderFrame::run(const EffectDeclaration& declaration, const RenderSnapshot& snapshot, const HostProfile& profile, const LayerGrid& grid, ofxgrip::RenderFrame& native, LogService& log, const Images& images)
{
	RenderFrame frame(snapshot, profile, grid, native, log);
	frame.output_ = FrameImage(stageOutput(native), grid);
	const PixelRect window = grid.fromPixels(native.args.renderWindow).intersect(frame.output_.bounds());
	frame.area_ = snapshot.result().intersect(window);
	if (frame.area_ != window) {
		if (Error error = clearOutput(native)) {
			return error;
		}
	}
	if (frame.area_.empty()) {
		return Error::none();
	}
	for (const LayerCheckout& checkout : snapshot.layers()) {
		const bool hasPixels = checkout.extent.connected && !checkout.extent.available.empty();
		frame.layers_.push_back({checkout.request, FrameImage(stageImage(hasPixels ? images(checkout) : nullptr), grid)});
	}
	return declaration.render(frame);
}

OFXGRIP_AEGRIP_NAMESPACE_END
