// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/OpenCLResampleStage.hpp>

#include <ofxgrip/gpu/OpenCLBackend.hpp>

#include "OpenCLStageImages.hpp"

#include <algorithm>
#include <memory>

OFXGRIP_NAMESPACE_BEGIN

namespace opencl {

namespace {

struct ResampleParams {
	StageImage image;
	StageImage destination;
	std::int32_t winX1, winY1, winX2, winY2;
	float matrix[9];
	std::int32_t filter;
	std::int32_t grid;
};

constexpr const char* kResampleKernel = R"CL(
typedef struct {
    StageImage image;
    StageImage destination;
    int winX1, winY1, winX2, winY2;
    float matrix[9];
    int filter;
    int grid;
} ResampleParams;

void cubicWeights(float t, float* w)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    w[0] = -0.5f * t3 + t2 - 0.5f * t;
    w[1] = 1.5f * t3 - 2.5f * t2 + 1.0f;
    w[2] = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
    w[3] = 0.5f * t3 - 0.5f * t2;
}

float4 resampleAt(__global const uchar* image, StageImage i, int filter, float x, float y)
{
    // A position past any image, or none at all, does not fit an integer.
    if (!(fabs(x) < 1.0e8f && fabs(y) < 1.0e8f)) {
        return (float4)(0.0f);
    }
    if (filter == 0) {
        return stageTexel(image, i, (int)floor(x), (int)floor(y));
    }
    const float bx = floor(x - 0.5f);
    const float by = floor(y - 0.5f);
    const float tx = x - 0.5f - bx;
    const float ty = y - 0.5f - by;
    const int x0 = (int)bx;
    const int y0 = (int)by;
    if (filter == 1) {
        const float4 low = mix(stageTexel(image, i, x0, y0), stageTexel(image, i, x0 + 1, y0), tx);
        const float4 high = mix(stageTexel(image, i, x0, y0 + 1), stageTexel(image, i, x0 + 1, y0 + 1), tx);
        return mix(low, high, ty);
    }
    float wx[4];
    float wy[4];
    cubicWeights(tx, wx);
    cubicWeights(ty, wy);
    float4 sum = (float4)(0.0f);
    for (int j = 0; j < 4; ++j) {
        for (int k = 0; k < 4; ++k) {
            sum += stageTexel(image, i, x0 + k - 1, y0 + j - 1) * (wx[k] * wy[j]);
        }
    }
    return sum;
}

__kernel void resampleStage(__global const uchar* image, __global uchar* destination, ResampleParams p)
{
    const int x = p.winX1 + (int)get_global_id(0);
    const int y = p.winY1 + (int)get_global_id(1);
    if (x >= p.winX2 || y >= p.winY2) {
        return;
    }
    const float step = 1.0f / (float)p.grid;
    float4 sum = (float4)(0.0f);
    for (int j = 0; j < p.grid; ++j) {
        for (int i = 0; i < p.grid; ++i) {
            const float px = (float)x + ((float)i + 0.5f) * step;
            const float py = (float)y + ((float)j + 0.5f) * step;
            const float w = p.matrix[6] * px + p.matrix[7] * py + p.matrix[8];
            if (w > 0.0f) {
                sum += resampleAt(image, p.image, p.filter, (p.matrix[0] * px + p.matrix[1] * py + p.matrix[2]) / w, (p.matrix[3] * px + p.matrix[4] * py + p.matrix[5]) / w);
            }
        }
    }
    stageWriteTexel(destination, p.destination, x, y, sum * (step * step));
}
)CL";

}  // namespace

Error openCLResampleStage(const ResampleStage& stage)
{
	const RectI bounds = stage.destination.bounds();
	const RectI window = stage.window.empty() ? bounds : stage.window.intersect(bounds);
	if (window.empty()) {
		return Error::none();
	}
	ResampleParams params{};
	if (Error e = describeStageImage(stage.image, params.image)) {
		return e;
	}
	if (Error e = describeStageImage(stage.destination, params.destination)) {
		return e;
	}
	const std::shared_ptr<OpenCLContext> backend = OpenCLContext::forQueue(stage.destination.gpu.queue);
	if (!backend) {
		return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
	}
	static const std::string source = std::string(kStageImageSource) + kResampleKernel;
	OpenCLKernel kernel;
	if (Error e = backend->kernel("ofxgrip.resampleStage", source.c_str(), "resampleStage", kernel)) {
		return e;
	}
	params.winX1 = window.x1;
	params.winY1 = window.y1;
	params.winX2 = window.x2;
	params.winY2 = window.y2;
	std::transform(stage.sourceFromDestination.m.begin(), stage.sourceFromDestination.m.end(), params.matrix, [](double v) { return static_cast<float>(v); });
	params.filter = static_cast<std::int32_t>(stage.filter);
	params.grid = resampleGrid(stage, window);

	OpenCLDispatch dispatch;
	dispatch.kernel = kernel;
	dispatch.globalSize[0] = static_cast<std::size_t>(window.width());
	dispatch.globalSize[1] = static_cast<std::size_t>(window.height());
	// An unconnected image is never read, and its argument still needs a buffer.
	dispatch.buffers = {{stage.image.connected ? stage.image.gpu.handle : stage.destination.gpu.handle, 0}, {stage.destination.gpu.handle, 1}};
	dispatch.bytes = {{&params, sizeof params, 2}};
	return backend->enqueue(dispatch);
}

}  // namespace opencl

OFXGRIP_NAMESPACE_END
