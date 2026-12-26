// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/KernelImageEffect.hpp>

#include <utility>

OFXGRIP_NAMESPACE_BEGIN

template <typename Base>
void KernelArchetype<Base>::prepare(EffectDescriptor& effect)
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

template <typename Base>
void KernelArchetype<Base>::conclude(EffectDescriptor& effect)
{
	for (const auto& [api, declared] : {std::pair{GpuApi::Metal, &effect.metalRender}, std::pair{GpuApi::Cuda, &effect.cudaRender}, std::pair{GpuApi::OpenCL, &effect.openCLRender}}) {
		*declared = *declared && kernels_.loadOn(api, effect.log) && (!effect.colourManagement || kernelsConvertColorOn(api, effect.log));
	}
	effect.cudaStream = effect.cudaStream && effect.cudaRender;
}

template <typename Base>
void KernelArchetype<Base>::prepareContext(ContextDescriptor& context)
{
	declareKernels(context, kernels_);
	if (context.purpose() == DescribePurpose::Instance) {
		accelerator_ = openCpuAccelerator(cpuAccelerator(), nullptr);
	}
}

template <typename Base>
std::optional<ClipFrames> KernelArchetype<Base>::framesNeeded(Time time, const RenderSnapshot& snapshot)
{
	return kernelFramesNeeded(kernels_, time, snapshot.info(), [&](const KernelProgram& program) { return kernelValues(program, snapshot); });
}

template <typename Base>
std::optional<RectD> KernelArchetype<Base>::regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	return kernelRegionOfDefinition(kernels_, kernelSources(), [&](const std::string& name) { return this->clip(name).regionOfDefinition(args.time); }, emptyExtent(snapshot), [&](const KernelProgram& program) { return kernelValues(program, snapshot); }, [&](const KernelProgram& program) {
		KernelImageMap images;
		computeImages(program, snapshot, images);
		return images;
	});
}

template <typename Base>
std::optional<ClipRegions> KernelArchetype<Base>::regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot)
{
	return kernelRegionsOfInterest(kernels_, [&](const std::string& name) { return this->clip(name).regionOfDefinition(args.time); }, args, [&](const KernelProgram& program) { return kernelValues(program, snapshot); });
}

template <typename Base>
KernelValueMap KernelArchetype<Base>::kernelValues(const KernelProgram& program, const RenderSnapshot& snapshot) const
{
	KernelValueMap values = snapshot.values();
	computeValues(program, snapshot, values);
	return values;
}

template <typename Base>
std::vector<std::string> KernelArchetype<Base>::kernelSources() const
{
	return kernelSourceClips(kernels_, this->clips());
}

template <typename Base>
RectD KernelArchetype<Base>::emptyExtent(const RenderSnapshot&)
{
	return projectRegion(this->host());
}

template <typename Base>
Error KernelArchetype<Base>::runPrimary(RenderFrame& frame, const KernelValueMap* values)
{
	const KernelProgram* primary = kernels_.primary();
	return primary != nullptr ? runKernel(frame, primary->record.name, values) : Error::make(ErrorCode::NotFound, "The effect has no kernel");
}

template <typename Base>
Error KernelArchetype<Base>::runKernel(RenderFrame& frame, std::string_view name, const KernelValueMap* values)
{
	const KernelProgram* program = kernels_.find(name);
	if (program == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect has no such kernel").with("kernel", std::string(name));
	}
	const KernelValueMap computed = values == nullptr ? kernelValues(*program, frame.snapshot) : KernelValueMap{};
	KernelImageMap images;
	computeImages(*program, frame.snapshot, images);
	return ofxgrip::runKernel(frame, {.program = *program,
	                                  .values = values != nullptr ? *values : computed,
	                                  .cacheKey = this->host().pluginId() + "." + program->record.name,
	                                  .log = this->host().log(),
	                                  .cpuAccelerator = accelerator_,
	                                  .sources = kernelSources(),
	                                  .images = std::move(images),
	                                  .prepare = [this, program](KernelDispatch& dispatch) { prepareDispatch(dispatch, *program); }});
}

template class KernelArchetype<FilterEffect>;
template class KernelArchetype<GeneratorEffect>;
template class KernelArchetype<TransitionEffect>;

Error KernelImageEffect::filter(RenderFrame& frame, const InputImage&)
{
	return runPrimary(frame);
}

Error KernelImageGenerator::render(RenderFrame& frame)
{
	return runPrimary(frame);
}

RectD KernelImageGenerator::emptyExtent(const RenderSnapshot& snapshot)
{
	return userPicksExtent() ? extent().region(snapshot) : projectRegion(host());
}

Error KernelTransitionEffect::blend(RenderFrame& frame, const InputImage&, const InputImage&, double amount)
{
	const KernelProgram* primary = kernels().primary();
	if (primary == nullptr) {
		return runPrimary(frame);
	}
	KernelValueMap values = kernelValues(*primary, frame.snapshot);
	setKernelValue(values, primary->metadata, "transition", Value(amount));
	return runPrimary(frame, &values);
}

OFXGRIP_NAMESPACE_END
