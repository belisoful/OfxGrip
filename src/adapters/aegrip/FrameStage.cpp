// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/aegrip/FrameStage.hpp>

#include "features/PremultipliedFrame.hpp"

#include <ofxgrip/ofx/effect/RenderStage.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr PixelRect kEverything{-PixelRect::kFar, -PixelRect::kFar, PixelRect::kFar, PixelRect::kFar};

int whole(double side) noexcept
{
	return static_cast<int>(std::clamp<double>(side, -PixelRect::kFar, PixelRect::kFar));
}

/*! How far the filter shows a layer past its edge, in the layer's pixels. A move by whole pixels keeps every
    pixel as it is. */
int spreadOf(ResampleFilter filter, const Transform2D& matrix) noexcept
{
	const Point2D moved = matrix.apply({0, 0}).value_or(Point2D{});
	const bool keepsPixels = (Transform2D::translation({-std::rint(moved.x), -std::rint(moved.y)}) * matrix).isIdentity();
	return filter == ResampleFilter::Nearest || keepsPixels ? 0 : resampleReach(filter);
}

/*! Runs a stage between premultiplied copies of the frame's images. */
template <typename Stage>
Error runPremultiplied(const RenderFrame& frame, Stage stage)
{
	if (Error error = makePremultipliedImage(frame.output().forKernel(), stage.destination)) {
		return error;
	}
	stage.window = frame.grid().toPixels(frame.area());
	const KernelImage drawn = stage.destination;
	if (Error error = runRenderStage(frame.native(), std::move(stage))) {
		return error;
	}
	return writePremultiplied(frame, drawn);
}

}  // namespace

PixelRect transformedRect(const PixelRect& rect, const Transform2D& matrix)
{
	if (rect.empty()) {
		return {};
	}
	const std::optional<RectD> bounds = matrix.bounds({static_cast<double>(rect.left), static_cast<double>(rect.top), static_cast<double>(rect.right), static_cast<double>(rect.bottom)});
	if (!bounds) {
		return kEverything;
	}
	// The slack keeps a rounding error from adding a row that shows nothing.
	constexpr double kSlack = 1e-6;
	const PixelRect out{whole(std::floor(bounds->x1 + kSlack)), whole(std::floor(bounds->y1 + kSlack)), whole(std::ceil(bounds->x2 - kSlack)), whole(std::ceil(bounds->y2 - kSlack))};
	return out.empty() ? PixelRect{} : out;
}

Error requestTransformed(PreRender& pre, LayerRequest name, const Transform2D& matrix, ResampleFilter filter)
{
	const std::optional<Transform2D> back = matrix.inverse();
	const PixelRect area = back ? transformedRect(pre.requested(), *back).grownBy(resampleReach(filter)) : PixelRect{};
	const LayerExtent layer = pre.request(name, area);
	// The filter spreads the layer's edge. A matrix without an inverse shows nothing.
	const PixelRect largest = back ? transformedRect(layer.largest.grownBy(spreadOf(filter, matrix)), matrix) : PixelRect{};
	pre.setResult(largest.intersect(pre.requested()), largest);
	return Error::none();
}

Error drawTransformed(const RenderFrame& frame, LayerRequest source, const Transform2D& matrix, ResampleFilter filter)
{
	const std::optional<Transform2D> back = matrix.inverse();
	ResampleStage stage;
	if (back) {
		if (Error error = premultipliedImage(frame, frame.kernelImage(source), stage.image)) {
			return error;
		}
	}
	if (!stage.image.connected) {
		return clearOutput(frame.native());
	}
	// From a pixel of the layer to OpenFX's, and back.
	const RectI& layer = frame.grid().pixels();
	const Transform2D up = Transform2D::translation({static_cast<double>(layer.x1), static_cast<double>(layer.y2)}) * Transform2D::scaling({1, -1});
	const Transform2D down = Transform2D::scaling({1, -1}) * Transform2D::translation({-static_cast<double>(layer.x1), -static_cast<double>(layer.y2)});
	stage.sourceFromDestination = up * *back * down;
	stage.filter = filter;
	return runPremultiplied(frame, std::move(stage));
}

Error drawDissolve(const RenderFrame& frame, LayerRequest from, LayerRequest to, double amount)
{
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.mix = static_cast<float>(amount);
	if (Error error = premultipliedImage(frame, frame.kernelImage(from), stage.original)) {
		return error;
	}
	if (Error error = premultipliedImage(frame, frame.kernelImage(to), stage.image)) {
		return error;
	}
	if (!stage.image.connected) {
		if (!stage.original.connected) {
			return clearOutput(frame.native());
		}
		// A render stage without an image takes the destination, so the one image goes there.
		std::swap(stage.image, stage.original);
		stage.mix = 1 - stage.mix;
	}
	return runPremultiplied(frame, std::move(stage));
}

OFXGRIP_AEGRIP_NAMESPACE_END
