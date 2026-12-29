// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameKernel.hpp
	@brief A Slang kernel that renders a frame, on the CPU or on the GPU the host rendered it on.

	Introduced in OfxGrip 0.5.0. An effect keeps a `FrameKernel` as a member and calls `run` in
	`Effect::render`. The same call serves every render path.
*/
#pragma once

#include <ofxgrip/adapters/aegrip/RenderFrame.hpp>
#include <ofxgrip/gpu/KernelCpu.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>

#include <initializer_list>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! The color a kernel reads and writes. The adapter's frames hold straight color. */
enum class KernelAlpha : std::uint8_t {
	Straight = 0,
	/*! The color times its alpha, which a kernel needs that filters, blends, or composites. The frame is
	    converted around the kernel, on its own device. The kernels of FxGrip and OfxGrip have this form. */
	Premultiplied,
};

/*! What one run of a kernel gets. Each name is a key of the kernel's metadata. */
struct KernelRun {
	using Input = std::pair<std::string_view, Value>;
	/*! An image that shows with its center at another place. */
	struct Placement {
		std::string_view key{};
		Point2D center{};  /*!< In the frame's pixels with y down, as a point parameter gives it. */
		double scale{1};   /*!< 1 shows the image at its own size. 0 or less shows nothing of it. */
	};

	/*! A value for each uniform and constant. */
	std::vector<Input> inputs{};
	/*! The layers for the textures without a key, in order. */
	std::vector<LayerRequest> sources{LayerRequest{1}};
	/*! The layers for the textures of an `imageref` and of the kernel's `frames`. One left out is transparent. */
	std::vector<std::pair<std::string_view, LayerRequest>> layers{};
	/*! Pictures the effect made, for an `imageref`, a gradient (`gradientImage`), or curves (`curveSetImage`).
	    The numbers reach the kernel as they are. The size of a picture with a render scale of 1 is in
	    full-resolution pixels. */
	std::vector<std::pair<std::string_view, std::shared_ptr<const ImageBuffer>>> pictures{};
	std::vector<Placement> placements{};
};

/*! A kernel with its builds. Constant after it is made, and safe on several threads at once. */
class FrameKernel {
public:
	/*! A value by the key of the kernel's metadata. */
	using Input = KernelRun::Input;

	/*! Takes a kernel that `ofxgrip_add_kernels` embedded: `FrameKernel(OFXGRIP_KERNEL(Name))`. */
	explicit FrameKernel(const EmbeddedKernel& kernel, KernelAlpha alpha = KernelAlpha::Straight);
	FrameKernel(const FrameKernel&) = delete;
	FrameKernel& operator=(const FrameKernel&) = delete;

	/*! Whether the kernel has a build for an API. `None` is the CPU. */
	bool runsOn(GpuApi api) const noexcept { return programs_.resolveOn(api); }
	/*! Whether this machine runs the kernel on an API. The log gets the reason for a no. */
	bool loadsOn(GpuApi api, LogService* log) const;

	/*! Computes the frame's area.

		@param inputs A value for each uniform and constant that the kernel binds to a key. A key in
		              `pixelUnits` takes a length at full resolution, or a point as the frame's
		              parameters give it. The kernel gets both in OpenFX's pixels, with y up.
		@param sources The layers for the kernel's textures, in order.

		A wrong or missing key is a mistake in the effect's code and throws. */
	Error run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources = {LayerRequest{1}}) const;
	/*! The same for a kernel with images of its own. */
	Error run(const RenderFrame& frame, const KernelRun& given) const;

	/*! Collects the kernels that are made on this thread while the object lives, so the adapter knows an
	    effect's kernels. The framework uses it. */
	class Collector {
	public:
		Collector() noexcept;
		~Collector();
		Collector(const Collector&) = delete;
		Collector& operator=(const Collector&) = delete;
		std::vector<const FrameKernel*> kernels;

	private:
		Collector* outer_;
	};

private:
	KernelPrograms programs_;
	KernelAlpha alpha_;
};

OFXGRIP_AEGRIP_NAMESPACE_END
