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

std::vector<std::string> KernelImageEffect::kernelSources() const
{
	std::vector<std::string> sources;
	for (const ClipDeclaration& clip : clips()) {
		bool keyed = clip.mask;
		for (const KernelProgram& program : kernels_.programs()) {
			const KernelBinding* binding = program.metadata.bindingForKey(clip.name);
			keyed = keyed || (binding != nullptr && binding->type == ParameterType::ImageRef);
		}
		if (!keyed) {
			sources.push_back(clip.name);
		}
	}
	return sources;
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
	return ofxgrip::runKernel(frame, {.program = *program,
	                                  .values = values != nullptr ? *values : frame.snapshot.values(),
	                                  .cacheKey = host().pluginId() + "." + program->record.name,
	                                  .log = host().log(),
	                                  .cpuAccelerator = accelerator_,
	                                  .sources = kernelSources(),
	                                  .prepare = [this, program](KernelDispatch& dispatch) { prepareDispatch(dispatch, *program); }});
}

OFXGRIP_NAMESPACE_END
