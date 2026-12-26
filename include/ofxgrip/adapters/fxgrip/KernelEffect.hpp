// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelEffect.hpp
	@brief The effect base whose parameters, clips, capabilities, and render come from Slang
	       kernels built against the GripKernel module.

	Introduced in OfxGrip 0.4.0. This is FxGrip's `FxGripKernelEffect` on OpenFX. A factory
	takes a base manifest and the kernels `ofxgrip_add_kernels` embedded, scans each kernel's
	metadata block for its parameters, adds a clip for each `imageref` record, declares to the
	host the GPU paths on which every kernel resolves, and parses each build's reflection layout
	once. A render packs the snapshot's values, binds the clips, and dispatches the primary
	kernel on the frame's backend (`runKernel`).

	Color. A kernel's metadata names the colourspace it computes in (`KernelColorSpace`). When
	the render snapshot names the colourspace of the frames, the dispatch carries the
	conversion into the kernel's space and back, and the engine runs it around the kernel. The
	snapshot names one only for an effect whose manifest declares `colorManagement`. Such an
	effect declares a GPU path only where the conversion kernel also runs. An effect that chains
	kernels clears `dispatch.color` in `onPrepareDispatch` for a pass that reads another pass's
	result.
*/
#pragma once

#include <ofxgrip/adapters/fxgrip/Namespace.hpp>
#include <ofxgrip/adapters/fxgrip/Effect.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>

#include <memory>
#include <map>
#include <string>
#include <vector>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

/*! One kernel, with its records as manifest parameters. */
struct CompiledKernel : KernelProgram {
	std::vector<ParameterSpec> parameters;
};

/*! The kernels of one effect, shared by every instance. */
class KernelSet {
public:
	/*! Adds a kernel and parses its builds for every API it has an implementation for on this
	    host family and OS. The first kernel is the primary kernel. */
	Error add(const KernelRecord& record, std::string_view hostFamily = {}, std::string_view os = currentOsName());
	const std::vector<CompiledKernel>& kernels() const noexcept { return kernels_; }
	const CompiledKernel* find(std::string_view name) const noexcept;
	const CompiledKernel* primary() const noexcept { return kernels_.empty() ? nullptr : &kernels_.front(); }
	const KernelCatalog& catalog() const noexcept { return programs_.catalog(); }
	/*! The kernels as the native layer runs them. Introduced in OfxGrip 0.5.0. */
	const KernelPrograms& programs() const noexcept { return programs_; }
	/*! The parameters every kernel declares, in kernel order. Fails on a duplicate ID or key. */
	Error collectParameters(std::vector<ParameterSpec>& out) const;
	/*! The clips the `imageref` records declare, named by their keys. */
	std::vector<ClipSpec> imageClips() const;

private:
	KernelPrograms programs_;
	std::vector<CompiledKernel> kernels_;
};

/*! The effect. A subclass can override `render` to run several kernels through
    `dispatchKernel`, or `onPrepareDispatch` to adjust one dispatch. */
class KernelEffect : public Effect {
public:
	/*! Renders the primary kernel. */
	Error render(RenderContext& context) override;
	/*! Names the frames the kernels declare. An override that adds to them starts from this
	    answer. Introduced in OfxGrip 0.5.0. */
	Error onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override;
	/*! The sources, the images the kernels place, and their draw areas. Introduced in OfxGrip 0.5.0. */
	Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled) override;
	/*! The part of each placed image the render shows. Introduced in OfxGrip 0.5.0. */
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled) override;
	/*! Runs one kernel over the render context. `values` replaces `kernelValues` when
	    given. The destination is the context's output; the sources are the context's inputs in
	    clip order, with the `imageref` clips and the declared frames bound by key. */
	Error dispatchKernel(RenderContext& context, std::string_view kernel, const KernelValueMap* values = nullptr);
	/*! Sets what a kernel's `values` array declares, with `setKernelValue`, or changes the value of a
	    parameter. `values` starts with the snapshot's. The render, the regions, and the frames call
	    it. FxGrip's `shaderValuesAtTime:`. Introduced in OfxGrip 0.5.0. */
	virtual void onKernelValues(const KernelProgram& kernel, const RenderSnapshot& snapshot, KernelValueMap& values);
	/*! Makes the images of a kernel's `imageref` values, with `setKernelImage`. The render calls it, and
	    so does the region of definition when a placement shows one. FxGrip's `keyedTextures:`.
	    Introduced in OfxGrip 0.5.0. */
	virtual void onKernelImages(const KernelProgram& kernel, const RenderSnapshot& snapshot, KernelImageMap& images);
	/*! The values a kernel runs with: the snapshot's, after `onKernelValues`. Introduced in OfxGrip
	    0.5.0. */
	KernelValueMap kernelValues(const KernelProgram& kernel, const RenderSnapshot& snapshot);
	/*! Edits a dispatch before it runs. The default does nothing. */
	virtual void onPrepareDispatch(KernelDispatch& dispatch, const CompiledKernel& kernel);
	const KernelSet* kernels() const noexcept { return kernels_; }
	/*! Set by the factory before the instance attaches. */
	void setKernels(const KernelSet* kernels) noexcept { kernels_ = kernels; }
	/*! The backend that runs the kernels when the host renders CPU frames; `None` is the CPU
	    backend. Set by the factory before the instance attaches. Introduced in OfxGrip 0.5.0. */
	GpuApi cpuAccelerator() const noexcept { return cpuAccelerator_; }
	void setCpuAccelerator(GpuApi api) noexcept { cpuAccelerator_ = api; }

private:
	const KernelSet* kernels_{nullptr};
	GpuApi cpuAccelerator_{GpuApi::None};
};

/*! The factory: builds the manifest from a base and the kernels, and creates instances. */
class KernelEffectFactory : public EffectFactory {
public:
	/*! `base` carries the identity, version, base clips, and parameters the kernels do not
	    declare. The kernel parameters append after them. A kernel that declares frames gives
	    `Source` temporal access. Every context of the manifest then needs that clip, and `error`
	    says so when one lacks it. */
	KernelEffectFactory(EffectManifest base, std::vector<KernelRecord> kernels);
	const EffectManifest& manifest() const override { return manifest_; }
	/*! The manifest assembly's failure, if any. Describe reports it. */
	const Error& error() const noexcept { return error_; }
	const KernelSet& kernels() const noexcept { return kernels_; }
	/*! Names the backend that runs the kernels when the host renders CPU frames. `Vulkan`
	    uploads the frames to OfxGrip's own Vulkan device, and runs when the kernel has a SPIR-V
	    build and a device opens; the CPU backend runs otherwise, and after a failed accelerated
	    dispatch. The default is `None`. The environment variable `OFXGRIP_KERNEL_ACCELERATOR`
	    (`vulkan` or `none`), read at the load action, overrides the setting. Introduced in
	    OfxGrip 0.5.0. */
	void setCpuAccelerator(GpuApi api) noexcept { cpuAccelerator_ = api; }
	GpuApi cpuAccelerator() const noexcept { return cpuAccelerator_; }
	void onLoad(const HostProfile& profile, LogService& log) override;

protected:
	/*! Sets the kernel set on a fresh instance. Subclasses call it from `create`. */
	std::unique_ptr<Effect> finish(std::unique_ptr<KernelEffect> effect);

private:
	/*! Gives `Source` temporal access when a kernel declares frames. */
	Error declareFrames();

	EffectManifest manifest_;
	KernelSet kernels_;
	Error error_;
	GpuApi cpuAccelerator_{GpuApi::None};
};

/*! A factory that default-constructs a kernel effect class. */
template <typename E>
class KernelEffectFactoryFor final : public KernelEffectFactory {
public:
	KernelEffectFactoryFor(EffectManifest base, std::vector<KernelRecord> kernels) : KernelEffectFactory(std::move(base), std::move(kernels)) {}
	std::unique_ptr<Effect> create() override { return finish(std::make_unique<E>()); }
};

using ofxgrip::registerKernelBackends;

OFXGRIP_FXGRIP_NAMESPACE_END
