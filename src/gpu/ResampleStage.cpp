// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/gpu/ResampleStage.hpp>

#include <ofxgrip/gpu/KernelBuilds.hpp>

#include <algorithm>
#include <cmath>

OFXGRIP_DECLARE_KERNEL(GripResample);

OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr const char* kResampleKernelName = "GripResample";

// The identifiers of the kernel's metadata block. The three rows of the matrix follow each other.
constexpr ParameterId kFirstRow = 1;
constexpr ParameterId kBounds = 4;
constexpr ParameterId kFilter = 5;
constexpr ParameterId kGrid = 6;
constexpr ParameterId kImageAlpha = 7;

constexpr double kMaximumGrid = 8;

const KernelBuild* resampleBuild(GpuApi api)
{
	static const auto* builds = new KernelBuilds(OFXGRIP_KERNEL(GripResample));
	return builds->find(api);
}

}  // namespace

int resampleReach(ResampleFilter filter) noexcept
{
	return filter == ResampleFilter::Cubic ? 2 : 1;
}

int resampleGrid(const ResampleStage& stage, const RectI& window) noexcept
{
	if (stage.filter == ResampleFilter::Nearest) {
		return 1;
	}
	double step = 1;
	for (const Point2D corner : {Point2D{static_cast<double>(window.x1), static_cast<double>(window.y1)}, Point2D{static_cast<double>(window.x2), static_cast<double>(window.y1)}, Point2D{static_cast<double>(window.x1), static_cast<double>(window.y2)}, Point2D{static_cast<double>(window.x2), static_cast<double>(window.y2)}}) {
		const std::optional<Point2D> here = stage.sourceFromDestination.apply(corner);
		for (const Point2D next : {Point2D{corner.x + 1, corner.y}, Point2D{corner.x, corner.y + 1}}) {
			const std::optional<Point2D> there = stage.sourceFromDestination.apply(next);
			if (here && there) {
				step = std::max(step, std::hypot(there->x - here->x, there->y - here->y));
			}
		}
	}
	// A step a rounding error above a whole number stays at that number.
	return static_cast<int>(std::ceil(std::min(step, kMaximumGrid) - 1e-6));
}

bool resampleStageRunsOn(GpuApi api) noexcept
{
	const KernelBackend* backend = KernelEngine::shared().backend(api);
	const KernelBuild* build = resampleBuild(api);
	return backend != nullptr && backend->available() && build != nullptr && backend->accepts(*build->implementation);
}

Error runResampleStage(const ResampleStage& stage)
{
	const RectI bounds = stage.destination.bounds();
	const RectI window = stage.window.empty() ? bounds : stage.window.intersect(bounds);
	if (window.empty()) {
		return Error::none();
	}
	const GpuApi api = stage.destination.isGpu() ? stage.destination.gpu.api : GpuApi::None;
	if (stage.image.connected && (stage.image.isGpu() ? stage.image.gpu.api : GpuApi::None) != api) {
		return Error::make(ErrorCode::InvalidParameter, "A resampling stage needs its image where its destination is").with("api", std::string(toString(api)));
	}
	const KernelBuild* build = resampleBuild(api);
	if (build == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The resampling stage has no build for this API").with("api", std::string(toString(api)));
	}
	KernelValueMap values;
	for (std::size_t row = 0; row < 3; ++row) {
		const double* m = stage.sourceFromDestination.m.data() + row * 3;
		values[kFirstRow + static_cast<ParameterId>(row)] = Value(RGBA{m[0], m[1], m[2], 0});
	}
	const RectI source = stage.image.connected ? stage.image.bounds() : RectI{};
	values[kBounds] = Value(RGBA{static_cast<double>(source.x1), static_cast<double>(source.y1), static_cast<double>(source.x2), static_cast<double>(source.y2)});
	values[kFilter] = Value(static_cast<int>(stage.filter));
	values[kGrid] = Value(resampleGrid(stage, window));
	values[kImageAlpha] = Value(stage.destination.desc().components == Components::Alpha ? 1 : 0);
	KernelDispatch dispatch;
	dispatch.layout = &build->layout;
	dispatch.implementation = build->implementation;
	dispatch.plan = &build->plan;
	dispatch.cacheKey = kResampleKernelName;
	dispatch.uniforms = packKernelUniforms(build->layout, build->plan, values, 1.0);
	dispatch.constants = packKernelConstants(build->plan, values, 1.0);
	dispatch.window = window;
	dispatch.destination = stage.destination;
	dispatch.sources = {stage.image};
	dispatch.threading = stage.threading;
	dispatch.abort = stage.abort;
	return KernelEngine::shared().run(dispatch);
}

OFXGRIP_NAMESPACE_END
