// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/OpenCLLiveImage.hpp>

#include <ofxgrip/gpu/OpenCLBackend.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

namespace {

struct SnapshotParams {
	std::uint32_t sourceWidth, sourceHeight;
	std::uint32_t width, height;
	std::uint32_t samples;
	std::uint32_t components;
	std::uint32_t alpha;  /*!< 0 opaque, 1 premultiplied, 2 unpremultiplied. */
	std::uint32_t rowPixels;  /*!< The snapshot's row, its padding included. */
	std::uint64_t rowBytes;
};

constexpr const char* kSnapshotKernel = R"CL(
typedef struct {
    uint sourceWidth, sourceHeight;
    uint width, height;
    uint samples;
    uint components;
    uint alpha;
    uint rowPixels;
    ulong rowBytes;
} SnapshotParams;

#define TO_UNIT_BYTE(ptr) ((float)(*(ptr)) / 255.0f)
#define TO_UNIT_SHORT(ptr) ((float)(*(ptr)) / 65535.0f)
#define TO_UNIT_HALF(ptr) held(vload_half(0, (ptr)))
#define TO_UNIT_FLOAT(ptr) held(*(ptr))

inline float held(float v) { return v > 0.0f ? min(v, 1.0f) : 0.0f; }

// The formula of samplePositions in LiveImage.cpp.
inline ulong sampleAt(uint at, uint sample, uint samples, uint extent, uint count)
{
    return (2ul * ((ulong)at * samples + sample) + 1ul) * extent / (2ul * samples * count);
}

#define SNAPSHOT_KERNEL(NAME, T, TO_UNIT)                                                             \
__kernel void NAME(__global const uchar* source, __global uchar* out, SnapshotParams p)               \
{                                                                                                     \
    const uint gx = (uint)get_global_id(0);                                                           \
    const uint gy = (uint)get_global_id(1);                                                           \
    if (gx >= p.width || gy >= p.height) {                                                            \
        return;                                                                                       \
    }                                                                                                 \
    float4 sum = (float4)(0.0f);                                                                      \
    for (uint j = 0; j < p.samples; ++j) {                                                            \
        __global const uchar* row = source + sampleAt(gy, j, p.samples, p.sourceHeight, p.height) * p.rowBytes; \
        for (uint i = 0; i < p.samples; ++i) {                                                        \
            __global const T* s = (__global const T*)row + sampleAt(gx, i, p.samples, p.sourceWidth, p.width) * p.components; \
            const float first = TO_UNIT(s);                                                           \
            float4 color = (float4)(first, first, first, 1.0f);                                       \
            if (p.components > 1) {                                                                   \
                color.y = TO_UNIT(s + 1);                                                             \
                color.z = TO_UNIT(s + 2);                                                             \
            }                                                                                         \
            if (p.components == 4 && p.alpha != 0) {                                                  \
                const float a = TO_UNIT(s + 3);                                                       \
                color.w = p.alpha == 2 ? 1.0f : a;                                                    \
                color = p.alpha == 2 ? color * a : color;                                             \
            }                                                                                         \
            sum += color;                                                                             \
        }                                                                                             \
    }                                                                                                 \
    vstore4(convert_uchar4(sum * (255.0f / (float)(p.samples * p.samples)) + 0.5f), gy * p.rowPixels + gx, out); \
}

SNAPSHOT_KERNEL(snapshot_byte, uchar, TO_UNIT_BYTE)
SNAPSHOT_KERNEL(snapshot_short, ushort, TO_UNIT_SHORT)
SNAPSHOT_KERNEL(snapshot_half, half, TO_UNIT_HALF)
SNAPSHOT_KERNEL(snapshot_float, float, TO_UNIT_FLOAT)
)CL";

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

Error openCLLiveImage(LiveImageFeed& feed, std::size_t slot, const GpuImage& image)
{
	if (!feed.watched()) {
		return Error::none();
	}
	if (slot >= feed.slotCount()) {
		return Error::make(ErrorCode::BadIndex, "The live image feed has no such slot").with("slot", std::to_string(slot));
	}
	const char* kernelName = kernelNameFor(image.desc.depth);
	if (kernelName == nullptr || image.api != GpuApi::OpenCL || image.handle == nullptr || image.desc.bounds.empty() || image.desc.components == Components::None
	    || image.rowBytes < static_cast<std::ptrdiff_t>(image.desc.minimumRowBytes())) {
		return Error::make(ErrorCode::Format, "The OpenCL frame is unusable for a live image");
	}
	const std::shared_ptr<OpenCLContext> backend = OpenCLContext::forQueue(image.queue);
	if (!backend) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	OpenCLKernel kernel;
	if (Error e = backend->kernel("ofxgrip.liveimage", kSnapshotKernel, kernelName, kernel)) {
		return e;
	}
	auto frame = std::make_shared<LiveFrame>();
	frame->source = image.desc;
	ImageDesc desc;
	desc.bounds = feed.snapshotBounds(image.desc);
	desc.regionOfDefinition = desc.bounds;
	desc.depth = BitDepth::UInt8;
	desc.components = Components::RGBA;
	frame->pixels = ImageBuffer(desc);
	const ImageView to = frame->pixels.view();
	const std::size_t length = static_cast<std::size_t>(to.rowBytes) * static_cast<std::size_t>(desc.bounds.height());
	const OpenCLBuffer pixels = backend->scratch(length);
	if (!pixels.valid()) {
		return Error::make(ErrorCode::Memory, "No OpenCL buffer is available for a live image");
	}
	SnapshotParams params{};
	params.sourceWidth = static_cast<std::uint32_t>(image.desc.bounds.width());
	params.sourceHeight = static_cast<std::uint32_t>(image.desc.bounds.height());
	params.width = static_cast<std::uint32_t>(desc.bounds.width());
	params.height = static_cast<std::uint32_t>(desc.bounds.height());
	params.samples = static_cast<std::uint32_t>(LiveImageFeed::samplesPerAxis(image.desc, desc.bounds));
	params.components = static_cast<std::uint32_t>(componentCount(image.desc.components));
	params.alpha = alphaMode(image.desc.premultiplication);
	params.rowPixels = static_cast<std::uint32_t>(to.rowBytes / 4);
	params.rowBytes = static_cast<std::uint64_t>(image.rowBytes);
	OpenCLDispatch dispatch;
	dispatch.kernel = kernel;
	dispatch.globalSize[0] = params.width;
	dispatch.globalSize[1] = params.height;
	dispatch.buffers = {{image.handle, 0}, {pixels.handle(), 1}};
	dispatch.bytes = {{&params, sizeof params, 2}};
	if (Error e = backend->enqueue(dispatch)) {
		return e;
	}
	if (Error e = backend->read(pixels.handle(), 0, length, to.data)) {
		return e;
	}
	feed.store(slot, std::move(frame));
	return Error::none();
}

}  // namespace opencl

OFXGRIP_NAMESPACE_END
