// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderStage.hpp
	@brief Runs a pixel or a resampling stage on the images of a render, wherever the host put them.

	Introduced in OfxGrip 0.5.0. A component uses it for its part of a render. The images are CPU,
	Metal, OpenCL, or CUDA frames, and all of one render's are of one kind.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/gpu/PixelStage.hpp>
#include <ofxgrip/gpu/ResampleStage.hpp>
#include <ofxgrip/ofx/effect/RenderFrame.hpp>

#include <memory>

OFXGRIP_NAMESPACE_BEGIN

/*! An input as a stage reads it. Null and unconnected inputs read zero. */
KernelImage stageImage(const InputImage* input);
/*! The render's output. */
KernelImage stageOutput(const RenderFrame& frame);

/*! Runs `stage` with the threads, the abort, and the render scale of `frame`. A stage without an
    image and a destination works on the frame's output in place, over the render window. */
Error runRenderStage(RenderFrame& frame, PixelStage stage);
/*! The same for a resampling stage. A stage without a destination writes the frame's output, over the
    render window. Straight color is multiplied by its alpha for the resampling and divided after it. */
Error runRenderStage(RenderFrame& frame, ResampleStage stage);
/*! Makes the output transparent over the render window. */
Error clearOutput(RenderFrame& frame);

/*! Whether `runRenderStage` serves the API on this machine. */
bool renderStageRunsOn(GpuApi api) noexcept;

/*! An image the size of `like`, on its device, for a stage to write.
    @discussion A CPU and an OpenCL image have `like`'s format. A Metal and a CUDA image are 32-bit
    float RGBA. `out.owner` keeps the pixels until the last holder lets go and the GPU is done. */
Error makeStageImage(const KernelImage& like, KernelImage& out);
/*! The same with the pixels of `bounds` alone, for a stage that needs a part of the image. Introduced in
    OfxGrip 0.5.0. */
Error makeStageImage(const KernelImage& like, const RectI& bounds, KernelImage& out);

/*! Replaces a straight RGBA image with a copy that is premultiplied and says so, for a stage that adds
    pixels up. Any other image stays. `part`, unless empty, is all of the image the copy holds. Introduced
    in OfxGrip 0.5.0. */
Error premultiplyStageImage(RenderFrame& frame, KernelImage& image, const RectI& part = {});

/*! Points an input at an image a stage wrote. */
void replacePixels(InputImage& input, const KernelImage& image);

OFXGRIP_NAMESPACE_END
