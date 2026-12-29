// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/effect/RenderStage.hpp>

#if defined(OFXGRIP_HAS_METAL)
#include <ofxgrip/gpu/MetalBackend.hpp>
#endif
#if defined(OFXGRIP_HAS_OPENCL)
#include <ofxgrip/gpu/OpenCLBackend.hpp>
#include <ofxgrip/gpu/OpenCLPixelStage.hpp>
#include <ofxgrip/gpu/OpenCLResampleStage.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The pixels of the image a resampling stage reads. The whole image where they are not known. */
RectI readBy(const ResampleStage& stage)
{
	const RectI whole = stage.image.bounds();
	const RectI window = stage.window.empty() ? stage.destination.bounds() : stage.window;
	const std::optional<RectD> read = stage.sourceFromDestination.bounds({static_cast<double>(window.x1), static_cast<double>(window.y1), static_cast<double>(window.x2), static_cast<double>(window.y2)});
	if (!read) {
		return whole;
	}
	const double reach = resampleReach(stage.filter);
	const RectD wanted = grownByPixels(*read, {reach, reach}, {1, 1});
	RectI part;
	part.x1 = static_cast<int>(std::floor(std::clamp(wanted.x1, static_cast<double>(whole.x1), static_cast<double>(whole.x2))));
	part.y1 = static_cast<int>(std::floor(std::clamp(wanted.y1, static_cast<double>(whole.y1), static_cast<double>(whole.y2))));
	part.x2 = static_cast<int>(std::ceil(std::clamp(wanted.x2, static_cast<double>(whole.x1), static_cast<double>(whole.x2))));
	part.y2 = static_cast<int>(std::ceil(std::clamp(wanted.y2, static_cast<double>(whole.y1), static_cast<double>(whole.y2))));
	return part.empty() ? whole : part;
}

}  // namespace

KernelImage stageImage(const InputImage* input)
{
	KernelImage image;
	if (input != nullptr && input->connected) {
		image.connected = true;
		image.gpu = input->gpu;
		image.cpu = input->view;
	}
	return image;
}

KernelImage stageOutput(const RenderFrame& frame)
{
	KernelImage image;
	image.connected = true;
	image.gpu = frame.outputGpu;
	image.cpu = frame.output;
	return image;
}

Error runRenderStage(RenderFrame& frame, PixelStage stage)
{
	if (frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no images for a pixel stage");
	}
	if (!stage.destination.connected) {
		stage.destination = stageOutput(frame);
		stage.window = frame.args.renderWindow;
	}
	if (!stage.image.connected) {
		stage.image = stage.destination;
	}
	stage.pixelScale = frame.args.renderScale;
	stage.threading = &frame.threading();
	stage.abort = [&frame] { return frame.abortRequested(); };
#if defined(OFXGRIP_HAS_OPENCL)
	if (stage.destination.isGpu() && stage.destination.gpu.api == GpuApi::OpenCL) {
		return opencl::openCLPixelStage(stage);
	}
#endif
	return runPixelStage(stage);
}

Error runRenderStage(RenderFrame& frame, ResampleStage stage)
{
	if (frame.args.openGLEnabled) {
		return Error::make(ErrorCode::Unsupported, "An OpenGL render has no images for a resampling stage");
	}
	if (!stage.destination.connected) {
		stage.destination = stageOutput(frame);
		stage.window = frame.args.renderWindow;
	}
	// A mean of straight colors counts the color of transparent pixels. The result is straight again, also
	// where the host calls its output premultiplied: `Unpremultiply` multiplies that output after the effect.
	if (stage.image.connected && stage.filter != ResampleFilter::Nearest && stage.image.desc().premultiplication == Premultiplication::Unpremultiplied && stage.image.desc().components == Components::RGBA && stage.destination.desc().components == Components::RGBA) {
		if (Error e = premultiplyStageImage(frame, stage.image, readBy(stage))) {
			return e;
		}
		PixelStage divide;
		divide.operation = PixelOperation::Unpremultiply;
		divide.image = stage.destination;
		divide.destination = stage.destination;
		divide.window = stage.window;
		if (Error e = runRenderStage(frame, std::move(stage))) {
			return e;
		}
		return runRenderStage(frame, std::move(divide));
	}
	stage.threading = &frame.threading();
	stage.abort = [&frame] { return frame.abortRequested(); };
#if defined(OFXGRIP_HAS_OPENCL)
	if (stage.destination.isGpu() && stage.destination.gpu.api == GpuApi::OpenCL) {
		return opencl::openCLResampleStage(stage);
	}
#endif
	return runResampleStage(stage);
}

Error clearOutput(RenderFrame& frame)
{
	// A blend with nothing, entirely.
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.mix = 0;
	return runRenderStage(frame, std::move(stage));
}

bool renderStageRunsOn(GpuApi api) noexcept
{
#if defined(OFXGRIP_HAS_OPENCL)
	if (api == GpuApi::OpenCL) {
		return true;
	}
#endif
	return pixelStageRunsOn(api) && resampleStageRunsOn(api);
}

Error makeStageImage(const KernelImage& like, KernelImage& out)
{
	return makeStageImage(like, like.bounds(), out);
}

Error makeStageImage(const KernelImage& like, const RectI& bounds, KernelImage& out)
{
	out = KernelImage{};
	if (!like.isGpu()) {
		ImageDesc desc = like.cpu.desc;
		desc.bounds = bounds;
		auto buffer = std::make_shared<ImageBuffer>(desc);
		out.connected = true;
		out.cpu = buffer->view();
		out.owner = std::move(buffer);
		return Error::none();
	}
#if defined(OFXGRIP_HAS_OPENCL)
	if (like.gpu.api == GpuApi::OpenCL) {
		const std::shared_ptr<opencl::OpenCLContext> context = opencl::OpenCLContext::forQueue(like.gpu.queue);
		if (!context) {
			return Error::make(ErrorCode::MissingHostFeature, "The host passed no OpenCL command queue");
		}
		ImageDesc desc = like.gpu.desc;
		desc.bounds = bounds;
		const std::size_t rowBytes = desc.minimumRowBytes();
		auto buffer = std::make_shared<opencl::OpenCLBuffer>(context->scratch(rowBytes * static_cast<std::size_t>(bounds.height())));
		if (!buffer->valid()) {
			return Error::make(ErrorCode::Memory, "No OpenCL buffer is available for a stage's image");
		}
		out.connected = true;
		out.gpu = like.gpu;
		out.gpu.desc = desc;
		out.gpu.handle = buffer->handle();
		out.gpu.rowBytes = static_cast<std::ptrdiff_t>(rowBytes);
		out.gpu.needsIntermediateCopy = false;
		// The pool belongs to the context.
		out.owner = std::shared_ptr<void>(buffer.get(), [context, buffer](void*) mutable { buffer.reset(); });
		return Error::none();
	}
#endif
	KernelBackend* backend = KernelEngine::shared().backend(like.gpu.api);
	if (backend == nullptr) {
		return Error::make(ErrorCode::Unsupported, "No stage's image is made on this API").with("api", std::string(toString(like.gpu.api)));
	}
	if (Error e = backend->makeScratch(like, bounds, out)) {
		return e;
	}
#if defined(OFXGRIP_HAS_METAL)
	if (like.gpu.api == GpuApi::Metal) {
		// The effect's own command buffers may still read the pixels when the render returns. A
		// command buffer after them on the queue keeps the pixels out of the pool until they are done.
		out.owner = std::shared_ptr<void>(out.owner.get(), [owner = out.owner, queue = like.gpu.queue](void*) mutable {
			if (const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::forQueue(queue)) {
				metal::MetalCommandBuffer last = context->commandBuffer();
				if (last.valid()) {
					last.retain(*std::static_pointer_cast<metal::MetalBuffer>(owner));
					static_cast<void>(last.commit());
				}
			}
			owner.reset();
		});
	}
#endif
	return Error::none();
}

Error premultiplyStageImage(RenderFrame& frame, KernelImage& image, const RectI& part)
{
	if (!image.connected || image.desc().premultiplication != Premultiplication::Unpremultiplied || image.desc().components != Components::RGBA) {
		return Error::none();
	}
	PixelStage stage;
	stage.operation = PixelOperation::Premultiply;
	stage.image = image;
	if (Error e = makeStageImage(image, part.empty() ? image.bounds() : part, stage.destination)) {
		return e;
	}
	stage.destination.cpu.desc.premultiplication = Premultiplication::Premultiplied;
	stage.destination.gpu.desc.premultiplication = Premultiplication::Premultiplied;
	const KernelImage copy = stage.destination;
	if (Error e = runRenderStage(frame, std::move(stage))) {
		return e;
	}
	image = copy;
	return Error::none();
}

void replacePixels(InputImage& input, const KernelImage& image)
{
	input.gpu = image.gpu;
	input.view = image.isGpu() ? ImageView{} : image.cpu;
	if (image.isGpu()) {
		input.view.desc = image.gpu.desc;
	}
}

OFXGRIP_NAMESPACE_END
