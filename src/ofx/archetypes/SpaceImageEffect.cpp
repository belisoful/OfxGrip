// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <ofxgrip/ofx/archetypes/SpaceImageEffect.hpp>

#include <ofxgrip/ofx/archetypes/KernelProgram.hpp>
#include <ofxgrip/ofx/features/SceneCapture.hpp>

OFXGRIP_NAMESPACE_BEGIN

void SpaceImageEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Filter, EffectKind::General};
	effect.metalRender = !hasEngine();
	effect.cudaRender = !hasEngine();
	effect.openCLRender = !hasEngine();
	// Particles move while every parameter stands still.
	effect.frameVarying = true;
	configure(effect);
	effect.metalRender = effect.metalRender && SpaceStage::runsOn(GpuApi::Metal, effect.log);
	effect.cudaRender = effect.cudaRender && SpaceStage::runsOn(GpuApi::Cuda, effect.log);
	effect.openCLRender = effect.openCLRender && SpaceStage::runsOn(GpuApi::OpenCL, effect.log);
	effect.cudaStream = effect.cudaStream && effect.cudaRender;
}

void SpaceImageEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource).optional();
	}
	declare(context);
	context.add<SceneCapture>(lightCount_);
	if (context.purpose() == DescribePurpose::Instance) {
		stage_.setCpuAccelerator(openCpuAccelerator(cpuAccelerator(), nullptr));
		stage_.setEngine(makeEngine());
	}
}

Error SpaceImageEffect::particles(const RenderFrame&, const SceneSnapshot&, std::vector<ParticleSprite>&)
{
	return Error::none();
}

std::optional<ClipRegions> SpaceImageEffect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot&)
{
	const std::optional<RectD> source = clip(kClipSource).regionOfDefinition(args.time);
	return source ? std::optional<ClipRegions>(ClipRegions{{kClipSource, *source}}) : std::nullopt;
}

Error SpaceImageEffect::render(RenderFrame& frame)
{
	return stage_.render(frame, host().log(), [&](const SceneSnapshot& scene, std::vector<ParticleSprite>& out) { return particles(frame, scene, out); }, simulationSignature(frame.snapshot));
}

OFXGRIP_NAMESPACE_END
