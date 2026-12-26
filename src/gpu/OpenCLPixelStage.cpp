// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/OpenCLPixelStage.hpp>

#include <ofxgrip/gpu/OpenCLBackend.hpp>

#include "OpenCLStageImages.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

namespace {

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
    } else if (p.operation >= 3) {
        const float4 before = stageTexel(original, p.original, x, y);
        float amount = p.mix;
        if (p.masked != 0) {
            const float cover = clamp(stageTexel(mask, p.mask, x, y).w, 0.0f, 1.0f);
            amount *= p.invertMask != 0 ? 1.0f - cover : cover;
        }
        if (p.operation == 3) {
            color = before + (color - before) * (amount * (float4)(p.channels[0], p.channels[1], p.channels[2], p.channels[3]));
        } else {
            color = color * amount + before * (1.0f - color.w * amount);
        }
    }
    stageWriteTexel(destination, p.destination, x, y, color);
}
)CL";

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
		if (Error e = describeStageImage(*images[i], *described[i])) {
			return e;
		}
	}
	const std::shared_ptr<OpenCLContext> backend = OpenCLContext::forQueue(stage.destination.gpu.queue);
	if (!backend) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	static const std::string source = std::string(kStageImageSource) + kStageKernel;
	OpenCLKernel kernel;
	if (Error e = backend->kernel("ofxgrip.pixelStage", source.c_str(), "pixelStage", kernel)) {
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
