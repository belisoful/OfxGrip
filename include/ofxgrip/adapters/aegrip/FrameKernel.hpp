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
#include <string_view>
#include <utility>
#include <vector>

OFXGRIP_AEGRIP_NAMESPACE_BEGIN

/*! A kernel with its builds. Constant after it is made, and safe on several threads at once. */
class FrameKernel {
public:
	/*! A value by the key of the kernel's metadata. */
	using Input = std::pair<std::string_view, Value>;

	/*! Takes a kernel that `ofxgrip_add_kernels` embedded: `FrameKernel(OFXGRIP_KERNEL(Name))`. */
	explicit FrameKernel(const EmbeddedKernel& kernel);
	FrameKernel(const FrameKernel&) = delete;
	FrameKernel& operator=(const FrameKernel&) = delete;

	/*! Whether the kernel has a build for an API. `None` is the CPU. */
	bool runsOn(GpuApi api) const noexcept { return programs_.resolveOn(api); }
	/*! Whether this machine runs the kernel on an API. The log gets the reason for a no. */
	bool loadsOn(GpuApi api, LogService* log) const { return runsOn(api) && programs_.loadOn(api, log); }

	/*! Computes the frame's area.

		@param inputs A value for each uniform and constant that the kernel binds to a key. A key in
		              `pixelUnits` takes a length at full resolution, or a point as the frame's
		              parameters give it. The kernel gets both in OpenFX's pixels, with y up.
		@param sources The layers for the kernel's textures, in order.

		A wrong or missing key is a mistake in the effect's code and throws. */
	Error run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources = {LayerRequest{1}}) const;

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
};

OFXGRIP_AEGRIP_NAMESPACE_END
