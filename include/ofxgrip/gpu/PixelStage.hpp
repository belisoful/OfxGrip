// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PixelStage.hpp
	@brief One operation on every pixel of a frame: the stage the blocks of a native effect run.

	Introduced in OfxGrip 0.5.0. A CPU frame is worked on in place, at its own depth. A Metal or a
	CUDA frame runs `kernels/GripPixelStage.slang`, and an OpenCL frame runs the kernel of
	`OpenCLPixelStage.hpp`. The three compute the same values.

	An image reads as RGBA. An RGB image has an alpha of 1, and an Alpha image is black. A pixel
	outside an image, or in an unconnected one, reads zero.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>

#include <array>
#include <functional>

OFXGRIP_NAMESPACE_BEGIN

/*! The values are the operation numbers of the kernels. */
enum class PixelOperation : std::uint8_t {
	Copy = 0,
	/*! Multiplies the color by the alpha. */
	Premultiply,
	/*! Divides the color by the alpha. A pixel with an alpha of 0 keeps its color. */
	Unpremultiply,
	/*! Blends from `original` to `image`, per channel, by the mix and the mask. */
	Blend,
	/*! Composites `image` over `original` with source-over. Both hold premultiplied color. The mix and
	    the mask scale the image, and the channels are not read. */
	Over,
};

struct PixelStage {
	PixelOperation operation{PixelOperation::Copy};
	KernelImage image;
	KernelImage original;
	/*! Its alpha, held to 0 and 1, scales the mix. An unconnected mask covers nothing. */
	KernelImage mask;
	bool masked{false};
	bool invertMask{false};
	float mix{1};
	/*! 0 keeps the channel of `original`. In the order red, green, blue, alpha. */
	std::array<float, 4> channels{1, 1, 1, 1};
	/*! May be `image`. */
	KernelImage destination;
	RectI window;                          /*!< The pixels to write. Empty is the whole destination. */
	Point2D pixelScale{1, 1};
	ThreadingService* threading{nullptr};  /*!< For a CPU frame. Null runs on the calling thread. */
	std::function<bool()> abort;           /*!< Polled between bands of a CPU frame. */
};

/*! Runs a stage on CPU frames, or on the kernel engine's backend for the destination's API. */
Error runPixelStage(const PixelStage& stage);

/*! Whether `runPixelStage` serves the API on this machine. `None` is the CPU. */
bool pixelStageRunsOn(GpuApi api) noexcept;

OFXGRIP_NAMESPACE_END
