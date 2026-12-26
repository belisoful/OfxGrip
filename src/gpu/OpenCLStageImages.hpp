// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// How the library's OpenCL stages read and write a host's buffers, on both sides of the queue.
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>

#include <cstdint>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

/*! One image as a stage's kernel reads it. Every member is four bytes, so both compilers lay it out
    alike. */
struct StageImage {
	std::int32_t x1, y1, x2, y2;
	std::int32_t rowBytes;
	std::int32_t components;  /*!< 0 reads zero everywhere. */
	std::int32_t depth;       /*!< 0 is 8-bit, 1 is 16-bit, 2 is half, 3 is float. */
	std::int32_t pad;
};

/*! The kernel's half: `StageImage`, `stageTexel`, and `stageWriteTexel`. A stage's source follows it. */
inline constexpr const char* kStageImageSource = R"CL(
typedef struct {
    int x1, y1, x2, y2;
    int rowBytes;
    int components;
    int depth;
    int pad;
} StageImage;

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

void stageWriteTexel(__global uchar* data, StageImage d, int x, int y, float4 color)
{
    __global uchar* out = data + (y - d.y1) * d.rowBytes + (x - d.x1) * stagePixelBytes(d);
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

inline Error describeStageImage(const KernelImage& image, StageImage& out)
{
	out = StageImage{};
	if (!image.connected) {
		return Error::none();
	}
	if (image.gpu.api != GpuApi::OpenCL || image.gpu.handle == nullptr || image.gpu.rowBytes <= 0) {
		return Error::make(ErrorCode::InvalidParameter, "An OpenCL stage needs OpenCL frames");
	}
	switch (image.gpu.desc.depth) {
	case BitDepth::UInt8: out.depth = 0; break;
	case BitDepth::UInt16: out.depth = 1; break;
	case BitDepth::Half: out.depth = 2; break;
	case BitDepth::Float: out.depth = 3; break;
	default: return Error::make(ErrorCode::Format, "An OpenCL stage has no path for this bit depth").with("depth", std::string(toString(image.gpu.desc.depth)));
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

}  // namespace opencl

OFXGRIP_NAMESPACE_END
