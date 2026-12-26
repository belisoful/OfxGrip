// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/OpenCLPixelStage.hpp>

#include <ofxgrip/gpu/OpenCLBackend.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

namespace {

/*! One image as the kernel reads it. Every member is four bytes, so both compilers lay it out
    alike. */
struct StageImage {
	std::int32_t x1, y1, x2, y2;
	std::int32_t rowBytes;
	std::int32_t components;  /*!< 0 reads zero everywhere. */
	std::int32_t depth;       /*!< 0 is 8-bit, 1 is 16-bit, 2 is half, 3 is float. */
	std::int32_t pad;
};

struct StageParams {
	StageImage image;
	StageImage original;
	StageImage mask;
	StageImage destination;
	std::int32_t winX1, winY1, winX2, winY2;
	float channels[4];
	std::int32_t operation;
	std::int32_t masked;
	std::int32_t invertMask;
	float mix;
};

constexpr const char* kStageKernel = R"CL(
typedef struct {
    int x1, y1, x2, y2;
    int rowBytes;
    int components;
    int depth;
    int pad;
} StageImage;

typedef struct {
    StageImage image;
    StageImage original;
    StageImage mask;
    StageImage destination;
    int winX1, winY1, winX2, winY2;
    float channels[4];
    int operation;
    int masked;
    int invertMask;
    float mix;
} StageParams;

float stageRead(__global const uchar* pixel, int depth, int c)
{
    switch (depth) {
    case 0: return (float)pixel[c] / 255.0f;
    case 1: return (float)((__global const ushort*)pixel)[c] / 65535.0f;
    case 2: return vload_half(c, (__global const half*)pixel);
    default: return ((__global const float*)pixel)[c];
    }
}

void stageWrite(__global uchar* pixel, int depth, int c, float v)
{
    switch (depth) {
    case 0: pixel[c] = (uchar)(clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); break;
    case 1: ((__global ushort*)pixel)[c] = (ushort)(clamp(v, 0.0f, 1.0f) * 65535.0f + 0.5f); break;
    case 2: vstore_half_rte(v, c, (__global half*)pixel); break;
    default: ((__global float*)pixel)[c] = v; break;
    }
}

int stagePixelBytes(StageImage i)
{
    return i.components * (i.depth == 0 ? 1 : i.depth == 3 ? 4 : 2);
}

float4 stageTexel(__global const uchar* data, StageImage i, int x, int y)
{
    if (i.components == 0 || x < i.x1 || x >= i.x2 || y < i.y1 || y >= i.y2) {
        return (float4)(0.0f);
    }
    __global const uchar* p = data + (y - i.y1) * i.rowBytes + (x - i.x1) * stagePixelBytes(i);
    if (i.components == 1) {
        return (float4)(0.0f, 0.0f, 0.0f, stageRead(p, i.depth, 0));
    }
    return (float4)(stageRead(p, i.depth, 0), stageRead(p, i.depth, 1), stageRead(p, i.depth, 2), i.components == 4 ? stageRead(p, i.depth, 3) : 1.0f);
}

__kernel void pixelStage(__global const uchar* image, __global const uchar* original, __global const uchar* mask, __global uchar* destination, StageParams p)
{
    const int x = p.winX1 + (int)get_global_id(0);
    const int y = p.winY1 + (int)get_global_id(1);
    if (x >= p.winX2 || y >= p.winY2) {
        return;
    }
    float4 color = stageTexel(image, p.image, x, y);
    if (p.operation == 1) {
        color.xyz *= color.w;
    } else if (p.operation == 2) {
        color.xyz = color.w > 0.0f ? color.xyz / color.w : color.xyz;
    } else if (p.operation == 3) {
        const float4 before = stageTexel(original, p.original, x, y);
        float amount = p.mix;
        if (p.masked != 0) {
            const float cover = clamp(stageTexel(mask, p.mask, x, y).w, 0.0f, 1.0f);
            amount *= p.invertMask != 0 ? 1.0f - cover : cover;
        }
        color = before + (color - before) * (amount * (float4)(p.channels[0], p.channels[1], p.channels[2], p.channels[3]));
    }
    const StageImage d = p.destination;
    __global uchar* out = destination + (y - d.y1) * d.rowBytes + (x - d.x1) * stagePixelBytes(d);
    if (d.components == 1) {
        stageWrite(out, d.depth, 0, color.w);
        return;
    }
    stageWrite(out, d.depth, 0, color.x);
    stageWrite(out, d.depth, 1, color.y);
    stageWrite(out, d.depth, 2, color.z);
    if (d.components == 4) {
        stageWrite(out, d.depth, 3, color.w);
    }
}
)CL";

Error describe(const KernelImage& image, StageImage& out)
{
	out = StageImage{};
	if (!image.connected) {
		return Error::none();
	}
	if (image.gpu.api != GpuApi::OpenCL || image.gpu.handle == nullptr || image.gpu.rowBytes <= 0) {
		return Error::make(ErrorCode::InvalidParameter, "An OpenCL pixel stage needs OpenCL frames");
	}
	switch (image.gpu.desc.depth) {
	case BitDepth::UInt8: out.depth = 0; break;
	case BitDepth::UInt16: out.depth = 1; break;
	case BitDepth::Half: out.depth = 2; break;
	case BitDepth::Float: out.depth = 3; break;
	default: return Error::make(ErrorCode::Format, "An OpenCL pixel stage has no path for this bit depth").with("depth", std::string(toString(image.gpu.desc.depth)));
	}
	const RectI& b = image.gpu.desc.bounds;
	out.x1 = b.x1;
	out.y1 = b.y1;
	out.x2 = b.x2;
	out.y2 = b.y2;
	out.rowBytes = static_cast<std::int32_t>(image.gpu.rowBytes);
	out.components = static_cast<std::int32_t>(componentCount(image.gpu.desc.components));
	return Error::none();
}

}  // namespace

Error openCLPixelStage(const PixelStage& stage)
{
	const RectI bounds = stage.destination.bounds();
	const RectI window = stage.window.empty() ? bounds : stage.window.intersect(bounds);
	if (window.empty()) {
		return Error::none();
	}
	StageParams params{};
	const std::array<const KernelImage*, 4> images{&stage.image, &stage.original, &stage.mask, &stage.destination};
	const std::array<StageImage*, 4> described{&params.image, &params.original, &params.mask, &params.destination};
	for (std::size_t i = 0; i < images.size(); ++i) {
		if (Error e = describe(*images[i], *described[i])) {
			return e;
		}
	}
	const std::shared_ptr<OpenCLContext> backend = OpenCLContext::forQueue(stage.destination.gpu.queue);
	if (!backend) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	OpenCLKernel kernel;
	if (Error e = backend->kernel("ofxgrip.pixelStage", kStageKernel, "pixelStage", kernel)) {
		return e;
	}
	params.winX1 = window.x1;
	params.winY1 = window.y1;
	params.winX2 = window.x2;
	params.winY2 = window.y2;
	std::copy(stage.channels.begin(), stage.channels.end(), params.channels);
	params.operation = static_cast<std::int32_t>(stage.operation);
	params.masked = stage.masked ? 1 : 0;
	params.invertMask = stage.invertMask ? 1 : 0;
	params.mix = stage.mix;

	OpenCLDispatch dispatch;
	dispatch.kernel = kernel;
	dispatch.globalSize[0] = static_cast<std::size_t>(window.width());
	dispatch.globalSize[1] = static_cast<std::size_t>(window.height());
	for (unsigned i = 0; i < images.size(); ++i) {
		// An unconnected image is never read, and its argument still needs a buffer.
		dispatch.buffers.push_back({images[i]->connected ? images[i]->gpu.handle : stage.destination.gpu.handle, i});
	}
	dispatch.bytes = {{&params, sizeof params, 4}};
	return backend->enqueue(dispatch);
}

}  // namespace opencl

OFXGRIP_NAMESPACE_END
