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

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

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
	out = KernelImage{};
	if (!like.isGpu()) {
		auto buffer = std::make_shared<ImageBuffer>(like.cpu.desc);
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
		const std::size_t rowBytes = like.gpu.desc.minimumRowBytes();
		auto buffer = std::make_shared<opencl::OpenCLBuffer>(context->scratch(rowBytes * static_cast<std::size_t>(like.gpu.desc.bounds.height())));
		if (!buffer->valid()) {
			return Error::make(ErrorCode::Memory, "No OpenCL buffer is available for a stage's image");
		}
		out.connected = true;
		out.gpu = like.gpu;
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
	if (Error e = backend->makeScratch(like, like.bounds(), out)) {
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

void replacePixels(InputImage& input, const KernelImage& image)
{
	input.gpu = image.gpu;
	input.view = image.isGpu() ? ImageView{} : image.cpu;
	if (image.isGpu()) {
		input.view.desc = image.gpu.desc;
	}
}

OFXGRIP_NAMESPACE_END
