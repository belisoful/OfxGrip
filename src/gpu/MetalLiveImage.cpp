// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/MetalLiveImage.hpp>

#include <ofxgrip/gpu/MetalBackend.hpp>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

namespace metal {

namespace {

struct SnapshotParams {
	std::uint32_t sourceWidth, sourceHeight;
	std::uint32_t width, height;
	std::uint32_t samples;
	std::uint32_t components;
	std::uint32_t alpha;  /*!< 0 opaque, 1 premultiplied, 2 unpremultiplied. */
	std::uint32_t pad;
	std::uint64_t rowBytes;
};

constexpr const char* kSnapshotShader = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct SnapshotParams {
    uint sourceWidth, sourceHeight;
    uint width, height;
    uint samples;
    uint components;
    uint alpha;
    uint pad;
    ulong rowBytes;
};

template <typename T> inline float toUnit(T v);
template <> inline float toUnit<uchar>(uchar v) { return float(v) / 255.0f; }
template <> inline float toUnit<ushort>(ushort v) { return float(v) / 65535.0f; }
template <> inline float toUnit<half>(half v) { return v > 0.0h ? min(float(v), 1.0f) : 0.0f; }
template <> inline float toUnit<float>(float v) { return v > 0.0f ? min(v, 1.0f) : 0.0f; }

// The formula of samplePositions in LiveImage.cpp.
inline ulong sampleAt(uint at, uint sample, uint samples, uint extent, uint count)
{
    return (2ul * (ulong(at) * samples + sample) + 1ul) * extent / (2ul * samples * count);
}

template <typename T>
inline void snapshotPixel(device const uchar* source, device uchar4* out, constant SnapshotParams& p, uint2 gid)
{
    if (gid.x >= p.width || gid.y >= p.height) {
        return;
    }
    float4 sum = 0.0f;
    for (uint j = 0; j < p.samples; ++j) {
        device const uchar* row = source + sampleAt(gid.y, j, p.samples, p.sourceHeight, p.height) * p.rowBytes;
        for (uint i = 0; i < p.samples; ++i) {
            device const T* s = (device const T*)row + sampleAt(gid.x, i, p.samples, p.sourceWidth, p.width) * p.components;
            const float first = toUnit<T>(s[0]);
            if (p.components == 1) {
                sum += float4(first, first, first, 1.0f);
                continue;
            }
            float4 color = float4(first, toUnit<T>(s[1]), toUnit<T>(s[2]), 1.0f);
            if (p.components == 4 && p.alpha != 0) {
                color.a = toUnit<T>(s[3]);
                if (p.alpha == 2) {
                    color.rgb *= color.a;
                }
            }
            sum += color;
        }
    }
    out[gid.y * p.width + gid.x] = uchar4(sum * (255.0f / float(p.samples * p.samples)) + 0.5f);
}

kernel void snapshot_byte(device const uchar* source [[buffer(0)]], device uchar4* out [[buffer(1)]], constant SnapshotParams& p [[buffer(2)]], uint2 gid [[thread_position_in_grid]]) { snapshotPixel<uchar>(source, out, p, gid); }
kernel void snapshot_short(device const uchar* source [[buffer(0)]], device uchar4* out [[buffer(1)]], constant SnapshotParams& p [[buffer(2)]], uint2 gid [[thread_position_in_grid]]) { snapshotPixel<ushort>(source, out, p, gid); }
kernel void snapshot_half(device const uchar* source [[buffer(0)]], device uchar4* out [[buffer(1)]], constant SnapshotParams& p [[buffer(2)]], uint2 gid [[thread_position_in_grid]]) { snapshotPixel<half>(source, out, p, gid); }
kernel void snapshot_float(device const uchar* source [[buffer(0)]], device uchar4* out [[buffer(1)]], constant SnapshotParams& p [[buffer(2)]], uint2 gid [[thread_position_in_grid]]) { snapshotPixel<float>(source, out, p, gid); }
)MSL";

const char* kernelNameFor(BitDepth depth) noexcept
{
	switch (depth) {
	case BitDepth::UInt8: return "snapshot_byte";
	case BitDepth::UInt16: return "snapshot_short";
	case BitDepth::Half: return "snapshot_half";
	case BitDepth::Float: return "snapshot_float";
	case BitDepth::None: break;
	}
	return nullptr;
}

std::uint32_t alphaMode(Premultiplication premultiplication) noexcept
{
	switch (premultiplication) {
	case Premultiplication::Opaque: return 0;
	case Premultiplication::Premultiplied: return 1;
	case Premultiplication::Unpremultiplied: return 2;
	}
	return 1;
}

}  // namespace

struct MetalLivePublisher::Impl {
	struct Copy {
		MetalCommandBuffer command;
		MetalBuffer pixels;
		ImageDesc source;
		RectI bounds;
		std::size_t slot{0};
	};

	std::shared_ptr<LiveImageFeed> feed;
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<Copy> copies;
	std::vector<bool> underWay;
	bool stopping{false};
	std::thread worker;

	Error start(std::size_t slot, const GpuImage& image, Copy& out) const
	{
		const char* kernel = kernelNameFor(image.desc.depth);
		const std::shared_ptr<MetalContext> backend = MetalContext::forQueue(image.queue);
		if (kernel == nullptr || !backend) {
			return Error::make(ErrorCode::Format, "The Metal frame is unusable for a live image");
		}
		MetalPipeline pipeline;
		if (Error e = backend->pipeline("ofxgrip.liveimage", kSnapshotShader, kernel, pipeline)) {
			return e;
		}
		out.slot = slot;
		out.source = image.desc;
		out.bounds = feed->snapshotBounds(image.desc);
		out.pixels = backend->scratch(static_cast<std::size_t>(out.bounds.width()) * static_cast<std::size_t>(out.bounds.height()) * 4);
		out.command = backend->commandBuffer();
		if (!out.pixels.valid() || !out.command.valid()) {
			return Error::make(ErrorCode::Memory, "No Metal buffer is available for a live image");
		}
		SnapshotParams params{};
		params.sourceWidth = static_cast<std::uint32_t>(image.desc.bounds.width());
		params.sourceHeight = static_cast<std::uint32_t>(image.desc.bounds.height());
		params.width = static_cast<std::uint32_t>(out.bounds.width());
		params.height = static_cast<std::uint32_t>(out.bounds.height());
		params.samples = static_cast<std::uint32_t>(LiveImageFeed::samplesPerAxis(image.desc, out.bounds));
		params.components = static_cast<std::uint32_t>(componentCount(image.desc.components));
		params.alpha = alphaMode(image.desc.premultiplication);
		params.rowBytes = static_cast<std::uint64_t>(image.rowBytes);
		MetalDispatch dispatch;
		dispatch.pipeline = pipeline;
		dispatch.width = params.width;
		dispatch.height = params.height;
		dispatch.buffers = {{image.handle, 0, 0}, {out.pixels.handle(), 0, 1}};
		dispatch.bytes = {{&params, sizeof params, 2}};
		if (Error e = out.command.dispatch(dispatch)) {
			return e;
		}
		return out.command.commit();
	}

	void finish(Copy& copy) const
	{
		if (copy.command.wait()) {
			return;
		}
		auto frame = std::make_shared<LiveFrame>();
		ImageDesc desc;
		desc.bounds = copy.bounds;
		desc.regionOfDefinition = copy.bounds;
		desc.depth = BitDepth::UInt8;
		desc.components = Components::RGBA;
		frame->pixels = ImageBuffer(desc);
		frame->source = copy.source;
		const auto rowBytes = static_cast<std::size_t>(copy.bounds.width()) * 4;
		const auto* from = static_cast<const std::uint8_t*>(copy.pixels.contents());
		const ImageView to = frame->pixels.view();
		for (int y = 0; y < copy.bounds.height(); ++y) {
			std::memcpy(to.pixel(0, y), from + static_cast<std::size_t>(y) * rowBytes, rowBytes);
		}
		feed->store(copy.slot, std::move(frame));
	}

	void run()
	{
		std::unique_lock<std::mutex> lock(mutex);
		for (;;) {
			changed.wait(lock, [this] { return stopping || !copies.empty(); });
			if (copies.empty()) {
				return;
			}
			std::size_t slot = 0;
			{
				Copy copy = std::move(copies.front());
				copies.pop_front();
				slot = copy.slot;
				lock.unlock();
				finish(copy);
			}
			lock.lock();
			underWay[slot] = false;
			changed.notify_all();
		}
	}
};

MetalLivePublisher::MetalLivePublisher(std::shared_ptr<LiveImageFeed> feed) : impl_(std::make_unique<Impl>())
{
	impl_->feed = feed != nullptr ? std::move(feed) : std::make_shared<LiveImageFeed>(0);
	impl_->underWay.resize(impl_->feed->slotCount(), false);
}

MetalLivePublisher::~MetalLivePublisher()
{
	{
		const std::lock_guard<std::mutex> lock(impl_->mutex);
		impl_->stopping = true;
	}
	impl_->changed.notify_all();
	if (impl_->worker.joinable()) {
		impl_->worker.join();
	}
}

bool MetalLivePublisher::publish(std::size_t slot, const GpuImage& image)
{
	const bool usable = image.api == GpuApi::Metal && image.handle != nullptr && !image.desc.bounds.empty() && image.desc.components != Components::None
	                    && image.rowBytes >= static_cast<std::ptrdiff_t>(image.desc.minimumRowBytes());
	if (!usable || slot >= impl_->underWay.size() || !impl_->feed->watched()) {
		return false;
	}
	{
		const std::lock_guard<std::mutex> lock(impl_->mutex);
		if (impl_->underWay[slot]) {
			return false;
		}
		impl_->underWay[slot] = true;
	}
	Impl::Copy copy;
	const Error failed = impl_->start(slot, image, copy);
	{
		const std::lock_guard<std::mutex> lock(impl_->mutex);
		if (failed) {
			impl_->underWay[slot] = false;
		} else {
			impl_->copies.push_back(std::move(copy));
			if (!impl_->worker.joinable()) {
				impl_->worker = std::thread([impl = impl_.get()] { impl->run(); });
			}
		}
	}
	impl_->changed.notify_all();
	return !failed;
}

void MetalLivePublisher::waitIdle()
{
	std::unique_lock<std::mutex> lock(impl_->mutex);
	impl_->changed.wait(lock, [this] { return std::none_of(impl_->underWay.begin(), impl_->underWay.end(), [](bool busy) { return busy; }); });
}

}  // namespace metal

OFXGRIP_NAMESPACE_END
