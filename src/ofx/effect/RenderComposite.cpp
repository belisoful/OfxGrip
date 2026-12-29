// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/RenderComposite.hpp>

#include <ofxgrip/ofx/effect/RenderStage.hpp>

#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The part of an image inside `area`, as the 32-bit float RGBA every upload takes. */
ImageBuffer uploadPixels(const ImageView& image, const RectI& area)
{
	ImageDesc desc;
	desc.bounds = area;
	desc.regionOfDefinition = area;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	desc.premultiplication = Premultiplication::Premultiplied;
	ImageBuffer pixels(desc);
	// Over a transparent image, an overlay keeps its values.
	compositeOver(image, 1.0f, pixels.view(), area);
	return pixels;
}

Error upload(const KernelImage& like, const ImageBuffer& pixels, KernelImage& out)
{
#if defined(OFXGRIP_HAS_OPENCL)
	if (like.gpu.api == GpuApi::OpenCL) {
		const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::forQueue(like.gpu.queue);
		if (!context) {
			return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
		}
		auto buffer = std::make_shared<opencl::OpenCLBuffer>(context->newBuffer(pixels.bytes().size(), pixels.bytes().data()));
		if (!buffer->valid()) {
			return Error::make(ErrorCode::Memory, "No OpenCL buffer is available for an overlay");
		}
		out.connected = true;
		out.gpu.api = GpuApi::OpenCL;
		out.gpu.queue = like.gpu.queue;
		out.gpu.handle = buffer->handle();
		out.gpu.desc = pixels.desc();
		out.gpu.rowBytes = static_cast<std::ptrdiff_t>(pixels.rowBytes());
		out.owner = std::move(buffer);
		return Error::none();
	}
#endif
	KernelBackend* backend = KernelEngine::shared().backend(like.gpu.api);
	if (backend == nullptr || !backend->available()) {
		return Error::make(ErrorCode::Unsupported, "No overlay is drawn on this API").with("api", std::string(toString(like.gpu.api)));
	}
	return backend->uploadImage(like, pixels.view(), out);
}

/*! An 8-bit image stretched or squeezed to a width. Each pixel averages the part of the row it covers. */
ImageBuffer withWidth(const ImageBuffer& image, int width)
{
	const int from = image.desc().bounds.width();
	const int height = image.desc().bounds.height();
	ImageDesc desc = image.desc();
	desc.bounds = {0, 0, width, height};
	desc.regionOfDefinition = desc.bounds;
	ImageBuffer out(desc);
	const double step = static_cast<double>(from) / width;
	const double reach = std::max(step, 1.0) / 2;
	const std::size_t channels = componentCount(desc.components);
	const ImageView source = image.view();
	const ImageView target = out.view();
	for (int x = 0; x < width; ++x) {
		const double middle = (x + 0.5) * step;
		const double low = std::max(0.0, middle - reach);
		const double high = std::min(static_cast<double>(from), middle + reach);
		for (int y = 0; y < height; ++y) {
			double sum[4] = {};
			for (int column = static_cast<int>(low); column < from && column < high; ++column) {
				const double part = std::min(high, column + 1.0) - std::max(low, static_cast<double>(column));
				const std::uint8_t* pixel = source.pixel(source.desc.bounds.x1 + column, source.desc.bounds.y1 + y);
				for (std::size_t c = 0; c < channels; ++c) {
					sum[c] += pixel[c] * part;
				}
			}
			for (std::size_t c = 0; c < channels; ++c) {
				target.pixel(x, y)[c] = static_cast<std::uint8_t>(std::lround(sum[c] / (high - low)));
			}
		}
	}
	return out;
}

}  // namespace

Error compositeOver(RenderFrame& frame, const ImageView& overlay, float opacity)
{
	if (frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no image to composite over");
	}
	if (!overlay.valid() || overlay.desc.components == Components::None) {
		return Error::make(ErrorCode::InvalidParameter, "The overlay has no pixels");
	}
	const KernelImage output = stageOutput(frame);
	const RectI limit = frame.args.renderWindow.empty() ? output.bounds() : frame.args.renderWindow.intersect(output.bounds());
	const RectI area = limit.intersect(overlay.desc.bounds);
	const float scale = std::clamp(opacity, 0.0f, 1.0f);
	if (area.empty() || !(scale > 0)) {
		return Error::none();
	}
	PixelStage stage;
	stage.operation = PixelOperation::Over;
	stage.mix = scale;
	stage.original = output;
	stage.destination = output;
	stage.window = area;
	if (!output.isGpu()) {
		stage.image.connected = true;
		stage.image.cpu = overlay;
		return runRenderStage(frame, std::move(stage));
	}
	const ImageBuffer pixels = uploadPixels(overlay, area);
	if (Error e = upload(output, pixels, stage.image)) {
		return e;
	}
	return runRenderStage(frame, std::move(stage));
}

Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, int x, int y)
{
	const std::optional<ImageBuffer> text = textImage(utf8, style, 0);
	if (!text) {
		return Error::make(textRenderingAvailable() ? ErrorCode::InvalidParameter : ErrorCode::Unsupported, "The text has no image");
	}
	ImageView placed = text->view();
	placed.desc.bounds = {x, y, x + placed.desc.bounds.width(), y + placed.desc.bounds.height()};
	placed.desc.regionOfDefinition = placed.desc.bounds;
	return compositeOver(frame, placed);
}

RectD textArea(std::string_view utf8, const TextStyle& style, const Point2D& center)
{
	const std::optional<ImageBuffer> text = textImage(utf8, style, 0);
	if (!text) {
		return {};
	}
	const double width = text->desc().bounds.width();
	const double height = text->desc().bounds.height();
	return {center.x - width / 2, center.y - height / 2, center.x + width / 2, center.y + height / 2};
}

Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, const RectD& area)
{
	if (utf8.empty() || area.empty()) {
		return Error::none();
	}
	const std::optional<ImageBuffer> natural = textImage(utf8, style, 0);
	if (!natural) {
		return Error::make(textRenderingAvailable() ? ErrorCode::InvalidParameter : ErrorCode::Unsupported, "The text has no image");
	}
	const double stated = stageOutput(frame).desc().pixelAspect;
	const double across = frame.args.renderScale.x / (stated > 0 ? stated : 1.0);
	const double up = frame.args.renderScale.y;
	if (!(across > 0) || !(up > 0)) {
		return Error::make(ErrorCode::InvalidParameter, "The render has no scale");
	}
	const RectD pixels{area.x1 * across, area.y1 * up, area.x2 * across, area.y2 * up};
	const double shrink = pixels.height() / natural->desc().bounds.height();
	TextStyle scaled = style;
	scaled.size = std::max(1.0, style.size * shrink);
	std::optional<ImageBuffer> text = textImage(utf8, scaled, 0);
	if (!text) {
		return Error::make(ErrorCode::InvalidParameter, "The text has no image");
	}
	// The rasterizer rounds a size, so a pixel or two of difference is no squeeze.
	const double squeeze = pixels.width() / natural->desc().bounds.width() / shrink;
	if (std::abs(squeeze - 1) > 0.02) {
		text = withWidth(*text, std::max(1, static_cast<int>(std::lround(text->desc().bounds.width() * squeeze))));
	}
	const int width = text->desc().bounds.width();
	const int height = text->desc().bounds.height();
	ImageView placed = text->view();
	const int x = static_cast<int>(std::lround((pixels.x1 + pixels.x2 - width) / 2));
	const int y = static_cast<int>(std::lround((pixels.y1 + pixels.y2 - height) / 2));
	placed.desc.bounds = {x, y, x + width, y + height};
	placed.desc.regionOfDefinition = placed.desc.bounds;
	return compositeOver(frame, placed);
}

OFXGRIP_NAMESPACE_END
