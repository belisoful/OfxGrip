// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/KernelImageEffect.hpp>

OFXGRIP_NAMESPACE_BEGIN

void KernelImageEffect::prepare(EffectDescriptor& effect)
{
	if (kernels_.error()) {
		throw OfxGripException(kernels_.error());
	}
	if (effect.log != nullptr) {
		kernels_.logFailures(*effect.log);
	}
	effect.cpuRender = kernels_.resolveOn(GpuApi::None);
	effect.metalRender = kernels_.resolveOn(GpuApi::Metal);
	effect.cudaRender = kernels_.resolveOn(GpuApi::Cuda);
	effect.openCLRender = kernels_.resolveOn(GpuApi::OpenCL);
}

void KernelImageEffect::conclude(EffectDescriptor& effect)
{
	for (const auto& [api, declared] : {std::pair{GpuApi::Metal, &effect.metalRender}, std::pair{GpuApi::Cuda, &effect.cudaRender}, std::pair{GpuApi::OpenCL, &effect.openCLRender}}) {
		*declared = *declared && kernels_.loadOn(api, effect.log) && (!effect.colourManagement || kernelsConvertColorOn(api, effect.log));
	}
	effect.cudaStream = effect.cudaStream && effect.cudaRender;
}

void KernelImageEffect::prepareContext(ContextDescriptor& context)
{
	declareKernels(context, kernels_);
	if (context.purpose() == DescribePurpose::Instance) {
		accelerator_ = openCpuAccelerator(cpuAccelerator(), nullptr);
	}
}

std::optional<ClipFrames> KernelImageEffect::framesNeeded(Time time, const RenderSnapshot& snapshot)
{
	return kernelFramesNeeded(kernels_, time, snapshot.info(), [&](const KernelProgram& program) { return kernelValues(program, snapshot); });
}

std::optional<RectD> KernelImageEffect::regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	return kernelRegionOfDefinition(kernels_, kernelSources(), [&](const std::string& name) { return clip(name).regionOfDefinition(args.time); }, projectRegion(host()), [&](const KernelProgram& program) { return kernelValues(program, snapshot); });
}

std::optional<ClipRegions> KernelImageEffect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	return kernelRegionsOfInterest(kernels_, [&](const std::string& name) { return clip(name).regionOfDefinition(args.time); }, args, [&](const KernelProgram& program) { return kernelValues(program, snapshot); });
}

KernelValueMap KernelImageEffect::kernelValues(const KernelProgram& program, const RenderSnapshot& snapshot) const
{
	KernelValueMap values = snapshot.values();
	computeValues(program, snapshot, values);
	return values;
}

std::vector<std::string> KernelImageEffect::kernelSources() const
{
	return kernelSourceClips(kernels_, clips());
}

Error KernelImageEffect::filter(RenderFrame& frame, const InputImage&)
{
	const KernelProgram* primary = kernels_.primary();
	return primary != nullptr ? runKernel(frame, primary->record.name) : Error::make(ErrorCode::NotFound, "The effect has no kernel");
}

Error KernelImageEffect::runKernel(RenderFrame& frame, std::string_view name, const KernelValueMap* values)
{
	const KernelProgram* program = kernels_.find(name);
	if (program == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect has no such kernel").with("kernel", std::string(name));
	}
	const KernelValueMap computed = values == nullptr ? kernelValues(*program, frame.snapshot) : KernelValueMap{};
	return ofxgrip::runKernel(frame, {.program = *program,
	                                  .values = values != nullptr ? *values : computed,
	                                  .cacheKey = host().pluginId() + "." + program->record.name,
	                                  .log = host().log(),
	                                  .cpuAccelerator = accelerator_,
	                                  .sources = kernelSources(),
	                                  .prepare = [this, program](KernelDispatch& dispatch) { prepareDispatch(dispatch, *program); }});
}

OFXGRIP_NAMESPACE_END
