// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/PixelStage.hpp>

#include <ofxgrip/gpu/KernelBuilds.hpp>

#include "KernelPixels.hpp"

#include <algorithm>

OFXGRIP_DECLARE_KERNEL(GripPixelStage);

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr const char* kPixelStageKernelName = "GripPixelStage";

// The identifiers of the kernel's metadata block.
constexpr ParameterId kChannels = 1;
constexpr ParameterId kMix = 2;
constexpr ParameterId kOperation = 3;
constexpr ParameterId kMasked = 4;
constexpr ParameterId kInvertMask = 5;
constexpr ParameterId kImageAlpha = 6;
constexpr ParameterId kOriginalAlpha = 7;
constexpr ParameterId kMaskAlpha = 8;

using Texel = std::array<float, 4>;

const KernelBuild* buildFor(GpuApi api)
{
	static const auto* builds = new KernelBuilds(OFXGRIP_KERNEL(GripPixelStage));
	return builds->find(api);
}

bool alphaOnly(const KernelImage& image) noexcept
{
	return image.desc().components == Components::Alpha;
}

Texel read(const KernelImage& image, int x, int y) noexcept
{
	if (!image.connected) {
		return {0, 0, 0, 0};
	}
	const Texel texel = kernelTexel(image.cpu, x, y);
	return alphaOnly(image) ? Texel{0, 0, 0, texel[0]} : texel;
}

Texel stagePixel(const PixelStage& stage, int x, int y) noexcept
{
	Texel color = read(stage.image, x, y);
	switch (stage.operation) {
	case PixelOperation::Copy:
		break;
	case PixelOperation::Premultiply:
		for (std::size_t c = 0; c < 3; ++c) {
			color[c] *= color[3];
		}
		break;
	case PixelOperation::Unpremultiply:
		for (std::size_t c = 0; c < 3 && color[3] > 0; ++c) {
			color[c] /= color[3];
		}
		break;
	case PixelOperation::Blend:
	case PixelOperation::Over: {
		const Texel before = read(stage.original, x, y);
		float amount = stage.mix;
		if (stage.masked) {
			const float cover = std::clamp(read(stage.mask, x, y)[3], 0.0f, 1.0f);
			amount *= stage.invertMask ? 1.0f - cover : cover;
		}
		if (stage.operation == PixelOperation::Over) {
			const float keep = 1.0f - color[3] * amount;
			for (std::size_t c = 0; c < 4; ++c) {
				color[c] = color[c] * amount + before[c] * keep;
			}
			break;
		}
		for (std::size_t c = 0; c < 4; ++c) {
			const float weight = amount * stage.channels[c];
			// Exact at both ends, so an unmasked pixel keeps its value at every depth.
			color[c] = weight == 0.0f ? before[c] : weight == 1.0f ? color[c] : before[c] + (color[c] - before[c]) * weight;
		}
		break;
	}
	}
	return color;
}

Error runOnCpu(const PixelStage& stage, const RectI& window)
{
	const unsigned bands = stage.threading != nullptr ? std::max(1u, stage.threading->cpuCount() * 2) : 1;
	Error failure;
	const Error error = processBands(
	    window, bands,
	    [&stage, &failure](unsigned count, const std::function<void(unsigned)>& fn) {
		    if (stage.threading != nullptr) {
			    failure = stage.threading->parallelFor(count, [&fn](unsigned index, unsigned) { fn(index); });
			    return;
		    }
		    for (unsigned index = 0; index < count; ++index) {
			    fn(index);
		    }
	    },
	    [&stage]() { return stage.abort && stage.abort(); },
	    [&stage](const RectI& band) {
		    for (int y = band.y1; y < band.y2; ++y) {
			    for (int x = band.x1; x < band.x2; ++x) {
				    writeKernelTexel(stage.destination.cpu, x, y, stagePixel(stage, x, y).data());
			    }
		    }
	    });
	return error ? error : failure;
}

}  // namespace

bool pixelStageRunsOn(GpuApi api) noexcept
{
	if (api == GpuApi::None) {
		return true;
	}
	const KernelBackend* backend = KernelEngine::shared().backend(api);
	const KernelBuild* build = buildFor(api);
	return backend != nullptr && backend->available() && build != nullptr && backend->accepts(*build->implementation);
}

Error runPixelStage(const PixelStage& stage)
{
	const RectI bounds = stage.destination.bounds();
	const RectI window = stage.window.empty() ? bounds : stage.window.intersect(bounds);
	if (window.empty()) {
		return Error::none();
	}
	const GpuApi api = stage.destination.isGpu() ? stage.destination.gpu.api : GpuApi::None;
	for (const KernelImage* image : {&stage.image, &stage.original, &stage.mask}) {
		if (image->connected && (image->isGpu() ? image->gpu.api : GpuApi::None) != api) {
			return Error::make(ErrorCode::InvalidParameter, "A pixel stage needs every image where its destination is").with("api", std::string(toString(api)));
		}
	}
	if (api == GpuApi::None) {
		return runOnCpu(stage, window);
	}
	const KernelBuild* build = buildFor(api);
	if (build == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The pixel stage has no build for this API").with("api", std::string(toString(api)));
	}
	KernelValueMap values;
	values[kChannels] = Value(RGBA{stage.channels[0], stage.channels[1], stage.channels[2], stage.channels[3]});
	values[kMix] = Value(static_cast<double>(stage.mix));
	values[kOperation] = Value(static_cast<int>(stage.operation));
	values[kMasked] = Value(stage.masked ? 1 : 0);
	values[kInvertMask] = Value(stage.invertMask ? 1 : 0);
	values[kImageAlpha] = Value(alphaOnly(stage.image) ? 1 : 0);
	// An overlay's result has the layout of the frame under it, also when that frame is not connected.
	values[kOriginalAlpha] = Value(alphaOnly(stage.original.connected ? stage.original : stage.destination) ? 1 : 0);
	values[kMaskAlpha] = Value(alphaOnly(stage.mask) ? 1 : 0);
	KernelDispatch dispatch;
	dispatch.layout = &build->layout;
	dispatch.implementation = build->implementation;
	dispatch.plan = &build->plan;
	dispatch.cacheKey = kPixelStageKernelName;
	dispatch.uniforms = packKernelUniforms(build->layout, build->plan, values, 1.0);
	dispatch.constants = packKernelConstants(build->plan, values, 1.0);
	dispatch.window = window;
	dispatch.pixelScale = stage.pixelScale;
	dispatch.destination = stage.destination;
	dispatch.sources = {stage.image, stage.original, stage.mask};
	for (KernelImage& source : dispatch.sources) {
		if (source.connected && source.gpu.handle == stage.destination.gpu.handle) {
			// A kernel does not read the texture it writes.
			source.gpu.needsIntermediateCopy = true;
		}
	}
	dispatch.abort = stage.abort;
	return KernelEngine::shared().run(dispatch);
}

OFXGRIP_NAMESPACE_END
