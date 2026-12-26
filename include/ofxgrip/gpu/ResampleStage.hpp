// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ResampleStage.hpp
	@brief Draws an image through a matrix, on CPU frames and on the frames of a kernel backend.

	Introduced in OfxGrip 0.5.0. A sample outside the image reads zero. Where the matrix shrinks the
	image, the stage averages several samples per pixel.
*/
#pragma once

#include <ofxgrip/core/Error.hpp>
#include <ofxgrip/core/Image.hpp>
#include <ofxgrip/core/Services.hpp>
#include <ofxgrip/core/Transform2D.hpp>
#include <ofxgrip/gpu/KernelEngine.hpp>

#include <functional>

OFXGRIP_NAMESPACE_BEGIN

/*! The values are the filter numbers of the kernels. */
enum class ResampleFilter : std::uint8_t {
	Nearest = 0,
	Bilinear,
	/*! Catmull-Rom, which keeps the image's own pixels where the matrix moves it by whole ones. It
	    may leave the range of the image at a hard edge. */
	Cubic,
};

/*! The pixels around a position a filter reads, in each direction. */
int resampleReach(ResampleFilter filter) noexcept;

struct ResampleStage {
	KernelImage image;
	/*! Not `image`. It has the image's components. */
	KernelImage destination;
	/*! From a destination pixel to a pixel of the image. A pixel's center is at a half. */
	Transform2D sourceFromDestination;
	ResampleFilter filter{ResampleFilter::Cubic};
	RectI window;                          /*!< The pixels to write. Empty is the whole destination. */
	ThreadingService* threading{nullptr};  /*!< For a CPU frame. Null runs on the calling thread. */
	std::function<bool()> abort;           /*!< Polled between bands of a CPU frame. */
};

/*! The samples per pixel, along one side of a square, the stage takes over a window. 1 to 8. */
int resampleGrid(const ResampleStage& stage, const RectI& window) noexcept;

/*! Runs a stage on the kernel engine's backend for the destination's API. */
Error runResampleStage(const ResampleStage& stage);

/*! Whether `runResampleStage` serves the API on this machine. `None` is the CPU. */
bool resampleStageRunsOn(GpuApi api) noexcept;

OFXGRIP_NAMESPACE_END
