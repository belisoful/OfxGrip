// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelImageEffect.hpp
	@brief The base of a filter whose parameters, extra inputs, and render come from Slang kernels.

	Introduced in OfxGrip 0.5.0. The effect declares each GPU on which this machine runs every kernel.
	An effect that adds nothing needs no more than its label.

	@code
	OFXGRIP_DECLARE_KERNEL(Glow);

	class Glow final : public ofxgrip::KernelImageEffect {
	public:
		Glow() : KernelImageEffect(kernels()) {}

	protected:
		void configure(ofxgrip::EffectDescriptor& effect) override { effect.label = "Glow"; }

	private:
		static const ofxgrip::KernelPrograms& kernels()
		{
			static const ofxgrip::KernelPrograms programs({ofxgrip::kernelRecordFor(OFXGRIP_KERNEL(Glow))});
			return programs;
		}
	};
	@endcode
*/
#pragma once

#include <ofxgrip/ofx/archetypes/FilterEffect.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

class KernelImageEffect : public FilterEffect {
public:
	/*! The kernels outlive the effect. The first is the one `filter` runs. */
	explicit KernelImageEffect(const KernelPrograms& kernels) : kernels_(kernels) {}
	const KernelPrograms& kernels() const noexcept { return kernels_; }
	/*! The frames the kernels declare. An override that adds to them starts from this answer. */
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	/*! The source, the images the kernels place, and their draw areas. The host's default without
	    either. */
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	/*! The part of each placed image the render shows. */
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;

protected:
	/*! Adds to what the kernels declare. The clips of a kernel's `imageref` records are there. */
	void declare(ContextDescriptor& context) override { (void)context; }
	/*! Runs the primary kernel. */
	Error filter(RenderFrame& frame, const InputImage& source) override;

	/*! Runs a kernel over the frame. `values` replaces the snapshot's. */
	Error runKernel(RenderFrame& frame, std::string_view name, const KernelValueMap* values = nullptr);
	/*! Changes a dispatch before it runs. A chain clears `dispatch.color` for a pass that reads
	    another pass's result. */
	virtual void prepareDispatch(KernelDispatch& dispatch, const KernelProgram& program) const { (void)dispatch; (void)program; }
	/*! The clips the kernels' textures without a key read, in order. The default is every clip that
	    has no kernel's key and is no mask. */
	virtual std::vector<std::string> kernelSources() const;
	/*! The backend for CPU frames (`openCpuAccelerator`). */
	virtual GpuApi cpuAccelerator() const { return GpuApi::None; }

	void prepare(EffectDescriptor& effect) override;
	void prepareContext(ContextDescriptor& context) override;
	void conclude(EffectDescriptor& effect) override;

private:
	const KernelPrograms& kernels_;
	GpuApi accelerator_{GpuApi::None};
};

OFXGRIP_NAMESPACE_END
