// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/RenderComposite.hpp>

#include <ofxgrip/ofx/effect/RenderStage.hpp>

#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#endif

#include <algorithm>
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

OFXGRIP_NAMESPACE_END
