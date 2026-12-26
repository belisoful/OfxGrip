// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelImageEffect.hpp
	@brief The bases of a filter, a generator, and a transition whose parameters, extra inputs, and
	       render come from Slang kernels.

	Introduced in OfxGrip 0.5.0. The effect declares each GPU on which this machine runs every kernel.
	An effect that adds nothing needs no more than its label.

	- `KernelImageEffect` → a filter. Its first kernel's texture without a key is `Source`.
	- `KernelImageGenerator` → a generator. The `GeneratorExtent` block gives the image its size.
	- `KernelTransitionEffect` → a transition. The first two textures without a key are `SourceFrom`
	  and `SourceTo`. A number `transition` in the metadata's `values` array gets the amount.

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
#include <ofxgrip/ofx/archetypes/GeneratorEffect.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>
#include <ofxgrip/ofx/archetypes/TransitionEffect.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

OFXGRIP_NAMESPACE_BEGIN

/*! What the bases below share: the kernels' part of the description, the regions, the frames, and the
    render. */
template <typename Base>
class KernelArchetype : public Base {
public:
	/*! The kernels outlive the effect. The first is the primary one. */
	explicit KernelArchetype(const KernelPrograms& kernels) : kernels_(kernels) {}
	const KernelPrograms& kernels() const noexcept { return kernels_; }
	/*! The frames the kernels declare. An override that adds to them starts from this answer. */
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	/*! The source, the images the kernels place, and their draw areas. The answer of the base and of
	    the blocks stands without either. */
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	/*! The part of each placed image the render shows. */
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;

protected:
	/*! Adds to what the kernels declare. The clips of a kernel's `imageref` records are there. */
	void declare(ContextDescriptor& context) override { (void)context; }
	/*! Runs the primary kernel. */
	Error runPrimary(RenderFrame& frame, const KernelValueMap* values = nullptr);

	/*! Sets what a kernel's `values` array declares, with `setKernelValue`, or changes the value of a
	    parameter. `values` starts with the snapshot's. The render, the regions, and the frames call it. */
	virtual void computeValues(const KernelProgram& program, const RenderSnapshot& snapshot, KernelValueMap& values) const { (void)program; (void)snapshot; (void)values; }
	/*! Makes the images of a kernel's `imageref` values, with `setKernelImage`. The render calls it, and
	    so does the region of definition when a placement shows one. */
	virtual void computeImages(const KernelProgram& program, const RenderSnapshot& snapshot, KernelImageMap& images) const { (void)program; (void)snapshot; (void)images; }
	/*! The values a kernel runs with: the snapshot's, after `computeValues`. */
	KernelValueMap kernelValues(const KernelProgram& program, const RenderSnapshot& snapshot) const;
	/*! Runs a kernel over the frame. `values` replaces `kernelValues`, and a chain that changes some of
	    them starts from there. */
	Error runKernel(RenderFrame& frame, std::string_view name, const KernelValueMap* values = nullptr);
	/*! Changes a dispatch before it runs. A chain clears `dispatch.color` for a pass that reads
	    another pass's result. */
	virtual void prepareDispatch(KernelDispatch& dispatch, const KernelProgram& program) const { (void)dispatch; (void)program; }
	/*! The clips the kernels' textures without a key read, in order. The default is every clip that
	    has no kernel's key and is no mask. */
	virtual std::vector<std::string> kernelSources() const;
	/*! The backend for CPU frames (`openCpuAccelerator`). */
	virtual GpuApi cpuAccelerator() const { return GpuApi::None; }
	/*! The extent an effect without a source clip starts from. The default is the project's. */
	virtual RectD emptyExtent(const RenderSnapshot& snapshot);

	void prepare(EffectDescriptor& effect) override;
	void prepareContext(ContextDescriptor& context) override;
	void conclude(EffectDescriptor& effect) override;

private:
	const KernelPrograms& kernels_;
	GpuApi accelerator_{GpuApi::None};
};

extern template class KernelArchetype<FilterEffect>;
extern template class KernelArchetype<GeneratorEffect>;
extern template class KernelArchetype<TransitionEffect>;

class KernelImageEffect : public KernelArchetype<FilterEffect> {
public:
	using KernelArchetype::KernelArchetype;

protected:
	/*! Runs the primary kernel. */
	Error filter(RenderFrame& frame, const InputImage& source) override;
};

class KernelImageGenerator : public KernelArchetype<GeneratorEffect> {
public:
	using KernelArchetype::KernelArchetype;

protected:
	/*! Runs the primary kernel. */
	Error render(RenderFrame& frame) override;
	/*! The size the user picks, or the project's. */
	RectD emptyExtent(const RenderSnapshot& snapshot) override;
};

class KernelTransitionEffect : public KernelArchetype<TransitionEffect> {
public:
	using KernelArchetype::KernelArchetype;

protected:
	/*! Runs the primary kernel. */
	Error blend(RenderFrame& frame, const InputImage& from, const InputImage& to, double amount) override;
};

OFXGRIP_NAMESPACE_END
