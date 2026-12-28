// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/adapters/fxgrip/SpaceEffect.hpp>

#include <ofxgrip/adapters/fxgrip/SceneExtension.hpp>
#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>

OFXGRIP_FXGRIP_NAMESPACE_BEGIN

// ---- SpaceEffect --------------------------------------------------------------------------------

Error SpaceEffect::buildParticles(const RenderContext&, const SceneSnapshot&, std::vector<ParticleSprite>&)
{
	return Error::none();
}

Error SpaceEffect::onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot&, std::map<std::string, RectD>& regions, bool& handled)
{
	if (const std::optional<RectD> source = clip(kClipSource).regionOfDefinition(args.time)) {
		regions[kClipSource] = *source;
		handled = true;
	}
	return Error::none();
}

Error SpaceEffect::render(RenderContext& context)
{
	return stage_.render(context, services().log(), [&](const SceneSnapshot& scene, std::vector<ParticleSprite>& out) { return buildParticles(context, scene, out); }, simulationSignature(context.snapshot));
}

// ---- SpaceEffectFactory -------------------------------------------------------------------------

SpaceEffectFactory::SpaceEffectFactory(EffectManifest base, ParameterId firstSceneId, unsigned lightCount) : manifest_(std::move(base))
{
	registerKernelBackends();
	addSceneParameters(manifest_, firstSceneId, lightCount);
	manifest_.capabilities.cpuRender = true;
	manifest_.capabilities.metalRender = hasSceneKernelBuild(GpuApi::Metal);
	manifest_.capabilities.cudaRender = hasSceneKernelBuild(GpuApi::Cuda);
	manifest_.capabilities.openCLRender = hasSceneKernelBuild(GpuApi::OpenCL);
	manifest_.capabilities.openGLRender = false;
	// Particles move while every parameter stands still.
	manifest_.capabilities.frameVarying = true;
	if (Error e = manifest_.validate()) {
		error_ = e;
	}
}

void SpaceEffectFactory::onLoad(const HostProfile&, LogService& log)
{
	cpuAccelerator_ = openCpuAccelerator(cpuAccelerator_, &log);
	// A GPU path stays declared only when this machine loads the scene kernel's build for it.
	manifest_.capabilities.metalRender = manifest_.capabilities.metalRender && SpaceStage::runsOn(GpuApi::Metal, &log);
	manifest_.capabilities.cudaRender = manifest_.capabilities.cudaRender && SpaceStage::runsOn(GpuApi::Cuda, &log);
	manifest_.capabilities.openCLRender = manifest_.capabilities.openCLRender && SpaceStage::runsOn(GpuApi::OpenCL, &log);
	manifest_.capabilities.cudaStream = manifest_.capabilities.cudaStream && manifest_.capabilities.cudaRender;
	if (error_) {
		log.error("The Space effect's manifest is invalid: " + error_.describe());
	}
}

std::unique_ptr<Effect> SpaceEffectFactory::finish(std::unique_ptr<SpaceEffect> effect)
{
	if (effect) {
		effect->setCpuAccelerator(cpuAccelerator_);
		if (sceneEngineMaker_) {
			effect->setSceneEngine(sceneEngineMaker_());
		}
	}
	return effect;
}

void SpaceEffectFactory::setSceneEngineMaker(SceneEngineMaker maker)
{
	sceneEngineMaker_ = std::move(maker);
	const bool kernelOnly = !sceneEngineMaker_;
	manifest_.capabilities.metalRender = kernelOnly && hasSceneKernelBuild(GpuApi::Metal);
	manifest_.capabilities.cudaRender = kernelOnly && hasSceneKernelBuild(GpuApi::Cuda);
	manifest_.capabilities.openCLRender = kernelOnly && hasSceneKernelBuild(GpuApi::OpenCL);
}

OFXGRIP_FXGRIP_NAMESPACE_END
